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

#if defined(WINDOW_MANAGER_ENABLE_PAM)
#include <security/pam_appl.h>

typedef struct generic_pam_conversation_data {
    const char *password;
} Generic_Pam_Conversation_Data;

static int generic_pam_conversation(int message_count, const struct pam_message **messages, struct pam_response **output_responses, void *user_data) {
    if (message_count <= 0 || output_responses == NULL || user_data == NULL) {
        return PAM_CONV_ERR;
    }

    const Generic_Pam_Conversation_Data *conversation_data = user_data;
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

bool platform_authenticate_user_sync(const char *username, const char *password) {
    if (username == NULL || username[0] == '\0' || password == NULL) return false;

    Generic_Pam_Conversation_Data conversation_data = {
        .password = password,
    };

    struct pam_conv conversation = {
        .conv        = generic_pam_conversation,
        .appdata_ptr = &conversation_data,
    };

    pam_handle_t *pam_handle = NULL;
    int status               = pam_start("login", username, &conversation, &pam_handle);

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
        fprintf(stderr, "Error: PAM authentication failed (login): %s\n", pam_strerror(pam_handle, status));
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
