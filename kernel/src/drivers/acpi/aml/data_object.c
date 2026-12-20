#include <constants.h>
#include <config.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_ACPI_AML)

#include <types.h>

#include "opcodes.h"
#include "reader.h"
#include "data_object.h"

bool aml_skip_data_object(aml_parser_t* parser) {
    uint8_t op;

    if (!aml_read_byte(parser, &op))
        return false;

    switch (op) {
    case AML_ZERO_OP:
    case AML_ONE_OP:
    case AML_ONES_OP:
        return true;

    case AML_BYTE_PREFIX: {
        uint8_t v;
        return aml_read_byte(parser, &v);
    }

    case AML_WORD_PREFIX: {
        uint16_t v;
        return aml_read_u16(parser, &v);
    }

    case AML_DWORD_PREFIX: {
        uint32_t v;
        return aml_read_u32(parser, &v);
    }

    case AML_QWORD_PREFIX: {
        uint64_t v;
        return aml_read_u64(parser, &v);
    }

    case AML_STRING_PREFIX: {
        uint8_t c;

        do {
            if (!aml_read_byte(parser, &c))
                return false;
        } while (c != 0);

        return true;
    }

    case AML_BUFFER_OP:
    case AML_PACKAGE_OP:
    case AML_VAR_PACKAGE_OP: {
        size_t end;

        if (!aml_read_pkg_length(parser, &end))
            return false;

        parser->position = end;

        return true;
    }

    default:
        return false;
    }
}

#endif
