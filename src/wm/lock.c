typedef enum {
    LOCK_STATUS_IDLE = 0,
    LOCK_STATUS_VERIFYING,
    LOCK_STATUS_FAILED,
} Lock_Status;

typedef bool (*Lock_Test_Authenticate_Procedure)(const char *password);

struct lock_state {
    bool locked;
    Lock_Status status;
    char username[128];
    char password[256];
    int password_length;
    int password_character_count;
    int auth_result_file_descriptor;
    struct wl_event_source *auth_event_source;
    Bar_Font_Atlas *clock_font_atlas;
    Lock_Test_Authenticate_Procedure test_authenticate_procedure;
};

#define lock_state (active_window_manager_context->lock_module_state)

void input_cancel_interactive_grab(void);
void wayland_xdg_dismiss_popups(void);
void wayland_seat_set_keyboard_focus(Wayland_Surface *surface);
void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y);

static void lock_clear_password_buffer(void) {
    platform_secure_zero_memory(lock_state->password, sizeof(lock_state->password));
    lock_state->password_length          = 0;
    lock_state->password_character_count = 0;
}

static void lock_cleanup_authentication_handle(void) {
    if (lock_state->auth_event_source != NULL) {
        wl_event_source_remove(lock_state->auth_event_source);
        lock_state->auth_event_source = NULL;
    }

    if (lock_state->auth_result_file_descriptor >= 0) {
        close(lock_state->auth_result_file_descriptor);
        lock_state->auth_result_file_descriptor = -1;
    }
}

void lock_state_initialize(void) {
    lock_state->locked                      = false;
    lock_state->status                      = LOCK_STATUS_IDLE;
    lock_state->auth_result_file_descriptor = -1;
    lock_state->auth_event_source           = NULL;
    lock_state->clock_font_atlas            = NULL;
    lock_state->test_authenticate_procedure = NULL;
    lock_clear_password_buffer();
    platform_get_current_username(lock_state->username, (int)sizeof(lock_state->username));
}

void lock_state_shutdown(void) {
    lock_cleanup_authentication_handle();
    lock_clear_password_buffer();

    if (lock_state->clock_font_atlas != NULL) {
        bar_font_atlas_destroy(lock_state->clock_font_atlas);
        lock_state->clock_font_atlas = NULL;
    }

    lock_state->locked = false;
    lock_state->status = LOCK_STATUS_IDLE;
}

bool lock_screen_is_locked(void) {
    return lock_state != NULL && lock_state->locked;
}

void lock_screen_lock(void) {
    if (lock_state->locked) return;

    lock_cleanup_authentication_handle();
    lock_clear_password_buffer();
    platform_get_current_username(lock_state->username, (int)sizeof(lock_state->username));

    lock_state->locked = true;
    lock_state->status = LOCK_STATUS_IDLE;

    input_cancel_interactive_grab();
    wayland_xdg_dismiss_popups();
    wayland_seat_set_keyboard_focus(NULL);
    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);

    backend_schedule_all_outputs();
}

void lock_screen_unlock(void) {
    lock_cleanup_authentication_handle();
    lock_clear_password_buffer();

    lock_state->locked = false;
    lock_state->status = LOCK_STATUS_IDLE;

    Managed_Window *focused = window_get_focused();

    if (focused != NULL && focused->mapped && focused->workspace_index == window_state->active_workspace_index && focused->surface != NULL) {
        wayland_seat_set_keyboard_focus(focused->surface);
    }

    backend_schedule_all_outputs();
}

static int lock_authentication_result_handler(int file_descriptor, uint32_t mask, void *user_data) {
    UNUSED(user_data);

    u8 result_byte   = 0;
    bool got_success = false;

    if ((mask & WL_EVENT_READABLE) != 0) {
        ssize_t bytes_read = read(file_descriptor, &result_byte, 1);
        got_success        = (bytes_read == 1 && result_byte == 1);
    }

    lock_cleanup_authentication_handle();

    if (got_success) {
        lock_screen_unlock();
    } else {
        lock_state->status = LOCK_STATUS_FAILED;
        backend_schedule_all_outputs();
    }

    return 0;
}

static void lock_screen_submit_password(void) {
    if (lock_state->status == LOCK_STATUS_VERIFYING) return;

    if (lock_state->test_authenticate_procedure != NULL) {
        bool ok = lock_state->test_authenticate_procedure(lock_state->password);
        lock_clear_password_buffer();

        if (ok) {
            lock_screen_unlock();
        } else {
            lock_state->status = LOCK_STATUS_FAILED;
            backend_schedule_all_outputs();
        }

        return;
    }

    int result_file_descriptor = -1;
    bool started               = platform_start_user_authentication(lock_state->password, &result_file_descriptor);

    lock_clear_password_buffer();

    if (!started || result_file_descriptor < 0) {
        lock_state->status = LOCK_STATUS_FAILED;
        backend_schedule_all_outputs();
        return;
    }

    lock_state->auth_result_file_descriptor = result_file_descriptor;
    lock_state->status                      = LOCK_STATUS_VERIFYING;

    if (wayland_state->event_loop != NULL) {
        lock_state->auth_event_source = wl_event_loop_add_fd(wayland_state->event_loop, result_file_descriptor,
                                                             WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
                                                             lock_authentication_result_handler, NULL);
    }

    if (lock_state->auth_event_source == NULL) {
        lock_authentication_result_handler(result_file_descriptor, WL_EVENT_READABLE, NULL);
        return;
    }

    backend_schedule_all_outputs();
}

static void lock_delete_last_utf8_character(void) {
    if (lock_state->password_length <= 0) return;

    int index = lock_state->password_length - 1;

    while (index > 0 && ((u8)lock_state->password[index] & 0xC0) == 0x80) {
        index -= 1;
    }

    platform_secure_zero_memory(lock_state->password + index, (size_t)(lock_state->password_length - index));
    lock_state->password_length = index;

    if (lock_state->password_character_count > 0) {
        lock_state->password_character_count -= 1;
    }
}

void lock_screen_handle_key(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym, u32 active_modifiers) {
    if (!lock_state->locked || lock_state->status == LOCK_STATUS_VERIFYING) return;

    if (keysym == XKB_KEY_Return || keysym == XKB_KEY_KP_Enter) {
        lock_screen_submit_password();
        return;
    }

    if (keysym == XKB_KEY_BackSpace) {
        lock_delete_last_utf8_character();

        if (lock_state->status == LOCK_STATUS_FAILED) {
            lock_state->status = LOCK_STATUS_IDLE;
        }

        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Escape ||
        ((active_modifiers & KEYBINDING_MODIFIER_CONTROL) != 0 && (keysym == XKB_KEY_u || keysym == XKB_KEY_U))) {
        lock_clear_password_buffer();
        lock_state->status = LOCK_STATUS_IDLE;
        backend_schedule_all_outputs();
        return;
    }

    if ((active_modifiers & (KEYBINDING_MODIFIER_CONTROL | KEYBINDING_MODIFIER_ALT | KEYBINDING_MODIFIER_SUPER)) != 0) {
        return;
    }

    if (wayland_state->xkb_state == NULL) return;

    char utf8_buffer[32];
    int byte_count = xkb_state_key_get_utf8(wayland_state->xkb_state, xkb_keycode, utf8_buffer, sizeof(utf8_buffer));

    if (byte_count <= 0) {
        platform_secure_zero_memory(utf8_buffer, sizeof(utf8_buffer));
        return;
    }

    u8 first_byte = (u8)utf8_buffer[0];

    if (first_byte < 0x20 || first_byte == 0x7F) {
        platform_secure_zero_memory(utf8_buffer, sizeof(utf8_buffer));
        return;
    }

    if (lock_state->password_length + byte_count < (int)sizeof(lock_state->password)) {
        memcpy(lock_state->password + lock_state->password_length, utf8_buffer, (size_t)byte_count);
        lock_state->password_length += byte_count;
        lock_state->password[lock_state->password_length] = '\0';
        lock_state->password_character_count += 1;

        if (lock_state->status == LOCK_STATUS_FAILED) {
            lock_state->status = LOCK_STATUS_IDLE;
        }

        backend_schedule_all_outputs();
    }

    platform_secure_zero_memory(utf8_buffer, sizeof(utf8_buffer));
}

static Bar_Font_Atlas *lock_clock_font_atlas_ensure_loaded(void) {
    if (lock_state->clock_font_atlas == NULL) {
        lock_state->clock_font_atlas = memory_allocate(default_allocator, sizeof(Bar_Font_Atlas));
    }

    Bar_Font_Atlas *atlas = lock_state->clock_font_atlas;

    if (!atlas->initialized && active_renderer != NULL) {
        bar_font_atlas_load_with_size(atlas, 48);
    }

    return atlas;
}

void lock_screen_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer) {
    if (output == NULL) return;

    Color_Rgba backdrop_color   = color_rgba_from_hex_u32(0x111318FF);
    Color_Rgba box_fill_color   = color_rgba_from_hex_u32(0x1A1D26FF);
    Color_Rgba border_color     = color_rgba_from_hex_u32(0x3B4252FF);
    Color_Rgba text_color       = color_rgba_from_hex_u32(0xE5E9F0FF);
    Color_Rgba muted_color      = color_rgba_from_hex_u32(0x6C7689FF);
    Color_Rgba dot_color        = color_rgba_from_hex_u32(0xE5E9F0FF);
    const char *status_message  = "Enter password to unlock";
    Color_Rgba status_color     = muted_color;

    if (lock_state->status == LOCK_STATUS_VERIFYING) {
        border_color   = color_rgba_from_hex_u32(0xE0AF68FF);
        status_message = "Checking...";
        status_color   = border_color;
    } else if (lock_state->status == LOCK_STATUS_FAILED) {
        border_color   = color_rgba_from_hex_u32(0xF7768EFF);
        status_message = "Wrong password";
        status_color   = border_color;
    } else if (lock_state->password_character_count > 0) {
        border_color = color_rgba_from_hex_u32(0x7AA2F7FF);
    }

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = {
            .x      = 0.0f,
            .y      = 0.0f,
            .width  = (float32)output->width,
            .height = (float32)output->height,
        },
        .color   = backdrop_color,
        .opacity = 1.0f,
    });

    Bar_Font_Atlas *clock_atlas = lock_clock_font_atlas_ensure_loaded();
    Bar_Font_Atlas *ui_atlas    = bar_font_atlas_ensure_loaded();

    float32 center_x = (float32)output->width * 0.5f;
    float32 center_y = (float32)output->height * 0.5f;

    char clock_buffer[32];

    if (platform_format_local_clock(clock_buffer, (int)sizeof(clock_buffer), settings.clock_show_seconds)) {
        snprintf(scene_state->last_rendered_clock, sizeof(scene_state->last_rendered_clock), "%s", clock_buffer);

        float32 clock_bitmap_scale = 5.0f;
        float32 clock_width        = bar_measure_text_width(clock_atlas, clock_buffer, clock_bitmap_scale);
        int clock_baseline_y       = (int)(center_y - 90.0f);

        bar_emit_text_at_baseline(output_buffer, clock_atlas, clock_buffer, center_x - clock_width * 0.5f, clock_baseline_y, clock_bitmap_scale, text_color);
    }

    if (lock_state->username[0] != '\0') {
        float32 username_width = bar_measure_text_width(ui_atlas, lock_state->username, 2.0f);
        int username_baseline  = (int)(center_y - 44.0f);

        bar_emit_text_at_baseline(output_buffer, ui_atlas, lock_state->username, center_x - username_width * 0.5f, username_baseline, 2.0f, muted_color);
    }

    const float32 box_width     = 320.0f;
    const float32 box_height    = 44.0f;
    const float32 box_border    = 2.0f;
    Rectangle_Float outer_box   = {
        .x      = center_x - box_width * 0.5f,
        .y      = center_y - box_height * 0.5f,
        .width  = box_width,
        .height = box_height,
    };
    Rectangle_Float inner_box = rectangle_float_inset(outer_box, box_border);

    scene_push_command(output_buffer, (Scene_Command) {
        .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle     = outer_box,
        .color         = border_color,
        .opacity       = 1.0f,
        .corner_radius = 8.0f,
    });

    scene_push_command(output_buffer, (Scene_Command) {
        .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle     = inner_box,
        .color         = box_fill_color,
        .opacity       = 1.0f,
        .corner_radius = 6.0f,
    });

    if (lock_state->password_character_count > 0) {
        const float32 dot_size    = 8.0f;
        const float32 dot_spacing = 14.0f;
        int maximum_visible_dots  = 18;
        int visible_dot_count     = MIN(lock_state->password_character_count, maximum_visible_dots);
        float32 total_dots_width  = (float32)(visible_dot_count - 1) * dot_spacing + dot_size;
        float32 start_x           = center_x - total_dots_width * 0.5f;
        float32 dot_y             = center_y - dot_size * 0.5f;

        for (int i = 0; i < visible_dot_count; i++) {
            scene_push_command(output_buffer, (Scene_Command) {
                .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                .rectangle     = {
                    .x      = start_x + (float32)i * dot_spacing,
                    .y      = dot_y,
                    .width  = dot_size,
                    .height = dot_size,
                },
                .color         = dot_color,
                .opacity       = 1.0f,
                .corner_radius = 4.0f,
            });
        }
    } else {
        const char *placeholder = "Password";
        float32 placeholder_width = bar_measure_text_width(ui_atlas, placeholder, 2.0f);
        int placeholder_baseline  = (int)(center_y + (ui_atlas != NULL && ui_atlas->loaded_truetype ? (float32)ui_atlas->cap_height * 0.5f : 7.0f));

        bar_emit_text_at_baseline(output_buffer, ui_atlas, placeholder, center_x - placeholder_width * 0.5f, placeholder_baseline, 2.0f, muted_color);
    }

    float32 status_width = bar_measure_text_width(ui_atlas, status_message, 1.5f);
    int status_baseline  = (int)(center_y + box_height * 0.5f + 24.0f);

    bar_emit_text_at_baseline(output_buffer, ui_atlas, status_message, center_x - status_width * 0.5f, status_baseline, 1.5f, status_color);
}
