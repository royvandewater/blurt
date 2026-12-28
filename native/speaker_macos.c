#include <dlfcn.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t OSStatus;
typedef struct OpaqueUnit *AudioUnit;
typedef struct OpaqueComponent *AudioComponent;

typedef struct {
    uint32_t type, subtype, manufacturer, flags, flags_mask;
} ComponentDescription;

typedef struct {
    double rate;
    uint32_t format, flags, packet_bytes, packet_frames, frame_bytes, channels, channel_bits, reserved;
} StreamFormat;

typedef struct {
    uint32_t channels, bytes;
    void *data;
} Buffer;

typedef struct {
    uint32_t count;
    Buffer buffers[];
} BufferList;

typedef struct {
    double sample_time;
    uint64_t host_time;
} TimeStamp;

typedef struct {
    uint32_t selector, scope, element;
} PropertyAddress;

typedef struct {
    OSStatus (*render)(void *, uint32_t *, const TimeStamp *, uint32_t, uint32_t, BufferList *);
    void *context;
} RenderCallback;

struct system_audio {
    AudioComponent (*find)(AudioComponent, const ComponentDescription *);
    OSStatus (*create)(AudioComponent, AudioUnit *);
    OSStatus (*set)(AudioUnit, uint32_t, uint32_t, uint32_t, const void *, uint32_t);
    OSStatus (*get)(AudioUnit, uint32_t, uint32_t, uint32_t, void *, uint32_t *);
    OSStatus (*initialize)(AudioUnit);
    OSStatus (*start)(AudioUnit);
    OSStatus (*stop)(AudioUnit);
    OSStatus (*dispose)(AudioUnit);
    OSStatus (*device)(uint32_t, const PropertyAddress *, uint32_t, const void *, uint32_t *, void *);
};

struct block {
    struct block *_Atomic next;
    size_t count;
    float samples[];
};

struct speaker {
    struct system_audio audio;
    AudioUnit unit;
    pthread_t starter;
    double rate;
    uint32_t repeats;
    struct block *oldest;
    struct block *newest;
    struct block *_Atomic playing;
    size_t at;
    uint64_t added;
    _Atomic uint64_t taken;
    _Atomic uint64_t heard_by;
    _Atomic uint64_t latency;
    _Atomic OSStatus problem;
};

enum {
    LOWEST_RATE = 1000,
    NO_SYSTEM_AUDIO = -1,
    NO_COMPONENT = -2,
    STREAM_FORMAT = 8,
    RENDER_CALLBACK = 23,
    CURRENT_DEVICE = 2000,
    GLOBAL_SCOPE = 0,
    INPUT_SCOPE = 1,
    FLOAT_PACKED_SEPARATE = 1 | 8 | 32,
};

static uint64_t nanoseconds(uint64_t ticks) {
    mach_timebase_info_data_t base;
    mach_timebase_info(&base);
    return (uint64_t)((__uint128_t)ticks * base.numer / base.denom);
}

static struct block *new_block(size_t count) {
    struct block *block = malloc(sizeof(struct block) + count * sizeof(float));
    if (!block) abort();
    atomic_init(&block->next, NULL);
    block->count = count;
    return block;
}

static OSStatus render(void *context, uint32_t *flags, const TimeStamp *time, uint32_t bus, uint32_t frames, BufferList *output) {
    (void)flags;
    (void)bus;
    struct speaker *speaker = context;
    struct block *block = atomic_load_explicit(&speaker->playing, memory_order_relaxed);
    uint32_t filled = 0;
    while (filled < frames) {
        if (speaker->at == block->count) {
            struct block *next = atomic_load_explicit(&block->next, memory_order_acquire);
            if (!next) break;
            block = next;
            speaker->at = 0;
            continue;
        }
        size_t count = block->count - speaker->at;
        if (count > frames - filled) count = frames - filled;
        for (uint32_t channel = 0; channel < output->count; channel++) {
            memcpy((float *)output->buffers[channel].data + filled, block->samples + speaker->at, count * sizeof(float));
        }
        speaker->at += count;
        filled += count;
    }
    for (uint32_t channel = 0; channel < output->count; channel++) {
        memset((float *)output->buffers[channel].data + filled, 0, (frames - filled) * sizeof(float));
    }
    if (filled) {
        atomic_store_explicit(&speaker->heard_by, nanoseconds(time->host_time) + (uint64_t)(filled / speaker->rate * 1e9), memory_order_relaxed);
        atomic_fetch_add_explicit(&speaker->taken, filled, memory_order_release);
    }
    atomic_store_explicit(&speaker->playing, block, memory_order_release);
    return 0;
}

static int find_system_audio(struct system_audio *audio) {
    void *library = dlopen("/System/Library/Frameworks/AudioToolbox.framework/AudioToolbox", RTLD_NOW);
    void *devices = dlopen("/System/Library/Frameworks/CoreAudio.framework/CoreAudio", RTLD_NOW);
    if (!library || !devices) return 0;
    *(void **)&audio->find = dlsym(library, "AudioComponentFindNext");
    *(void **)&audio->create = dlsym(library, "AudioComponentInstanceNew");
    *(void **)&audio->set = dlsym(library, "AudioUnitSetProperty");
    *(void **)&audio->get = dlsym(library, "AudioUnitGetProperty");
    *(void **)&audio->initialize = dlsym(library, "AudioUnitInitialize");
    *(void **)&audio->start = dlsym(library, "AudioOutputUnitStart");
    *(void **)&audio->stop = dlsym(library, "AudioOutputUnitStop");
    *(void **)&audio->dispose = dlsym(library, "AudioComponentInstanceDispose");
    *(void **)&audio->device = dlsym(devices, "AudioObjectGetPropertyData");
    return audio->find && audio->create && audio->set && audio->get && audio->initialize && audio->start && audio->stop &&
           audio->dispose && audio->device;
}

static uint64_t device_latency(struct speaker *speaker) {
    uint32_t device = 0, frames = 0, size = sizeof(device);
    double rate = 0;
    if (speaker->audio.get(speaker->unit, CURRENT_DEVICE, GLOBAL_SCOPE, 0, &device, &size)) return 0;
    size = sizeof(frames);
    if (speaker->audio.device(device, &(PropertyAddress){'ltnc', 'outp', 0}, 0, NULL, &size, &frames)) return 0;
    size = sizeof(rate);
    if (speaker->audio.device(device, &(PropertyAddress){'nsrt', 'glob', 0}, 0, NULL, &size, &rate) || rate <= 0) return 0;
    return (uint64_t)(frames / rate * 1e9);
}

static OSStatus begin(struct speaker *speaker) {
    if (!find_system_audio(&speaker->audio)) return NO_SYSTEM_AUDIO;
    AudioComponent component = speaker->audio.find(NULL, &(ComponentDescription){'auou', 'def ', 'appl', 0, 0});
    if (!component) return NO_COMPONENT;
    OSStatus status = speaker->audio.create(component, &speaker->unit);
    if (status) return status;
    StreamFormat format = {speaker->rate, 'lpcm', FLOAT_PACKED_SEPARATE, 4, 1, 4, 2, 32, 0};
    status = speaker->audio.set(speaker->unit, STREAM_FORMAT, INPUT_SCOPE, 0, &format, sizeof(format));
    if (status) return status;
    RenderCallback callback = {render, speaker};
    status = speaker->audio.set(speaker->unit, RENDER_CALLBACK, INPUT_SCOPE, 0, &callback, sizeof(callback));
    if (status) return status;
    status = speaker->audio.initialize(speaker->unit);
    if (status) return status;
    atomic_store(&speaker->latency, device_latency(speaker));
    return speaker->audio.start(speaker->unit);
}

static void *start(void *context) {
    struct speaker *speaker = context;
    atomic_store(&speaker->problem, begin(speaker));
    return NULL;
}

uint64_t blurt_speaker_open(uint32_t rate) {
    struct speaker *speaker = calloc(1, sizeof(struct speaker));
    if (!speaker) abort();
    speaker->repeats = rate < LOWEST_RATE ? (LOWEST_RATE + rate - 1) / rate : 1;
    speaker->rate = (double)rate * speaker->repeats;
    speaker->oldest = speaker->newest = new_block(0);
    atomic_init(&speaker->playing, speaker->oldest);
    if (pthread_create(&speaker->starter, NULL, start, speaker)) abort();
    return (uint64_t)(uintptr_t)speaker;
}

void blurt_speaker_add(uint64_t handle, const float *samples, size_t count) {
    struct speaker *speaker = (struct speaker *)(uintptr_t)handle;
    struct block *playing = atomic_load_explicit(&speaker->playing, memory_order_acquire);
    while (speaker->oldest != playing) {
        struct block *next = atomic_load_explicit(&speaker->oldest->next, memory_order_relaxed);
        free(speaker->oldest);
        speaker->oldest = next;
    }
    struct block *block = new_block(count * speaker->repeats);
    for (size_t index = 0; index < block->count; index++) block->samples[index] = samples[index / speaker->repeats];
    speaker->added += block->count;
    atomic_store_explicit(&speaker->newest->next, block, memory_order_release);
    speaker->newest = block;
}

uint64_t blurt_speaker_remaining(uint64_t handle) {
    struct speaker *speaker = (struct speaker *)(uintptr_t)handle;
    uint64_t taken = atomic_load_explicit(&speaker->taken, memory_order_acquire);
    uint64_t waiting = (uint64_t)((speaker->added - taken) / speaker->rate * 1e9);
    if (!taken) return waiting;
    uint64_t heard_by = atomic_load_explicit(&speaker->heard_by, memory_order_relaxed) + atomic_load(&speaker->latency);
    uint64_t now = nanoseconds(mach_absolute_time());
    return waiting + (heard_by > now ? heard_by - now : 0);
}

int32_t blurt_speaker_problem(uint64_t handle) {
    return atomic_load(&((struct speaker *)(uintptr_t)handle)->problem);
}

void blurt_speaker_close(uint64_t handle) {
    struct speaker *speaker = (struct speaker *)(uintptr_t)handle;
    pthread_join(speaker->starter, NULL);
    if (speaker->unit) {
        speaker->audio.stop(speaker->unit);
        speaker->audio.dispose(speaker->unit);
    }
    while (speaker->oldest) {
        struct block *next = atomic_load(&speaker->oldest->next);
        free(speaker->oldest);
        speaker->oldest = next;
    }
    free(speaker);
}
