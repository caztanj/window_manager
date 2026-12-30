#define LOCK_KEY_REPEAT_DELAY_MILLISECONDS      400
#define LOCK_KEY_REPEAT_INTERVAL_MILLISECONDS   40
#define LOCK_CURSOR_BLINK_INTERVAL_MILLISECONDS 530
#define LOCK_PASSWORD_MAXIMUM_VISIBLE_DOTS      20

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
    int password_cursor_byte_index;
    bool has_selection;
    int selection_anchor_byte_index;
    int scroll_character_offset;
    bool cursor_visible;
    bool key_repeat_active;
    xkb_keycode_t key_repeat_keycode;
    struct wl_event_source *key_repeat_timer_source;
    struct wl_event_source *cursor_blink_timer_source;
    int auth_result_file_descriptor;
    struct wl_event_source *auth_event_source;
    Bar_Font_Atlas *clock_font_atlas;
    Lock_Test_Authenticate_Procedure test_authenticate_procedure;
};

#define lock_state (active_window_manager_context->lock_module_state)

void input_cancel_interactive_grab(void);
u32 input_get_active_modifier_mask(void);
void wayland_xdg_dismiss_popups(void);
void wayland_seat_cancel_drag(void);
void wayland_seat_set_keyboard_focus(Wayland_Surface *surface);
void wayland_tablet_clear_all_tool_focus(void);
void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y);
void lock_screen_handle_key(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym, u32 active_modifiers);

static int lock_previous_utf8_byte_index(const char *text, int byte_index) {
    if (text == NULL || byte_index <= 0) return 0;

    int index = byte_index - 1;

    while (index > 0 && ((u8)text[index] & 0xC0) == 0x80) {
        index -= 1;
    }

    return index;
}

static int lock_next_utf8_byte_index(const char *text, int text_length, int byte_index) {
    if (text == NULL || byte_index >= text_length) return text_length;

    int index = MAX(0, byte_index) + 1;

    while (index < text_length && ((u8)text[index] & 0xC0) == 0x80) {
        index += 1;
    }

    return index;
}

static int lock_count_utf8_characters_in_range(const char *text, int start_byte_index, int end_byte_index) {
    if (text == NULL || end_byte_index <= start_byte_index) return 0;

    int character_count = 0;

    for (int i = start_byte_index; i < end_byte_index; i++) {
        if (((u8)text[i] & 0xC0) != 0x80) {
            character_count += 1;
        }
    }

    return character_count;
}

static void lock_get_selection_byte_range(int *output_start, int *output_end) {
    int anchor_byte_index = MIN(MAX(0, lock_state->selection_anchor_byte_index), lock_state->password_length);
    int cursor_byte_index = MIN(MAX(0, lock_state->password_cursor_byte_index), lock_state->password_length);

    if (anchor_byte_index <= cursor_byte_index) {
        *output_start = anchor_byte_index;
        *output_end   = cursor_byte_index;
    } else {
        *output_start = cursor_byte_index;
        *output_end   = anchor_byte_index;
    }
}

static void lock_begin_or_clear_selection(bool extend_selection) {
    if (extend_selection) {
        if (!lock_state->has_selection) {
            lock_state->has_selection               = true;
            lock_state->selection_anchor_byte_index = lock_state->password_cursor_byte_index;
        }
    } else {
        lock_state->has_selection = false;
    }
}

static void lock_collapse_empty_selection(void) {
    if (lock_state->has_selection && lock_state->password_cursor_byte_index == lock_state->selection_anchor_byte_index) {
        lock_state->has_selection = false;
    }
}

static void lock_ensure_cursor_visible_in_viewport(void) {
    int cursor_character_index = lock_count_utf8_characters_in_range(lock_state->password, 0, lock_state->password_cursor_byte_index);
    int maximum_scroll_offset  = MAX(0, lock_state->password_character_count - LOCK_PASSWORD_MAXIMUM_VISIBLE_DOTS);

    if (cursor_character_index < lock_state->scroll_character_offset) {
        lock_state->scroll_character_offset = cursor_character_index;
    } else if (cursor_character_index > lock_state->scroll_character_offset + LOCK_PASSWORD_MAXIMUM_VISIBLE_DOTS) {
        lock_state->scroll_character_offset = cursor_character_index - LOCK_PASSWORD_MAXIMUM_VISIBLE_DOTS;
    }

    if (lock_state->scroll_character_offset < 0) {
        lock_state->scroll_character_offset = 0;
    } else if (lock_state->scroll_character_offset > maximum_scroll_offset) {
        lock_state->scroll_character_offset = maximum_scroll_offset;
    }
}

static void lock_clear_password_buffer(void) {
    platform_secure_zero_memory(lock_state->password, sizeof(lock_state->password));
    lock_state->password_length             = 0;
    lock_state->password_character_count    = 0;
    lock_state->password_cursor_byte_index  = 0;
    lock_state->has_selection               = false;
    lock_state->selection_anchor_byte_index = 0;
    lock_state->scroll_character_offset     = 0;
}

static void lock_delete_byte_range(int start_byte_index, int end_byte_index) {
    int clamped_start = MIN(MAX(0, start_byte_index), lock_state->password_length);
    int clamped_end   = MIN(MAX(clamped_start, end_byte_index), lock_state->password_length);
    int removed_count = clamped_end - clamped_start;

    if (removed_count <= 0) {
        lock_state->has_selection = false;
        return;
    }

    int tail_length = lock_state->password_length - clamped_end;

    if (tail_length > 0) {
        memmove(lock_state->password + clamped_start, lock_state->password + clamped_end, (size_t)tail_length);
    }

    int new_length = lock_state->password_length - removed_count;
    platform_secure_zero_memory(lock_state->password + new_length, (size_t)removed_count);

    lock_state->password_length            = new_length;
    lock_state->password[new_length]       = '\0';
    lock_state->password_cursor_byte_index = clamped_start;
    lock_state->has_selection              = false;
    lock_state->password_character_count   = lock_count_utf8_characters_in_range(lock_state->password, 0, lock_state->password_length);

    lock_ensure_cursor_visible_in_viewport();
}

static bool lock_delete_selection(void) {
    if (!lock_state->has_selection) return false;

    int selection_start = 0;
    int selection_end   = 0;

    lock_get_selection_byte_range(&selection_start, &selection_end);

    if (selection_end <= selection_start) {
        lock_state->password_cursor_byte_index = selection_start;
        lock_state->has_selection              = false;
        return false;
    }

    lock_delete_byte_range(selection_start, selection_end);
    return true;
}

static bool lock_insert_utf8_bytes(const char *utf8_bytes, int byte_count) {
    if (utf8_bytes == NULL || byte_count <= 0) return false;

    int removed_length = 0;

    if (lock_state->has_selection) {
        int selection_start = 0;
        int selection_end   = 0;

        lock_get_selection_byte_range(&selection_start, &selection_end);
        removed_length = selection_end - selection_start;
    }

    int resulting_length = lock_state->password_length - removed_length + byte_count;

    if (resulting_length >= (int)sizeof(lock_state->password)) {
        return false;
    }

    if (lock_state->has_selection) {
        lock_delete_selection();
    }

    int cursor_byte_index = lock_state->password_cursor_byte_index;
    int tail_length       = lock_state->password_length - cursor_byte_index;

    if (tail_length > 0) {
        memmove(lock_state->password + cursor_byte_index + byte_count, lock_state->password + cursor_byte_index, (size_t)tail_length);
    }

    memcpy(lock_state->password + cursor_byte_index, utf8_bytes, (size_t)byte_count);

    lock_state->password_length += byte_count;
    lock_state->password[lock_state->password_length] = '\0';
    lock_state->password_cursor_byte_index += byte_count;
    lock_state->password_character_count = lock_count_utf8_characters_in_range(lock_state->password, 0, lock_state->password_length);

    lock_ensure_cursor_visible_in_viewport();
    return true;
}

static void lock_stop_key_repeat(void) {
    lock_state->key_repeat_active  = false;
    lock_state->key_repeat_keycode = 0;

    if (lock_state->key_repeat_timer_source != NULL) {
        wl_event_source_timer_update(lock_state->key_repeat_timer_source, 0);
    }
}

void lock_screen_cancel_key_repeat(void) {
    if (lock_state == NULL) return;

    lock_stop_key_repeat();
}

static int lock_key_repeat_timer_callback(void *user_data) {
    UNUSED(user_data);

    if (!lock_state->locked || !lock_state->key_repeat_active ||
        lock_state->status == LOCK_STATUS_VERIFYING || wayland_state->xkb_state == NULL) {
        lock_stop_key_repeat();
        return 0;
    }

    xkb_keycode_t keycode = lock_state->key_repeat_keycode;
    xkb_keysym_t keysym   = xkb_state_key_get_one_sym(wayland_state->xkb_state, keycode);
    u32 active_modifiers  = input_get_active_modifier_mask();

    lock_screen_handle_key(keycode, keysym, active_modifiers);

    if (lock_state->locked && lock_state->key_repeat_active &&
        lock_state->status != LOCK_STATUS_VERIFYING && lock_state->key_repeat_timer_source != NULL) {
        wl_event_source_timer_update(lock_state->key_repeat_timer_source, LOCK_KEY_REPEAT_INTERVAL_MILLISECONDS);
    }

    return 0;
}

static void lock_start_key_repeat(xkb_keycode_t xkb_keycode) {
    if (wayland_state->event_loop == NULL) return;

    if (lock_state->key_repeat_timer_source == NULL) {
        lock_state->key_repeat_timer_source = wl_event_loop_add_timer(wayland_state->event_loop, lock_key_repeat_timer_callback, NULL);
    }

    if (lock_state->key_repeat_timer_source == NULL) return;

    lock_state->key_repeat_active  = true;
    lock_state->key_repeat_keycode = xkb_keycode;

    wl_event_source_timer_update(lock_state->key_repeat_timer_source, LOCK_KEY_REPEAT_DELAY_MILLISECONDS);
}

static void lock_stop_cursor_blink(void) {
    lock_state->cursor_visible = false;

    if (lock_state->cursor_blink_timer_source != NULL) {
        wl_event_source_timer_update(lock_state->cursor_blink_timer_source, 0);
    }
}

static int lock_cursor_blink_timer_callback(void *user_data) {
    UNUSED(user_data);

    if (!lock_state->locked || lock_state->status == LOCK_STATUS_VERIFYING) {
        lock_stop_cursor_blink();
        return 0;
    }

    lock_state->cursor_visible = !lock_state->cursor_visible;

    if (lock_state->cursor_blink_timer_source != NULL) {
        wl_event_source_timer_update(lock_state->cursor_blink_timer_source, LOCK_CURSOR_BLINK_INTERVAL_MILLISECONDS);
    }

    backend_schedule_all_outputs();
    return 0;
}

static void lock_reset_cursor_blink(void) {
    if (!lock_state->locked || lock_state->status == LOCK_STATUS_VERIFYING) {
        lock_stop_cursor_blink();
        return;
    }

    lock_state->cursor_visible = true;

    if (wayland_state->event_loop == NULL) return;

    if (lock_state->cursor_blink_timer_source == NULL) {
        lock_state->cursor_blink_timer_source = wl_event_loop_add_timer(wayland_state->event_loop, lock_cursor_blink_timer_callback, NULL);
    }

    if (lock_state->cursor_blink_timer_source != NULL) {
        wl_event_source_timer_update(lock_state->cursor_blink_timer_source, LOCK_CURSOR_BLINK_INTERVAL_MILLISECONDS);
    }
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
    lock_state->cursor_visible              = false;
    lock_state->key_repeat_active           = false;
    lock_state->key_repeat_keycode          = 0;
    lock_state->key_repeat_timer_source     = NULL;
    lock_state->cursor_blink_timer_source   = NULL;
    lock_state->auth_result_file_descriptor = -1;
    lock_state->auth_event_source           = NULL;
    lock_state->clock_font_atlas            = NULL;
    lock_state->test_authenticate_procedure = NULL;
    lock_clear_password_buffer();
    platform_get_current_username(lock_state->username, (int)sizeof(lock_state->username));
}

void lock_state_shutdown(void) {
    lock_stop_key_repeat();
    lock_stop_cursor_blink();

    if (lock_state->key_repeat_timer_source != NULL) {
        wl_event_source_remove(lock_state->key_repeat_timer_source);
        lock_state->key_repeat_timer_source = NULL;
    }

    if (lock_state->cursor_blink_timer_source != NULL) {
        wl_event_source_remove(lock_state->cursor_blink_timer_source);
        lock_state->cursor_blink_timer_source = NULL;
    }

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

bool lock_screen_is_caps_lock_active(void) {
    if (wayland_state->xkb_state == NULL) return false;

    return xkb_state_mod_name_is_active(wayland_state->xkb_state, XKB_MOD_NAME_CAPS, XKB_STATE_MODS_EFFECTIVE) > 0;
}

void lock_screen_lock(void) {
    if (lock_state->locked || wayland_session_lock_is_locked()) return;

    launcher_close();
    lock_stop_key_repeat();
    lock_cleanup_authentication_handle();
    lock_clear_password_buffer();
    platform_get_current_username(lock_state->username, (int)sizeof(lock_state->username));

    lock_state->locked = true;
    lock_state->status = LOCK_STATUS_IDLE;

    lock_reset_cursor_blink();
    input_cancel_interactive_grab();
    wayland_seat_cancel_drag();
    wayland_xdg_dismiss_popups();
    wayland_seat_set_keyboard_focus(NULL);
    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
    wayland_tablet_clear_all_tool_focus();
    window_reconfigure_all_mapped();
    wayland_image_copy_capture_mark_all_dirty();

    backend_schedule_all_outputs();
}

void lock_screen_unlock(void) {
    lock_stop_key_repeat();
    lock_stop_cursor_blink();
    lock_cleanup_authentication_handle();
    lock_clear_password_buffer();

    lock_state->locked = false;
    lock_state->status = LOCK_STATUS_IDLE;

    Managed_Window *focused = window_get_focused();

    if (focused != NULL && focused->mapped && focused->workspace_index == window_state->active_workspace_index && focused->surface != NULL) {
        wayland_seat_set_keyboard_focus(focused->surface);
    }

    window_reconfigure_all_mapped();
    wayland_image_copy_capture_mark_all_dirty();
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
        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
    }

    return 0;
}

static void lock_screen_submit_password(void) {
    if (lock_state->status == LOCK_STATUS_VERIFYING) return;

    lock_stop_key_repeat();
    lock_stop_cursor_blink();

    if (lock_state->test_authenticate_procedure != NULL) {
        bool ok = lock_state->test_authenticate_procedure(lock_state->password);
        lock_clear_password_buffer();

        if (ok) {
            lock_screen_unlock();
        } else {
            lock_state->status = LOCK_STATUS_FAILED;
            lock_reset_cursor_blink();
            backend_schedule_all_outputs();
        }

        return;
    }

    int result_file_descriptor = -1;
    bool started               = platform_start_user_authentication(lock_state->password, &result_file_descriptor);

    lock_clear_password_buffer();

    if (!started || result_file_descriptor < 0) {
        lock_state->status = LOCK_STATUS_FAILED;
        lock_reset_cursor_blink();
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

void lock_screen_handle_key(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym, u32 active_modifiers) {
    if (!lock_state->locked || lock_state->status == LOCK_STATUS_VERIFYING) return;

    bool shift_held   = (active_modifiers & KEYBINDING_MODIFIER_SHIFT) != 0;
    bool control_held = (active_modifiers & KEYBINDING_MODIFIER_CONTROL) != 0;

    if (keysym == XKB_KEY_Return || keysym == XKB_KEY_KP_Enter) {
        lock_screen_submit_password();
        return;
    }

    if (keysym == XKB_KEY_Escape || (control_held && (keysym == XKB_KEY_u || keysym == XKB_KEY_U))) {
        lock_clear_password_buffer();
        lock_state->status = LOCK_STATUS_IDLE;
        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (control_held && (keysym == XKB_KEY_a || keysym == XKB_KEY_A)) {
        if (lock_state->password_length > 0) {
            lock_state->has_selection               = true;
            lock_state->selection_anchor_byte_index = 0;
            lock_state->password_cursor_byte_index  = lock_state->password_length;
            lock_ensure_cursor_visible_in_viewport();
        }

        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Left || keysym == XKB_KEY_KP_Left) {
        if (control_held) {
            lock_begin_or_clear_selection(shift_held);
            lock_state->password_cursor_byte_index = 0;
            lock_collapse_empty_selection();
        } else if (lock_state->has_selection && !shift_held) {
            int selection_start = 0;
            int selection_end   = 0;

            lock_get_selection_byte_range(&selection_start, &selection_end);
            lock_state->password_cursor_byte_index = selection_start;
            lock_state->has_selection              = false;
        } else {
            lock_begin_or_clear_selection(shift_held);
            lock_state->password_cursor_byte_index = lock_previous_utf8_byte_index(lock_state->password, lock_state->password_cursor_byte_index);
            lock_collapse_empty_selection();
        }

        lock_ensure_cursor_visible_in_viewport();
        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Right || keysym == XKB_KEY_KP_Right) {
        if (control_held) {
            lock_begin_or_clear_selection(shift_held);
            lock_state->password_cursor_byte_index = lock_state->password_length;
            lock_collapse_empty_selection();
        } else if (lock_state->has_selection && !shift_held) {
            int selection_start = 0;
            int selection_end   = 0;

            lock_get_selection_byte_range(&selection_start, &selection_end);
            lock_state->password_cursor_byte_index = selection_end;
            lock_state->has_selection              = false;
        } else {
            lock_begin_or_clear_selection(shift_held);
            lock_state->password_cursor_byte_index = lock_next_utf8_byte_index(lock_state->password, lock_state->password_length, lock_state->password_cursor_byte_index);
            lock_collapse_empty_selection();
        }

        lock_ensure_cursor_visible_in_viewport();
        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Home || keysym == XKB_KEY_KP_Home) {
        lock_begin_or_clear_selection(shift_held);
        lock_state->password_cursor_byte_index = 0;
        lock_collapse_empty_selection();
        lock_ensure_cursor_visible_in_viewport();
        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_End || keysym == XKB_KEY_KP_End) {
        lock_begin_or_clear_selection(shift_held);
        lock_state->password_cursor_byte_index = lock_state->password_length;
        lock_collapse_empty_selection();
        lock_ensure_cursor_visible_in_viewport();
        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_BackSpace) {
        bool deleted = false;

        if (lock_state->has_selection) {
            deleted = lock_delete_selection();
        } else if (lock_state->password_cursor_byte_index > 0) {
            int delete_start = control_held ? 0 : lock_previous_utf8_byte_index(lock_state->password, lock_state->password_cursor_byte_index);
            lock_delete_byte_range(delete_start, lock_state->password_cursor_byte_index);
            deleted = true;
        }

        if (deleted && lock_state->status == LOCK_STATUS_FAILED) {
            lock_state->status = LOCK_STATUS_IDLE;
        }

        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Delete || keysym == XKB_KEY_KP_Delete) {
        bool deleted = false;

        if (lock_state->has_selection) {
            deleted = lock_delete_selection();
        } else if (lock_state->password_cursor_byte_index < lock_state->password_length) {
            int delete_end = control_held
                ? lock_state->password_length
                : lock_next_utf8_byte_index(lock_state->password, lock_state->password_length, lock_state->password_cursor_byte_index);
            lock_delete_byte_range(lock_state->password_cursor_byte_index, delete_end);
            deleted = true;
        }

        if (deleted && lock_state->status == LOCK_STATUS_FAILED) {
            lock_state->status = LOCK_STATUS_IDLE;
        }

        lock_reset_cursor_blink();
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

    if (lock_insert_utf8_bytes(utf8_buffer, byte_count)) {
        if (lock_state->status == LOCK_STATUS_FAILED) {
            lock_state->status = LOCK_STATUS_IDLE;
        }

        lock_reset_cursor_blink();
        backend_schedule_all_outputs();
    }

    platform_secure_zero_memory(utf8_buffer, sizeof(utf8_buffer));
}

void lock_screen_handle_key_press(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym, u32 active_modifiers) {
    lock_screen_handle_key(xkb_keycode, keysym, active_modifiers);

    if (!lock_state->locked || lock_state->status == LOCK_STATUS_VERIFYING) {
        lock_stop_key_repeat();
        return;
    }

    bool control_held = (active_modifiers & KEYBINDING_MODIFIER_CONTROL) != 0;
    bool non_repeatable = (keysym == XKB_KEY_Return || keysym == XKB_KEY_KP_Enter || keysym == XKB_KEY_Escape ||
                           (control_held && (keysym == XKB_KEY_u || keysym == XKB_KEY_U || keysym == XKB_KEY_a || keysym == XKB_KEY_A)));

    if (non_repeatable) {
        lock_stop_key_repeat();
        return;
    }

    if (wayland_state->xkb_keymap == NULL || xkb_keymap_key_repeats(wayland_state->xkb_keymap, xkb_keycode)) {
        lock_start_key_repeat(xkb_keycode);
    }
}

void lock_screen_handle_key_release(xkb_keycode_t xkb_keycode) {
    if (lock_state->key_repeat_active && lock_state->key_repeat_keycode == xkb_keycode) {
        lock_stop_key_repeat();
    }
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
    Color_Rgba caret_color      = color_rgba_from_hex_u32(0x7AA2F7FF);
    Color_Rgba selection_color  = color_rgba_from_hex_u32(0x7AA2F755);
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

    const float32 box_width  = 320.0f;
    const float32 box_height = 44.0f;
    const float32 box_border = 2.0f;
    Rectangle_Float outer_box = {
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

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_PUSH_CLIP,
        .rectangle = inner_box,
    });

    const float32 inner_padding = 14.0f;
    const float32 content_left  = inner_box.x + inner_padding;
    const float32 dot_size      = 8.0f;
    const float32 dot_spacing   = 14.0f;

    lock_ensure_cursor_visible_in_viewport();

    int cursor_character_index = lock_count_utf8_characters_in_range(lock_state->password, 0, lock_state->password_cursor_byte_index);

    if (lock_state->password_character_count > 0) {
        if (lock_state->has_selection) {
            int selection_start_byte = 0;
            int selection_end_byte   = 0;

            lock_get_selection_byte_range(&selection_start_byte, &selection_end_byte);

            int selection_start_character = lock_count_utf8_characters_in_range(lock_state->password, 0, selection_start_byte);
            int selection_end_character   = lock_count_utf8_characters_in_range(lock_state->password, 0, selection_end_byte);
            int visible_window_end        = lock_state->scroll_character_offset + LOCK_PASSWORD_MAXIMUM_VISIBLE_DOTS;
            int clipped_start             = MAX(selection_start_character, lock_state->scroll_character_offset);
            int clipped_end               = MIN(selection_end_character, visible_window_end);

            if (clipped_end > clipped_start) {
                float32 highlight_x     = content_left + (float32)(clipped_start - lock_state->scroll_character_offset) * dot_spacing;
                float32 highlight_width = (float32)(clipped_end - clipped_start) * dot_spacing;

                scene_push_command(output_buffer, (Scene_Command) {
                    .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                    .rectangle     = {
                        .x      = highlight_x,
                        .y      = center_y - 11.0f,
                        .width  = highlight_width,
                        .height = 22.0f,
                    },
                    .color         = selection_color,
                    .opacity       = 1.0f,
                    .corner_radius = 3.0f,
                });
            }
        }

        int visible_end_character = MIN(lock_state->password_character_count, lock_state->scroll_character_offset + LOCK_PASSWORD_MAXIMUM_VISIBLE_DOTS);
        float32 dot_y             = center_y - dot_size * 0.5f;

        for (int i = lock_state->scroll_character_offset; i < visible_end_character; i++) {
            int visible_index = i - lock_state->scroll_character_offset;
            float32 dot_x     = content_left + (float32)visible_index * dot_spacing + (dot_spacing - dot_size) * 0.5f;

            scene_push_command(output_buffer, (Scene_Command) {
                .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                .rectangle     = {
                    .x      = dot_x,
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
        const char *placeholder  = "Password";
        int placeholder_baseline = (int)(center_y + (ui_atlas != NULL && ui_atlas->loaded_truetype ? (float32)ui_atlas->cap_height * 0.5f : 7.0f));

        bar_emit_text_at_baseline(output_buffer, ui_atlas, placeholder, content_left + 6.0f, placeholder_baseline, 2.0f, muted_color);
    }

    if (lock_state->cursor_visible && lock_state->status != LOCK_STATUS_VERIFYING) {
        int visible_cursor_index = cursor_character_index - lock_state->scroll_character_offset;
        float32 caret_x          = content_left + (float32)visible_cursor_index * dot_spacing - 1.0f;
        float32 minimum_caret_x  = inner_box.x + 2.0f;
        float32 maximum_caret_x  = inner_box.x + inner_box.width - 4.0f;

        caret_x = MIN(MAX(caret_x, minimum_caret_x), maximum_caret_x);

        scene_push_command(output_buffer, (Scene_Command) {
            .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle     = {
                .x      = caret_x,
                .y      = center_y - 10.0f,
                .width  = 2.0f,
                .height = 20.0f,
            },
            .color         = caret_color,
            .opacity       = 1.0f,
            .corner_radius = 1.0f,
        });
    }

    scene_push_command(output_buffer, (Scene_Command) {
        .kind = SCENE_COMMAND_POP_CLIP,
    });

    float32 status_width = bar_measure_text_width(ui_atlas, status_message, 1.5f);
    int status_baseline  = (int)(center_y + box_height * 0.5f + 24.0f);

    bar_emit_text_at_baseline(output_buffer, ui_atlas, status_message, center_x - status_width * 0.5f, status_baseline, 1.5f, status_color);

    if (lock_screen_is_caps_lock_active()) {
        const char *caps_lock_message = "Caps Lock is on";
        float32 caps_lock_width       = bar_measure_text_width(ui_atlas, caps_lock_message, 1.5f);
        int caps_lock_baseline        = status_baseline + 24;
        Color_Rgba caps_lock_color    = color_rgba_from_hex_u32(0xE0AF68FF);

        bar_emit_text_at_baseline(output_buffer, ui_atlas, caps_lock_message, center_x - caps_lock_width * 0.5f, caps_lock_baseline, 1.5f, caps_lock_color);
    }
}
