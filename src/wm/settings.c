#define DEFAULT_WORKSPACE_COUNT 9
#define MAXIMUM_WORKSPACE_COUNT 9

typedef enum {
    MODIFIER_CHOICE_AUTO = 0,
    MODIFIER_CHOICE_SUPER,
    MODIFIER_CHOICE_ALT,
} Modifier_Choice;

typedef struct settings {
    int outer_gap;
    int inner_gap;
    int border_width;
    int bar_height;
    int bar_font_size;
    char bar_font[128];
    char bar_font_path[256];
    float32 master_ratio;
    int workspace_count;
    bool focus_follows_pointer;
    Modifier_Choice modifier_choice;
    bool use_alt_modifier;
    Color_Rgba background_color;
    Color_Rgba focused_border_color;
    Color_Rgba unfocused_border_color;
    Color_Rgba bar_background_color;
    Color_Rgba bar_border_color;
    Color_Rgba bar_text_color;
    Color_Rgba bar_active_text_color;
    Color_Rgba bar_muted_text_color;
    Color_Rgba workspace_active_color;
    Color_Rgba workspace_occupied_color;
    Color_Rgba workspace_empty_color;
    char terminal_command[256];
} Settings;

struct settings_state {
    Settings settings;
};

#define settings (active_window_manager_context->settings_module_state->settings)

static void settings_detect_default_terminal(void) {
    const char *environment_terminal = getenv("TERMINAL");

    if (environment_terminal != NULL && environment_terminal[0] != '\0') {
        snprintf(settings.terminal_command, sizeof(settings.terminal_command), "%s", environment_terminal);
        return;
    }

    static const char *const candidates[] = {
        "ghostty",
        "foot",
        "alacritty",
        "kitty",
        "wezterm",
        "xterm",
    };

    int candidate_count = (int)(sizeof(candidates) / sizeof(candidates[0]));

    for (int i = 0; i < candidate_count; i++) {
        if (platform_command_exists_in_path(candidates[i])) {
            snprintf(settings.terminal_command, sizeof(settings.terminal_command), "%s", candidates[i]);
            return;
        }
    }

    snprintf(settings.terminal_command, sizeof(settings.terminal_command), "ghostty");
}

void settings_initialize_defaults(void) {
    settings = (Settings) {
        .outer_gap                = 8,
        .inner_gap                = 8,
        .border_width             = 2,
        .bar_height               = 28,
        .bar_font_size            = 14,
        .bar_font                 = "Fira Code",
        .bar_font_path            = "",
        .master_ratio             = 0.55f,
        .workspace_count          = DEFAULT_WORKSPACE_COUNT,
        .focus_follows_pointer    = true,
        .modifier_choice          = MODIFIER_CHOICE_AUTO,
        .use_alt_modifier         = false,
        .background_color         = color_rgba_from_hex_u32(0x16181DFF),
        .focused_border_color     = color_rgba_from_hex_u32(0x7AA2F7FF),
        .unfocused_border_color   = color_rgba_from_hex_u32(0x3B4252FF),
        .bar_background_color     = color_rgba_from_hex_u32(0x1A1D26FF),
        .bar_border_color         = color_rgba_from_hex_u32(0x2E3440FF),
        .bar_text_color           = color_rgba_from_hex_u32(0xE5E9F0FF),
        .bar_active_text_color    = color_rgba_from_hex_u32(0x16181DFF),
        .bar_muted_text_color     = color_rgba_from_hex_u32(0x6C7689FF),
        .workspace_active_color   = color_rgba_from_hex_u32(0x7AA2F7FF),
        .workspace_occupied_color = color_rgba_from_hex_u32(0x9ECE6AFF),
        .workspace_empty_color    = color_rgba_from_hex_u32(0x3B425299),
    };

    settings_detect_default_terminal();
}

void settings_shutdown(void) {
}

static bool parse_settings_integer(String value, int *output_value) {
    if (value.count <= 0) return false;

    char *cstring = to_cstring_with_allocator(value, temporary_allocator);
    char *end     = NULL;
    long parsed   = strtol(cstring, &end, 10);

    if (end == cstring || *end != '\0') return false;

    *output_value = (int)parsed;
    return true;
}

static bool parse_settings_float(String value, float32 *output_value) {
    if (value.count <= 0) return false;

    char *cstring = to_cstring_with_allocator(value, temporary_allocator);
    char *end     = NULL;
    float parsed  = strtof(cstring, &end);

    if (end == cstring || *end != '\0') return false;

    *output_value = parsed;
    return true;
}

static bool parse_settings_boolean(String value, bool *output_value) {
    if (string_equals_cstring(value, "true") || string_equals_cstring(value, "1") || string_equals_cstring(value, "yes")) {
        *output_value = true;
        return true;
    }

    if (string_equals_cstring(value, "false") || string_equals_cstring(value, "0") || string_equals_cstring(value, "no")) {
        *output_value = false;
        return true;
    }

    return false;
}

static bool parse_settings_color(String value, Color_Rgba *output_color) {
    if (value.count > 0 && value.data[0] == '#') {
        value = slice(value, 1, value.count - 1);
    }

    if (value.count != 6 && value.count != 8) return false;

    char *cstring       = to_cstring_with_allocator(value, temporary_allocator);
    char *end           = NULL;
    unsigned long hex   = strtoul(cstring, &end, 16);

    if (end == cstring || *end != '\0') return false;

    if (value.count == 6) {
        hex = (hex << 8) | 0xFFUL;
    }

    *output_color = color_rgba_from_hex_u32((u32)hex);
    return true;
}

static void settings_apply_key_value(String key, String value) {
    int integer_value   = 0;
    float32 float_value = 0.0f;
    bool boolean_value  = false;
    Color_Rgba color    = { 0 };

    if (string_equals_cstring(key, "outer_gap")) {
        if (parse_settings_integer(value, &integer_value)) {
            settings.outer_gap = clamp_integer(integer_value, 0, 128);
        }
    } else if (string_equals_cstring(key, "inner_gap")) {
        if (parse_settings_integer(value, &integer_value)) {
            settings.inner_gap = clamp_integer(integer_value, 0, 128);
        }
    } else if (string_equals_cstring(key, "border_width")) {
        if (parse_settings_integer(value, &integer_value)) {
            settings.border_width = clamp_integer(integer_value, 0, 32);
        }
    } else if (string_equals_cstring(key, "bar_height")) {
        if (parse_settings_integer(value, &integer_value)) {
            settings.bar_height = clamp_integer(integer_value, 0, 128);
        }
    } else if (string_equals_cstring(key, "bar_font_size")) {
        if (parse_settings_integer(value, &integer_value)) {
            settings.bar_font_size = clamp_integer(integer_value, 8, 48);
        }
    } else if (string_equals_cstring(key, "bar_font")) {
        char *cstring = to_cstring_with_allocator(value, temporary_allocator);

        if (cstring[0] != '\0') {
            snprintf(settings.bar_font, sizeof(settings.bar_font), "%s", cstring);
        }
    } else if (string_equals_cstring(key, "bar_font_path")) {
        char *cstring = to_cstring_with_allocator(value, temporary_allocator);
        snprintf(settings.bar_font_path, sizeof(settings.bar_font_path), "%s", cstring);
    } else if (string_equals_cstring(key, "master_ratio")) {
        if (parse_settings_float(value, &float_value)) {
            settings.master_ratio = clamp_float32(float_value, 0.2f, 0.8f);
        }
    } else if (string_equals_cstring(key, "focus_follows_pointer")) {
        if (parse_settings_boolean(value, &boolean_value)) {
            settings.focus_follows_pointer = boolean_value;
        }
    } else if (string_equals_cstring(key, "modifier")) {
        if (string_equals_cstring(value, "super")) {
            settings.modifier_choice = MODIFIER_CHOICE_SUPER;
        } else if (string_equals_cstring(value, "alt")) {
            settings.modifier_choice = MODIFIER_CHOICE_ALT;
        } else if (string_equals_cstring(value, "auto")) {
            settings.modifier_choice = MODIFIER_CHOICE_AUTO;
        }
    } else if (string_equals_cstring(key, "terminal")) {
        char *cstring = to_cstring_with_allocator(value, temporary_allocator);

        if (cstring[0] != '\0') {
            snprintf(settings.terminal_command, sizeof(settings.terminal_command), "%s", cstring);
        }
    } else if (string_equals_cstring(key, "background_color")) {
        if (parse_settings_color(value, &color)) {
            settings.background_color = color;
        }
    } else if (string_equals_cstring(key, "focused_border_color")) {
        if (parse_settings_color(value, &color)) {
            settings.focused_border_color = color;
        }
    } else if (string_equals_cstring(key, "unfocused_border_color")) {
        if (parse_settings_color(value, &color)) {
            settings.unfocused_border_color = color;
        }
    } else if (string_equals_cstring(key, "bar_background_color")) {
        if (parse_settings_color(value, &color)) {
            settings.bar_background_color = color;
        }
    } else if (string_equals_cstring(key, "bar_border_color")) {
        if (parse_settings_color(value, &color)) {
            settings.bar_border_color = color;
        }
    } else if (string_equals_cstring(key, "bar_text_color")) {
        if (parse_settings_color(value, &color)) {
            settings.bar_text_color = color;
        }
    } else if (string_equals_cstring(key, "bar_active_text_color")) {
        if (parse_settings_color(value, &color)) {
            settings.bar_active_text_color = color;
        }
    } else if (string_equals_cstring(key, "bar_muted_text_color")) {
        if (parse_settings_color(value, &color)) {
            settings.bar_muted_text_color = color;
        }
    }
}

void settings_load_from_disk(void) {
    char *config_directory = platform_get_config_directory(temporary_allocator);

    if (config_directory == NULL) return;

    char path_buffer[1024];
    int path_length = snprintf(path_buffer, sizeof(path_buffer), "%s/window_manager/settings", config_directory);

    if (path_length <= 0 || path_length >= (int)sizeof(path_buffer)) return;

    Read_Entire_File_Result file_result = read_text_file_with_allocator(string_from_constant_cstring(path_buffer), temporary_allocator);

    if (file_result.error) return;

    Array_String lines = split_with_allocator(file_result.content, '\n', temporary_allocator);

    for (int i = 0; i < lines.count; i++) {
        String trimmed = string_trim_ascii_whitespace(lines.data[i]);

        if (trimmed.count == 0 || trimmed.data[0] == '#') continue;

        Split_From_Left_Result pair = split_from_left(trimmed, '=');

        if (!pair.found) continue;

        String key   = string_trim_ascii_whitespace(pair.left);
        String value = string_trim_ascii_whitespace(pair.right);

        if (key.count == 0) continue;

        settings_apply_key_value(key, value);
    }
}
