#include "memory.h"
#include <pthread.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define ALIGNMENT 64
#define SMALLEST_MAPPED 65536

typedef struct Block {
    size_t mapped_size;
    struct Block *next;
} Block;

static pthread_mutex_t blocks = PTHREAD_MUTEX_INITIALIZER;
static Block *free_blocks;
static const OrtMemoryInfo *memory_info;

void *blurt_map(size_t size) {
    void *mapped = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    return mapped == MAP_FAILED ? NULL : mapped;
}

static Block *take_free_block(size_t size) {
    pthread_mutex_lock(&blocks);
    Block **best = NULL;
    for (Block **link = &free_blocks; *link != NULL; link = &(*link)->next) {
        size_t available = (*link)->mapped_size;
        if (available < size || available / 2 > size) continue;
        if (best == NULL || available < (*best)->mapped_size) best = link;
    }
    Block *block = best == NULL ? NULL : *best;
    if (block != NULL) *best = block->next;
    pthread_mutex_unlock(&blocks);
    return block;
}

static Block *map_block(size_t size) {
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    size = (size + page - 1) / page * page;
    Block *block = take_free_block(size);
    if (block != NULL) return block;
    block = blurt_map(size);
    if (block != NULL) block->mapped_size = size;
    return block;
}

static Block *small_block(size_t size) {
    void *block = NULL;
    if (posix_memalign(&block, ALIGNMENT, size) != 0) return NULL;
    ((Block *)block)->mapped_size = 0;
    return block;
}

static void *ORT_API_CALL allocate(OrtAllocator *allocator, size_t size) {
    (void)allocator;
    if (size == 0 || size > SIZE_MAX / 2) return NULL;
    size += ALIGNMENT;
    Block *block = size < SMALLEST_MAPPED ? small_block(size) : map_block(size);
    return block == NULL ? NULL : (char *)block + ALIGNMENT;
}

static void ORT_API_CALL release(OrtAllocator *allocator, void *memory) {
    (void)allocator;
    if (memory == NULL) return;
    Block *block = (Block *)((char *)memory - ALIGNMENT);
    if (block->mapped_size == 0) {
        free(block);
        return;
    }
    pthread_mutex_lock(&blocks);
    block->next = free_blocks;
    free_blocks = block;
    pthread_mutex_unlock(&blocks);
}

static const OrtMemoryInfo *ORT_API_CALL describe(const OrtAllocator *allocator) {
    (void)allocator;
    return memory_info;
}

OrtAllocator *blurt_allocator(const OrtMemoryInfo *info) {
    static OrtAllocator allocator = {
        .version = ORT_API_VERSION, .Alloc = allocate, .Free = release, .Info = describe, .Reserve = allocate};
    memory_info = info;
    return &allocator;
}

void blurt_unmap_free_blocks(void) {
    pthread_mutex_lock(&blocks);
    Block *block = free_blocks;
    free_blocks = NULL;
    pthread_mutex_unlock(&blocks);

    while (block != NULL) {
        Block *next = block->next;
        munmap(block, block->mapped_size);
        block = next;
    }
}
