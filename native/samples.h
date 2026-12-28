#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { LOWEST_RATE = 1000 };

struct block {
    struct block *_Atomic next;
    size_t count;
    float samples[];
};

struct queue {
    double rate;
    uint32_t repeats;
    struct block *oldest;
    struct block *newest;
    struct block *_Atomic playing;
    size_t at;
    uint64_t added;
    _Atomic uint64_t taken;
    _Atomic uint64_t heard_by;
};

static struct block *new_block(size_t count) {
    struct block *block = malloc(sizeof(struct block) + count * sizeof(float));
    if (!block) abort();
    atomic_init(&block->next, NULL);
    block->count = count;
    return block;
}

static void queue_open(struct queue *queue, uint32_t rate) {
    queue->repeats = rate < LOWEST_RATE ? (LOWEST_RATE + rate - 1) / rate : 1;
    queue->rate = (double)rate * queue->repeats;
    queue->oldest = queue->newest = new_block(0);
    atomic_init(&queue->playing, queue->oldest);
}

static void queue_add(struct queue *queue, const float *samples, size_t count) {
    struct block *playing = atomic_load_explicit(&queue->playing, memory_order_acquire);
    while (queue->oldest != playing) {
        struct block *next = atomic_load_explicit(&queue->oldest->next, memory_order_relaxed);
        free(queue->oldest);
        queue->oldest = next;
    }
    struct block *block = new_block(count * queue->repeats);
    for (size_t index = 0; index < block->count; index++) block->samples[index] = samples[index / queue->repeats];
    queue->added += block->count;
    atomic_store_explicit(&queue->newest->next, block, memory_order_release);
    queue->newest = block;
}

static void queue_take(struct queue *queue, float *output, size_t wanted, uint64_t starts_at) {
    struct block *block = atomic_load_explicit(&queue->playing, memory_order_relaxed);
    size_t filled = 0;
    while (filled < wanted) {
        if (queue->at == block->count) {
            struct block *next = atomic_load_explicit(&block->next, memory_order_acquire);
            if (!next) break;
            block = next;
            queue->at = 0;
            continue;
        }
        size_t count = block->count - queue->at;
        if (count > wanted - filled) count = wanted - filled;
        memcpy(output + filled, block->samples + queue->at, count * sizeof(float));
        queue->at += count;
        filled += count;
    }
    memset(output + filled, 0, (wanted - filled) * sizeof(float));
    if (filled) {
        atomic_store_explicit(&queue->heard_by, starts_at + (uint64_t)(filled / queue->rate * 1e9), memory_order_relaxed);
        atomic_fetch_add_explicit(&queue->taken, filled, memory_order_release);
    }
    atomic_store_explicit(&queue->playing, block, memory_order_release);
}

static uint64_t queue_remaining(struct queue *queue, uint64_t now, uint64_t latency) {
    uint64_t taken = atomic_load_explicit(&queue->taken, memory_order_acquire);
    uint64_t waiting = (uint64_t)((queue->added - taken) / queue->rate * 1e9);
    if (!taken) return waiting;
    uint64_t heard_by = atomic_load_explicit(&queue->heard_by, memory_order_relaxed) + latency;
    return waiting + (heard_by > now ? heard_by - now : 0);
}

static void queue_close(struct queue *queue) {
    while (queue->oldest) {
        struct block *next = atomic_load(&queue->oldest->next);
        free(queue->oldest);
        queue->oldest = next;
    }
}
