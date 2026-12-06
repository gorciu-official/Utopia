#pragma once

#include "common.h"
#include "namespace.h"

bool aml_parse_field_op(aml_parser_t* parser, aml_node_t* scope, size_t end);
bool aml_parse_index_field_op(aml_parser_t* parser, aml_node_t* scope, size_t end);
