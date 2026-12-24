#include "weights.h"
#include "memory.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define ALIGNMENT 64
#define SMALLEST_MOVED 1024

enum { VARINT = 0, FIXED64 = 1, LENGTH_DELIMITED = 2, FIXED32 = 5 };
enum { MODEL_GRAPH = 7, GRAPH_INITIALIZER = 5, TENSOR_RAW_DATA = 9, TENSOR_EXTERNAL_DATA = 13, TENSOR_DATA_LOCATION = 14 };
enum { ENTRY_KEY = 1, ENTRY_VALUE = 2 };
enum { EXTERNAL = 1 };

typedef enum { MODEL, GRAPH, TENSOR } Message;

static int read_varint(const uint8_t **at, const uint8_t *end, uint64_t *value) {
    *value = 0;
    for (int shift = 0; shift < 64 && *at < end; shift += 7) {
        uint8_t byte = *(*at)++;
        *value |= (uint64_t)(byte & 127) << shift;
        if (byte < 128) return 1;
    }
    return 0;
}

static void append(Bytes *out, const void *data, size_t length) {
    if (length == 0) return;
    if (out->length + length > out->capacity) {
        out->capacity = (out->length + length) * 2;
        out->data = realloc(out->data, out->capacity);
    }
    memcpy(out->data + out->length, data, length);
    out->length += length;
}

static void append_varint(Bytes *out, uint64_t value) {
    uint8_t encoded[10];
    size_t length = 0;
    for (; value > 127; value >>= 7) encoded[length++] = (uint8_t)(value | 128);
    encoded[length++] = (uint8_t)value;
    append(out, encoded, length);
}

static void append_field(Bytes *out, int field, const void *data, size_t length) {
    append_varint(out, (uint64_t)field << 3 | LENGTH_DELIMITED);
    append_varint(out, length);
    append(out, data, length);
}

static void append_entry(Bytes *tensor, const char *key, const char *value) {
    Bytes entry = {0};
    append_field(&entry, ENTRY_KEY, key, strlen(key));
    append_field(&entry, ENTRY_VALUE, value, strlen(value));
    append_field(tensor, TENSOR_EXTERNAL_DATA, entry.data, entry.length);
    free(entry.data);
}

static void move_weights(Bytes *tensor, Bytes *weights, const uint8_t *data, size_t length) {
    char offset_text[24], length_text[24];
    size_t offset = (weights->length + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
    memcpy(weights->data + offset, data, length);
    weights->length = offset + length;

    snprintf(offset_text, sizeof offset_text, "%zu", offset);
    snprintf(length_text, sizeof length_text, "%zu", length);
    append_entry(tensor, "location", WEIGHTS_FILE);
    append_entry(tensor, "offset", offset_text);
    append_entry(tensor, "length", length_text);
    append_varint(tensor, TENSOR_DATA_LOCATION << 3 | VARINT);
    append_varint(tensor, EXTERNAL);
}

static int split(Message message, const uint8_t *at, const uint8_t *end, Bytes *out, Bytes *weights) {
    while (at < end) {
        const uint8_t *start = at;
        uint64_t tag, length = 0;
        if (!read_varint(&at, end, &tag)) return 0;
        switch (tag & 7) {
        case VARINT: {
            uint64_t ignored;
            if (!read_varint(&at, end, &ignored)) return 0;
            break;
        }
        case FIXED64: length = 8; break;
        case FIXED32: length = 4; break;
        case LENGTH_DELIMITED:
            if (!read_varint(&at, end, &length)) return 0;
            break;
        default: return 0;
        }
        if (length > (size_t)(end - at)) return 0;
        const uint8_t *body = at;
        at += length;

        uint64_t field = tag >> 3;
        int is_message = (tag & 7) == LENGTH_DELIMITED;
        if (is_message && ((message == MODEL && field == MODEL_GRAPH) || (message == GRAPH && field == GRAPH_INITIALIZER))) {
            Bytes inner = {0};
            int whole = split(message == MODEL ? GRAPH : TENSOR, body, at, &inner, weights);
            append_field(out, (int)field, inner.data, inner.length);
            free(inner.data);
            if (!whole) return 0;
        } else if (is_message && message == TENSOR && field == TENSOR_RAW_DATA && length >= SMALLEST_MOVED) {
            move_weights(out, weights, body, length);
        } else {
            append(out, start, (size_t)(at - start));
        }
    }
    return 1;
}

const char *blurt_split_model(const char *path, Bytes *graph, Bytes *weights) {
    struct stat info;
    const char *problem = NULL;
    int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) return strerror(errno);
    if (fstat(file, &info) != 0) {
        problem = strerror(errno);
        close(file);
        return problem;
    }
    if (info.st_size == 0) {
        close(file);
        return "the file is empty";
    }
    size_t size = (size_t)info.st_size;
    const uint8_t *model = mmap(NULL, size, PROT_READ, MAP_PRIVATE, file, 0);
    if (model == MAP_FAILED) problem = strerror(errno);
    close(file);
    if (problem != NULL) return problem;

    weights->capacity = size + size / SMALLEST_MOVED * ALIGNMENT + ALIGNMENT;
    weights->data = blurt_map(weights->capacity);
    if (weights->data == NULL) problem = "there is not enough memory";
    else if (!split(MODEL, model, model + size, graph, weights)) problem = "the file is damaged";
    munmap((void *)model, size);
    return problem;
}

void blurt_free_weights(Bytes *weights) {
    if (weights->data != NULL) munmap(weights->data, weights->capacity);
}
