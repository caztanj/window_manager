#include <dirent.h>
#include <math.h>

#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
#include <editor.h>
#endif

#if defined(WINDOW_MANAGER_ENABLE_LIBPNG)
#include <png.h>
#endif

#define LAUNCHER_KEY_REPEAT_DELAY_MILLISECONDS      400
#define LAUNCHER_KEY_REPEAT_INTERVAL_MILLISECONDS   40
#define LAUNCHER_CURSOR_BLINK_INTERVAL_MILLISECONDS 530
#define LAUNCHER_ICON_SIZE                          48
#define LAUNCHER_MODAL_PADDING                      20
#define LAUNCHER_SEARCH_BOX_HEIGHT                  44
#define LAUNCHER_TILE_HEIGHT                        112
#define LAUNCHER_TILE_GAP                           12
#define LAUNCHER_SCROLLBAR_WIDTH                8
#define LAUNCHER_SCROLLBAR_GAP                  8
#define LAUNCHER_SCROLL_PIXELS_PER_AXIS_UNIT    3.0f
#define LAUNCHER_SCROLL_SMOOTHING_RATE          18.0f

typedef struct launcher_application {
    char desktop_id[256];
    char name[256];
    char generic_name[256];
    char comment[256];
    char keywords[256];
    char exec_command[512];
    char icon_name[256];
    bool run_in_terminal;
    u64 search_character_mask;
    bool icon_load_attempted;
    Renderer_Texture icon_texture;
} Launcher_Application;

ARRAY_OF(Launcher_Application, launcher_application, Launcher_Application)

typedef struct launcher_match {
    int application_index;
    int score;
    Fuzzy_Match_Positions name_match_positions;
} Launcher_Match;

ARRAY_OF(Launcher_Match, launcher_match, Launcher_Match)

typedef struct launcher_layout {
    Rectangle_Integer modal_rectangle;
    Rectangle_Integer search_box_rectangle;
    int separator_y;
    Rectangle_Integer grid_rectangle;
    Rectangle_Integer scrollbar_track_rectangle;
    int column_count;
    int tile_width;
    int tile_height;
    int tile_gap;
    int visible_row_count;
} Launcher_Layout;

struct launcher_state {
    bool open;
    Array_Launcher_Application applications;
    Array_Launcher_Match filtered_matches;
    int selected_index;
    int hovered_index;
    float32 scroll_offset_y;
    float32 target_scroll_offset_y;
    bool scrollbar_dragging;
    bool scrollbar_hovered;
    float32 scrollbar_drag_grab_offset_y;
    char search_query[256];
    int search_query_length;
    int search_cursor_byte_index;
    int search_cursor_column;
    bool cursor_visible;
    bool key_repeat_active;
    xkb_keycode_t key_repeat_keycode;
    struct wl_event_source *key_repeat_timer_source;
    struct wl_event_source *cursor_blink_timer_source;
    Bar_Font_Atlas *icon_monogram_font_atlas;
#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
    Editor_Context *search_editor;
#endif
};

#define launcher_state (active_window_manager_context->launcher_module_state)

u32 input_get_active_modifier_mask(void);
void input_cancel_interactive_grab(void);
void wayland_xdg_dismiss_popups(void);
void wayland_seat_set_keyboard_focus(Wayland_Surface *surface);
void wayland_tablet_clear_all_tool_focus(void);
bool wayland_activation_create_compositor_token(int workspace_index, const char *application_identifier, char *output_token, size_t output_capacity);
void wayland_seat_update_pointer_focus(Wayland_Surface *surface, float64 surface_x, float64 surface_y);
void launcher_handle_key(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym, u32 active_modifiers);

static char launcher_ascii_to_lower(char character) {
    if (character >= 'A' && character <= 'Z') {
        return (char)(character - 'A' + 'a');
    }

    return character;
}

static char launcher_ascii_to_upper(char character) {
    if (character >= 'a' && character <= 'z') {
        return (char)(character - 'a' + 'A');
    }

    return character;
}

static bool launcher_cstring_ends_with(const char *text, const char *suffix) {
    if (text == NULL || suffix == NULL) return false;

    size_t text_length   = strlen(text);
    size_t suffix_length = strlen(suffix);

    if (text_length < suffix_length) return false;

    return strcmp(text + text_length - suffix_length, suffix) == 0;
}

static int launcher_compare_cstring_case_insensitive(const char *left, const char *right) {
    int index = 0;

    while (left[index] != '\0' && right[index] != '\0') {
        char left_lower  = launcher_ascii_to_lower(left[index]);
        char right_lower = launcher_ascii_to_lower(right[index]);

        if (left_lower != right_lower) {
            return ((u8)left_lower < (u8)right_lower) ? -1 : 1;
        }

        index += 1;
    }

    if (left[index] != right[index]) {
        return (left[index] == '\0') ? -1 : 1;
    }

    return strcmp(left, right);
}

static int launcher_compare_applications_by_name(const void *left_pointer, const void *right_pointer) {
    const Launcher_Application *left  = (const Launcher_Application *)left_pointer;
    const Launcher_Application *right = (const Launcher_Application *)right_pointer;

    int name_comparison = launcher_compare_cstring_case_insensitive(left->name, right->name);

    if (name_comparison != 0) return name_comparison;

    return strcmp(left->desktop_id, right->desktop_id);
}

static int launcher_compare_matches(const void *left_pointer, const void *right_pointer) {
    const Launcher_Match *left  = (const Launcher_Match *)left_pointer;
    const Launcher_Match *right = (const Launcher_Match *)right_pointer;

    if (left->score != right->score) {
        return (left->score > right->score) ? -1 : 1;
    }

    if (left->application_index != right->application_index) {
        return (left->application_index < right->application_index) ? -1 : 1;
    }

    return 0;
}

static void launcher_clear_applications(void) {
    for (int i = 0; i < launcher_state->applications.count; i++) {
        Launcher_Application *application = &launcher_state->applications.data[i];

        if (application->icon_texture.valid) {
            renderer_destroy_texture(&application->icon_texture);
        }
    }

    launcher_state->applications.count             = 0;
    launcher_state->filtered_matches.count         = 0;
    launcher_state->selected_index                 = 0;
    launcher_state->hovered_index                  = -1;
    launcher_state->scroll_offset_y                = 0.0f;
    launcher_state->target_scroll_offset_y         = 0.0f;
    launcher_state->scrollbar_dragging             = false;
    launcher_state->scrollbar_hovered              = false;
    launcher_state->scrollbar_drag_grab_offset_y   = 0.0f;
}

static void launcher_strip_exec_field_codes(const char *raw_exec, char *output, int output_capacity) {
    if (output == NULL || output_capacity <= 0) return;

    output[0] = '\0';

    if (raw_exec == NULL) return;

    int read_index  = 0;
    int write_index = 0;

    while (raw_exec[read_index] != '\0' && write_index < output_capacity - 1) {
        if (raw_exec[read_index] == '%' && raw_exec[read_index + 1] != '\0') {
            char next_character = raw_exec[read_index + 1];

            if (next_character == '%') {
                output[write_index++] = '%';
                read_index += 2;
                continue;
            }

            if (next_character == 'f' || next_character == 'F' || next_character == 'u' || next_character == 'U' ||
                next_character == 'd' || next_character == 'D' || next_character == 'n' || next_character == 'N' ||
                next_character == 'i' || next_character == 'c' || next_character == 'k' || next_character == 'v' ||
                next_character == 'm') {
                read_index += 2;

                while (write_index > 0 && output[write_index - 1] == ' ' && (raw_exec[read_index] == ' ' || raw_exec[read_index] == '\0')) {
                    write_index -= 1;
                }

                continue;
            }
        }

        output[write_index++] = raw_exec[read_index++];
    }

    while (write_index > 0 && (output[write_index - 1] == ' ' || output[write_index - 1] == '\t' ||
                               output[write_index - 1] == '\r' || output[write_index - 1] == '\n')) {
        write_index -= 1;
    }

    output[write_index] = '\0';
}

static bool launcher_string_array_contains(const Array_String *items, const char *target) {
    for (int i = 0; i < items->count; i++) {
        if (string_equals_cstring(items->data[i], target)) {
            return true;
        }
    }

    return false;
}

static void launcher_copy_string_to_buffer(String source, char *output, int output_capacity) {
    if (output == NULL || output_capacity <= 0) return;

    int copy_length = MIN(source.count, output_capacity - 1);

    if (copy_length > 0 && source.data != NULL) {
        memcpy(output, source.data, (size_t)copy_length);
    }

    output[copy_length] = '\0';
}

static void launcher_parse_desktop_file(const char *file_path, const char *desktop_id, Array_String *seen_desktop_ids) {
    if (file_path == NULL || desktop_id == NULL) return;
    if (launcher_string_array_contains(seen_desktop_ids, desktop_id)) return;

    String content = { 0 };

    if (!platform_read_entire_file(file_path, temporary_allocator, &content)) {
        return;
    }

    bool in_desktop_entry = false;
    bool is_application   = false;
    bool hidden           = false;
    bool no_display       = false;
    bool run_in_terminal  = false;
    char name[256]         = { 0 };
    char generic_name[256] = { 0 };
    char comment[256]      = { 0 };
    char keywords[256]     = { 0 };
    char raw_exec[512]     = { 0 };
    char try_exec[256]     = { 0 };
    char icon_name[256]    = { 0 };

    int line_start = 0;

    while (line_start < content.count) {
        int line_end = line_start;

        while (line_end < content.count && content.data[line_end] != '\n') {
            line_end += 1;
        }

        String line = string_trim_ascii_whitespace(slice(content, line_start, line_end - line_start));
        line_start  = (line_end < content.count) ? (line_end + 1) : content.count;

        if (line.count == 0 || line.data[0] == '#') continue;

        if (line.data[0] == '[' && line.data[line.count - 1] == ']') {
            in_desktop_entry = string_equals_cstring(line, "[Desktop Entry]");
            continue;
        }

        if (!in_desktop_entry) continue;

        Split_From_Left_Result pair = split_from_left(line, '=');

        if (!pair.found) continue;

        String key   = string_trim_ascii_whitespace(pair.left);
        String value = string_trim_ascii_whitespace(pair.right);

        if (key.count == 0 || value.count == 0) continue;

        if (string_equals_cstring(key, "Type")) {
            is_application = string_equals_cstring(value, "Application");
        } else if (string_equals_cstring(key, "Name")) {
            launcher_copy_string_to_buffer(value, name, (int)sizeof(name));
        } else if (string_equals_cstring(key, "GenericName")) {
            launcher_copy_string_to_buffer(value, generic_name, (int)sizeof(generic_name));
        } else if (string_equals_cstring(key, "Comment")) {
            launcher_copy_string_to_buffer(value, comment, (int)sizeof(comment));
        } else if (string_equals_cstring(key, "Keywords")) {
            launcher_copy_string_to_buffer(value, keywords, (int)sizeof(keywords));
        } else if (string_equals_cstring(key, "Exec")) {
            launcher_copy_string_to_buffer(value, raw_exec, (int)sizeof(raw_exec));
        } else if (string_equals_cstring(key, "TryExec")) {
            launcher_copy_string_to_buffer(value, try_exec, (int)sizeof(try_exec));
        } else if (string_equals_cstring(key, "Icon")) {
            launcher_copy_string_to_buffer(value, icon_name, (int)sizeof(icon_name));
        } else if (string_equals_cstring(key, "NoDisplay")) {
            no_display = string_equals_cstring(value, "true");
        } else if (string_equals_cstring(key, "Hidden")) {
            hidden = string_equals_cstring(value, "true");
        } else if (string_equals_cstring(key, "Terminal")) {
            run_in_terminal = string_equals_cstring(value, "true");
        }
    }

    array_string_add(seen_desktop_ids, string_clone_with_allocator(string_from_constant_cstring((char *)desktop_id), temporary_allocator));

    if (!is_application || hidden || no_display || name[0] == '\0' || raw_exec[0] == '\0') {
        return;
    }

    if (try_exec[0] != '\0' && !platform_command_exists_in_path(try_exec)) {
        return;
    }

    Launcher_Application application = { 0 };
    snprintf(application.desktop_id, sizeof(application.desktop_id), "%s", desktop_id);
    snprintf(application.name, sizeof(application.name), "%s", name);
    snprintf(application.generic_name, sizeof(application.generic_name), "%s", generic_name);
    snprintf(application.comment, sizeof(application.comment), "%s", comment);
    snprintf(application.keywords, sizeof(application.keywords), "%s", keywords);
    snprintf(application.icon_name, sizeof(application.icon_name), "%s", icon_name);
    launcher_strip_exec_field_codes(raw_exec, application.exec_command, (int)sizeof(application.exec_command));
    application.run_in_terminal = run_in_terminal;

    if (application.exec_command[0] == '\0') {
        return;
    }

    u64 mask = 0;
    mask |= compute_fuzzy_ascii_bitmask((const u8 *)application.name, (int)strlen(application.name));
    mask |= compute_fuzzy_ascii_bitmask((const u8 *)application.generic_name, (int)strlen(application.generic_name));
    mask |= compute_fuzzy_ascii_bitmask((const u8 *)application.keywords, (int)strlen(application.keywords));
    mask |= compute_fuzzy_ascii_bitmask((const u8 *)application.exec_command, (int)strlen(application.exec_command));
    mask |= compute_fuzzy_ascii_bitmask((const u8 *)application.comment, (int)strlen(application.comment));
    application.search_character_mask = mask;

    array_launcher_application_add(&launcher_state->applications, application);
}

static void launcher_rebuild_filtered_applications(void) {
    launcher_state->filtered_matches.count = 0;

    int query_length = launcher_state->search_query_length;

    if (query_length <= 0) {
        for (int i = 0; i < launcher_state->applications.count; i++) {
            array_launcher_match_add(&launcher_state->filtered_matches, (Launcher_Match) {
                .application_index = i,
                .score             = 0,
            });
        }
    } else {
        const char *query = launcher_state->search_query;
        u64 query_mask    = compute_fuzzy_query_ascii_bitmask(query, query_length);

        for (int i = 0; i < launcher_state->applications.count; i++) {
            const Launcher_Application *application = &launcher_state->applications.data[i];

            if ((application->search_character_mask & query_mask) != query_mask) {
                continue;
            }

            bool matched                  = false;
            int best_score                = FUZZY_SCORE_NEGATIVE_INFINITY;
            Fuzzy_Match_Positions name_positions = { 0 };

            Fuzzy_Match_Result name_result = fuzzy_match_cstring_with_positions(application->name, query, query_length, &name_positions);

            if (name_result.matched) {
                int candidate_score = name_result.score + 200;

                if (name_result.start == 0) {
                    candidate_score += 50;
                }

                if (candidate_score > best_score) {
                    best_score = candidate_score;
                    matched    = true;
                }
            }

            Fuzzy_Match_Result generic_result = fuzzy_match_cstring(application->generic_name, query, query_length);

            if (generic_result.matched && generic_result.score + 60 > best_score) {
                best_score = generic_result.score + 60;
                matched    = true;
            }

            Fuzzy_Match_Result keywords_result = fuzzy_match_cstring(application->keywords, query, query_length);

            if (keywords_result.matched && keywords_result.score + 40 > best_score) {
                best_score = keywords_result.score + 40;
                matched    = true;
            }

            Fuzzy_Match_Result exec_result = fuzzy_match_cstring(application->exec_command, query, query_length);

            if (exec_result.matched && exec_result.score + 20 > best_score) {
                best_score = exec_result.score + 20;
                matched    = true;
            }

            Fuzzy_Match_Result comment_result = fuzzy_match_cstring(application->comment, query, query_length);

            if (comment_result.matched && comment_result.score > best_score) {
                best_score = comment_result.score;
                matched    = true;
            }

            if (matched) {
                Fuzzy_Match_Positions highlight_positions = { .count = 0 };

                if (name_result.matched) {
                    highlight_positions = name_positions;
                }

                array_launcher_match_add(&launcher_state->filtered_matches, (Launcher_Match) {
                    .application_index    = i,
                    .score                = best_score,
                    .name_match_positions = highlight_positions,
                });
            }
        }

        if (launcher_state->filtered_matches.count > 1) {
            qsort(launcher_state->filtered_matches.data, (size_t)launcher_state->filtered_matches.count, sizeof(Launcher_Match), launcher_compare_matches);
        }
    }

    launcher_state->selected_index               = 0;
    launcher_state->hovered_index                = -1;
    launcher_state->scroll_offset_y              = 0.0f;
    launcher_state->target_scroll_offset_y       = 0.0f;
    launcher_state->scrollbar_dragging           = false;
    launcher_state->scrollbar_hovered            = false;
    launcher_state->scrollbar_drag_grab_offset_y = 0.0f;
}

void launcher_scan_applications_in_directories(const char *const *directories, int directory_count) {
    launcher_clear_applications();

    Temporary_Storage_Mark mark   = temporary_storage_mark();
    Array_String seen_desktop_ids = array_string_new_with_allocator(temporary_allocator);

    for (int i = 0; i < directory_count; i++) {
        const char *directory_path = directories[i];

        if (directory_path == NULL || directory_path[0] == '\0') continue;

        DIR *directory_stream = opendir(directory_path);

        if (directory_stream == NULL) continue;

        struct dirent *entry = NULL;

        while ((entry = readdir(directory_stream)) != NULL) {
            if (entry->d_name[0] == '.' || !launcher_cstring_ends_with(entry->d_name, ".desktop")) {
                continue;
            }

            char full_path[1024];
            int path_length = snprintf(full_path, sizeof(full_path), "%s/%s", directory_path, entry->d_name);

            if (path_length <= 0 || path_length >= (int)sizeof(full_path)) {
                continue;
            }

            launcher_parse_desktop_file(full_path, entry->d_name, &seen_desktop_ids);
        }

        closedir(directory_stream);
    }

    if (launcher_state->applications.count > 1) {
        qsort(launcher_state->applications.data, (size_t)launcher_state->applications.count, sizeof(Launcher_Application), launcher_compare_applications_by_name);
    }

    temporary_storage_restore(mark);
    launcher_rebuild_filtered_applications();
}

static void launcher_add_unique_directory(Array_String *directories, const char *candidate_path) {
    if (candidate_path == NULL || candidate_path[0] == '\0') return;

    if (!launcher_string_array_contains(directories, candidate_path)) {
        array_string_add(directories, string_clone_with_allocator(string_from_constant_cstring((char *)candidate_path), temporary_allocator));
    }
}

void launcher_scan_installed_applications(void) {
    Temporary_Storage_Mark mark = temporary_storage_mark();
    Array_String directories    = array_string_new_with_allocator(temporary_allocator);
    const char *home_directory  = getenv("HOME");
    const char *xdg_data_home   = getenv("XDG_DATA_HOME");
    const char *xdg_data_dirs   = getenv("XDG_DATA_DIRS");
    char path_buffer[1024];

    if (xdg_data_home != NULL && xdg_data_home[0] != '\0') {
        snprintf(path_buffer, sizeof(path_buffer), "%s/applications", xdg_data_home);
        launcher_add_unique_directory(&directories, path_buffer);
    } else if (home_directory != NULL && home_directory[0] != '\0') {
        snprintf(path_buffer, sizeof(path_buffer), "%s/.local/share/applications", home_directory);
        launcher_add_unique_directory(&directories, path_buffer);
    }

    if (xdg_data_dirs != NULL && xdg_data_dirs[0] != '\0') {
        const char *cursor = xdg_data_dirs;

        while (*cursor != '\0') {
            const char *separator = strchr(cursor, ':');
            size_t part_length    = (separator != NULL) ? (size_t)(separator - cursor) : strlen(cursor);

            if (part_length > 0 && part_length + 16 < sizeof(path_buffer)) {
                memcpy(path_buffer, cursor, part_length);
                snprintf(path_buffer + part_length, sizeof(path_buffer) - part_length, "/applications");
                launcher_add_unique_directory(&directories, path_buffer);
            }

            if (separator == NULL) break;

            cursor = separator + 1;
        }
    } else {
        launcher_add_unique_directory(&directories, "/usr/local/share/applications");
        launcher_add_unique_directory(&directories, "/usr/share/applications");
    }

    if (home_directory != NULL && home_directory[0] != '\0') {
        snprintf(path_buffer, sizeof(path_buffer), "%s/.local/share/flatpak/exports/share/applications", home_directory);
        launcher_add_unique_directory(&directories, path_buffer);
    }

    launcher_add_unique_directory(&directories, "/var/lib/flatpak/exports/share/applications");

    const char **directory_pointers = NULL;

    if (directories.count > 0) {
        directory_pointers = memory_allocate_uninitialized(temporary_allocator, (s64)directories.count * (s64)sizeof(const char *));

        for (int i = 0; i < directories.count; i++) {
            directory_pointers[i] = to_cstring_with_allocator(directories.data[i], temporary_allocator);
        }
    }

    launcher_scan_applications_in_directories(directory_pointers, directories.count);
    temporary_storage_restore(mark);
}

#if defined(WINDOW_MANAGER_ENABLE_LIBPNG)
static bool launcher_resolve_png_icon_path(const char *icon_name, char *output_path, int output_capacity) {
    if (icon_name == NULL || icon_name[0] == '\0' || output_path == NULL || output_capacity <= 0) {
        return false;
    }

    output_path[0] = '\0';

    if (icon_name[0] == '/') {
        if (launcher_cstring_ends_with(icon_name, ".png") && access(icon_name, R_OK) == 0) {
            snprintf(output_path, (size_t)output_capacity, "%s", icon_name);
            return true;
        }

        return false;
    }

    const char *size_directories[] = { "48x48", "64x64", "128x128", "32x32", "256x256" };
    int size_directory_count       = (int)(sizeof(size_directories) / sizeof(size_directories[0]));
    const char *xdg_data_home      = getenv("XDG_DATA_HOME");
    const char *home_directory     = getenv("HOME");
    char icon_roots[4][512];
    int icon_root_count = 0;

    if (xdg_data_home != NULL && xdg_data_home[0] != '\0' && icon_root_count < 4) {
        snprintf(icon_roots[icon_root_count++], sizeof(icon_roots[0]), "%s/icons", xdg_data_home);
    } else if (home_directory != NULL && home_directory[0] != '\0' && icon_root_count < 4) {
        snprintf(icon_roots[icon_root_count++], sizeof(icon_roots[0]), "%s/.local/share/icons", home_directory);
    }

    if (icon_root_count < 4) {
        snprintf(icon_roots[icon_root_count++], sizeof(icon_roots[0]), "/usr/local/share/icons");
    }

    if (icon_root_count < 4) {
        snprintf(icon_roots[icon_root_count++], sizeof(icon_roots[0]), "/usr/share/icons");
    }

    const char *extension = launcher_cstring_ends_with(icon_name, ".png") ? "" : ".png";

    for (int root_index = 0; root_index < icon_root_count; root_index++) {
        for (int size_index = 0; size_index < size_directory_count; size_index++) {
            int length = snprintf(output_path, (size_t)output_capacity, "%s/hicolor/%s/apps/%s%s",
                                  icon_roots[root_index], size_directories[size_index], icon_name, extension);

            if (length > 0 && length < output_capacity && access(output_path, R_OK) == 0) {
                return true;
            }
        }
    }

    const char *pixmap_directories[] = { "/usr/share/pixmaps", "/usr/local/share/pixmaps" };

    for (int i = 0; i < 2; i++) {
        int length = snprintf(output_path, (size_t)output_capacity, "%s/%s%s", pixmap_directories[i], icon_name, extension);

        if (length > 0 && length < output_capacity && access(output_path, R_OK) == 0) {
            return true;
        }
    }

    output_path[0] = '\0';
    return false;
}

static bool launcher_load_png_icon_texture(const char *file_path, Renderer_Texture *output_texture) {
    if (file_path == NULL || output_texture == NULL || active_renderer == NULL) return false;

    FILE *file = fopen(file_path, "rb");

    if (file == NULL) return false;

    u8 signature[8] = { 0 };

    if (fread(signature, 1, 8, file) != 8 || png_sig_cmp(signature, 0, 8) != 0) {
        fclose(file);
        return false;
    }

    png_structp png_pointer = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);

    if (png_pointer == NULL) {
        fclose(file);
        return false;
    }

    png_infop info_pointer = png_create_info_struct(png_pointer);

    if (info_pointer == NULL) {
        png_destroy_read_struct(&png_pointer, NULL, NULL);
        fclose(file);
        return false;
    }

    u8 *volatile source_pixels_volatile = NULL;
    png_bytep *volatile row_pointers_volatile = NULL;

    if (setjmp(png_jmpbuf(png_pointer))) {
        if (row_pointers_volatile != NULL) free((void *)row_pointers_volatile);
        if (source_pixels_volatile != NULL) free((void *)source_pixels_volatile);
        png_destroy_read_struct(&png_pointer, &info_pointer, NULL);
        fclose(file);
        return false;
    }

    png_init_io(png_pointer, file);
    png_set_sig_bytes(png_pointer, 8);
    png_read_info(png_pointer, info_pointer);

    int source_width  = (int)png_get_image_width(png_pointer, info_pointer);
    int source_height = (int)png_get_image_height(png_pointer, info_pointer);
    png_byte color_type = png_get_color_type(png_pointer, info_pointer);
    png_byte bit_depth  = png_get_bit_depth(png_pointer, info_pointer);

    if (source_width <= 0 || source_height <= 0 || source_width > 2048 || source_height > 2048) {
        png_destroy_read_struct(&png_pointer, &info_pointer, NULL);
        fclose(file);
        return false;
    }

    if (bit_depth == 16) png_set_strip_16(png_pointer);
    if (color_type == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png_pointer);
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) png_set_expand_gray_1_2_4_to_8(png_pointer);
    if (png_get_valid(png_pointer, info_pointer, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png_pointer);
    if (color_type == PNG_COLOR_TYPE_RGB || color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png_pointer, 0xFF, PNG_FILLER_AFTER);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY || color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png_pointer);
    }

    png_read_update_info(png_pointer, info_pointer);

    size_t row_bytes    = (size_t)source_width * 4;
    u8 *source_pixels   = malloc(row_bytes * (size_t)source_height);
    png_bytep *row_pointers = malloc((size_t)source_height * sizeof(png_bytep));

    if (source_pixels == NULL || row_pointers == NULL) {
        free(row_pointers);
        free(source_pixels);
        png_destroy_read_struct(&png_pointer, &info_pointer, NULL);
        fclose(file);
        return false;
    }

    source_pixels_volatile = source_pixels;
    row_pointers_volatile  = row_pointers;

    for (int y = 0; y < source_height; y++) {
        row_pointers[y] = source_pixels + (size_t)y * row_bytes;
    }

    png_read_image(png_pointer, row_pointers);
    png_destroy_read_struct(&png_pointer, &info_pointer, NULL);
    fclose(file);
    free(row_pointers);

    u8 scaled_pixels[LAUNCHER_ICON_SIZE * LAUNCHER_ICON_SIZE * 4];

    for (int destination_y = 0; destination_y < LAUNCHER_ICON_SIZE; destination_y++) {
        float32 source_y_float = ((float32)destination_y + 0.5f) * ((float32)source_height / (float32)LAUNCHER_ICON_SIZE) - 0.5f;
        int y0                 = clamp_integer((int)source_y_float, 0, source_height - 1);
        int y1                 = clamp_integer(y0 + 1, 0, source_height - 1);
        float32 weight_y       = clamp_float32(source_y_float - (float32)y0, 0.0f, 1.0f);

        for (int destination_x = 0; destination_x < LAUNCHER_ICON_SIZE; destination_x++) {
            float32 source_x_float = ((float32)destination_x + 0.5f) * ((float32)source_width / (float32)LAUNCHER_ICON_SIZE) - 0.5f;
            int x0                 = clamp_integer((int)source_x_float, 0, source_width - 1);
            int x1                 = clamp_integer(x0 + 1, 0, source_width - 1);
            float32 weight_x       = clamp_float32(source_x_float - (float32)x0, 0.0f, 1.0f);

            const u8 *sample_00 = source_pixels + ((size_t)y0 * (size_t)source_width + (size_t)x0) * 4;
            const u8 *sample_10 = source_pixels + ((size_t)y0 * (size_t)source_width + (size_t)x1) * 4;
            const u8 *sample_01 = source_pixels + ((size_t)y1 * (size_t)source_width + (size_t)x0) * 4;
            const u8 *sample_11 = source_pixels + ((size_t)y1 * (size_t)source_width + (size_t)x1) * 4;

            float32 w00 = (1.0f - weight_x) * (1.0f - weight_y);
            float32 w10 = weight_x * (1.0f - weight_y);
            float32 w01 = (1.0f - weight_x) * weight_y;
            float32 w11 = weight_x * weight_y;

            float32 red   = sample_00[0] * w00 + sample_10[0] * w10 + sample_01[0] * w01 + sample_11[0] * w11;
            float32 green = sample_00[1] * w00 + sample_10[1] * w10 + sample_01[1] * w01 + sample_11[1] * w11;
            float32 blue  = sample_00[2] * w00 + sample_10[2] * w10 + sample_01[2] * w01 + sample_11[2] * w11;
            float32 alpha = sample_00[3] * w00 + sample_10[3] * w10 + sample_01[3] * w01 + sample_11[3] * w11;

            /* Premultiply RGB by alpha to match GL_ONE, GL_ONE_MINUS_SRC_ALPHA blending in gles2.c. */
            float32 alpha_factor = alpha / 255.0f;
            size_t pixel_offset  = ((size_t)destination_y * (size_t)LAUNCHER_ICON_SIZE + (size_t)destination_x) * 4;

            scaled_pixels[pixel_offset + 0] = (u8)clamp_float32(red * alpha_factor + 0.5f, 0.0f, 255.0f);
            scaled_pixels[pixel_offset + 1] = (u8)clamp_float32(green * alpha_factor + 0.5f, 0.0f, 255.0f);
            scaled_pixels[pixel_offset + 2] = (u8)clamp_float32(blue * alpha_factor + 0.5f, 0.0f, 255.0f);
            scaled_pixels[pixel_offset + 3] = (u8)clamp_float32(alpha + 0.5f, 0.0f, 255.0f);
        }
    }

    free(source_pixels);

    return renderer_upload_shm_texture(output_texture, scaled_pixels, LAUNCHER_ICON_SIZE, LAUNCHER_ICON_SIZE,
                                       LAUNCHER_ICON_SIZE * 4, WL_SHM_FORMAT_ABGR8888);
}
#endif

static void launcher_ensure_application_icon_loaded(Launcher_Application *application) {
    if (application == NULL || application->icon_load_attempted) return;

    application->icon_load_attempted = true;

#if defined(WINDOW_MANAGER_ENABLE_LIBPNG)
    char resolved_path[1024];

    if (launcher_resolve_png_icon_path(application->icon_name, resolved_path, (int)sizeof(resolved_path))) {
        launcher_load_png_icon_texture(resolved_path, &application->icon_texture);
    }
#endif
}

static Bar_Font_Atlas *launcher_monogram_font_atlas_ensure_loaded(void) {
    if (launcher_state->icon_monogram_font_atlas == NULL) {
        launcher_state->icon_monogram_font_atlas = memory_allocate(default_allocator, sizeof(Bar_Font_Atlas));
    }

    Bar_Font_Atlas *atlas = launcher_state->icon_monogram_font_atlas;

    if (!atlas->initialized && active_renderer != NULL) {
        bar_font_atlas_load_with_size(atlas, 24);
    }

    return atlas;
}

#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
static void launcher_sync_search_state_from_editor(bool rebuild_matches) {
    if (launcher_state->search_editor == NULL) return;

    char previous_query[256];
    snprintf(previous_query, sizeof(previous_query), "%s", launcher_state->search_query);

    char *copied_text    = NULL;
    size_t copied_length = 0;

    if (editor_copy_buffer_text(launcher_state->search_editor, 0, &copied_text, &copied_length) && copied_text != NULL) {
        int write_index = 0;

        for (size_t i = 0; i < copied_length && write_index < (int)sizeof(launcher_state->search_query) - 1; i++) {
            char character = copied_text[i];

            if (character == '\n' || character == '\r') break;

            launcher_state->search_query[write_index++] = character;
        }

        launcher_state->search_query[write_index] = '\0';
        launcher_state->search_query_length       = write_index;
        editor_free_string(copied_text);
    } else {
        launcher_state->search_query[0]     = '\0';
        launcher_state->search_query_length = 0;
    }

    Editor_Cursor_Position cursor_position = { 0 };

    if (editor_get_cursor(launcher_state->search_editor, &cursor_position)) {
        launcher_state->search_cursor_byte_index = clamp_integer(cursor_position.byte_index, 0, launcher_state->search_query_length);
        launcher_state->search_cursor_column     = MAX(0, cursor_position.column);
    } else {
        launcher_state->search_cursor_byte_index = launcher_state->search_query_length;
        launcher_state->search_cursor_column     = launcher_state->search_query_length;
    }

    if (rebuild_matches && strcmp(previous_query, launcher_state->search_query) != 0) {
        launcher_rebuild_filtered_applications();
    }
}
#endif

static void launcher_destroy_search_editor(void) {
#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
    if (launcher_state->search_editor != NULL) {
        editor_destroy(launcher_state->search_editor);
        launcher_state->search_editor = NULL;
    }
#endif
}

static void launcher_create_search_editor(void) {
    launcher_destroy_search_editor();

    launcher_state->search_query[0]          = '\0';
    launcher_state->search_query_length      = 0;
    launcher_state->search_cursor_byte_index = 0;
    launcher_state->search_cursor_column     = 0;

#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
    Editor_Config config         = editor_default_config();
    config.viewport_width        = 120;
    config.viewport_height       = 1;
    config.load_user_settings    = false;
    config.enable_sessions       = false;
    config.enable_git            = false;
    config.enable_file_watcher   = false;
    launcher_state->search_editor = editor_create(&config);

    if (launcher_state->search_editor != NULL) {
        editor_set_buffer_syntax(launcher_state->search_editor, 0, "none");
        launcher_sync_search_state_from_editor(false);
    }
#endif
}

static void launcher_stop_key_repeat(void) {
    launcher_state->key_repeat_active  = false;
    launcher_state->key_repeat_keycode = 0;

    if (launcher_state->key_repeat_timer_source != NULL) {
        wl_event_source_timer_update(launcher_state->key_repeat_timer_source, 0);
    }
}

void launcher_cancel_key_repeat(void) {
    if (launcher_state == NULL) return;

    launcher_stop_key_repeat();
}

static int launcher_key_repeat_timer_callback(void *user_data) {
    UNUSED(user_data);

    if (!launcher_state->open || !launcher_state->key_repeat_active || wayland_state->xkb_state == NULL) {
        launcher_stop_key_repeat();
        return 0;
    }

    xkb_keycode_t keycode = launcher_state->key_repeat_keycode;
    xkb_keysym_t keysym   = xkb_state_key_get_one_sym(wayland_state->xkb_state, keycode);
    u32 active_modifiers  = input_get_active_modifier_mask();

    launcher_handle_key(keycode, keysym, active_modifiers);

    if (launcher_state->open && launcher_state->key_repeat_active && launcher_state->key_repeat_timer_source != NULL) {
        wl_event_source_timer_update(launcher_state->key_repeat_timer_source, LAUNCHER_KEY_REPEAT_INTERVAL_MILLISECONDS);
    }

    return 0;
}

static void launcher_start_key_repeat(xkb_keycode_t xkb_keycode) {
    if (wayland_state->event_loop == NULL) return;

    if (launcher_state->key_repeat_timer_source == NULL) {
        launcher_state->key_repeat_timer_source = wl_event_loop_add_timer(wayland_state->event_loop, launcher_key_repeat_timer_callback, NULL);
    }

    if (launcher_state->key_repeat_timer_source == NULL) return;

    launcher_state->key_repeat_active  = true;
    launcher_state->key_repeat_keycode = xkb_keycode;

    wl_event_source_timer_update(launcher_state->key_repeat_timer_source, LAUNCHER_KEY_REPEAT_DELAY_MILLISECONDS);
}

static void launcher_stop_cursor_blink(void) {
    launcher_state->cursor_visible = false;

    if (launcher_state->cursor_blink_timer_source != NULL) {
        wl_event_source_timer_update(launcher_state->cursor_blink_timer_source, 0);
    }
}

static int launcher_cursor_blink_timer_callback(void *user_data) {
    UNUSED(user_data);

    if (!launcher_state->open) {
        launcher_stop_cursor_blink();
        return 0;
    }

    launcher_state->cursor_visible = !launcher_state->cursor_visible;

    if (launcher_state->cursor_blink_timer_source != NULL) {
        wl_event_source_timer_update(launcher_state->cursor_blink_timer_source, LAUNCHER_CURSOR_BLINK_INTERVAL_MILLISECONDS);
    }

    backend_schedule_all_outputs();
    return 0;
}

static void launcher_reset_cursor_blink(void) {
    if (!launcher_state->open) {
        launcher_stop_cursor_blink();
        return;
    }

    launcher_state->cursor_visible = true;

    if (wayland_state->event_loop == NULL) return;

    if (launcher_state->cursor_blink_timer_source == NULL) {
        launcher_state->cursor_blink_timer_source = wl_event_loop_add_timer(wayland_state->event_loop, launcher_cursor_blink_timer_callback, NULL);
    }

    if (launcher_state->cursor_blink_timer_source != NULL) {
        wl_event_source_timer_update(launcher_state->cursor_blink_timer_source, LAUNCHER_CURSOR_BLINK_INTERVAL_MILLISECONDS);
    }
}

void launcher_state_initialize(void) {
    launcher_state->open                      = false;
    launcher_state->applications              = array_launcher_application_new();
    launcher_state->filtered_matches          = array_launcher_match_new();
    launcher_state->selected_index               = 0;
    launcher_state->hovered_index                = -1;
    launcher_state->scroll_offset_y              = 0.0f;
    launcher_state->target_scroll_offset_y       = 0.0f;
    launcher_state->scrollbar_dragging           = false;
    launcher_state->scrollbar_hovered            = false;
    launcher_state->scrollbar_drag_grab_offset_y = 0.0f;
    launcher_state->search_query[0]              = '\0';
    launcher_state->search_query_length       = 0;
    launcher_state->search_cursor_byte_index  = 0;
    launcher_state->search_cursor_column      = 0;
    launcher_state->cursor_visible            = false;
    launcher_state->key_repeat_active         = false;
    launcher_state->key_repeat_keycode        = 0;
    launcher_state->key_repeat_timer_source   = NULL;
    launcher_state->cursor_blink_timer_source = NULL;
    launcher_state->icon_monogram_font_atlas  = NULL;
#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
    launcher_state->search_editor = NULL;
#endif
}

void launcher_state_shutdown(void) {
    launcher_stop_key_repeat();
    launcher_stop_cursor_blink();

    if (launcher_state->key_repeat_timer_source != NULL) {
        wl_event_source_remove(launcher_state->key_repeat_timer_source);
        launcher_state->key_repeat_timer_source = NULL;
    }

    if (launcher_state->cursor_blink_timer_source != NULL) {
        wl_event_source_remove(launcher_state->cursor_blink_timer_source);
        launcher_state->cursor_blink_timer_source = NULL;
    }

    launcher_destroy_search_editor();
    launcher_clear_applications();
    array_launcher_application_free(&launcher_state->applications);
    array_launcher_match_free(&launcher_state->filtered_matches);

    if (launcher_state->icon_monogram_font_atlas != NULL) {
        bar_font_atlas_destroy(launcher_state->icon_monogram_font_atlas);
        launcher_state->icon_monogram_font_atlas = NULL;
    }

    launcher_state->open = false;
}

bool launcher_is_open(void) {
    return launcher_state != NULL && launcher_state->open;
}

static Launcher_Layout launcher_compute_layout(const Output *output) {
    Launcher_Layout layout = { 0 };

    if (output == NULL) return layout;

    int modal_width  = clamp_integer((int)((float32)output->width * 0.8f), 200, output->width);
    int modal_height = clamp_integer((int)((float32)output->height * 0.8f), 160, output->height);

    layout.modal_rectangle = (Rectangle_Integer) {
        .x      = (output->width - modal_width) / 2,
        .y      = (output->height - modal_height) / 2,
        .width  = modal_width,
        .height = modal_height,
    };

    int inner_x     = layout.modal_rectangle.x + LAUNCHER_MODAL_PADDING;
    int inner_y     = layout.modal_rectangle.y + LAUNCHER_MODAL_PADDING;
    int inner_width = MAX(64, layout.modal_rectangle.width - LAUNCHER_MODAL_PADDING * 2);

    layout.search_box_rectangle = (Rectangle_Integer) {
        .x      = inner_x,
        .y      = inner_y,
        .width  = inner_width,
        .height = LAUNCHER_SEARCH_BOX_HEIGHT,
    };

    layout.separator_y = inner_y + LAUNCHER_SEARCH_BOX_HEIGHT + 14;

    int grid_y      = layout.separator_y + 16;
    int grid_height = MAX(64, (layout.modal_rectangle.y + layout.modal_rectangle.height - LAUNCHER_MODAL_PADDING) - grid_y);

    layout.grid_rectangle = (Rectangle_Integer) {
        .x      = inner_x,
        .y      = grid_y,
        .width  = inner_width,
        .height = grid_height,
    };

    int scrollbar_gutter = LAUNCHER_SCROLLBAR_WIDTH + LAUNCHER_SCROLLBAR_GAP;
    int usable_width     = MAX(120, inner_width - scrollbar_gutter);

    layout.tile_gap     = LAUNCHER_TILE_GAP;
    layout.tile_height  = LAUNCHER_TILE_HEIGHT;
    layout.column_count = clamp_integer(usable_width / 160, 2, 8);
    layout.tile_width   = MAX(64, (usable_width - (layout.column_count - 1) * layout.tile_gap) / layout.column_count);
    layout.visible_row_count = MAX(1, (grid_height + layout.tile_gap) / (layout.tile_height + layout.tile_gap));

    layout.scrollbar_track_rectangle = (Rectangle_Integer) {
        .x      = inner_x + inner_width - LAUNCHER_SCROLLBAR_WIDTH,
        .y      = grid_y,
        .width  = LAUNCHER_SCROLLBAR_WIDTH,
        .height = grid_height,
    };

    return layout;
}

static int launcher_get_total_row_count(const Launcher_Layout *layout) {
    if (layout->column_count <= 0 || launcher_state->filtered_matches.count <= 0) {
        return 0;
    }

    return (launcher_state->filtered_matches.count + layout->column_count - 1) / layout->column_count;
}

static int launcher_get_total_content_height(const Launcher_Layout *layout) {
    int total_rows = launcher_get_total_row_count(layout);

    if (total_rows <= 0) return 0;

    return total_rows * layout->tile_height + (total_rows - 1) * layout->tile_gap;
}

static float32 launcher_get_maximum_scroll_offset(const Launcher_Layout *layout) {
    int content_height = launcher_get_total_content_height(layout);

    return MAX(0.0f, (float32)content_height - (float32)layout->grid_rectangle.height);
}

static void launcher_clamp_scroll_offsets(const Launcher_Layout *layout) {
    float32 maximum_scroll_offset          = launcher_get_maximum_scroll_offset(layout);
    launcher_state->scroll_offset_y        = clamp_float32(launcher_state->scroll_offset_y, 0.0f, maximum_scroll_offset);
    launcher_state->target_scroll_offset_y = clamp_float32(launcher_state->target_scroll_offset_y, 0.0f, maximum_scroll_offset);
}

static Rectangle_Integer launcher_get_tile_rectangle(const Launcher_Layout *layout, int match_index) {
    int row      = match_index / layout->column_count;
    int column   = match_index % layout->column_count;
    int scroll_y = (int)(launcher_state->scroll_offset_y + 0.5f);

    return (Rectangle_Integer) {
        .x      = layout->grid_rectangle.x + column * (layout->tile_width + layout->tile_gap),
        .y      = layout->grid_rectangle.y + row * (layout->tile_height + layout->tile_gap) - scroll_y,
        .width  = layout->tile_width,
        .height = layout->tile_height,
    };
}

static void launcher_ensure_selected_visible(const Launcher_Layout *layout) {
    if (launcher_state->filtered_matches.count <= 0 || layout->column_count <= 0) {
        launcher_state->scroll_offset_y        = 0.0f;
        launcher_state->target_scroll_offset_y = 0.0f;
        return;
    }

    int selected_row        = launcher_state->selected_index / layout->column_count;
    float32 tile_top        = (float32)(selected_row * (layout->tile_height + layout->tile_gap));
    float32 tile_bottom     = tile_top + (float32)layout->tile_height;
    float32 viewport_height = (float32)layout->grid_rectangle.height;

    if (tile_top < launcher_state->target_scroll_offset_y) {
        launcher_state->target_scroll_offset_y = tile_top;
    } else if (tile_bottom > launcher_state->target_scroll_offset_y + viewport_height) {
        launcher_state->target_scroll_offset_y = tile_bottom - viewport_height;
    }

    launcher_clamp_scroll_offsets(layout);
}

static Rectangle_Integer launcher_get_scrollbar_hit_rectangle(const Launcher_Layout *layout) {
    return (Rectangle_Integer) {
        .x      = layout->scrollbar_track_rectangle.x - 4,
        .y      = layout->scrollbar_track_rectangle.y,
        .width  = layout->scrollbar_track_rectangle.width + 8,
        .height = layout->scrollbar_track_rectangle.height,
    };
}

static bool launcher_get_scrollbar_thumb_rectangle(const Launcher_Layout *layout, Rectangle_Float *output_thumb) {
    float32 maximum_scroll_offset = launcher_get_maximum_scroll_offset(layout);

    if (maximum_scroll_offset <= 0.0f) return false;

    int content_height       = launcher_get_total_content_height(layout);
    float32 track_height     = (float32)layout->scrollbar_track_rectangle.height;
    float32 thumb_height     = clamp_float32(track_height * ((float32)layout->grid_rectangle.height / (float32)content_height), 28.0f, track_height);
    float32 scrollable_track = MAX(1.0f, track_height - thumb_height);
    float32 progress         = clamp_float32(launcher_state->scroll_offset_y / maximum_scroll_offset, 0.0f, 1.0f);

    if (output_thumb != NULL) {
        *output_thumb = (Rectangle_Float) {
            .x      = (float32)layout->scrollbar_track_rectangle.x,
            .y      = (float32)layout->scrollbar_track_rectangle.y + scrollable_track * progress,
            .width  = (float32)layout->scrollbar_track_rectangle.width,
            .height = thumb_height,
        };
    }

    return true;
}

static void launcher_set_scroll_from_scrollbar_pointer_y(const Launcher_Layout *layout, float64 pointer_y, float32 grab_offset_y) {
    float32 maximum_scroll_offset = launcher_get_maximum_scroll_offset(layout);

    if (maximum_scroll_offset <= 0.0f) {
        launcher_state->scroll_offset_y        = 0.0f;
        launcher_state->target_scroll_offset_y = 0.0f;
        return;
    }

    Rectangle_Float thumb_rectangle = { 0 };

    if (!launcher_get_scrollbar_thumb_rectangle(layout, &thumb_rectangle)) return;

    float32 track_y          = (float32)layout->scrollbar_track_rectangle.y;
    float32 track_height     = (float32)layout->scrollbar_track_rectangle.height;
    float32 scrollable_track = MAX(1.0f, track_height - thumb_rectangle.height);
    float32 target_thumb_y   = clamp_float32((float32)pointer_y - grab_offset_y, track_y, track_y + scrollable_track);
    float32 progress         = clamp_float32((target_thumb_y - track_y) / scrollable_track, 0.0f, 1.0f);
    float32 scroll_value     = progress * maximum_scroll_offset;

    launcher_state->scroll_offset_y        = scroll_value;
    launcher_state->target_scroll_offset_y = scroll_value;
}

bool launcher_is_scrollbar_dragging(void) {
    return launcher_is_open() && launcher_state->scrollbar_dragging;
}

bool launcher_update_scroll_animation(float64 delta_seconds) {
    if (!launcher_is_open()) return false;

    Output *output = backend_get_primary_output();

    if (output == NULL) return false;

    Launcher_Layout layout = launcher_compute_layout(output);
    launcher_clamp_scroll_offsets(&layout);

    if (launcher_state->scrollbar_dragging) return false;

    float32 difference = launcher_state->target_scroll_offset_y - launcher_state->scroll_offset_y;

    if (fabsf(difference) < 0.5f) {
        launcher_state->scroll_offset_y = launcher_state->target_scroll_offset_y;
        return false;
    }

    float64 step_seconds = (delta_seconds <= 0.0 || delta_seconds > 0.05) ? 0.016 : clamp_float32((float32)delta_seconds, 0.001f, 0.05f);
    float32 factor       = 1.0f - expf(-LAUNCHER_SCROLL_SMOOTHING_RATE * (float32)step_seconds);

    launcher_state->scroll_offset_y += difference * factor;
    launcher_clamp_scroll_offsets(&layout);

    if (fabsf(launcher_state->target_scroll_offset_y - launcher_state->scroll_offset_y) < 0.5f) {
        launcher_state->scroll_offset_y = launcher_state->target_scroll_offset_y;
        return false;
    }

    return true;
}

void launcher_open(void) {
    if (lock_screen_is_locked()) return;

    if (launcher_state->open) {
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    launcher_stop_key_repeat();
    launcher_scan_installed_applications();
    launcher_create_search_editor();

    launcher_state->open                         = true;
    launcher_state->selected_index               = 0;
    launcher_state->hovered_index                = -1;
    launcher_state->scroll_offset_y              = 0.0f;
    launcher_state->target_scroll_offset_y       = 0.0f;
    launcher_state->scrollbar_dragging           = false;
    launcher_state->scrollbar_hovered            = false;
    launcher_state->scrollbar_drag_grab_offset_y = 0.0f;

    launcher_reset_cursor_blink();
    input_cancel_interactive_grab();
    wayland_xdg_dismiss_popups();
    wayland_seat_set_keyboard_focus(NULL);
    wayland_seat_update_pointer_focus(NULL, 0.0, 0.0);
    wayland_tablet_clear_all_tool_focus();

    backend_schedule_all_outputs();
}

void launcher_close(void) {
    if (!launcher_state->open) return;

    launcher_stop_key_repeat();
    launcher_stop_cursor_blink();
    launcher_destroy_search_editor();

    launcher_state->open                         = false;
    launcher_state->hovered_index                = -1;
    launcher_state->scrollbar_dragging           = false;
    launcher_state->scrollbar_hovered            = false;
    launcher_state->scrollbar_drag_grab_offset_y = 0.0f;

    if (!lock_screen_is_locked()) {
        Managed_Window *focused = window_get_focused();

        if (focused != NULL && focused->mapped && focused->workspace_index == window_state->active_workspace_index && focused->surface != NULL) {
            wayland_seat_set_keyboard_focus(focused->surface);
        }
    }

    backend_schedule_all_outputs();
}

void launcher_toggle(void) {
    if (launcher_state->open) {
        launcher_close();
    } else {
        launcher_open();
    }
}

static void launcher_launch_application_index(int application_index) {
    if (application_index < 0 || application_index >= launcher_state->applications.count) {
        return;
    }

    const Launcher_Application *application = &launcher_state->applications.data[application_index];
    char command_buffer[1024];

    if (application->run_in_terminal) {
        snprintf(command_buffer, sizeof(command_buffer), "%s -e %s", settings.terminal_command, application->exec_command);
    } else {
        snprintf(command_buffer, sizeof(command_buffer), "%s", application->exec_command);
    }

    /* Destroy libeditor (and join its worker threads) before forking the launched process. */
    launcher_close();

    char activation_token[ACTIVATION_TOKEN_STRING_LENGTH];
    bool has_token = wayland_activation_create_compositor_token(window_state->active_workspace_index, NULL, activation_token, sizeof(activation_token));
    platform_spawn_client_process_with_activation_token(command_buffer, wayland_state->socket_name, has_token ? activation_token : NULL);
}

static void launcher_move_selection(int delta) {
    if (launcher_state->filtered_matches.count <= 0) return;

    int maximum_index              = launcher_state->filtered_matches.count - 1;
    launcher_state->selected_index = clamp_integer(launcher_state->selected_index + delta, 0, maximum_index);

    Output *output = backend_get_primary_output();

    if (output != NULL) {
        Launcher_Layout layout = launcher_compute_layout(output);
        launcher_ensure_selected_visible(&layout);
    }
}

#if !defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
static void launcher_fallback_insert_utf8(const char *utf8_bytes, int byte_count) {
    if (utf8_bytes == NULL || byte_count <= 0) return;
    if (launcher_state->search_query_length + byte_count >= (int)sizeof(launcher_state->search_query)) return;

    int cursor = launcher_state->search_cursor_byte_index;
    int tail   = launcher_state->search_query_length - cursor;

    if (tail > 0) {
        memmove(launcher_state->search_query + cursor + byte_count, launcher_state->search_query + cursor, (size_t)tail);
    }

    memcpy(launcher_state->search_query + cursor, utf8_bytes, (size_t)byte_count);
    launcher_state->search_query_length += byte_count;
    launcher_state->search_query[launcher_state->search_query_length] = '\0';
    launcher_state->search_cursor_byte_index += byte_count;
    launcher_state->search_cursor_column += 1;
    launcher_rebuild_filtered_applications();
}

static void launcher_fallback_delete_left(void) {
    if (launcher_state->search_cursor_byte_index <= 0) return;

    int start = launcher_state->search_cursor_byte_index - 1;

    while (start > 0 && ((u8)launcher_state->search_query[start] & 0xC0) == 0x80) {
        start -= 1;
    }

    int tail = launcher_state->search_query_length - launcher_state->search_cursor_byte_index;

    if (tail > 0) {
        memmove(launcher_state->search_query + start, launcher_state->search_query + launcher_state->search_cursor_byte_index, (size_t)tail);
    }

    launcher_state->search_query_length -= (launcher_state->search_cursor_byte_index - start);
    launcher_state->search_query[launcher_state->search_query_length] = '\0';
    launcher_state->search_cursor_byte_index = start;
    launcher_state->search_cursor_column     = MAX(0, launcher_state->search_cursor_column - 1);
    launcher_rebuild_filtered_applications();
}
#endif

void launcher_handle_key(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym, u32 active_modifiers) {
    if (!launcher_state->open) return;

    bool shift_held   = (active_modifiers & KEYBINDING_MODIFIER_SHIFT) != 0;
    bool control_held = (active_modifiers & KEYBINDING_MODIFIER_CONTROL) != 0;
    Output *output    = backend_get_primary_output();
    Launcher_Layout layout = (output != NULL) ? launcher_compute_layout(output) : (Launcher_Layout) { .column_count = 4, .visible_row_count = 4 };

    if (keysym == XKB_KEY_Escape) {
        launcher_close();
        return;
    }

    if (keysym == XKB_KEY_Return || keysym == XKB_KEY_KP_Enter) {
        if (launcher_state->filtered_matches.count > 0 && launcher_state->selected_index >= 0 &&
            launcher_state->selected_index < launcher_state->filtered_matches.count) {
            launcher_launch_application_index(launcher_state->filtered_matches.data[launcher_state->selected_index].application_index);
        }

        return;
    }

    if (keysym == XKB_KEY_Up || keysym == XKB_KEY_KP_Up) {
        launcher_move_selection(-MAX(1, layout.column_count));
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Down || keysym == XKB_KEY_KP_Down) {
        launcher_move_selection(MAX(1, layout.column_count));
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Page_Up || keysym == XKB_KEY_KP_Page_Up) {
        launcher_move_selection(-MAX(1, layout.column_count * layout.visible_row_count));
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Page_Down || keysym == XKB_KEY_KP_Page_Down) {
        launcher_move_selection(MAX(1, layout.column_count * layout.visible_row_count));
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Tab) {
        launcher_move_selection(shift_held ? -1 : 1);
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (control_held && (keysym == XKB_KEY_u || keysym == XKB_KEY_U)) {
#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
        if (launcher_state->search_editor != NULL) {
            editor_set_buffer_text(launcher_state->search_editor, 0, "", 0);
            launcher_sync_search_state_from_editor(true);
        }
#else
        launcher_state->search_query[0]          = '\0';
        launcher_state->search_query_length      = 0;
        launcher_state->search_cursor_byte_index = 0;
        launcher_state->search_cursor_column     = 0;
        launcher_rebuild_filtered_applications();
#endif
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
    if (launcher_state->search_editor != NULL) {
        if (control_held && (keysym == XKB_KEY_a || keysym == XKB_KEY_A)) {
            editor_execute_action(launcher_state->search_editor, "select_all");
            launcher_sync_search_state_from_editor(false);
            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (control_held && (keysym == XKB_KEY_z || keysym == XKB_KEY_Z)) {
            editor_execute_action(launcher_state->search_editor, shift_held ? "redo" : "undo");
            launcher_sync_search_state_from_editor(true);
            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (control_held && (keysym == XKB_KEY_y || keysym == XKB_KEY_Y)) {
            editor_execute_action(launcher_state->search_editor, "redo");
            launcher_sync_search_state_from_editor(true);
            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (keysym == XKB_KEY_BackSpace) {
            editor_execute_action(launcher_state->search_editor, control_held ? "delete_token_left" : "delete_left");
            launcher_sync_search_state_from_editor(true);
            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (keysym == XKB_KEY_Delete || keysym == XKB_KEY_KP_Delete) {
            editor_execute_action(launcher_state->search_editor, control_held ? "delete_token_right" : "delete_right");
            launcher_sync_search_state_from_editor(true);
            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (keysym == XKB_KEY_Left || keysym == XKB_KEY_KP_Left) {
            if (launcher_state->search_query_length > 0) {
                const char *action_name = control_held
                    ? (shift_held ? "select_token_left" : "move_cursor_token_left")
                    : (shift_held ? "select_left" : "move_cursor_left");
                editor_execute_action(launcher_state->search_editor, action_name);
                launcher_sync_search_state_from_editor(false);
            } else {
                launcher_move_selection(-1);
            }

            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (keysym == XKB_KEY_Right || keysym == XKB_KEY_KP_Right) {
            if (launcher_state->search_query_length > 0) {
                const char *action_name = control_held
                    ? (shift_held ? "select_token_right" : "move_cursor_token_right")
                    : (shift_held ? "select_right" : "move_cursor_right");
                editor_execute_action(launcher_state->search_editor, action_name);
                launcher_sync_search_state_from_editor(false);
            } else {
                launcher_move_selection(1);
            }

            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (keysym == XKB_KEY_Home || keysym == XKB_KEY_KP_Home) {
            if (launcher_state->search_query_length > 0) {
                editor_execute_action(launcher_state->search_editor, shift_held ? "select_to_start_of_line" : "move_to_start_of_line");
                launcher_sync_search_state_from_editor(false);
            } else {
                launcher_state->selected_index = 0;
                launcher_ensure_selected_visible(&layout);
            }

            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }

        if (keysym == XKB_KEY_End || keysym == XKB_KEY_KP_End) {
            if (launcher_state->search_query_length > 0) {
                editor_execute_action(launcher_state->search_editor, shift_held ? "select_to_end_of_line" : "move_to_end_of_line");
                launcher_sync_search_state_from_editor(false);
            } else if (launcher_state->filtered_matches.count > 0) {
                launcher_state->selected_index = launcher_state->filtered_matches.count - 1;
                launcher_ensure_selected_visible(&layout);
            }

            launcher_reset_cursor_blink();
            backend_schedule_all_outputs();
            return;
        }
    }
#else
    if (keysym == XKB_KEY_BackSpace) {
        launcher_fallback_delete_left();
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Left || keysym == XKB_KEY_KP_Left) {
        launcher_move_selection(-1);
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }

    if (keysym == XKB_KEY_Right || keysym == XKB_KEY_KP_Right) {
        launcher_move_selection(1);
        launcher_reset_cursor_blink();
        backend_schedule_all_outputs();
        return;
    }
#endif

    if ((active_modifiers & (KEYBINDING_MODIFIER_CONTROL | KEYBINDING_MODIFIER_ALT | KEYBINDING_MODIFIER_SUPER)) != 0) {
        return;
    }

    if (wayland_state->xkb_state == NULL) return;

    char utf8_buffer[32];
    int byte_count = xkb_state_key_get_utf8(wayland_state->xkb_state, xkb_keycode, utf8_buffer, sizeof(utf8_buffer));

    if (byte_count <= 0) return;

    u8 first_byte = (u8)utf8_buffer[0];

    if (first_byte < 0x20 || first_byte == 0x7F) return;

#if defined(WINDOW_MANAGER_ENABLE_LIBEDITOR)
    if (launcher_state->search_editor != NULL) {
        editor_push_text(launcher_state->search_editor, utf8_buffer, (size_t)byte_count);
        launcher_sync_search_state_from_editor(true);
    }
#else
    launcher_fallback_insert_utf8(utf8_buffer, byte_count);
#endif

    launcher_reset_cursor_blink();
    backend_schedule_all_outputs();
}

void launcher_handle_key_press(xkb_keycode_t xkb_keycode, xkb_keysym_t keysym, u32 active_modifiers) {
    launcher_handle_key(xkb_keycode, keysym, active_modifiers);

    if (!launcher_state->open) {
        launcher_stop_key_repeat();
        return;
    }

    bool control_held   = (active_modifiers & KEYBINDING_MODIFIER_CONTROL) != 0;
    bool non_repeatable = (keysym == XKB_KEY_Return || keysym == XKB_KEY_KP_Enter || keysym == XKB_KEY_Escape ||
                           (control_held && (keysym == XKB_KEY_u || keysym == XKB_KEY_U ||
                                             keysym == XKB_KEY_a || keysym == XKB_KEY_A ||
                                             keysym == XKB_KEY_z || keysym == XKB_KEY_Z ||
                                             keysym == XKB_KEY_y || keysym == XKB_KEY_Y)));

    if (non_repeatable) {
        launcher_stop_key_repeat();
        return;
    }

    if (wayland_state->xkb_keymap == NULL || xkb_keymap_key_repeats(wayland_state->xkb_keymap, xkb_keycode)) {
        launcher_start_key_repeat(xkb_keycode);
    }
}

void launcher_handle_key_release(xkb_keycode_t xkb_keycode) {
    if (launcher_state->key_repeat_active && launcher_state->key_repeat_keycode == xkb_keycode) {
        launcher_stop_key_repeat();
    }
}

static int launcher_hit_test_tile(const Launcher_Layout *layout, int x, int y) {
    if (!rectangle_integer_contains_point(layout->grid_rectangle, x, y)) {
        return -1;
    }

    if (launcher_get_maximum_scroll_offset(layout) > 0.0f &&
        rectangle_integer_contains_point(launcher_get_scrollbar_hit_rectangle(layout), x, y)) {
        return -1;
    }

    int row_stride        = layout->tile_height + layout->tile_gap;
    int first_visible_row = MAX(0, (int)(launcher_state->scroll_offset_y / (float32)row_stride));
    int last_visible_row  = (int)((launcher_state->scroll_offset_y + (float32)layout->grid_rectangle.height) / (float32)row_stride);
    int start_index       = first_visible_row * layout->column_count;
    int end_index         = MIN(launcher_state->filtered_matches.count, (last_visible_row + 1) * layout->column_count);

    for (int i = start_index; i < end_index; i++) {
        Rectangle_Integer tile = launcher_get_tile_rectangle(layout, i);

        if (rectangle_integer_contains_point(tile, x, y)) {
            return i;
        }
    }

    return -1;
}

void launcher_handle_pointer_motion(const Output *output, float64 x, float64 y) {
    if (!launcher_state->open || output == NULL) return;

    Launcher_Layout layout = launcher_compute_layout(output);

    if (launcher_state->scrollbar_dragging) {
        launcher_set_scroll_from_scrollbar_pointer_y(&layout, y, launcher_state->scrollbar_drag_grab_offset_y);
        launcher_state->hovered_index = -1;
        backend_schedule_all_outputs();
        return;
    }

    float32 maximum_scroll_offset     = launcher_get_maximum_scroll_offset(&layout);
    launcher_state->scrollbar_hovered = (maximum_scroll_offset > 0.0f) &&
                                        rectangle_integer_contains_point(launcher_get_scrollbar_hit_rectangle(&layout), (int)x, (int)y);

    if (launcher_state->scrollbar_hovered) {
        launcher_state->hovered_index = -1;
    } else {
        int hit_index = launcher_hit_test_tile(&layout, (int)x, (int)y);

        if (hit_index != launcher_state->hovered_index) {
            launcher_state->hovered_index = hit_index;

            if (hit_index >= 0) {
                launcher_state->selected_index = hit_index;
            }
        }
    }

    backend_schedule_all_outputs();
}

void launcher_handle_pointer_button(const Output *output, float64 x, float64 y, u32 button_code, bool pressed) {
    if (!launcher_state->open || output == NULL) return;
    if (button_code != BTN_LEFT) return;

    if (!pressed) {
        if (launcher_state->scrollbar_dragging) {
            launcher_state->scrollbar_dragging = false;
            backend_schedule_all_outputs();
        }

        return;
    }

    Launcher_Layout layout = launcher_compute_layout(output);

    if (!rectangle_integer_contains_point(layout.modal_rectangle, (int)x, (int)y)) {
        launcher_close();
        return;
    }

    if (launcher_get_maximum_scroll_offset(&layout) > 0.0f &&
        rectangle_integer_contains_point(launcher_get_scrollbar_hit_rectangle(&layout), (int)x, (int)y)) {
        Rectangle_Float thumb_rectangle = { 0 };

        if (launcher_get_scrollbar_thumb_rectangle(&layout, &thumb_rectangle)) {
            launcher_state->scrollbar_dragging = true;

            if (y >= (float64)thumb_rectangle.y && y <= (float64)(thumb_rectangle.y + thumb_rectangle.height)) {
                launcher_state->scrollbar_drag_grab_offset_y = (float32)y - thumb_rectangle.y;
            } else {
                launcher_state->scrollbar_drag_grab_offset_y = thumb_rectangle.height * 0.5f;
                launcher_set_scroll_from_scrollbar_pointer_y(&layout, y, launcher_state->scrollbar_drag_grab_offset_y);
            }

            backend_schedule_all_outputs();
        }

        return;
    }

    int hit_index = launcher_hit_test_tile(&layout, (int)x, (int)y);

    if (hit_index >= 0 && hit_index < launcher_state->filtered_matches.count) {
        launcher_launch_application_index(launcher_state->filtered_matches.data[hit_index].application_index);
    }
}

void launcher_handle_pointer_axis(const Output *output, bool horizontal, float64 delta_value) {
    if (!launcher_state->open || horizontal || output == NULL) return;

    Launcher_Layout layout = launcher_compute_layout(output);

    if (delta_value == 0.0) return;

    launcher_state->scrollbar_dragging     = false;
    launcher_state->target_scroll_offset_y += (float32)delta_value * LAUNCHER_SCROLL_PIXELS_PER_AXIS_UNIT;
    launcher_clamp_scroll_offsets(&layout);
    backend_schedule_all_outputs();
}

static Color_Rgba launcher_badge_color_for_name(const char *name) {
    static const u32 palette[] = {
        0x3B5998FF,
        0x2E7D6BFF,
        0x7C4D8BFF,
        0xA65E3EFF,
        0x3D6E8EFF,
        0x8E4A5BFF,
        0x4A7745FF,
        0x5A647AFF,
    };

    u32 hash = 2166136261U;

    for (int i = 0; name[i] != '\0'; i++) {
        hash ^= (u32)(u8)name[i];
        hash *= 16777619U;
    }

    return color_rgba_from_hex_u32(palette[hash % (sizeof(palette) / sizeof(palette[0]))]);
}

static void launcher_emit_highlighted_label(Scene_Command_Buffer *output_buffer, const Bar_Font_Atlas *atlas, const char *label, const Fuzzy_Match_Positions *positions, float32 origin_x, int baseline_y, Color_Rgba normal_color, Color_Rgba highlight_color) {
    if (label == NULL || label[0] == '\0') return;

    if (atlas == NULL || !atlas->loaded_truetype || !atlas->texture.valid) {
        bar_emit_text_at_baseline(output_buffer, atlas, label, origin_x, baseline_y, 1.5f, normal_color);
        return;
    }

    int cursor_x = (int)(origin_x + 0.5f);

    for (int i = 0; label[i] != '\0'; i++) {
        unsigned char character = (unsigned char)label[i];

        if (character >= 128 || !atlas->glyphs[character].valid) continue;

        const Bar_Glyph_Metrics *metrics = &atlas->glyphs[character];
        Color_Rgba glyph_color           = fuzzy_match_positions_contains(positions, i) ? highlight_color : normal_color;

        if (metrics->width > 0 && metrics->height > 0) {
            scene_push_command(output_buffer, (Scene_Command) {
                .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
                .rectangle        = {
                    .x      = (float32)(cursor_x + metrics->bearing_x),
                    .y      = (float32)(baseline_y - metrics->bearing_y),
                    .width  = (float32)metrics->width,
                    .height = (float32)metrics->height,
                },
                .source_rectangle = metrics->uv_rectangle,
                .color            = glyph_color,
                .opacity          = 1.0f,
                .has_tint         = true,
                .texture          = atlas->texture,
            });
        }

        cursor_x += metrics->advance_x;
    }
}

static void launcher_truncate_label_to_width(const Bar_Font_Atlas *atlas, const char *source, float32 maximum_width, char *output, int output_capacity) {
    if (output == NULL || output_capacity <= 0) return;

    output[0] = '\0';

    if (source == NULL || source[0] == '\0') return;

    int source_length = (int)strlen(source);

    if (bar_measure_text_width(atlas, source, 1.5f) <= maximum_width) {
        int copy_length = MIN(source_length, output_capacity - 1);
        memcpy(output, source, (size_t)copy_length);
        output[copy_length] = '\0';
        return;
    }

    int limit = MIN(source_length, output_capacity - 4);

    for (int length = limit; length >= 1; length--) {
        if (((u8)source[length] & 0xC0) == 0x80) continue;

        memcpy(output, source, (size_t)length);
        memcpy(output + length, "...", 4);

        if (bar_measure_text_width(atlas, output, 1.5f) <= maximum_width) {
            return;
        }
    }

    snprintf(output, (size_t)output_capacity, "...");
}

void launcher_emit_to_scene(Output *output, Scene_Command_Buffer *output_buffer) {
    if (!launcher_state->open || output == NULL) return;

    Launcher_Layout layout       = launcher_compute_layout(output);
    Bar_Font_Atlas *ui_atlas     = bar_font_atlas_ensure_loaded();
    Bar_Font_Atlas *monogram_atlas = launcher_monogram_font_atlas_ensure_loaded();

    Color_Rgba dim_backdrop      = color_rgba_from_hex_u32(0x0B0D12B8);
    Color_Rgba modal_border      = color_rgba_from_hex_u32(0x3B4252FF);
    Color_Rgba modal_fill        = color_rgba_from_hex_u32(0x161922FF);
    Color_Rgba search_fill       = color_rgba_from_hex_u32(0x1F2430FF);
    Color_Rgba accent_color      = color_rgba_from_hex_u32(0x7AA2F7FF);
    Color_Rgba text_color        = color_rgba_from_hex_u32(0xE5E9F0FF);
    Color_Rgba muted_color       = color_rgba_from_hex_u32(0x6C7689FF);
    Color_Rgba tile_hover_fill   = color_rgba_from_hex_u32(0x232938FF);
    Color_Rgba tile_selected_fill = color_rgba_from_hex_u32(0x28324AFF);

    launcher_clamp_scroll_offsets(&layout);

    /* Dimmed backdrop behind modal. */
    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = { 0.0f, 0.0f, (float32)output->width, (float32)output->height },
        .color     = dim_backdrop,
        .opacity   = 1.0f,
    });

    /* Modal container border + background. */
    Rectangle_Float outer_modal = rectangle_float_from_integer(layout.modal_rectangle);
    Rectangle_Float inner_modal = rectangle_float_inset(outer_modal, 1.5f);

    scene_push_command(output_buffer, (Scene_Command) {
        .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle     = outer_modal,
        .color         = modal_border,
        .opacity       = 1.0f,
        .corner_radius = 12.0f,
    });

    scene_push_command(output_buffer, (Scene_Command) {
        .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle     = inner_modal,
        .color         = modal_fill,
        .opacity       = 1.0f,
        .corner_radius = 10.0f,
    });

    /* Search box border + background. */
    Rectangle_Float outer_search = rectangle_float_from_integer(layout.search_box_rectangle);
    Rectangle_Float inner_search = rectangle_float_inset(outer_search, 1.5f);

    scene_push_command(output_buffer, (Scene_Command) {
        .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle     = outer_search,
        .color         = accent_color,
        .opacity       = 1.0f,
        .corner_radius = 8.0f,
    });

    scene_push_command(output_buffer, (Scene_Command) {
        .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle     = inner_search,
        .color         = search_fill,
        .opacity       = 1.0f,
        .corner_radius = 6.0f,
    });

    char count_buffer[32];
    snprintf(count_buffer, sizeof(count_buffer), "%d / %d", launcher_state->filtered_matches.count, launcher_state->applications.count);

    float32 count_width    = bar_measure_text_width(ui_atlas, count_buffer, 1.5f);
    int search_baseline_y  = layout.search_box_rectangle.y + (layout.search_box_rectangle.height + (ui_atlas != NULL && ui_atlas->loaded_truetype ? ui_atlas->cap_height : 10)) / 2;
    float32 count_origin_x = outer_search.x + outer_search.width - 14.0f - count_width;

    bar_emit_text_at_baseline(output_buffer, ui_atlas, count_buffer, count_origin_x, search_baseline_y, 1.5f, muted_color);

    Rectangle_Float search_clip = {
        .x      = inner_search.x + 12.0f,
        .y      = inner_search.y + 2.0f,
        .width  = MAX(40.0f, (count_origin_x - 12.0f) - (inner_search.x + 12.0f)),
        .height = inner_search.height - 4.0f,
    };

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_PUSH_CLIP,
        .rectangle = search_clip,
    });

    char prefix_buffer[256];
    int prefix_length = clamp_integer(launcher_state->search_cursor_byte_index, 0, launcher_state->search_query_length);
    memcpy(prefix_buffer, launcher_state->search_query, (size_t)prefix_length);
    prefix_buffer[prefix_length] = '\0';

    float32 prefix_width = bar_measure_text_width(ui_atlas, prefix_buffer, 1.5f);
    float32 scroll_x     = 0.0f;

    if (prefix_width > search_clip.width - 6.0f) {
        scroll_x = prefix_width - (search_clip.width - 6.0f);
    }

    float32 text_origin_x = search_clip.x - scroll_x;

    if (launcher_state->search_query_length > 0) {
        bar_emit_text_at_baseline(output_buffer, ui_atlas, launcher_state->search_query, text_origin_x, search_baseline_y, 1.5f, text_color);
    } else {
        bar_emit_text_at_baseline(output_buffer, ui_atlas, "Search applications...", search_clip.x, search_baseline_y, 1.5f, muted_color);
    }

    if (launcher_state->cursor_visible) {
        float32 caret_x = search_clip.x + prefix_width - scroll_x;
        float32 caret_y = (float32)layout.search_box_rectangle.y + (float32)layout.search_box_rectangle.height * 0.5f - 10.0f;

        scene_push_command(output_buffer, (Scene_Command) {
            .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle     = {
                .x      = caret_x,
                .y      = caret_y,
                .width  = 2.0f,
                .height = 20.0f,
            },
            .color         = accent_color,
            .opacity       = 1.0f,
            .corner_radius = 1.0f,
        });
    }

    scene_push_command(output_buffer, (Scene_Command) {
        .kind = SCENE_COMMAND_POP_CLIP,
    });

    /* Separator line below search box. */
    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = {
            .x      = (float32)layout.search_box_rectangle.x,
            .y      = (float32)layout.separator_y,
            .width  = (float32)layout.search_box_rectangle.width,
            .height = 1.0f,
        },
        .color     = modal_border,
        .opacity   = 1.0f,
    });

    /* Clipped application grid viewport. */
    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_PUSH_CLIP,
        .rectangle = rectangle_float_from_integer(layout.grid_rectangle),
    });

    if (launcher_state->filtered_matches.count == 0) {
        const char *empty_message = "No matching applications";
        float32 empty_width       = bar_measure_text_width(ui_atlas, empty_message, 1.5f);
        float32 empty_x           = (float32)layout.grid_rectangle.x + ((float32)layout.grid_rectangle.width - empty_width) * 0.5f;
        int empty_y               = layout.grid_rectangle.y + layout.grid_rectangle.height / 2;

        bar_emit_text_at_baseline(output_buffer, ui_atlas, empty_message, empty_x, empty_y, 1.5f, muted_color);
    } else {
        int row_stride        = layout.tile_height + layout.tile_gap;
        int first_visible_row = MAX(0, (int)(launcher_state->scroll_offset_y / (float32)row_stride));
        int last_visible_row  = (int)((launcher_state->scroll_offset_y + (float32)layout.grid_rectangle.height) / (float32)row_stride);
        int start_index       = first_visible_row * layout.column_count;
        int end_index         = MIN(launcher_state->filtered_matches.count, (last_visible_row + 1) * layout.column_count);

        for (int i = start_index; i < end_index; i++) {
            const Launcher_Match *match       = &launcher_state->filtered_matches.data[i];
            Launcher_Application *application = &launcher_state->applications.data[match->application_index];
            Rectangle_Integer tile_integer    = launcher_get_tile_rectangle(&layout, i);
            Rectangle_Float tile              = rectangle_float_from_integer(tile_integer);
            bool is_selected                  = (i == launcher_state->selected_index);
            bool is_hovered                   = (i == launcher_state->hovered_index);

            if (is_selected) {
                scene_push_command(output_buffer, (Scene_Command) {
                    .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                    .rectangle     = tile,
                    .color         = accent_color,
                    .opacity       = 1.0f,
                    .corner_radius = 10.0f,
                });
                scene_push_command(output_buffer, (Scene_Command) {
                    .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                    .rectangle     = rectangle_float_inset(tile, 1.5f),
                    .color         = tile_selected_fill,
                    .opacity       = 1.0f,
                    .corner_radius = 8.5f,
                });
            } else if (is_hovered) {
                scene_push_command(output_buffer, (Scene_Command) {
                    .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                    .rectangle     = tile,
                    .color         = tile_hover_fill,
                    .opacity       = 1.0f,
                    .corner_radius = 10.0f,
                });
            }

            launcher_ensure_application_icon_loaded(application);

            float32 icon_x = tile.x + (tile.width - (float32)LAUNCHER_ICON_SIZE) * 0.5f;
            float32 icon_y = tile.y + 18.0f;

            if (application->icon_texture.valid) {
                scene_push_command(output_buffer, (Scene_Command) {
                    .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
                    .rectangle        = {
                        .x      = icon_x,
                        .y      = icon_y,
                        .width  = (float32)LAUNCHER_ICON_SIZE,
                        .height = (float32)LAUNCHER_ICON_SIZE,
                    },
                    .source_rectangle = { 0.0f, 0.0f, 1.0f, 1.0f },
                    .opacity          = 1.0f,
                    .texture          = application->icon_texture,
                });
            } else {
                scene_push_command(output_buffer, (Scene_Command) {
                    .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
                    .rectangle     = {
                        .x      = icon_x,
                        .y      = icon_y,
                        .width  = (float32)LAUNCHER_ICON_SIZE,
                        .height = (float32)LAUNCHER_ICON_SIZE,
                    },
                    .color         = launcher_badge_color_for_name(application->name),
                    .opacity       = 1.0f,
                    .corner_radius = 10.0f,
                });

                char monogram[2] = { launcher_ascii_to_upper(application->name[0]), '\0' };

                if ((u8)monogram[0] >= 33 && (u8)monogram[0] <= 126) {
                    float32 monogram_width = bar_measure_text_width(monogram_atlas, monogram, 3.0f);
                    float32 monogram_x     = icon_x + ((float32)LAUNCHER_ICON_SIZE - monogram_width) * 0.5f;
                    int monogram_baseline  = (int)(icon_y + ((float32)LAUNCHER_ICON_SIZE + (float32)(monogram_atlas != NULL && monogram_atlas->loaded_truetype ? monogram_atlas->cap_height : 18)) * 0.5f);

                    bar_emit_text_at_baseline(output_buffer, monogram_atlas, monogram, monogram_x, monogram_baseline, 3.0f, text_color);
                }
            }

            char truncated_label[128];
            launcher_truncate_label_to_width(ui_atlas, application->name, tile.width - 16.0f, truncated_label, (int)sizeof(truncated_label));

            float32 label_width = bar_measure_text_width(ui_atlas, truncated_label, 1.5f);
            float32 label_x     = tile.x + (tile.width - label_width) * 0.5f;
            int label_baseline  = (int)(icon_y + (float32)LAUNCHER_ICON_SIZE + 24.0f);

            launcher_emit_highlighted_label(output_buffer, ui_atlas, truncated_label, &match->name_match_positions, label_x, label_baseline, text_color, accent_color);
        }
    }

    scene_push_command(output_buffer, (Scene_Command) {
        .kind = SCENE_COMMAND_POP_CLIP,
    });

    /* Scrollbar when results exceed visible height. */
    Rectangle_Float thumb_rectangle = { 0 };

    if (launcher_get_scrollbar_thumb_rectangle(&layout, &thumb_rectangle)) {
        Color_Rgba thumb_color = launcher_state->scrollbar_dragging
            ? accent_color
            : (launcher_state->scrollbar_hovered ? color_rgba_from_hex_u32(0x6C7A96FF) : color_rgba_from_hex_u32(0x4C566AFF));

        scene_push_command(output_buffer, (Scene_Command) {
            .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle     = rectangle_float_from_integer(layout.scrollbar_track_rectangle),
            .color         = color_rgba_from_hex_u32(0x1F2430FF),
            .opacity       = 1.0f,
            .corner_radius = 4.0f,
        });

        scene_push_command(output_buffer, (Scene_Command) {
            .kind          = SCENE_COMMAND_SOLID_RECTANGLE,
            .rectangle     = thumb_rectangle,
            .color         = thumb_color,
            .opacity       = 1.0f,
            .corner_radius = 4.0f,
        });
    }
}
