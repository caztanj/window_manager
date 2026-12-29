const char *platform_get_operating_system_name(void) {
    return "OpenBSD";
}

int platform_create_anonymous_file_descriptor_raw(void) {
    char template_path[] = "/window_manager_shm_XXXXXXXXXX";
    int file_descriptor  = shm_mkstemp(template_path);

    if (file_descriptor < 0) {
        return -1;
    }

    shm_unlink(template_path);

    if (!posix_set_close_on_exec(file_descriptor)) {
        close(file_descriptor);
        return -1;
    }

    return file_descriptor;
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
        "/dev/drm0",
        "/dev/drm1",
    };

    return posix_pick_first_existing_path(candidates, (int)(sizeof(candidates) / sizeof(candidates[0])), output_path, output_capacity);
}

bool platform_find_fallback_drm_render_node_path(char *output_path, int output_capacity) {
    static const char *const candidates[] = {
        "/dev/drmR128",
        "/dev/drmR129",
        "/dev/drm0",
        "/dev/drm1",
    };

    return posix_pick_first_existing_path(candidates, (int)(sizeof(candidates) / sizeof(candidates[0])), output_path, output_capacity);
}

const char *const *platform_get_default_input_device_paths(int *output_count) {
    static const char *const paths[] = {
        "/dev/wskbd",
        "/dev/wsmouse",
        "/dev/wskbd0",
        "/dev/wsmouse0",
    };

    if (output_count != NULL) {
        *output_count = (int)(sizeof(paths) / sizeof(paths[0]));
    }

    return paths;
}

#include <login_cap.h>
#include <bsd_auth.h>

bool platform_authenticate_user_sync(const char *username, const char *password) {
    if (username == NULL || username[0] == '\0' || password == NULL) return false;

    char password_copy[256];
    snprintf(password_copy, sizeof(password_copy), "%s", password);

    int ok = auth_userokay((char *)username, NULL, "login", password_copy);
    platform_secure_zero_memory(password_copy, sizeof(password_copy));

    return ok != 0;
}
