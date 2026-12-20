#include <types.h>
#include <mm/pmm.h>
#include <exec/loaders/script.h>

#include "script_internal.h"

static bool script_matches(const exec_request_t* request) {
    const uint8_t* data = request->image.data;
    return request->path && request->image.size >= 2 && data[0] == '#' && data[1] == '!';
}

static exec_request_t interpreter_request(const exec_request_t* request, const shebang_t* shebang,
                                          const script_interpreter_image_t* image,
                                          char** argv, int argc) {
    exec_request_t next = *request;
    next.path = shebang->interpreter;
    next.image.data = image->data;
    next.image.size = image->size;
    next.args.argv = argv;
    next.args.argc = argc;
    next.depth = request->depth + 1;
    return next;
}

static exec_status_t script_prepare(const exec_request_t* request, exec_prepared_t* out) {
    shebang_t shebang;
    if (!shebang_parse(request->image.data, request->image.size, &shebang))
        return EXEC_ERR_UNRECOGNIZED;

    script_interpreter_image_t image;
    exec_status_t status = script_read_interpreter(shebang.interpreter, &image);
    if (status != EXEC_OK) return status;

    int argc = 0;
    char** argv = script_build_argv(request, &shebang, &argc);
    if (!argv) {
        free(image.data);
        return EXEC_ERR_NO_MEMORY;
    }

    exec_request_t next = interpreter_request(request, &shebang, &image, argv, argc);
    status = exec_prepare(&next, out);

    free(argv);
    free(image.data);
    return status;
}

const exec_loader_t script_loader = {
    .name = "script",
    .matches = script_matches,
    .prepare = script_prepare,
};
