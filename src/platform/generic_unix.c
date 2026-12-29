const char *platform_get_operating_system_name(void) {
#if defined(__FreeBSD__)
    return "FreeBSD";
#elif defined(__NetBSD__)
    return "NetBSD";
#elif defined(__DragonFly__)
    return "DragonFly";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "Unix";
#endif
}

int platform_create_anonymous_file_descriptor_raw(void) {
#if defined(SHM_ANON)
    int file_descriptor = shm_open(SHM_ANON, O_RDWR | O_CLOEXEC, 0600);

    if (file_descriptor >= 0) {
        return file_descriptor;
    }
#endif

    return -1;
}

bool platform_is_boot_vga_pci_device(u16 domain, u8 bus, u8 device, u8 function) {
    UNUSED(domain);
    UNUSED(bus);
    UNUSED(device);
    UNUSED(function);

    return false;
}

bool platform_find_fallback_drm_primary_device_path(char *output_path, int output_capacity) {
    static const char *const candidates[] = {
        "/dev/dri/card0",
        "/dev/dri/card1",
        "/dev/drm0",
    };

    return posix_pick_first_existing_path(candidates, (int)(sizeof(candidates) / sizeof(candidates[0])), output_path, output_capacity);
}

bool platform_find_fallback_drm_render_node_path(char *output_path, int output_capacity) {
    static const char *const candidates[] = {
        "/dev/dri/renderD128",
        "/dev/drmR128",
        "/dev/dri/card0",
        "/dev/drm0",
    };

    return posix_pick_first_existing_path(candidates, (int)(sizeof(candidates) / sizeof(candidates[0])), output_path, output_capacity);
}

const char *const *platform_get_default_input_device_paths(int *output_count) {
    static const char *const paths[] = {
        "/dev/input/event0",
        "/dev/input/event1",
        "/dev/wskbd",
        "/dev/wsmouse",
    };

    if (output_count != NULL) {
        *output_count = (int)(sizeof(paths) / sizeof(paths[0]));
    }

    return paths;
}
