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

#if defined(WINDOW_MANAGER_ENABLE_PAM)
#include <security/pam_appl.h>

typedef struct linux_pam_conversation_data {
    const char *password;
} Linux_Pam_Conversation_Data;

static int linux_pam_conversation(int message_count, const struct pam_message **messages, struct pam_response **output_responses, void *user_data) {
    if (message_count <= 0 || output_responses == NULL || user_data == NULL) {
        return PAM_CONV_ERR;
    }

    const Linux_Pam_Conversation_Data *conversation_data = user_data;
    struct pam_response *responses = calloc((size_t)message_count, sizeof(struct pam_response));

    if (responses == NULL) {
        return PAM_BUF_ERR;
    }

    for (int i = 0; i < message_count; i++) {
        int style = messages[i]->msg_style;

        if (style == PAM_PROMPT_ECHO_OFF || style == PAM_PROMPT_ECHO_ON) {
            size_t password_length = strlen(conversation_data->password);
            char *copied_password  = malloc(password_length + 1);

            if (copied_password == NULL) {
                for (int previous = 0; previous < i; previous++) {
                    if (responses[previous].resp != NULL) {
                        platform_secure_zero_memory(responses[previous].resp, strlen(responses[previous].resp));
                        free(responses[previous].resp);
                    }
                }

                free(responses);
                return PAM_BUF_ERR;
            }

            memcpy(copied_password, conversation_data->password, password_length + 1);
            responses[i].resp         = copied_password;
            responses[i].resp_retcode = 0;
        }
    }

    *output_responses = responses;
    return PAM_SUCCESS;
}

static const char *linux_select_pam_service_name(void) {
    if (access("/etc/pam.d/window_manager", R_OK) == 0) return "window_manager";
    if (access("/etc/pam.d/system-auth", R_OK) == 0) return "system-auth";
    return "login";
}

bool platform_authenticate_user_sync(const char *username, const char *password) {
    if (username == NULL || username[0] == '\0' || password == NULL) return false;

    Linux_Pam_Conversation_Data conversation_data = {
        .password = password,
    };

    struct pam_conv conversation = {
        .conv        = linux_pam_conversation,
        .appdata_ptr = &conversation_data,
    };

    pam_handle_t *pam_handle = NULL;
    const char *service_name = linux_select_pam_service_name();
    int status               = pam_start(service_name, username, &conversation, &pam_handle);

    if (status != PAM_SUCCESS) {
        return false;
    }

    status = pam_authenticate(pam_handle, PAM_SILENT);

    if (status == PAM_SUCCESS) {
        int account_status = pam_acct_mgmt(pam_handle, PAM_SILENT);

        if (account_status != PAM_SUCCESS && account_status != PAM_NEW_AUTHTOK_REQD) {
            status = account_status;
        }
    }

    if (status != PAM_SUCCESS && status != PAM_AUTH_ERR) {
        fprintf(stderr, "Error: PAM authentication failed (%s): %s\n", service_name, pam_strerror(pam_handle, status));
    }

    pam_end(pam_handle, status);
    return status == PAM_SUCCESS;
}
#else
bool platform_authenticate_user_sync(const char *username, const char *password) {
    UNUSED(username);
    UNUSED(password);

    fprintf(stderr, "Error: PAM authentication is disabled in this build\n");
    return false;
}
#endif
