#include <stddef.h>
#include <stdint.h>

#define WEIGHTS_FILE "weights"

typedef struct {
    uint8_t *data;
    size_t length;
    size_t capacity;
} Bytes;

const char *blurt_split_model(const char *path, Bytes *graph, Bytes *weights);
void blurt_free_weights(Bytes *weights);
