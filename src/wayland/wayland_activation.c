#define ACTIVATION_TOKEN_LIFETIME_NANOSECONDS 30000000000ULL

static bool wayland_activation_token_exists(const char *token_string) {
    Wayland_Activation_Token *entry = NULL;

    wl_list_for_each(entry, &wayland_state->activation_tokens, link) {
        if (strcmp(entry->token, token_string) == 0) {
            return true;
        }
    }

    return false;
}

static void wayland_activation_generate_token_string(char output_token[ACTIVATION_TOKEN_STRING_LENGTH]) {
    static const char hexadecimal_characters[] = "0123456789abcdef";

    for (int attempt = 0; attempt < 16; attempt++) {
        u8 random_bytes[16] = { 0 };
        bool filled         = false;
        int file_descriptor = open("/dev/urandom", O_RDONLY);

        if (file_descriptor >= 0) {
            size_t total_read = 0;

            while (total_read < sizeof(random_bytes)) {
                ssize_t bytes_read = read(file_descriptor, random_bytes + total_read, sizeof(random_bytes) - total_read);

                if (bytes_read <= 0) {
                    if (bytes_read < 0 && errno == EINTR) continue;
                    break;
                }

                total_read += (size_t)bytes_read;
            }

            close(file_descriptor);
            filled = (total_read == sizeof(random_bytes));
        }

        if (!filled) {
            u64 seed_high = platform_get_time_nanoseconds() ^ ((u64)getpid() << 16);
            u64 seed_low  = (++wayland_state->activation_token_counter) * 0x9E3779B97F4A7C15ULL;

            memcpy(random_bytes, &seed_high, sizeof(seed_high));
            memcpy(random_bytes + sizeof(seed_high), &seed_low, sizeof(seed_low));
        }

        for (size_t i = 0; i < sizeof(random_bytes); i++) {
            output_token[i * 2]     = hexadecimal_characters[(random_bytes[i] >> 4) & 0x0F];
            output_token[i * 2 + 1] = hexadecimal_characters[random_bytes[i] & 0x0F];
        }

        output_token[ACTIVATION_TOKEN_STRING_LENGTH - 1] = '\0';

        if (!wayland_activation_token_exists(output_token)) {
            return;
        }
    }
}

static void wayland_activation_prune_expired_tokens(u64 now_nanoseconds) {
    Wayland_Activation_Token *entry           = NULL;
    Wayland_Activation_Token *temporary_entry = NULL;

    wl_list_for_each_safe(entry, temporary_entry, &wayland_state->activation_tokens, link) {
        bool is_expired = (now_nanoseconds >= entry->created_timestamp_nanoseconds) &&
                          ((now_nanoseconds - entry->created_timestamp_nanoseconds) > ACTIVATION_TOKEN_LIFETIME_NANOSECONDS);

        if (is_expired) {
            wl_list_remove(&entry->link);
            memory_free(default_allocator, entry);
        }
    }
}

static void wayland_activation_store_token(const char *token_string, const char *application_identifier, bool has_workspace, int workspace_index) {
    u64 now_nanoseconds = platform_get_time_nanoseconds();
    wayland_activation_prune_expired_tokens(now_nanoseconds);

    int active_count                = 0;
    Wayland_Activation_Token *entry = NULL;
    Wayland_Activation_Token *oldest = NULL;

    wl_list_for_each(entry, &wayland_state->activation_tokens, link) {
        active_count += 1;

        if (oldest == NULL || entry->created_timestamp_nanoseconds < oldest->created_timestamp_nanoseconds) {
            oldest = entry;
        }
    }

    if (active_count >= MAXIMUM_ACTIVATION_TOKENS && oldest != NULL) {
        wl_list_remove(&oldest->link);
        memory_free(default_allocator, oldest);
    }

    Wayland_Activation_Token *token = memory_allocate(default_allocator, sizeof(Wayland_Activation_Token));
    snprintf(token->token, sizeof(token->token), "%s", token_string);

    if (application_identifier != NULL && application_identifier[0] != '\0') {
        snprintf(token->application_identifier, sizeof(token->application_identifier), "%s", application_identifier);
    }

    token->has_workspace                 = has_workspace;
    token->workspace_index               = workspace_index;
    token->created_timestamp_nanoseconds = now_nanoseconds;

    wl_list_insert(&wayland_state->activation_tokens, &token->link);
}

static void wayland_activation_token_destroy_handler(struct wl_resource *resource) {
    Wayland_Activation_Token_Builder *builder = wl_resource_get_user_data(resource);

    if (builder == NULL) return;

    wl_list_remove(&builder->link);
    memory_free(default_allocator, builder);
}

static void wayland_activation_token_set_serial_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial, struct wl_resource *seat_resource) {
    Wayland_Activation_Token_Builder *builder = wl_resource_get_user_data(resource);

    if (builder == NULL) return;

    if (builder->committed) {
        wl_resource_post_error(resource, XDG_ACTIVATION_TOKEN_V1_ERROR_ALREADY_USED, "activation token has already been committed");
        return;
    }

    builder->has_serial   = true;
    builder->serial_valid = wayland_seat_validate_input_serial(client, seat_resource, serial);
}

static void wayland_activation_token_set_application_identifier_request(struct wl_client *client, struct wl_resource *resource, const char *application_identifier) {
    UNUSED(client);

    Wayland_Activation_Token_Builder *builder = wl_resource_get_user_data(resource);

    if (builder == NULL) return;

    if (builder->committed) {
        wl_resource_post_error(resource, XDG_ACTIVATION_TOKEN_V1_ERROR_ALREADY_USED, "activation token has already been committed");
        return;
    }

    if (application_identifier != NULL) {
        snprintf(builder->application_identifier, sizeof(builder->application_identifier), "%s", application_identifier);
    } else {
        builder->application_identifier[0] = '\0';
    }
}

static void wayland_activation_token_set_surface_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *surface_resource) {
    UNUSED(client);

    Wayland_Activation_Token_Builder *builder = wl_resource_get_user_data(resource);

    if (builder == NULL) return;

    if (builder->committed) {
        wl_resource_post_error(resource, XDG_ACTIVATION_TOKEN_V1_ERROR_ALREADY_USED, "activation token has already been committed");
        return;
    }

    builder->has_requesting_surface = true;
    builder->requesting_surface     = (surface_resource != NULL) ? wl_resource_get_user_data(surface_resource) : NULL;
}

static void wayland_activation_token_commit_request(struct wl_client *client, struct wl_resource *resource) {
    Wayland_Activation_Token_Builder *builder = wl_resource_get_user_data(resource);

    if (builder == NULL) return;

    if (builder->committed) {
        wl_resource_post_error(resource, XDG_ACTIVATION_TOKEN_V1_ERROR_ALREADY_USED, "activation token has already been committed");
        return;
    }

    builder->committed = true;

    char token_string[ACTIVATION_TOKEN_STRING_LENGTH];
    wayland_activation_generate_token_string(token_string);

    bool surface_matches_client = (!builder->has_requesting_surface) ||
                                  (builder->requesting_surface != NULL &&
                                   builder->requesting_surface->resource != NULL &&
                                   wl_resource_get_client(builder->requesting_surface->resource) == client);

    bool token_is_valid = false;

    if (builder->has_serial) {
        token_is_valid = builder->serial_valid && surface_matches_client;
    } else if (builder->has_requesting_surface) {
        Managed_Window *focused_window = window_get_focused();

        token_is_valid = surface_matches_client &&
                         builder->requesting_surface != NULL &&
                         (wayland_state->keyboard_focus == builder->requesting_surface ||
                          (focused_window != NULL && focused_window->surface == builder->requesting_surface));
    }

    if (token_is_valid) {
        int workspace_index = window_state->active_workspace_index;

        if (builder->requesting_surface != NULL) {
            if (builder->requesting_surface->xdg_surface != NULL &&
                builder->requesting_surface->xdg_surface->toplevel != NULL &&
                builder->requesting_surface->xdg_surface->toplevel->window != NULL) {
                workspace_index = builder->requesting_surface->xdg_surface->toplevel->window->workspace_index;
            } else if (builder->requesting_surface->xwayland_surface != NULL &&
                       builder->requesting_surface->xwayland_surface->window != NULL &&
                       builder->requesting_surface->xwayland_surface->window->managed_window != NULL) {
                workspace_index = builder->requesting_surface->xwayland_surface->window->managed_window->workspace_index;
            }
        }

        wayland_activation_store_token(token_string, builder->application_identifier, true, workspace_index);
    }

    xdg_activation_token_v1_send_done(resource, token_string);
}

static void wayland_activation_token_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static const struct xdg_activation_token_v1_interface wayland_activation_token_implementation = {
    .set_serial  = wayland_activation_token_set_serial_request,
    .set_app_id  = wayland_activation_token_set_application_identifier_request,
    .set_surface = wayland_activation_token_set_surface_request,
    .commit      = wayland_activation_token_commit_request,
    .destroy     = wayland_activation_token_destroy_request,
};

static void wayland_activation_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_activation_get_activation_token_request(struct wl_client *client, struct wl_resource *resource, uint32_t token_identifier) {
    uint32_t version                   = wl_resource_get_version(resource);
    struct wl_resource *token_resource = wl_resource_create(client, &xdg_activation_token_v1_interface, version, token_identifier);

    if (token_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Activation_Token_Builder *builder = memory_allocate(default_allocator, sizeof(Wayland_Activation_Token_Builder));
    builder->resource                         = token_resource;

    wl_list_insert(&wayland_state->activation_token_builders, &builder->link);
    wl_resource_set_implementation(token_resource, &wayland_activation_token_implementation, builder, wayland_activation_token_destroy_handler);
}

static void wayland_activation_activate_request(struct wl_client *client, struct wl_resource *resource, const char *token_string, struct wl_resource *surface_resource) {
    UNUSED(client);
    UNUSED(resource);

    wayland_activation_prune_expired_tokens(platform_get_time_nanoseconds());

    if (token_string == NULL || token_string[0] == '\0' || surface_resource == NULL) return;

    Wayland_Activation_Token *matched_token = NULL;
    Wayland_Activation_Token *entry         = NULL;

    wl_list_for_each(entry, &wayland_state->activation_tokens, link) {
        if (strcmp(entry->token, token_string) == 0) {
            matched_token = entry;
            break;
        }
    }

    if (matched_token == NULL) return;

    if (session_is_locked() || launcher_is_open()) return;

    bool has_workspace  = matched_token->has_workspace;
    int workspace_index = matched_token->workspace_index;

    wl_list_remove(&matched_token->link);
    memory_free(default_allocator, matched_token);

    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) return;

    Managed_Window *target_window = NULL;

    if (surface->xdg_surface != NULL &&
        surface->xdg_surface->toplevel != NULL &&
        surface->xdg_surface->toplevel->window != NULL &&
        surface->xdg_surface->toplevel->window->mapped) {
        target_window = surface->xdg_surface->toplevel->window;
    } else if (surface->xwayland_surface != NULL &&
               surface->xwayland_surface->window != NULL &&
               surface->xwayland_surface->window->managed_window != NULL &&
               surface->xwayland_surface->window->managed_window->mapped) {
        target_window = surface->xwayland_surface->window->managed_window;
    }

    if (target_window != NULL) {
        if (target_window->workspace_index != window_state->active_workspace_index) {
            window_switch_workspace(target_window->workspace_index);
        }

        window_focus(target_window);
        return;
    }

    surface->has_pending_activation           = true;
    surface->has_pending_activation_workspace = has_workspace;
    surface->pending_activation_workspace     = workspace_index;
}

static const struct xdg_activation_v1_interface wayland_activation_implementation = {
    .destroy              = wayland_activation_destroy_request,
    .get_activation_token = wayland_activation_get_activation_token_request,
    .activate             = wayland_activation_activate_request,
};

static void wayland_activation_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &xdg_activation_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_activation_implementation, NULL, NULL);
}

bool wayland_activation_create_compositor_token(int workspace_index, const char *application_identifier, char *output_token, size_t output_capacity) {
    if (wayland_state == NULL || output_token == NULL || output_capacity < ACTIVATION_TOKEN_STRING_LENGTH) {
        return false;
    }

    char token_string[ACTIVATION_TOKEN_STRING_LENGTH];
    wayland_activation_generate_token_string(token_string);

    int clamped_workspace = clamp_integer(workspace_index, 0, settings.workspace_count - 1);
    wayland_activation_store_token(token_string, application_identifier, true, clamped_workspace);

    snprintf(output_token, output_capacity, "%s", token_string);
    return true;
}

void wayland_activation_clear_surface(Wayland_Surface *surface) {
    if (surface == NULL || wayland_state == NULL) return;

    Wayland_Activation_Token_Builder *builder = NULL;

    wl_list_for_each(builder, &wayland_state->activation_token_builders, link) {
        if (builder->requesting_surface == surface) {
            builder->requesting_surface = NULL;
        }
    }
}

bool wayland_activation_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->xdg_activation_global = wl_global_create(wayland_state->display, &xdg_activation_v1_interface, 1, NULL, wayland_activation_bind);
    return wayland_state->xdg_activation_global != NULL;
}

void wayland_activation_shutdown(void) {
    if (wayland_state == NULL) return;

    Wayland_Activation_Token *entry           = NULL;
    Wayland_Activation_Token *temporary_entry = NULL;

    wl_list_for_each_safe(entry, temporary_entry, &wayland_state->activation_tokens, link) {
        wl_list_remove(&entry->link);
        memory_free(default_allocator, entry);
    }

    if (wayland_state->xdg_activation_global != NULL) {
        wl_global_destroy(wayland_state->xdg_activation_global);
        wayland_state->xdg_activation_global = NULL;
    }
}
