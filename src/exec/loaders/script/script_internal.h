#pragma once

#include <types.h>
#include <exec/loader.h>

#define SHEBANG_LINE_MAX 256

typedef struct {
    char interpreter[SHEBANG_LINE_MAX];
    char argument[SHEBANG_LINE_MAX];
    bool has_argument;
} shebang_t;

typedef struct {
    uint8_t* data;
    uintptr_t size;
} script_interpreter_image_t;

bool shebang_parse(const uint8_t* data, uintptr_t size, shebang_t* out);

exec_status_t script_read_interpreter(const char* path, script_interpreter_image_t* out);
char** script_build_argv(const exec_request_t* request, const shebang_t* shebang, int* out_argc);
