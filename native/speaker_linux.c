#include "samples.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>

struct chunk {
    uint32_t offset, size;
    int32_t stride, flags;
};

struct data {
    uint32_t type, flags;
    int64_t fd;
    uint32_t map_offset, max_size;
    void *data;
    struct chunk *chunk;
};

struct contents {
    uint32_t metas, datas;
    void *meta;
    struct data *data;
};

struct buffer {
    struct contents *contents;
    void *user_data;
    uint64_t size, requested;
};

struct moment {
    int64_t now;
    uint32_t numerator, denominator;
    uint64_t ticks;
    int64_t delay;
    uint64_t queued, buffered;
    uint32_t queued_buffers, available_buffers;
    uint64_t size;
};

struct stream_events {
    uint32_t version;
    void (*destroy)(void *);
    void (*state_changed)(void *, int, int, const char *);
    void (*control_info)(void *, uint32_t, const void *);
    void (*io_changed)(void *, uint32_t, void *, uint32_t);
    void (*param_changed)(void *, uint32_t, const void *);
    void (*add_buffer)(void *, struct buffer *);
    void (*remove_buffer)(void *, struct buffer *);
    void (*process)(void *);
    void (*drained)(void *);
};

struct property {
    uint32_t key, flags, size, type, value, padding;
};

struct format {
    uint32_t size, type, object, id;
    struct property media, encoding, sample, rate, channels;
    uint32_t position_key, position_flags, position_size, position_type;
    uint32_t channel_size, channel_type, channel, padding;
};

struct listener {
    void *next, *previous;
    const void *callbacks;
    void *context;
    void (*removed)(struct listener *);
    void *owner;
};

struct pipewire {
    void (*init)(int *, char ***);
    const char *(*version)(void);
    void *(*new_loop)(const char *, const void *);
    void *(*inner_loop)(void *);
    int (*start_loop)(void *);
    void (*stop_loop)(void *);
    void (*free_loop)(void *);
    void *(*new_properties)(const char *, ...);
    void *(*new_context)(void *, void *, size_t);
    void *(*connect_context)(void *, void *, size_t);
    void (*free_context)(void *);
    void *(*new_stream)(void *, const char *, void *);
    void (*listen)(void *, struct listener *, const struct stream_events *, void *);
    int (*connect)(void *, int, uint32_t, int, const void **, uint32_t);
    void (*free_stream)(void *);
    struct buffer *(*next_buffer)(void *);
    int (*play_buffer)(void *, struct buffer *);
    int (*time)(void *, struct moment *);
    int (*sized_time)(void *, struct moment *, size_t);
};

struct speaker {
    struct queue queue;
    struct listener listener;
    void *loop;
    void *context;
    void *stream;
    _Atomic int32_t problem;
};

enum {
    NO_PIPEWIRE = -3,
    STOPPED = -4,
    FAILED_STATE = -1,
    UNCONNECTED_STATE = 0,
    OUTPUT = 1,
    ANY_DEVICE = -1,
    AUTOCONNECT = 1,
    MAP_BUFFERS = 4,
    PROCESS_IN_REAL_TIME = 16,
    ID = 3,
    INT = 4,
    ARRAY = 13,
    OBJECT = 15,
    FORMAT = 0x40003,
    OFFERED_FORMATS = 3,
    MEDIA_TYPE = 1,
    MEDIA_SUBTYPE = 2,
    AUDIO = 1,
    RAW = 1,
    SAMPLE_FORMAT = 0x10001,
    SAMPLE_RATE = 0x10003,
    CHANNELS = 0x10004,
    CHANNEL_POSITIONS = 0x10005,
    FLOAT_LITTLE_ENDIAN = 0x11b,
    MONO = 2,
};

static struct pipewire pipewire;
static int pipewire_found;

static void find_pipewire(void) {
    void *library = dlopen("libpipewire-0.3.so.0", RTLD_NOW);
    if (!library) return;
    *(void **)&pipewire.init = dlsym(library, "pw_init");
    *(void **)&pipewire.version = dlsym(library, "pw_get_library_version");
    *(void **)&pipewire.new_loop = dlsym(library, "pw_thread_loop_new");
    *(void **)&pipewire.inner_loop = dlsym(library, "pw_thread_loop_get_loop");
    *(void **)&pipewire.start_loop = dlsym(library, "pw_thread_loop_start");
    *(void **)&pipewire.stop_loop = dlsym(library, "pw_thread_loop_stop");
    *(void **)&pipewire.free_loop = dlsym(library, "pw_thread_loop_destroy");
    *(void **)&pipewire.new_properties = dlsym(library, "pw_properties_new");
    *(void **)&pipewire.new_stream = dlsym(library, "pw_stream_new");
    *(void **)&pipewire.listen = dlsym(library, "pw_stream_add_listener");
    *(void **)&pipewire.new_context = dlsym(library, "pw_context_new");
    *(void **)&pipewire.connect_context = dlsym(library, "pw_context_connect");
    *(void **)&pipewire.free_context = dlsym(library, "pw_context_destroy");
    *(void **)&pipewire.connect = dlsym(library, "pw_stream_connect");
    *(void **)&pipewire.free_stream = dlsym(library, "pw_stream_destroy");
    *(void **)&pipewire.next_buffer = dlsym(library, "pw_stream_dequeue_buffer");
    *(void **)&pipewire.play_buffer = dlsym(library, "pw_stream_queue_buffer");
    *(void **)&pipewire.time = dlsym(library, "pw_stream_get_time");
    *(void **)&pipewire.sized_time = dlsym(library, "pw_stream_get_time_n");
    pipewire_found = pipewire.init && pipewire.version && pipewire.new_loop && pipewire.inner_loop && pipewire.start_loop && pipewire.stop_loop &&
                     pipewire.free_loop && pipewire.new_properties && pipewire.new_context &&
                     pipewire.connect_context && pipewire.free_context && pipewire.new_stream && pipewire.listen && pipewire.connect && pipewire.free_stream && pipewire.next_buffer && pipewire.play_buffer &&
                     (pipewire.time || pipewire.sized_time);
    if (pipewire_found) pipewire.init(NULL, NULL);
}

static const char *real_time_settings(void) {
    int major = 0, minor = 0;
    sscanf(pipewire.version(), "%d.%d", &major, &minor);
    return major == 0 || (major == 1 && minor < 3) ? "client-rt.conf" : "client.conf";
}

static uint64_t clock_now(void) {
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (uint64_t)time.tv_sec * 1000000000 + (uint64_t)time.tv_nsec;
}

static uint64_t delay(struct speaker *speaker) {
    struct moment moment = {0};
    int status = pipewire.sized_time ? pipewire.sized_time(speaker->stream, &moment, sizeof(moment)) : pipewire.time(speaker->stream, &moment);
    if (status < 0 || !moment.denominator) return 0;
    double seconds = (moment.queued + moment.buffered) / speaker->queue.rate;
    if (moment.delay > 0) seconds += (double)moment.delay * moment.numerator / moment.denominator;
    return (uint64_t)(seconds * 1e9);
}

static void process(void *context) {
    struct speaker *speaker = context;
    struct buffer *buffer = pipewire.next_buffer(speaker->stream);
    if (!buffer) return;
    struct data *data = buffer->contents->data;
    size_t count = data->max_size / sizeof(float);
    if (pipewire.sized_time && buffer->requested && buffer->requested < count) count = buffer->requested;
    if (data->data) queue_take(&speaker->queue, data->data, count, clock_now() + delay(speaker));
    else count = 0;
    data->chunk->offset = 0;
    data->chunk->stride = sizeof(float);
    data->chunk->size = (uint32_t)(count * sizeof(float));
    buffer->size = count;
    pipewire.play_buffer(speaker->stream, buffer);
}

static void state_changed(void *context, int before, int state, const char *detail) {
    (void)before;
    (void)detail;
    struct speaker *speaker = context;
    if (state == FAILED_STATE || state == UNCONNECTED_STATE) atomic_store(&speaker->problem, STOPPED);
}

static const struct stream_events events = {.state_changed = state_changed, .process = process};

static int32_t begin(struct speaker *speaker) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, find_pipewire);
    if (!pipewire_found) return NO_PIPEWIRE;
    speaker->loop = pipewire.new_loop("blurt", NULL);
    if (!speaker->loop) return NO_PIPEWIRE;
    void *settings = pipewire.new_properties("config.name", real_time_settings(), NULL);
    speaker->context = pipewire.new_context(pipewire.inner_loop(speaker->loop), settings, 0);
    if (!speaker->context) return NO_PIPEWIRE;
    void *connection = pipewire.connect_context(speaker->context, NULL, 0);
    if (!connection) return NO_PIPEWIRE;
    void *properties = pipewire.new_properties("media.type", "Audio", "media.category", "Playback", "node.name", "blurt", NULL);
    speaker->stream = pipewire.new_stream(connection, "Speech", properties);
    if (!speaker->stream) return NO_PIPEWIRE;
    pipewire.listen(speaker->stream, &speaker->listener, &events, speaker);
    struct format format = {
        .size = sizeof(format) - 8,
        .type = OBJECT,
        .object = FORMAT,
        .id = OFFERED_FORMATS,
        .media = {MEDIA_TYPE, 0, 4, ID, AUDIO, 0},
        .encoding = {MEDIA_SUBTYPE, 0, 4, ID, RAW, 0},
        .sample = {SAMPLE_FORMAT, 0, 4, ID, FLOAT_LITTLE_ENDIAN, 0},
        .rate = {SAMPLE_RATE, 0, 4, INT, (uint32_t)speaker->queue.rate, 0},
        .channels = {CHANNELS, 0, 4, INT, 1, 0},
        .position_key = CHANNEL_POSITIONS,
        .position_size = 12,
        .position_type = ARRAY,
        .channel_size = 4,
        .channel_type = ID,
        .channel = MONO,
    };
    const void *offers[] = {&format};
    int flags = AUTOCONNECT | MAP_BUFFERS | PROCESS_IN_REAL_TIME;
    if (pipewire.connect(speaker->stream, OUTPUT, (uint32_t)ANY_DEVICE, flags, offers, 1) < 0) return NO_PIPEWIRE;
    return pipewire.start_loop(speaker->loop) < 0 ? STOPPED : 0;
}

uint64_t blurt_speaker_open(uint32_t rate) {
    struct speaker *speaker = calloc(1, sizeof(struct speaker));
    if (!speaker) abort();
    queue_open(&speaker->queue, rate);
    int32_t problem = begin(speaker);
    if (problem) atomic_store(&speaker->problem, problem);
    return (uint64_t)(uintptr_t)speaker;
}

void blurt_speaker_add(uint64_t handle, const float *samples, size_t count) {
    queue_add(&((struct speaker *)(uintptr_t)handle)->queue, samples, count);
}

uint64_t blurt_speaker_remaining(uint64_t handle) {
    return queue_remaining(&((struct speaker *)(uintptr_t)handle)->queue, clock_now(), 0);
}

int32_t blurt_speaker_problem(uint64_t handle) {
    return atomic_load(&((struct speaker *)(uintptr_t)handle)->problem);
}

void blurt_speaker_close(uint64_t handle) {
    struct speaker *speaker = (struct speaker *)(uintptr_t)handle;
    if (speaker->loop) pipewire.stop_loop(speaker->loop);
    if (speaker->stream) pipewire.free_stream(speaker->stream);
    if (speaker->context) pipewire.free_context(speaker->context);
    if (speaker->loop) pipewire.free_loop(speaker->loop);
    queue_close(&speaker->queue);
    free(speaker);
}
