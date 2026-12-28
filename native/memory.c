#include <stddef.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

void blurt_empty(float *values, size_t count) {
    uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
    uintptr_t from = ((uintptr_t)values + page - 1) / page * page;
    uintptr_t to = (uintptr_t)(values + count) / page * page;
    if (to > from) mmap((void *)from, to - from, PROT_READ | PROT_WRITE, MAP_FIXED | MAP_ANON | MAP_PRIVATE, -1, 0);
}
