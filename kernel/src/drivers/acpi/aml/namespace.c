#include <constants.h>
#include <config.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_ACPI_AML)

#include <types.h>
#include <mm/pmm.h>

#include "namespace.h"

static const char* const predefined_scopes[] = {
    "_GPE", "_PR_", "_SB_", "_SI_", "_TZ_"
};

static aml_node_t* aml_node_alloc(aml_node_type_t type) {
    aml_node_t* node = calloc(1, sizeof(aml_node_t));

    if (node)
        node->type = type;

    return node;
}

bool aml_node_opens_scope(const aml_node_t* node) {
    switch (node->type) {
    case AML_NODE_ROOT:
    case AML_NODE_SCOPE:
    case AML_NODE_DEVICE:
    case AML_NODE_THERMAL_ZONE:
    case AML_NODE_PROCESSOR:
    case AML_NODE_POWER_RESOURCE:
        return true;

    default:
        return false;
    }
}

aml_node_t* aml_node_find_child(const aml_node_t* parent, const char* seg) {
    for (aml_node_t* child = parent->first_child; child; child = child->next_sibling) {
        if (!memcmp(child->name, seg, AML_NODE_NAME_LEN))
            return child;
    }

    return NULL;
}

static void aml_node_link(aml_node_t* parent, aml_node_t* node) {
    node->parent = parent;

    if (parent->last_child)
        parent->last_child->next_sibling = node;
    else
        parent->first_child = node;

    parent->last_child = node;
}

aml_ns_status_t aml_node_append(
    aml_node_t* parent,
    const char* seg,
    aml_node_type_t type,
    aml_node_t** created
) {
    if (!aml_node_opens_scope(parent))
        return AML_NS_NOT_A_SCOPE;

    if (aml_node_find_child(parent, seg))
        return AML_NS_ALREADY_EXISTS;

    aml_node_t* node = aml_node_alloc(type);

    if (!node)
        return AML_NS_NO_MEMORY;

    memcpy(node->name, seg, AML_NODE_NAME_LEN);
    aml_node_link(parent, node);

    if (created)
        *created = node;

    return AML_NS_OK;
}

static bool aml_ns_add_predefined(aml_node_t* root) {
    size_t count = sizeof(predefined_scopes) / sizeof(predefined_scopes[0]);

    for (size_t i = 0; i < count; i++) {
        if (aml_node_append(root, predefined_scopes[i], AML_NODE_SCOPE, NULL) != AML_NS_OK)
            return false;
    }

    return true;
}

aml_node_t* aml_ns_create(void) {
    aml_node_t* root = aml_node_alloc(AML_NODE_ROOT);

    if (!root)
        return NULL;

    root->name[0] = '\\';

    if (!aml_ns_add_predefined(root)) {
        aml_ns_destroy(root);

        return NULL;
    }

    return root;
}

void aml_ns_destroy(aml_node_t* root) {
    aml_node_t* node = root;

    while (node) {
        aml_node_t* child = node->first_child;

        if (child) {
            node->first_child = child->next_sibling;
            node = child;
            continue;
        }

        aml_node_t* parent = node->parent;

        free(node);
        node = parent;
    }
}

aml_node_t* aml_ns_resolve_alias(aml_node_t* node) {
    while (node && node->type == AML_NODE_ALIAS)
        node = node->as.alias.target;

    return node;
}

void aml_ns_walk(aml_node_t* from, aml_ns_visit_t visit, void* arg) {
    aml_node_t* node = from;
    size_t depth = 0;

    while (node) {
        if (!visit(node, depth, arg))
            return;

        if (node->first_child) {
            node = node->first_child;
            depth++;
            continue;
        }

        while (node != from && !node->next_sibling) {
            node = node->parent;
            depth--;
        }

        if (node == from)
            return;

        node = node->next_sibling;
    }
}

static bool aml_count_node(aml_node_t* node, size_t depth, void* arg) {
    (void)node;
    (void)depth;

    (*(size_t*)arg)++;

    return true;
}

size_t aml_ns_count(aml_node_t* root) {
    size_t count = 0;

    aml_ns_walk(root, aml_count_node, &count);

    return count;
}

const char* aml_node_type_name(aml_node_type_t type) {
    switch (type) {
    case AML_NODE_ROOT:           return "Root";
    case AML_NODE_SCOPE:          return "Scope";
    case AML_NODE_DEVICE:         return "Device";
    case AML_NODE_THERMAL_ZONE:   return "ThermalZone";
    case AML_NODE_PROCESSOR:      return "Processor";
    case AML_NODE_POWER_RESOURCE: return "PowerResource";
    case AML_NODE_NAME:           return "Name";
    case AML_NODE_METHOD:         return "Method";
    case AML_NODE_MUTEX:          return "Mutex";
    case AML_NODE_OPREGION:       return "OperationRegion";
    case AML_NODE_FIELD:          return "Field";
    case AML_NODE_ALIAS:          return "Alias";
    }

    return "Unknown";
}

const char* aml_ns_status_name(aml_ns_status_t status) {
    switch (status) {
    case AML_NS_OK:             return "ok";
    case AML_NS_INVALID_PATH:   return "invalid path";
    case AML_NS_NOT_FOUND:      return "not found";
    case AML_NS_NOT_A_SCOPE:    return "parent is not a scope";
    case AML_NS_ALREADY_EXISTS: return "already exists";
    case AML_NS_NO_MEMORY:      return "out of memory";
    }

    return "unknown error";
}

#endif
