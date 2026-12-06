#include <constants.h>
#include <config.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_ACPI_AML)

#include <types.h>
#include <lib/string.h>
#include <mm/pmm.h>

#include "opcodes.h"
#include "namespace.h"

static aml_node_t* aml_path_start(aml_node_t* scope, const char** path) {
    aml_node_t* node = scope;

    if (**path == AML_ROOT_CHAR) {
        (*path)++;

        while (node->parent)
            node = node->parent;

        return node;
    }

    while (node && **path == AML_PARENT_CHAR) {
        (*path)++;
        node = node->parent;
    }

    return node;
}

static bool aml_path_take_seg(const char** path, char* seg) {
    const char* cursor = *path;

    for (size_t i = 0; i < AML_NODE_NAME_LEN; i++) {
        if (!cursor[i])
            return false;

        seg[i] = cursor[i];
    }

    cursor += AML_NODE_NAME_LEN;

    if (*cursor == '.') {
        cursor++;

        if (!*cursor)
            return false;
    } else if (*cursor) {
        return false;
    }

    *path = cursor;

    return true;
}

static bool aml_path_is_bare_seg(const char* path) {
    return strlen(path) == AML_NODE_NAME_LEN;
}

aml_ns_status_t aml_ns_add(
    aml_node_t* scope,
    const char* path,
    aml_node_type_t type,
    aml_node_t** created
) {
    aml_node_t* node = aml_path_start(scope, &path);
    char seg[AML_NODE_NAME_LEN];

    if (!node)
        return AML_NS_NOT_FOUND;

    while (true) {
        if (!aml_path_take_seg(&path, seg))
            return AML_NS_INVALID_PATH;

        if (!*path)
            break;

        node = aml_node_find_child(node, seg);

        if (!node)
            return AML_NS_NOT_FOUND;
    }

    return aml_node_append(node, seg, type, created);
}

aml_node_t* aml_ns_find(aml_node_t* scope, const char* path) {
    aml_node_t* node = aml_path_start(scope, &path);
    char seg[AML_NODE_NAME_LEN];

    while (node && *path) {
        if (!aml_path_take_seg(&path, seg))
            return NULL;

        node = aml_node_find_child(node, seg);
    }

    return node;
}

aml_node_t* aml_ns_lookup(aml_node_t* scope, const char* path) {
    if (!aml_path_is_bare_seg(path))
        return aml_ns_find(scope, path);

    for (aml_node_t* search = scope; search; search = search->parent) {
        aml_node_t* node = aml_node_find_child(search, path);

        if (node)
            return node;
    }

    return NULL;
}

static size_t aml_node_depth(const aml_node_t* node) {
    size_t depth = 0;

    for (; node->parent; node = node->parent)
        depth++;

    return depth;
}

bool aml_ns_node_path(const aml_node_t* node, char* out, size_t out_size) {
    size_t depth = aml_node_depth(node);
    size_t length = depth ? depth * (AML_NODE_NAME_LEN + 1) : 1;

    if (length >= out_size)
        return false;

    out[0] = AML_ROOT_CHAR;
    out[length] = '\0';

    size_t position = length;

    for (; node->parent; node = node->parent) {
        position -= AML_NODE_NAME_LEN;
        memcpy(out + position, node->name, AML_NODE_NAME_LEN);

        if (position > 1)
            out[--position] = '.';
    }

    return true;
}

#endif
