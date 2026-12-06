#include <constants.h>
#include <config.h>

#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) && defined(CONFIG_ACPI_AML)

#include <types.h>
#include <mm/pmm.h>
#include <exec/scheduler.h>
#include <lib/screen.h>

#include "namespace.h"
#include "termlist.h"

static aml_parser_t parser = {0};
static aml_node_t* namespace_root = NULL;

aml_node_t* acpi_aml_get_namespace(void) {
    return namespace_root;
}

static bool acpi_aml_load(void) {
    aml_node_t* root = aml_ns_create();

    if (!root) {
        printk(KMT_ERROR, "ACPI", "AML namespace allocation failed");

        return false;
    }

    bool parsed = aml_parse_term_list(&parser, root, parser.size, 0);

    aml_ns_dump(root);

    if (!parsed) {
        aml_ns_destroy(root);

        return false;
    }

    printk(KMT_LOG, "ACPI", "AML namespace has %u nodes", (unsigned)aml_ns_count(root));
    namespace_root = root;

    return true;
}

static void acpi_aml_interpreter(void* arg) {
    (void)arg;

    printk(
        KMT_LOG, "ACPI", "AML: Parsing AML at %p (size: %u)",
        parser.base, parser.size
    );

    if (!acpi_aml_load())
        printk(KMT_ERROR, "ACPI", "AML parse aborted.");
    else
        printk(KMT_LOG, "ACPI", "AML parse done.");

    thread_exit();
}

static thread_stack_t* acpi_aml_stack_alloc(void) {
    thread_stack_t* stack = malloc(sizeof(thread_stack_t));

    if (!stack)
        return NULL;

    memset(stack, 0, sizeof(thread_stack_t));

    stack->size = THREAD_KERNEL_STACK_SIZE;
    stack->base = malloc(stack->size);

    if (!stack->base) {
        free(stack);

        return NULL;
    }

    stack->ptr = (char*)stack->base + stack->size;

    return stack;
}

void acpi_aml_start_interpreter(char* base, size_t length) {
    parser.base = (const uint8_t*)base;
    parser.size = length;
    parser.position = 0;

    thread_stack_t* stack = acpi_aml_stack_alloc();

    if (!stack)
        return printk(
            KMT_ERROR, "ACPI",
            "Stack allocation for AML interpreter failed"
        );

    thread_t* thread = thread_create(
        "aml-interpreter", acpi_aml_interpreter, 0, 0, stack
    );

    if (!thread) {
        free(stack->base);
        free(stack);

        return printk(
            KMT_ERROR, "ACPI",
            "AML interpreter thread creation failed"
        );
    }

    scheduler_enqueue(thread);
}

#endif
