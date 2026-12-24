#include "memory.h"
#include <pthread.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define ALIGNMENT 64
#define SMALLEST_POOLED 65536
#define REGION_SIZE ((size_t)256 << 20)

typedef struct Region Region;

typedef struct Block {
    size_t size;
    struct Block *next;
    Region *region;
} Block;

struct Region {
    size_t size;
    Region *next;
    Block *free_blocks;
};

static pthread_mutex_t pool = PTHREAD_MUTEX_INITIALIZER;
static Region *regions;
static const OrtMemoryInfo *memory_info;

static size_t round_up(size_t size, size_t multiple) {
    return (size + multiple - 1) / multiple * multiple;
}

static Block *block_at(void *start, size_t offset) {
    return (Block *)((char *)start + offset);
}

void *blurt_map(size_t size) {
    void *mapped = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    return mapped == MAP_FAILED ? NULL : mapped;
}

static Block **smallest_fit(size_t size) {
    Block **best = NULL;
    for (Region *region = regions; region != NULL; region = region->next) {
        for (Block **link = &region->free_blocks; *link != NULL; link = &(*link)->next) {
            if ((*link)->size < size) continue;
            if (best == NULL || (*link)->size < (*best)->size) best = link;
        }
    }
    return best;
}

static Block **add_region(size_t size) {
    size += ALIGNMENT;
    size = size > REGION_SIZE ? round_up(size, (size_t)sysconf(_SC_PAGESIZE)) : REGION_SIZE;
    Region *region = blurt_map(size);
    if (region == NULL) return NULL;
    Block *whole = block_at(region, ALIGNMENT);
    *whole = (Block){size - ALIGNMENT, NULL, region};
    *region = (Region){size, regions, whole};
    regions = region;
    return &region->free_blocks;
}

static Block *pooled_block(size_t size) {
    size = round_up(size, ALIGNMENT);
    pthread_mutex_lock(&pool);
    Block **link = smallest_fit(size);
    if (link == NULL) link = add_region(size);
    Block *block = link == NULL ? NULL : *link;
    if (block != NULL && block->size > size) {
        Block *rest = block_at(block, size);
        *rest = (Block){block->size - size, block->next, block->region};
        *link = rest;
        block->size = size;
    } else if (block != NULL) {
        *link = block->next;
    }
    pthread_mutex_unlock(&pool);
    return block;
}

static void merge_with_next(Block *block) {
    Block *next = block->next;
    if (next == NULL || block_at(block, block->size) != next) return;
    block->size += next->size;
    block->next = next->next;
}

static void return_to_pool(Block *block) {
    pthread_mutex_lock(&pool);
    Block *before = NULL;
    Block **link = &block->region->free_blocks;
    while (*link != NULL && *link < block) {
        before = *link;
        link = &before->next;
    }
    block->next = *link;
    *link = block;
    merge_with_next(block);
    if (before != NULL) merge_with_next(before);
    pthread_mutex_unlock(&pool);
}

static Block *small_block(size_t size) {
    void *block = NULL;
    if (posix_memalign(&block, ALIGNMENT, size) != 0) return NULL;
    ((Block *)block)->region = NULL;
    return block;
}

static void *ORT_API_CALL allocate(OrtAllocator *allocator, size_t size) {
    (void)allocator;
    if (size == 0 || size > SIZE_MAX / 2) return NULL;
    size += ALIGNMENT;
    Block *block = size < SMALLEST_POOLED ? small_block(size) : pooled_block(size);
    return block == NULL ? NULL : (char *)block + ALIGNMENT;
}

static void ORT_API_CALL release(OrtAllocator *allocator, void *memory) {
    (void)allocator;
    if (memory == NULL) return;
    Block *block = (Block *)((char *)memory - ALIGNMENT);
    if (block->region == NULL) free(block);
    else return_to_pool(block);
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

void blurt_unmap_unused_regions(void) {
    pthread_mutex_lock(&pool);
    Region **link = &regions;
    while (*link != NULL) {
        Region *region = *link;
        if (region->free_blocks == NULL || region->free_blocks->size != region->size - ALIGNMENT) {
            link = &region->next;
            continue;
        }
        *link = region->next;
        munmap(region, region->size);
    }
    pthread_mutex_unlock(&pool);
}
