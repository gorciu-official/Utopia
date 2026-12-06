#include <constants.h>
#include <config.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_ACPI_AML)

#include <types.h>
#include <lib/screen.h>

#include "common.h"
#include "namespace.h"

static const char* aml_indent(size_t depth) {
    static const char spaces[] = "                                  ";
    size_t n = depth * 2 + 2;

    if (n > sizeof(spaces) - 1)
        n = sizeof(spaces) - 1;

    return spaces + (sizeof(spaces) - 1 - n);
}

static void aml_dump_field(const aml_node_t* node, const char* indent) {
    if (node->as.field.data)
        printk(
            KMT_LOG, "ACPI", "%sIndexField(%s, index=%s, data=%s, bit=%u, width=%u)",
            indent, node->name, node->as.field.target->name,
            node->as.field.data->name, (unsigned)node->as.field.bit_offset,
            (unsigned)node->as.field.bit_width
        );
    else
        printk(
            KMT_LOG, "ACPI", "%sField(%s, region=%s, bit=%u, width=%u)",
            indent, node->name, node->as.field.target->name,
            (unsigned)node->as.field.bit_offset, (unsigned)node->as.field.bit_width
        );
}

static void aml_dump_alias(const aml_node_t* node, const char* indent) {
    char target[AML_NAME_MAX];

    if (!aml_ns_node_path(node->as.alias.target, target, sizeof(target)))
        target[0] = '\0';

    printk(KMT_LOG, "ACPI", "%sAlias(%s -> %s)", indent, node->name, target);
}

static void aml_dump_node(const aml_node_t* node, const char* indent) {
    switch (node->type) {
    case AML_NODE_METHOD:
        printk(
            KMT_LOG, "ACPI", "%sMethod(%s, args=%u)",
            indent, node->name, (unsigned)node->as.method.arg_count
        );
        break;

    case AML_NODE_OPREGION:
        printk(
            KMT_LOG, "ACPI", "%sOperationRegion(%s, space=%u)",
            indent, node->name, (unsigned)node->as.region.space
        );
        break;

    case AML_NODE_FIELD:
        aml_dump_field(node, indent);
        break;

    case AML_NODE_ALIAS:
        aml_dump_alias(node, indent);
        break;

    default:
        printk(
            KMT_LOG, "ACPI", "%s%s(%s)",
            indent, aml_node_type_name(node->type), node->name
        );
        break;
    }
}

static bool aml_dump_visit(aml_node_t* node, size_t depth, void* arg) {
    (void)arg;

    aml_dump_node(node, aml_indent(depth));

    return true;
}

void aml_ns_dump(aml_node_t* root) {
    aml_ns_walk(root, aml_dump_visit, NULL);
}

#endif
