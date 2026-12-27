#include <constants.h>
#include <config.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_ACPI_AML)

#include <types.h>
#include <lib/screen.h>

#include "opcodes.h"
#include "reader.h"
#include "data_object.h"
#include "fields.h"
#include "namespace.h"
#include "termlist.h"

bool aml_report_malformed(const aml_parser_t* parser) {
    printk(KMT_ERROR, "ACPI", "AML: Malformed AML near %p", (uint64_t)parser->position);

    return false;
}

static bool aml_declare(
    aml_parser_t* parser,
    aml_node_t* scope,
    aml_node_type_t type,
    aml_node_t** node
) {
    char path[AML_NAME_MAX];

    if (!aml_read_name_string(parser, path, sizeof(path)))
        return aml_report_malformed(parser);

    aml_ns_status_t status = aml_ns_add(scope, path, type, node);

    if (status == AML_NS_OK)
        return true;

    printk(
        KMT_ERROR, "ACPI", "AML: cannot declare %s: %s",
        path, aml_ns_status_name(status)
    );

    return false;
}

static bool aml_open_scope(aml_parser_t* parser, aml_node_t* scope, aml_node_t** target) {
    char path[AML_NAME_MAX];

    if (!aml_read_name_string(parser, path, sizeof(path)))
        return aml_report_malformed(parser);

    *target = aml_ns_find(scope, path);

    if (*target && aml_node_opens_scope(*target))
        return true;

    printk(KMT_ERROR, "ACPI", "AML: Scope(%s) does not name a scope", path);

    return false;
}

static bool aml_parse_scope_body(
    aml_parser_t* parser,
    aml_node_t* node,
    size_t pkg_end,
    size_t end,
    size_t depth
) {
    if (parser->position > pkg_end || pkg_end > end)
        return aml_report_malformed(parser);

    if (!aml_parse_term_list(parser, node, pkg_end, depth + 1))
        return false;

    parser->position = pkg_end;

    return true;
}

static bool aml_parse_scope_op(
    aml_parser_t* parser,
    aml_node_t* scope,
    size_t end,
    size_t depth
) {
    size_t pkg_end;
    aml_node_t* target;

    if (!aml_read_pkg_length(parser, &pkg_end))
        return aml_report_malformed(parser);

    if (!aml_open_scope(parser, scope, &target))
        return false;

    return aml_parse_scope_body(parser, target, pkg_end, end, depth);
}

static bool aml_parse_device_op(
    aml_parser_t* parser,
    aml_node_t* scope,
    aml_node_type_t type,
    size_t end,
    size_t depth
) {
    size_t pkg_end;
    aml_node_t* node;

    if (!aml_read_pkg_length(parser, &pkg_end))
        return aml_report_malformed(parser);

    if (!aml_declare(parser, scope, type, &node))
        return false;

    return aml_parse_scope_body(parser, node, pkg_end, end, depth);
}

static bool aml_parse_processor_op(
    aml_parser_t* parser,
    aml_node_t* scope,
    size_t end,
    size_t depth
) {
    size_t pkg_end;
    aml_node_t* node;

    if (!aml_read_pkg_length(parser, &pkg_end))
        return aml_report_malformed(parser);

    if (!aml_declare(parser, scope, AML_NODE_PROCESSOR, &node))
        return false;

    if (
        !aml_read_byte(parser, &node->as.processor.id) ||
        !aml_read_u32(parser, &node->as.processor.pblk_address) ||
        !aml_read_byte(parser, &node->as.processor.pblk_length)
    )
        return aml_report_malformed(parser);

    return aml_parse_scope_body(parser, node, pkg_end, end, depth);
}

static bool aml_parse_power_resource_op(
    aml_parser_t* parser,
    aml_node_t* scope,
    size_t end,
    size_t depth
) {
    size_t pkg_end;
    aml_node_t* node;

    if (!aml_read_pkg_length(parser, &pkg_end))
        return aml_report_malformed(parser);

    if (!aml_declare(parser, scope, AML_NODE_POWER_RESOURCE, &node))
        return false;

    if (
        !aml_read_byte(parser, &node->as.power.system_level) ||
        !aml_read_u16(parser, &node->as.power.resource_order)
    )
        return aml_report_malformed(parser);

    return aml_parse_scope_body(parser, node, pkg_end, end, depth);
}

static bool aml_parse_name_op(aml_parser_t* parser, aml_node_t* scope) {
    aml_node_t* node;

    if (!aml_declare(parser, scope, AML_NODE_NAME, &node))
        return false;

    node->as.named.data_offset = parser->position;

    if (!aml_skip_data_object(parser))
        return aml_report_malformed(parser);

    return true;
}

static bool aml_parse_method_op(aml_parser_t* parser, aml_node_t* scope, size_t end) {
    size_t pkg_end;
    uint8_t flags;
    aml_node_t* node;

    if (!aml_read_pkg_length(parser, &pkg_end))
        return aml_report_malformed(parser);

    if (!aml_declare(parser, scope, AML_NODE_METHOD, &node))
        return false;

    if (!aml_read_byte(parser, &flags) || parser->position > pkg_end || pkg_end > end)
        return aml_report_malformed(parser);

    node->as.method.arg_count = flags & 7;
    node->as.method.body_offset = parser->position;
    node->as.method.body_size = pkg_end - parser->position;
    parser->position = pkg_end;

    return true;
}

static bool aml_parse_alias_op(aml_parser_t* parser, aml_node_t* scope) {
    char source[AML_NAME_MAX];
    aml_node_t* target;
    aml_node_t* alias;

    if (!aml_read_name_string(parser, source, sizeof(source)))
        return aml_report_malformed(parser);

    target = aml_ns_lookup(scope, source);

    if (!target) {
        printk(KMT_ERROR, "ACPI", "AML: Alias source %s not found", source);

        return false;
    }

    if (!aml_declare(parser, scope, AML_NODE_ALIAS, &alias))
        return false;

    alias->as.alias.target = target;

    return true;
}

static bool aml_parse_mutex_op(aml_parser_t* parser, aml_node_t* scope) {
    aml_node_t* node;
    uint8_t sync;

    if (!aml_declare(parser, scope, AML_NODE_MUTEX, &node))
        return false;

    if (!aml_read_byte(parser, &sync))
        return aml_report_malformed(parser);

    node->as.mutex.sync_level = sync & 0x0F;

    return true;
}

static bool aml_parse_opregion_op(aml_parser_t* parser, aml_node_t* scope) {
    aml_node_t* node;

    if (!aml_declare(parser, scope, AML_NODE_OPREGION, &node))
        return false;

    if (
        !aml_read_byte(parser, &node->as.region.space) ||
        !aml_skip_data_object(parser) ||
        !aml_skip_data_object(parser)
    )
        return aml_report_malformed(parser);

    return true;
}

static bool aml_parse_ext_op(
    aml_parser_t* parser,
    aml_node_t* scope,
    size_t end,
    size_t depth
) {
    size_t op_pos = parser->position;
    uint8_t ext;

    if (!aml_read_byte(parser, &ext))
        return aml_report_malformed(parser);

    switch (ext) {
    case AML_EXT_DEVICE_OP:
        return aml_parse_device_op(parser, scope, AML_NODE_DEVICE, end, depth);

    case AML_EXT_THERMALZONE_OP:
        return aml_parse_device_op(parser, scope, AML_NODE_THERMAL_ZONE, end, depth);

    case AML_EXT_PROCESSOR_OP:
        return aml_parse_processor_op(parser, scope, end, depth);

    case AML_EXT_POWERRES_OP:
        return aml_parse_power_resource_op(parser, scope, end, depth);

    case AML_EXT_OPREGION_OP:
        return aml_parse_opregion_op(parser, scope);

    case AML_EXT_MUTEX_OP:
        return aml_parse_mutex_op(parser, scope);

    case AML_EXT_FIELD_OP:
        return aml_parse_field_op(parser, scope, end);

    case AML_EXT_INDEXFIELD_OP:
        return aml_parse_index_field_op(parser, scope, end);

    default:
        printk(
            KMT_ERROR, "ACPI", "AML: Unhandled AML ext opcode 0x5B 0x%x at 0x%x",
            (unsigned)ext, (unsigned)op_pos
        );

        return false;
    }
}

static bool aml_parse_term(
    aml_parser_t* parser,
    aml_node_t* scope,
    size_t end,
    size_t depth
) {
    size_t op_pos = parser->position;
    uint8_t op;

    if (!aml_read_byte(parser, &op))
        return aml_report_malformed(parser);

    switch (op) {
    case AML_SCOPE_OP:
        return aml_parse_scope_op(parser, scope, end, depth);

    case AML_NAME_OP:
        return aml_parse_name_op(parser, scope);

    case AML_METHOD_OP:
        return aml_parse_method_op(parser, scope, end);

    case AML_ALIAS_OP:
        return aml_parse_alias_op(parser, scope);

    case AML_EXT_OP_PREFIX:
        return aml_parse_ext_op(parser, scope, end, depth);

    default:
        printk(
            KMT_ERROR, "ACPI", "AML: Unhandled AML opcode 0x%x at 0x%x",
            (unsigned)op, (unsigned)op_pos
        );

        return false;
    }
}

bool aml_parse_term_list(
    aml_parser_t* parser,
    aml_node_t* scope,
    size_t end,
    size_t depth
) {
    if (depth > AML_MAX_DEPTH) {
        printk(KMT_ERROR, "ACPI", "AML nesting too deep");

        return false;
    }

    while (parser->position < end) {
        if (!aml_parse_term(parser, scope, end, depth))
            return false;
    }

    return true;
}

#endif
