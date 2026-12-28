#include <stddef.h>
#include <stdint.h>

uint64_t blurt_speaker_open(uint32_t rate) {
    (void)rate;
    return 0;
}

void blurt_speaker_add(uint64_t speaker, const float *samples, size_t count) {
    (void)speaker;
    (void)samples;
    (void)count;
}

uint64_t blurt_speaker_remaining(uint64_t speaker) {
    (void)speaker;
    return 0;
}

int32_t blurt_speaker_problem(uint64_t speaker) {
    (void)speaker;
    return -1;
}

void blurt_speaker_close(uint64_t speaker) {
    (void)speaker;
}
