const char *platform_get_operating_system_name(void) {
    return "Linux";
}

int platform_create_anonymous_file_descriptor_raw(void) {
#if defined(MFD_CLOEXEC) && defined(MFD_ALLOW_SEALING)
    return memfd_create("window_manager_shared", MFD_CLOEXEC | MFD_ALLOW_SEALING);
#else
    return -1;
#endif
}

bool platform_is_boot_vga_pci_device(u16 domain, u8 bus, u8 device, u8 function) {
    char sysfs_path[128];
    int length = snprintf(sysfs_path, sizeof(sysfs_path),
                          "/sys/bus/pci/devices/%04x:%02x:%02x.%u/boot_vga",
                          (unsigned int)domain, (unsigned int)bus,
                          (unsigned int)device, (unsigned int)function);

    if (length <= 0 || length >= (int)sizeof(sysfs_path)) return false;

    FILE *file = fopen(sysfs_path, "rb");

    if (file == NULL) return false;

    int value = fgetc(file);
    fclose(file);

    return value == '1';
}

bool platform_find_fallback_drm_primary_device_path(char *output_path, int output_capacity) {
    static const char *const candidates[] = {
        "/dev/dri/card0",
        "/dev/dri/card1",
    };

    return posix_pick_first_existing_path(candidates, (int)(sizeof(candidates) / sizeof(candidates[0])), output_path, output_capacity);
}

bool platform_find_fallback_drm_render_node_path(char *output_path, int output_capacity) {
    static const char *const candidates[] = {
        "/dev/dri/renderD128",
        "/dev/dri/renderD129",
        "/dev/dri/card0",
        "/dev/dri/card1",
    };

    return posix_pick_first_existing_path(candidates, (int)(sizeof(candidates) / sizeof(candidates[0])), output_path, output_capacity);
}

const char *const *platform_get_default_input_device_paths(int *output_count) {
    static const char *const paths[] = {
        "/dev/input/event0",
        "/dev/input/event1",
        "/dev/input/event2",
        "/dev/input/event3",
        "/dev/input/event4",
        "/dev/input/event5",
        "/dev/input/event6",
        "/dev/input/event7",
        "/dev/input/event8",
        "/dev/input/event9",
        "/dev/input/event10",
        "/dev/input/event11",
        "/dev/input/event12",
        "/dev/input/event13",
        "/dev/input/event14",
        "/dev/input/event15",
    };

    if (output_count != NULL) {
        *output_count = (int)(sizeof(paths) / sizeof(paths[0]));
    }

    return paths;
}
