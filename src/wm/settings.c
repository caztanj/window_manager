#define DEFAULT_WORKSPACE_COUNT 9
#define MAXIMUM_WORKSPACE_COUNT 20

typedef enum {
    MODIFIER_CHOICE_AUTO = 0,
    MODIFIER_CHOICE_SUPER,
    MODIFIER_CHOICE_ALT,
} Modifier_Choice;

typedef struct settings {
    int workspace_count;
    bool clock_show_seconds;
    float32 output_scale;

    int outer_gap;
    int inner_gap;
    int border_width;
    int bar_height;
    int bar_font_size;
    char bar_font[128];
    char bar_font_path[256];
    float32 master_ratio;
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

typedef enum {
    SETTING_BOOLEAN,
    SETTING_INTEGER,
    SETTING_FLOAT,
} Setting_Type;

typedef struct setting_descriptor {
    const char *key;
    const char *label;
    Setting_Type type;
    size_t value_offset;
    bool has_value;
    bool default_boolean;
    int default_integer;
    int minimum_integer;
    int maximum_integer;
    float32 default_float;
    float32 minimum_float;
    float32 maximum_float;
} Setting_Descriptor;

struct settings_state {
    Settings settings;
    bool had_keybindings_section;
};

#define settings                        (active_window_manager_context->settings_module_state->settings)
#define settings_had_keybindings_section (active_window_manager_context->settings_module_state->had_keybindings_section)

void append_keybindings_to_settings_content(String *content);
void reset_keybindings_to_defaults_for_settings_load(void);
void parse_keybindings_settings_line(String line);

static inline void *get_setting_value_pointer(const Setting_Descriptor *descriptor) {
    if (descriptor == NULL || !descriptor->has_value) return NULL;
    return (u8 *)&settings + descriptor->value_offset;
}

const Setting_Descriptor setting_descriptors[] = {
    { "workspaces",         "Workspaces",         SETTING_INTEGER, offsetof(Settings, workspace_count),    true, false, DEFAULT_WORKSPACE_COUNT, 1, MAXIMUM_WORKSPACE_COUNT, 0.0f, 0.0f, 0.0f },
    { "clock_show_seconds", "Show clock seconds", SETTING_BOOLEAN, offsetof(Settings, clock_show_seconds), true, false, 0,                       0, 0,                       0.0f, 0.0f, 0.0f },
    { "output_scale",       "Output scale",       SETTING_FLOAT,   offsetof(Settings, output_scale),       true, false, 0,                       0, 0,                       0.0f, 0.0f, 4.0f },
};

const int setting_descriptor_count = (int)(sizeof(setting_descriptors) / sizeof(setting_descriptors[0]));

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

void apply_default_settings(void) {
    for (int i = 0; i < setting_descriptor_count; i++) {
        const Setting_Descriptor *descriptor = &setting_descriptors[i];
        void *value_pointer                  = get_setting_value_pointer(descriptor);

        if (value_pointer == NULL) continue;

        if (descriptor->type == SETTING_BOOLEAN) {
            *(bool *)value_pointer = descriptor->default_boolean;
        } else if (descriptor->type == SETTING_INTEGER) {
            *(int *)value_pointer = descriptor->default_integer;
        } else if (descriptor->type == SETTING_FLOAT) {
            *(float32 *)value_pointer = descriptor->default_float;
        }
    }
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

    apply_default_settings();
    settings_detect_default_terminal();
}

void settings_shutdown(void) {
}

char *get_settings_directory_with_allocator(Allocator allocator) {
    return platform_get_config_directory(allocator);
}

char *get_settings_path_with_allocator(Allocator allocator) {
    char *directory = get_settings_directory_with_allocator(temporary_allocator);

    if (directory == NULL) return NULL;

    int directory_length = (int)strlen(directory);
    char *path           = memory_allocate_uninitialized(allocator, (s64)directory_length + 10);

    snprintf(path, (size_t)directory_length + 10, "%s/settings", directory);

    return path;
}

bool ensure_directory_exists(const char *path) {
    if (path == NULL || path[0] == '\0') return false;

    int length   = (int)strlen(path);
    char *buffer = memory_allocate_uninitialized(temporary_allocator, (s64)length + 1);

    memcpy(buffer, path, (size_t)length + 1);

    for (int i = 1; i < length; i++) {
        if (!platform_is_path_separator((u8)buffer[i])) continue;
        if (i == 2 && buffer[1] == ':') continue;

        char separator = buffer[i];
        buffer[i]      = '\0';

        if (!platform_create_directory(buffer)) return false;

        buffer[i] = separator;
    }

    return platform_create_directory(buffer);
}

bool parse_strict_unsigned_integer(String text, int maximum_clamp, int *output_value) {
    if (text.count <= 0) return false;

    int parsed = 0;

    for (int i = 0; i < text.count; i++) {
        u8 byte = text.data[i];

        if (byte < '0' || byte > '9') return false;

        if (parsed <= maximum_clamp) {
            parsed = parsed * 10 + (int)(byte - '0');
        }
    }

    *output_value = parsed;

    return true;
}

bool parse_strict_float(String text, float32 *output_value) {
    if (text.count <= 0 || output_value == NULL) return false;

    float64 integer_part    = 0.0;
    float64 fractional_part = 0.0;
    float64 divisor         = 1.0;
    bool seen_decimal_point = false;
    bool seen_digit         = false;

    for (int i = 0; i < text.count; i++) {
        u8 byte = text.data[i];

        if (byte == '.') {
            if (seen_decimal_point) return false;
            seen_decimal_point = true;
            continue;
        }

        if (byte < '0' || byte > '9') return false;

        seen_digit = true;
        int digit  = (int)(byte - '0');

        if (!seen_decimal_point) {
            integer_part = integer_part * 10.0 + (float64)digit;
        } else {
            divisor *= 10.0;
            fractional_part += (float64)digit / divisor;
        }

        if (integer_part > 1000.0) return false;
    }

    if (!seen_digit) return false;

    *output_value = (float32)(integer_part + fractional_part);
    return true;
}

bool save_settings_to_path(const char *path) {
    if (path == NULL) return false;

    String content = string_new_with_capacity_and_allocator(512, temporary_allocator);
    char line_buffer[256];

    for (int i = 0; i < setting_descriptor_count; i++) {
        const Setting_Descriptor *descriptor = &setting_descriptors[i];
        void *value_pointer                  = get_setting_value_pointer(descriptor);
        int formatted_length                 = 0;

        if (descriptor->type == SETTING_BOOLEAN) {
            bool value       = *(bool *)value_pointer;
            formatted_length = snprintf(line_buffer, sizeof(line_buffer), "%s = %s\n", descriptor->key, value ? "true" : "false");
        } else if (descriptor->type == SETTING_INTEGER) {
            int value        = *(int *)value_pointer;
            formatted_length = snprintf(line_buffer, sizeof(line_buffer), "%s = %d\n", descriptor->key, value);
        } else if (descriptor->type == SETTING_FLOAT) {
            float32 value    = *(float32 *)value_pointer;
            formatted_length = snprintf(line_buffer, sizeof(line_buffer), "%s = %.4g\n", descriptor->key, (double)value);
        }

        if (formatted_length > 0) {
            int clamped_length = MIN(formatted_length, (int)sizeof(line_buffer) - 1);
            string_append_bytes(&content, line_buffer, clamped_length);
        }
    }

    append_keybindings_to_settings_content(&content);

    return platform_write_file_atomically(path, content.data, (s64)content.count);
}

bool save_settings(void) {
    char *directory = get_settings_directory_with_allocator(temporary_allocator);

    if (!ensure_directory_exists(directory)) return false;

    char *path = get_settings_path_with_allocator(temporary_allocator);

    return save_settings_to_path(path);
}

void load_settings_from_path(const char *path) {
    apply_default_settings();
    reset_keybindings_to_defaults_for_settings_load();
    settings_had_keybindings_section = false;

    if (path == NULL) return;

    String content = { 0 };

    if (!platform_read_entire_file(path, temporary_allocator, &content) || content.count <= 0) {
        return;
    }

    int position               = 0;
    bool in_keybindings_section = false;

    while (position < content.count) {
        int line_start = position;

        while (position < content.count && content.data[position] != '\n') {
            position += 1;
        }

        String raw_line = slice(content, line_start, position - line_start);

        if (position < content.count && content.data[position] == '\n') {
            position += 1;
        }

        String line = string_trim_ascii_whitespace(raw_line);

        if (line.count == 0 || line.data[0] == '#') continue;

        if (string_equals_cstring(line, "[keybindings]")) {
            in_keybindings_section           = true;
            settings_had_keybindings_section = true;
            continue;
        }

        if (line.data[0] == '[') {
            in_keybindings_section = false;
            continue;
        }

        if (in_keybindings_section) {
            parse_keybindings_settings_line(line);
            continue;
        }

        Split_From_Left_Result pair = split_from_left(line, '=');

        if (!pair.found) continue;

        String key   = string_trim_ascii_whitespace(pair.left);
        String value = string_trim_ascii_whitespace(pair.right);

        for (int i = 0; i < setting_descriptor_count; i++) {
            const Setting_Descriptor *descriptor = &setting_descriptors[i];

            if (!string_equals_cstring(key, descriptor->key)) continue;

            void *value_pointer = get_setting_value_pointer(descriptor);

            if (descriptor->type == SETTING_BOOLEAN) {
                if (string_equals_cstring(value, "true")) {
                    *(bool *)value_pointer = true;
                } else if (string_equals_cstring(value, "false")) {
                    *(bool *)value_pointer = false;
                }
            } else if (descriptor->type == SETTING_INTEGER) {
                int parsed_value = 0;

                if (parse_strict_unsigned_integer(value, descriptor->maximum_integer, &parsed_value)) {
                    *(int *)value_pointer = MIN(MAX(parsed_value, descriptor->minimum_integer), descriptor->maximum_integer);
                }
            } else if (descriptor->type == SETTING_FLOAT) {
                float32 parsed_value = 0.0f;

                if (parse_strict_float(value, &parsed_value)) {
                    if (parsed_value <= 0.0f) {
                        *(float32 *)value_pointer = 0.0f;
                    } else {
                        *(float32 *)value_pointer = MIN(MAX(parsed_value, 0.5f), descriptor->maximum_float);
                    }
                }
            }

            break;
        }
    }
}

void load_settings(void) {
    char *path = get_settings_path_with_allocator(temporary_allocator);
    load_settings_from_path(path);
}
