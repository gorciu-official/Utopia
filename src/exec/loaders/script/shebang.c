#include <types.h>
#include <mm/pmm.h>

#include "script_internal.h"

static bool is_blank(char c) {
    return c == ' ' || c == '\t';
}

static bool find_line_end(const uint8_t* data, uintptr_t size, uintptr_t* end) {
    uintptr_t limit = size < SHEBANG_LINE_MAX ? size : SHEBANG_LINE_MAX;

    for (uintptr_t i = 0; i < limit; i++) {
        if (data[i] != '\n') continue;
        *end = i;
        return true;
    }

    *end = limit;
    return size <= SHEBANG_LINE_MAX;
}

static void copy_span(const char* begin, const char* end, char* out) {
    size_t length = (size_t)(end - begin);
    memcpy(out, begin, length);
    out[length] = '\0';
}

static const char* skip_blanks(const char* cursor, const char* stop) {
    while (cursor < stop && is_blank(*cursor)) cursor++;
    return cursor;
}

static const char* skip_word(const char* cursor, const char* stop) {
    while (cursor < stop && !is_blank(*cursor)) cursor++;
    return cursor;
}

bool shebang_parse(const uint8_t* data, uintptr_t size, shebang_t* out) {
    memset(out, 0, sizeof(*out));

    if (size < 2 || data[0] != '#' || data[1] != '!') return false;

    uintptr_t end;
    if (!find_line_end(data, size, &end)) return false;

    const char* stop = (const char*)data + end;
    const char* cursor = skip_blanks((const char*)data + 2, stop);
    while (stop > cursor && is_blank(stop[-1])) stop--;
    if (cursor == stop) return false;

    const char* word_end = skip_word(cursor, stop);
    copy_span(cursor, word_end, out->interpreter);

    cursor = skip_blanks(word_end, stop);
    if (cursor == stop) return true;

    copy_span(cursor, stop, out->argument);
    out->has_argument = true;
    return true;
}
