#include <types.h>

#include "elf_constants.h"
#include "elf_internal.h"

uint8_t elf_resolve_abi(const uint8_t *data, uint64_t size) {
    if (!data || size < sizeof(elf64_ehdr_t)) return UTOPIA_ABI_NATIVE;

    const elf64_ehdr_t *ehdr = (const elf64_ehdr_t *)data;

    switch (ehdr->e_ident[EI_OSABI]) {
    case ELFOSABI_LINUX:
        return UTOPIA_ABI_LINUX;
    case ELFOSABI_SYSV:
        return UTOPIA_ABI_LINUX;
    case ELFOSABI_UTOPIA:
        return UTOPIA_ABI_NATIVE;
    default:
        return UTOPIA_ABI_NATIVE;
    }
}
