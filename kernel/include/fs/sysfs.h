#pragma once

#include <fs/filesystem.h>

void sysfs_init(void);

int sysfs_register_platform_class_device(const char* class_name, const char* device_name);
