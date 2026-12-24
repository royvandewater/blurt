#include "onnxruntime/onnxruntime_c_api.h"
#include <stddef.h>

void *blurt_map(size_t size);
OrtAllocator *blurt_allocator(const OrtMemoryInfo *info);
void blurt_unmap_unused_regions(void);
