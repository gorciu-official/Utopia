#pragma once

#include "common.h"
#include "namespace.h"

bool aml_parse_term_list(
    aml_parser_t* parser,
    aml_node_t* scope,
    size_t end,
    size_t depth
);

bool aml_report_malformed(const aml_parser_t* parser);
