#pragma once

#include <types.h>

#define AML_NODE_NAME_LEN 4

typedef enum {
    AML_NODE_ROOT,
    AML_NODE_SCOPE,
    AML_NODE_DEVICE,
    AML_NODE_THERMAL_ZONE,
    AML_NODE_PROCESSOR,
    AML_NODE_POWER_RESOURCE,
    AML_NODE_NAME,
    AML_NODE_METHOD,
    AML_NODE_MUTEX,
    AML_NODE_OPREGION,
    AML_NODE_FIELD,
    AML_NODE_ALIAS
} aml_node_type_t;

typedef enum {
    AML_NS_OK,
    AML_NS_INVALID_PATH,
    AML_NS_NOT_FOUND,
    AML_NS_NOT_A_SCOPE,
    AML_NS_ALREADY_EXISTS,
    AML_NS_NO_MEMORY
} aml_ns_status_t;

typedef struct aml_node aml_node_t;

struct aml_node {
    char name[AML_NODE_NAME_LEN + 1];
    aml_node_type_t type;
    aml_node_t* parent;
    aml_node_t* first_child;
    aml_node_t* last_child;
    aml_node_t* next_sibling;
    union {
        struct {
            size_t data_offset;
        } named;
        struct {
            size_t body_offset;
            size_t body_size;
            uint8_t arg_count;
        } method;
        struct {
            uint8_t space;
        } region;
        struct {
            aml_node_t* target;
            aml_node_t* data;
            size_t bit_offset;
            size_t bit_width;
            uint8_t flags;
        } field;
        struct {
            aml_node_t* target;
        } alias;
        struct {
            uint8_t sync_level;
        } mutex;
        struct {
            uint8_t id;
            uint32_t pblk_address;
            uint8_t pblk_length;
        } processor;
        struct {
            uint8_t system_level;
            uint16_t resource_order;
        } power;
    } as;
};

typedef bool (*aml_ns_visit_t)(aml_node_t* node, size_t depth, void* arg);

aml_node_t* aml_ns_create(void);
void aml_ns_destroy(aml_node_t* root);

aml_ns_status_t aml_ns_add(
    aml_node_t* scope,
    const char* path,
    aml_node_type_t type,
    aml_node_t** created
);

aml_node_t* aml_ns_find(aml_node_t* scope, const char* path);
aml_node_t* aml_ns_lookup(aml_node_t* scope, const char* path);
aml_node_t* aml_ns_resolve_alias(aml_node_t* node);

bool aml_ns_node_path(const aml_node_t* node, char* out, size_t out_size);

void aml_ns_walk(aml_node_t* from, aml_ns_visit_t visit, void* arg);
size_t aml_ns_count(aml_node_t* root);
void aml_ns_dump(aml_node_t* root);

aml_node_t* aml_node_find_child(const aml_node_t* parent, const char* seg);
aml_ns_status_t aml_node_append(
    aml_node_t* parent,
    const char* seg,
    aml_node_type_t type,
    aml_node_t** created
);
bool aml_node_opens_scope(const aml_node_t* node);

const char* aml_node_type_name(aml_node_type_t type);
const char* aml_ns_status_name(aml_ns_status_t status);

aml_node_t* acpi_aml_get_namespace(void);
