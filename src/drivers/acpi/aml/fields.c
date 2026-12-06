#include <constants.h>
#include <config.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_ACPI_AML)

#include <types.h>
#include <lib/screen.h>
#include <mm/pmm.h>

#include "opcodes.h"
#include "reader.h"
#include "data_object.h"
#include "fields.h"
#include "namespace.h"
#include "termlist.h"

#define AML_FIELD_ACCESS_TYPE_MASK 0x0F

typedef struct {
    aml_node_t* scope;
    aml_node_t* target;
    aml_node_t* data;
    size_t bit_offset;
    uint8_t flags;
} aml_field_ctx_t;

static bool aml_read_field_ref(
    aml_parser_t* parser,
    aml_node_t* scope,
    aml_node_type_t type,
    aml_node_t** node
) {
    char path[AML_NAME_MAX];

    if (!aml_read_name_string(parser, path, sizeof(path)))
        return aml_report_malformed(parser);

    *node = aml_ns_lookup(scope, path);

    if (*node && (*node)->type == type)
        return true;

    printk(
        KMT_ERROR, "ACPI", "AML: field refers to %s, which is not a %s",
        path, aml_node_type_name(type)
    );

    return false;
}

static bool aml_parse_reserved_field(aml_parser_t* parser, aml_field_ctx_t* ctx) {
    size_t bits;

    if (!aml_read_pkg_value(parser, &bits))
        return aml_report_malformed(parser);

    ctx->bit_offset += bits;

    return true;
}

static bool aml_parse_access_field(aml_parser_t* parser, aml_field_ctx_t* ctx) {
    uint8_t type;
    uint8_t attrib;

    if (!aml_read_byte(parser, &type) || !aml_read_byte(parser, &attrib))
        return aml_report_malformed(parser);

    ctx->flags = (ctx->flags & ~AML_FIELD_ACCESS_TYPE_MASK) | (type & AML_FIELD_ACCESS_TYPE_MASK);

    return true;
}

static bool aml_parse_ext_access_field(aml_parser_t* parser, aml_field_ctx_t* ctx) {
    uint8_t length;

    if (!aml_parse_access_field(parser, ctx) || !aml_read_byte(parser, &length))
        return aml_report_malformed(parser);

    return true;
}

static bool aml_parse_connect_field(aml_parser_t* parser) {
    char discarded[AML_NAME_MAX];
    uint8_t next;

    if (!aml_peek_byte(parser, &next))
        return aml_report_malformed(parser);

    if (next == AML_BUFFER_OP)
        return aml_skip_data_object(parser) || aml_report_malformed(parser);

    return aml_read_name_string(parser, discarded, sizeof(discarded))
        || aml_report_malformed(parser);
}

static void aml_fill_field_node(aml_node_t* node, const aml_field_ctx_t* ctx, size_t bits) {
    node->as.field.target = ctx->target;
    node->as.field.data = ctx->data;
    node->as.field.bit_offset = ctx->bit_offset;
    node->as.field.bit_width = bits;
    node->as.field.flags = ctx->flags;
}

static bool aml_parse_named_field(aml_parser_t* parser, aml_field_ctx_t* ctx) {
    char path[AML_NODE_NAME_LEN + 1] = {0};
    aml_node_t* node;
    size_t bits;

    if (!aml_read_name_seg(parser, path) || !aml_read_pkg_value(parser, &bits))
        return aml_report_malformed(parser);

    aml_ns_status_t status = aml_ns_add(ctx->scope, path, AML_NODE_FIELD, &node);

    if (status != AML_NS_OK) {
        printk(
            KMT_ERROR, "ACPI", "AML: cannot declare field %s: %s",
            path, aml_ns_status_name(status)
        );

        return false;
    }

    aml_fill_field_node(node, ctx, bits);
    ctx->bit_offset += bits;

    return true;
}

static bool aml_parse_field_element(aml_parser_t* parser, aml_field_ctx_t* ctx) {
    uint8_t lead;

    if (!aml_peek_byte(parser, &lead))
        return aml_report_malformed(parser);

    switch (lead) {
    case AML_FIELD_RESERVED:
        parser->position++;
        return aml_parse_reserved_field(parser, ctx);

    case AML_FIELD_ACCESS:
        parser->position++;
        return aml_parse_access_field(parser, ctx);

    case AML_FIELD_CONNECT:
        parser->position++;
        return aml_parse_connect_field(parser);

    case AML_FIELD_EXT_ACCESS:
        parser->position++;
        return aml_parse_ext_access_field(parser, ctx);

    default:
        return aml_parse_named_field(parser, ctx);
    }
}

static bool aml_parse_field_list(aml_parser_t* parser, aml_field_ctx_t* ctx, size_t pkg_end) {
    while (parser->position < pkg_end) {
        if (!aml_parse_field_element(parser, ctx))
            return false;
    }

    return parser->position == pkg_end || aml_report_malformed(parser);
}

static bool aml_parse_field_tail(aml_parser_t* parser, aml_field_ctx_t* ctx, size_t pkg_end) {
    if (!aml_read_byte(parser, &ctx->flags))
        return aml_report_malformed(parser);

    return aml_parse_field_list(parser, ctx, pkg_end);
}

bool aml_parse_field_op(aml_parser_t* parser, aml_node_t* scope, size_t end) {
    aml_field_ctx_t ctx = { .scope = scope };
    size_t pkg_end;

    if (!aml_read_pkg_length(parser, &pkg_end) || pkg_end > end)
        return aml_report_malformed(parser);

    if (!aml_read_field_ref(parser, scope, AML_NODE_OPREGION, &ctx.target))
        return false;

    return aml_parse_field_tail(parser, &ctx, pkg_end);
}

bool aml_parse_index_field_op(aml_parser_t* parser, aml_node_t* scope, size_t end) {
    aml_field_ctx_t ctx = { .scope = scope };
    size_t pkg_end;

    if (!aml_read_pkg_length(parser, &pkg_end) || pkg_end > end)
        return aml_report_malformed(parser);

    if (
        !aml_read_field_ref(parser, scope, AML_NODE_FIELD, &ctx.target) ||
        !aml_read_field_ref(parser, scope, AML_NODE_FIELD, &ctx.data)
    )
        return false;

    return aml_parse_field_tail(parser, &ctx, pkg_end);
}

#endif
