#include "onnxruntime/onnxruntime_c_api.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

#define STRINGIFY(value) #value
#define TO_STRING(value) STRINGIFY(value)

#ifdef __APPLE__
#define INSTALL_ADVICE "run: brew install onnxruntime"
#define UPGRADE_ADVICE "run: brew upgrade onnxruntime"
#else
#define INSTALL_ADVICE "get version 1." TO_STRING(ORT_API_VERSION) " or later from " \
    "https://github.com/microsoft/onnxruntime/releases and add the folder that holds its libonnxruntime.so.1 to LD_LIBRARY_PATH"
#define UPGRADE_ADVICE INSTALL_ADVICE
#endif

static _Thread_local char last_error[512];
static _Thread_local float *samples;
static _Thread_local size_t sample_count;

typedef struct Model {
    char *path;
    OrtSession *session;
    struct Model *next;
} Model;

static pthread_mutex_t loading = PTHREAD_MUTEX_INITIALIZER;
static OrtEnv *env;
static Model *models;

static int failed(const OrtApi *ort, OrtStatus *status) {
    if (status == NULL) return 0;
    snprintf(last_error, sizeof last_error, "%s", ort->GetErrorMessage(status));
    ort->ReleaseStatus(status);
    return 1;
}

static const OrtApi *load_onnxruntime(void) {
    void *library = dlopen("/opt/homebrew/lib/libonnxruntime.1.dylib", RTLD_NOW);
    if (library == NULL) library = dlopen("/usr/local/lib/libonnxruntime.1.dylib", RTLD_NOW);
    if (library == NULL) library = dlopen("libonnxruntime.so.1", RTLD_NOW);
    if (library == NULL) {
        snprintf(last_error, sizeof last_error, "onnxruntime is not installed; " INSTALL_ADVICE);
        return NULL;
    }
    const OrtApiBase *(*get_api_base)(void) = (const OrtApiBase *(*)(void))dlsym(library, "OrtGetApiBase");
    const OrtApi *ort = get_api_base == NULL ? NULL : get_api_base()->GetApi(ORT_API_VERSION);
    if (ort == NULL) {
        snprintf(last_error, sizeof last_error, "onnxruntime is too old; " UPGRADE_ADVICE);
    }
    return ort;
}

static int thread_count(void) {
    int count = 0;
#ifdef __APPLE__
    size_t size = sizeof count;
    if (sysctlbyname("hw.perflevel0.physicalcpu", &count, &size, NULL, 0) != 0) return 0;
#endif
    return count;
}

static OrtSession *load_session(const OrtApi *ort, const char *path) {
    OrtSessionOptions *options = NULL;
    OrtSession *session = NULL;

    if (env == NULL && failed(ort, ort->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "blurt", &env))) goto done;
    if (failed(ort, ort->CreateSessionOptions(&options))) goto done;
    if (failed(ort, ort->SetSessionGraphOptimizationLevel(options, ORT_DISABLE_ALL))) goto done;
    if (failed(ort, ort->SetIntraOpNumThreads(options, thread_count()))) goto done;
    if (failed(ort, ort->CreateSession(env, path, options, &session))) goto done;

done:
    if (options) ort->ReleaseSessionOptions(options);
    return session;
}

static OrtSession *session_for(const OrtApi *ort, const uint8_t *path, size_t path_len) {
    char *wanted = calloc(path_len + 1, 1);
    memcpy(wanted, path, path_len);

    pthread_mutex_lock(&loading);
    Model *model = models;
    while (model != NULL && strcmp(model->path, wanted) != 0) model = model->next;
    OrtSession *session = model == NULL ? load_session(ort, wanted) : model->session;
    if (model == NULL && session != NULL) {
        model = malloc(sizeof *model);
        *model = (Model){wanted, session, models};
        models = model;
        wanted = NULL;
    }
    pthread_mutex_unlock(&loading);

    free(wanted);
    return session;
}

int64_t blurt_synthesize(const uint8_t *path, size_t path_len, const int64_t *tokens, size_t token_count,
                         const float *style, size_t style_len, float speed) {
    const OrtApi *ort = load_onnxruntime();
    OrtMemoryInfo *memory = NULL;
    OrtValue *inputs[3] = {NULL, NULL, NULL};
    OrtValue *output = NULL;
    OrtTensorTypeAndShapeInfo *info = NULL;
    float *data = NULL;
    int64_t result = -1;

    if (ort == NULL) return -1;
    OrtSession *session = session_for(ort, path, path_len);
    if (session == NULL) return -1;

    const int64_t token_shape[] = {1, (int64_t)token_count};
    const int64_t style_shape[] = {1, (int64_t)style_len};
    const int64_t speed_shape[] = {1};
    const char *input_names[] = {"input_ids", "style", "speed"};
    const char *output_names[] = {"waveform"};

    if (failed(ort, ort->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory))) goto done;
    if (failed(ort, ort->CreateTensorWithDataAsOrtValue(memory, (void *)tokens, token_count * sizeof *tokens, token_shape, 2,
                                                       ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64, &inputs[0]))) goto done;
    if (failed(ort, ort->CreateTensorWithDataAsOrtValue(memory, (void *)style, style_len * sizeof *style, style_shape, 2,
                                                       ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inputs[1]))) goto done;
    if (failed(ort, ort->CreateTensorWithDataAsOrtValue(memory, &speed, sizeof speed, speed_shape, 1,
                                                       ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &inputs[2]))) goto done;
    if (failed(ort, ort->Run(session, NULL, input_names, (const OrtValue *const *)inputs, 3, output_names, 1, &output))) goto done;
    if (failed(ort, ort->GetTensorTypeAndShape(output, &info))) goto done;
    if (failed(ort, ort->GetTensorShapeElementCount(info, &sample_count))) goto done;
    if (failed(ort, ort->GetTensorMutableData(output, (void **)&data))) goto done;
    free(samples);
    samples = malloc(sample_count * sizeof *samples);
    memcpy(samples, data, sample_count * sizeof *samples);
    result = (int64_t)sample_count;

done:
    if (info) ort->ReleaseTensorTypeAndShapeInfo(info);
    if (output) ort->ReleaseValue(output);
    for (int i = 0; i < 3; i++) if (inputs[i]) ort->ReleaseValue(inputs[i]);
    if (memory) ort->ReleaseMemoryInfo(memory);
    return result;
}

void blurt_take_samples(float *out, size_t count) {
    memcpy(out, samples, (count < sample_count ? count : sample_count) * sizeof *samples);
    free(samples);
    samples = NULL;
    sample_count = 0;
}

int64_t blurt_last_error(uint8_t *out, size_t capacity) {
    size_t length = strlen(last_error);
    if (length > capacity) length = capacity;
    memcpy(out, last_error, length);
    return (int64_t)length;
}
