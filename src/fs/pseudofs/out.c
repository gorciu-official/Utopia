#include <fs/pseudofs.h>
#include <mm/pmm.h>
#include <lib/string.h>

#define OUT_INITIAL 256
#define OUT_LIMIT   (256 * 1024)

static bool reserve(pseudofs_out_t* out, size_t extra) {
    if (out->failed) return false;
    if (out->length + extra + 1 <= out->capacity) return true;

    size_t capacity = out->capacity ? out->capacity : OUT_INITIAL;
    while (capacity < out->length + extra + 1) capacity *= 2;

    if (capacity > OUT_LIMIT) {
        out->failed = true;
        return false;
    }

    char* grown = malloc(capacity);
    if (!grown) {
        out->failed = true;
        return false;
    }

    if (out->buffer) {
        memcpy(grown, out->buffer, out->length);
        free(out->buffer);
    }

    out->buffer = grown;
    out->capacity = capacity;
    return true;
}

void pseudofs_putc(pseudofs_out_t* out, char c) {
    if (!reserve(out, 1)) return;

    out->buffer[out->length++] = c;
    out->buffer[out->length] = '\0';
}

void pseudofs_puts(pseudofs_out_t* out, const char* text) {
    size_t len = strlen(text);
    if (!reserve(out, len)) return;

    memcpy(out->buffer + out->length, text, len + 1);
    out->length += len;
}

void pseudofs_put_u64(pseudofs_out_t* out, uint64_t value) {
    char digits[21];
    int i = sizeof(digits) - 1;

    digits[i] = '\0';
    do {
        digits[--i] = '0' + value % 10;
        value /= 10;
    } while (value);

    pseudofs_puts(out, digits + i);
}
