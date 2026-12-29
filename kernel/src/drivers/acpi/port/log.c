#include <lib/screen.h>
#include <uacpi/kernel_api.h>

static kernel_message_type_t message_type(uacpi_log_level level) {
    switch (level) {
    case UACPI_LOG_ERROR: return KMT_ERROR;
    case UACPI_LOG_WARN:  return KMT_WARNING;
    case UACPI_LOG_INFO:  return KMT_DEBUG;
    default:              return KMT_DEBUG;
    }
}

void uacpi_kernel_log(uacpi_log_level level, const uacpi_char* message) {
    printk(message_type(level), "ACPI", "uACPI message: %s", message);
}

uacpi_status uacpi_kernel_handle_firmware_request(uacpi_firmware_request* request) {
    if (request->type == UACPI_FIRMWARE_REQUEST_TYPE_FATAL)
        printk(KMT_ERROR, "ACPI", "Firmware reported a fatal error, code %x", request->fatal.code);

    return UACPI_STATUS_OK;
}
