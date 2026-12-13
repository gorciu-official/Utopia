#include <types.h>
#include <constants.h>
#include <mm/pmm.h>
#include <lib/string.h>
#include <boot/common.h>
#include <boot/limine.h>

#if BOOTLOADER == BOOTLOADER_CODE_LIMINE

void kmain(common_boot_structure_t* cbs);

// TODO: we gotta do arch_incredibly_early_setup()
#if ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
extern void aarch64_early_cpu_setup(void);
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
extern void riscv64_early_cpu_setup(void);
#endif

uint64_t boot_bsp_hartid = 0;

void* boot_rsdp = NULL;

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_rsdp_request rsdp_request = {
    .id = LIMINE_RSDP_REQUEST_ID,
    .revision = 0
};

#if ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
__attribute__((used, section(".limine_requests")))
static volatile struct limine_riscv_bsp_hartid_request bsp_hartid_request = {
    .id = LIMINE_RISCV_BSP_HARTID_REQUEST_ID,
    .revision = 0
};
#endif

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request module_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_stack_size_request stack_request = {
    .id = LIMINE_STACK_SIZE_REQUEST_ID,
    .revision = 0,
    .response = NULL,
    .stack_size = 2 * 1024 * 1024,
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_executable_cmdline_request cmdline_request = {
    .id = LIMINE_EXECUTABLE_CMDLINE_REQUEST_ID
};

void kinit() {
#if ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    aarch64_early_cpu_setup();
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    riscv64_early_cpu_setup();
#endif

    struct limine_framebuffer_response* framebuffer_res = framebuffer_request.response;
    common_boot_structure_t             cbs             = {0};
    struct limine_framebuffer*          framebuffer     = framebuffer_res ? framebuffer_res->framebuffers[0] : NULL;

    if (framebuffer) {
        // as you may have guessed by the look of these
        // declarations, i am a perfectionist
        cbs.framebuffer.addr   = (uintptr_t)framebuffer->address;
        cbs.framebuffer.width  =            framebuffer->width;
        cbs.framebuffer.height =            framebuffer->height;
        cbs.framebuffer.pitch  =            framebuffer->pitch;
        cbs.framebuffer.bpp    =            framebuffer->bpp;
        cbs.framebuffer.red_shift   = framebuffer->red_mask_shift;
        cbs.framebuffer.red_size    = framebuffer->red_mask_size;
        cbs.framebuffer.green_shift = framebuffer->green_mask_shift;
        cbs.framebuffer.green_size  = framebuffer->green_mask_size;
        cbs.framebuffer.blue_shift  = framebuffer->blue_mask_shift;
        cbs.framebuffer.blue_size   = framebuffer->blue_mask_size;
    }

    cbs.base_revision_supported = LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision);
    cbs.base_revision = LIMINE_LOADED_BASE_REVISION_VALID(limine_base_revision)
        ? LIMINE_LOADED_BASE_REVISION(limine_base_revision) : 0;

#if ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    if (bsp_hartid_request.response)
        boot_bsp_hartid = bsp_hartid_request.response->bsp_hartid;
#endif

    if (rsdp_request.response)
        boot_rsdp = (void*)rsdp_request.response->address;

    if (
        cmdline_request.response &&
        cmdline_request.response->cmdline &&
        cmdline_request.response->cmdline[0] != '\0'
    ) {
        cbs.cmdline = cmdline_request.response->cmdline;
    }

    if (module_request.response) {
        uint64_t module_count = module_request.response->module_count;
        struct limine_file** modules = module_request.response->modules;

        for (uint64_t i = 0; i < module_count; i++) {
            struct limine_file* mod = modules[i];
            if (strcmp(mod->path, "/initramfs.tar.zst") == 0 || strcmp(mod->path, "/initramfs.tar") == 0) {
                cbs.modules.initramfs_addr = mod->address;
                cbs.modules.initramfs_size = mod->size;
            }
        }
    }

    kmain(&cbs);
}

#endif
