#define WAYLAND_CURSOR_SHAPE_SLOT_COUNT 37
#define WAYLAND_CURSOR_SHAPE_DEFAULT_SIZE 24
#define WAYLAND_CURSOR_SHAPE_MINIMUM_SIZE 12
#define WAYLAND_CURSOR_SHAPE_MAXIMUM_SIZE 96
#define WAYLAND_CURSOR_SHAPE_MAXIMUM_IMAGE_DIMENSION 256
#define WAYLAND_CURSOR_SHAPE_FALLBACK_DIMENSION 24

#define WAYLAND_XCURSOR_MAGIC 0x72756358U
#define WAYLAND_XCURSOR_IMAGE_TYPE 0xFFFD0002U

typedef struct wayland_cursor_shape_slot {
    bool loaded;
    u8 *pixels_argb8888;
    int pixel_width;
    int pixel_height;
    int pixel_hotspot_x;
    int pixel_hotspot_y;
    int logical_width;
    int logical_height;
    int logical_hotspot_x;
    int logical_hotspot_y;
    Renderer_Texture texture;
    bool texture_attempted;
} Wayland_Cursor_Shape_Slot;

typedef struct wayland_cursor_shape_cache {
    u32 cached_scale_120;
    int base_size;
    Wayland_Cursor_Shape_Slot slots[WAYLAND_CURSOR_SHAPE_SLOT_COUNT];
} Wayland_Cursor_Shape_Cache;

static Wayland_Cursor_Shape_Cache *wayland_cursor_shape_get_cache(void) {
    if (wayland_state == NULL) return NULL;

    return (Wayland_Cursor_Shape_Cache *)wayland_state->cursor_shape_cache;
}

static void wayland_cursor_shape_clear_slot(Wayland_Cursor_Shape_Slot *slot) {
    if (slot == NULL) return;

    renderer_destroy_texture(&slot->texture);

    if (slot->pixels_argb8888 != NULL) {
        memory_free(default_allocator, slot->pixels_argb8888);
        slot->pixels_argb8888 = NULL;
    }

    *slot = (Wayland_Cursor_Shape_Slot) { 0 };
}

static void wayland_cursor_shape_clear_cache_slots(Wayland_Cursor_Shape_Cache *cache) {
    if (cache == NULL) return;

    for (int i = 0; i < WAYLAND_CURSOR_SHAPE_SLOT_COUNT; i++) {
        wayland_cursor_shape_clear_slot(&cache->slots[i]);
    }
}

static int wayland_cursor_shape_read_base_size(void) {
    const char *size_environment = getenv("XCURSOR_SIZE");

    if (size_environment == NULL || size_environment[0] == '\0') {
        return WAYLAND_CURSOR_SHAPE_DEFAULT_SIZE;
    }

    char *end_pointer = NULL;
    long parsed_size  = strtol(size_environment, &end_pointer, 10);

    if (end_pointer == size_environment || *end_pointer != '\0' || parsed_size <= 0) {
        return WAYLAND_CURSOR_SHAPE_DEFAULT_SIZE;
    }

    return clamp_integer((int)parsed_size, WAYLAND_CURSOR_SHAPE_MINIMUM_SIZE, WAYLAND_CURSOR_SHAPE_MAXIMUM_SIZE);
}

static u32 wayland_cursor_shape_read_little_endian_u32(const u8 *bytes) {
    return (u32)bytes[0] |
           ((u32)bytes[1] << 8) |
           ((u32)bytes[2] << 16) |
           ((u32)bytes[3] << 24);
}

static bool wayland_cursor_shape_read_file_exact(FILE *stream, s64 offset, void *destination, size_t byte_count) {
    if (fseek(stream, (long)offset, SEEK_SET) != 0) return false;

    return fread(destination, 1, byte_count, stream) == byte_count;
}

static bool wayland_cursor_shape_load_xcursor_file(const char *file_path, int target_pixel_size, Wayland_Cursor_Shape_Slot *output_slot) {
    FILE *stream = fopen(file_path, "rb");

    if (stream == NULL) return false;

    u8 header_bytes[16];

    if (!wayland_cursor_shape_read_file_exact(stream, 0, header_bytes, sizeof(header_bytes))) {
        fclose(stream);
        return false;
    }

    u32 magic       = wayland_cursor_shape_read_little_endian_u32(header_bytes + 0);
    u32 header_size = wayland_cursor_shape_read_little_endian_u32(header_bytes + 4);
    u32 entry_count = wayland_cursor_shape_read_little_endian_u32(header_bytes + 12);

    if (magic != WAYLAND_XCURSOR_MAGIC || header_size < 16 || entry_count == 0 || entry_count > 4096) {
        fclose(stream);
        return false;
    }

    u32 best_position = 0;
    int best_distance = 1000000;
    bool found_image  = false;

    for (u32 i = 0; i < entry_count; i++) {
        u8 entry_bytes[12];
        s64 entry_offset = (s64)header_size + (s64)i * 12;

        if (!wayland_cursor_shape_read_file_exact(stream, entry_offset, entry_bytes, sizeof(entry_bytes))) {
            break;
        }

        u32 chunk_type     = wayland_cursor_shape_read_little_endian_u32(entry_bytes + 0);
        u32 chunk_subtype  = wayland_cursor_shape_read_little_endian_u32(entry_bytes + 4);
        u32 chunk_position = wayland_cursor_shape_read_little_endian_u32(entry_bytes + 8);

        if (chunk_type != WAYLAND_XCURSOR_IMAGE_TYPE) continue;

        int distance = abs((int)chunk_subtype - target_pixel_size);

        if (!found_image || distance < best_distance) {
            found_image   = true;
            best_distance = distance;
            best_position = chunk_position;
        }
    }

    if (!found_image) {
        fclose(stream);
        return false;
    }

    u8 image_header_bytes[36];

    if (!wayland_cursor_shape_read_file_exact(stream, (s64)best_position, image_header_bytes, sizeof(image_header_bytes))) {
        fclose(stream);
        return false;
    }

    u32 image_header_size = wayland_cursor_shape_read_little_endian_u32(image_header_bytes + 0);
    u32 image_type        = wayland_cursor_shape_read_little_endian_u32(image_header_bytes + 4);
    u32 image_width       = wayland_cursor_shape_read_little_endian_u32(image_header_bytes + 16);
    u32 image_height      = wayland_cursor_shape_read_little_endian_u32(image_header_bytes + 20);
    u32 hotspot_x         = wayland_cursor_shape_read_little_endian_u32(image_header_bytes + 24);
    u32 hotspot_y         = wayland_cursor_shape_read_little_endian_u32(image_header_bytes + 28);

    if (image_type != WAYLAND_XCURSOR_IMAGE_TYPE ||
        image_header_size < 36 ||
        image_width == 0 || image_height == 0 ||
        image_width > WAYLAND_CURSOR_SHAPE_MAXIMUM_IMAGE_DIMENSION ||
        image_height > WAYLAND_CURSOR_SHAPE_MAXIMUM_IMAGE_DIMENSION) {
        fclose(stream);
        return false;
    }

    size_t pixel_byte_count = (size_t)image_width * (size_t)image_height * 4;
    u8 *pixels              = memory_allocate_uninitialized(default_allocator, (s64)pixel_byte_count);

    if (!wayland_cursor_shape_read_file_exact(stream, (s64)best_position + (s64)image_header_size, pixels, pixel_byte_count)) {
        memory_free(default_allocator, pixels);
        fclose(stream);
        return false;
    }

    fclose(stream);

    output_slot->pixels_argb8888  = pixels;
    output_slot->pixel_width      = (int)image_width;
    output_slot->pixel_height     = (int)image_height;
    output_slot->pixel_hotspot_x  = clamp_integer((int)hotspot_x, 0, (int)image_width - 1);
    output_slot->pixel_hotspot_y  = clamp_integer((int)hotspot_y, 0, (int)image_height - 1);
    output_slot->loaded           = true;
    return true;
}

static bool wayland_cursor_shape_read_theme_inherits(const char *theme_directory, char *output_inherits, size_t output_capacity) {
    char index_path[640];
    int index_path_length = snprintf(index_path, sizeof(index_path), "%s/index.theme", theme_directory);

    if (index_path_length <= 0 || (size_t)index_path_length >= sizeof(index_path)) return false;

    FILE *stream = fopen(index_path, "r");

    if (stream == NULL) return false;

    char line_buffer[256];
    bool found = false;

    while (fgets(line_buffer, (int)sizeof(line_buffer), stream) != NULL) {
        if (strncmp(line_buffer, "Inherits=", 9) != 0) continue;

        char *value = line_buffer + 9;
        size_t length = strlen(value);

        while (length > 0 && (value[length - 1] == '\n' || value[length - 1] == '\r' || value[length - 1] == ' ' || value[length - 1] == '\t')) {
            value[--length] = '\0';
        }

        char *comma = strchr(value, ',');

        if (comma != NULL) {
            *comma = '\0';
        }

        if (value[0] != '\0') {
            size_t value_length = strlen(value);
            size_t copy_length  = MIN(value_length, output_capacity - 1);
            memcpy(output_inherits, value, copy_length);
            output_inherits[copy_length] = '\0';
            found = true;
            break;
        }
    }

    fclose(stream);
    return found;
}

static int wayland_cursor_shape_collect_search_directories(char directories[][256], int maximum_directories) {
    int count = 0;

    const char *cursor_path_environment = getenv("XCURSOR_PATH");

    if (cursor_path_environment != NULL && cursor_path_environment[0] != '\0') {
        const char *cursor = cursor_path_environment;

        while (*cursor != '\0' && count < maximum_directories) {
            const char *separator = strchr(cursor, ':');
            size_t length         = (separator != NULL) ? (size_t)(separator - cursor) : strlen(cursor);

            if (length > 0 && length < 256) {
                memcpy(directories[count], cursor, length);
                directories[count][length] = '\0';
                count += 1;
            }

            if (separator == NULL) break;
            cursor = separator + 1;
        }

        return count;
    }

    const char *home_directory = getenv("HOME");
    const char *data_home      = getenv("XDG_DATA_HOME");

    if (home_directory != NULL && home_directory[0] != '\0' && count < maximum_directories) {
        snprintf(directories[count++], 256, "%s/.icons", home_directory);
    }

    if (data_home != NULL && data_home[0] != '\0' && count < maximum_directories) {
        snprintf(directories[count++], 256, "%s/icons", data_home);
    } else if (home_directory != NULL && home_directory[0] != '\0' && count < maximum_directories) {
        snprintf(directories[count++], 256, "%s/.local/share/icons", home_directory);
    }

    static const char *const system_directories[] = {
        "/usr/share/icons",
        "/usr/local/share/icons",
        "/usr/X11R6/share/icons",
    };

    for (int i = 0; i < (int)(sizeof(system_directories) / sizeof(system_directories[0])) && count < maximum_directories; i++) {
        snprintf(directories[count++], 256, "%s", system_directories[i]);
    }

    return count;
}

static const char *const *wayland_cursor_shape_get_candidate_names(u32 shape, int *output_count) {
    static const char *const names_default[]       = { "default", "left_ptr" };
    static const char *const names_context_menu[]  = { "context-menu", "left_ptr" };
    static const char *const names_help[]          = { "help", "question_arrow", "left_ptr_help" };
    static const char *const names_pointer[]       = { "pointer", "hand2", "hand1" };
    static const char *const names_progress[]      = { "progress", "left_ptr_watch", "half-busy" };
    static const char *const names_wait[]          = { "wait", "watch" };
    static const char *const names_cell[]          = { "cell", "plus" };
    static const char *const names_crosshair[]     = { "crosshair", "tcross", "cross" };
    static const char *const names_text[]          = { "text", "xterm", "ibeam" };
    static const char *const names_vertical_text[] = { "vertical-text", "text", "xterm" };
    static const char *const names_alias[]         = { "alias", "link", "dnd-link" };
    static const char *const names_copy[]          = { "copy", "dnd-copy", "plus" };
    static const char *const names_move[]          = { "move", "fleur", "dnd-move" };
    static const char *const names_no_drop[]       = { "no-drop", "not-allowed", "crossed_circle" };
    static const char *const names_not_allowed[]   = { "not-allowed", "crossed_circle", "circle" };
    static const char *const names_grab[]          = { "grab", "openhand", "hand1" };
    static const char *const names_grabbing[]      = { "grabbing", "closedhand", "dnd-move" };
    static const char *const names_e_resize[]      = { "e-resize", "right_side", "sb_h_double_arrow" };
    static const char *const names_n_resize[]      = { "n-resize", "top_side", "sb_v_double_arrow" };
    static const char *const names_ne_resize[]     = { "ne-resize", "top_right_corner", "fd_double_arrow" };
    static const char *const names_nw_resize[]     = { "nw-resize", "top_left_corner", "bd_double_arrow" };
    static const char *const names_s_resize[]      = { "s-resize", "bottom_side", "sb_v_double_arrow" };
    static const char *const names_se_resize[]     = { "se-resize", "bottom_right_corner", "bd_double_arrow" };
    static const char *const names_sw_resize[]     = { "sw-resize", "bottom_left_corner", "fd_double_arrow" };
    static const char *const names_w_resize[]      = { "w-resize", "left_side", "sb_h_double_arrow" };
    static const char *const names_ew_resize[]     = { "ew-resize", "h_double_arrow", "sb_h_double_arrow" };
    static const char *const names_ns_resize[]     = { "ns-resize", "v_double_arrow", "sb_v_double_arrow" };
    static const char *const names_nesw_resize[]   = { "nesw-resize", "fd_double_arrow", "size_bdiag" };
    static const char *const names_nwse_resize[]   = { "nwse-resize", "bd_double_arrow", "size_fdiag" };
    static const char *const names_col_resize[]    = { "col-resize", "sb_h_double_arrow", "h_double_arrow" };
    static const char *const names_row_resize[]    = { "row-resize", "sb_v_double_arrow", "v_double_arrow" };
    static const char *const names_all_scroll[]    = { "all-scroll", "fleur", "move" };
    static const char *const names_zoom_in[]       = { "zoom-in", "plus" };
    static const char *const names_zoom_out[]      = { "zoom-out", "minus" };
    static const char *const names_dnd_ask[]       = { "dnd-ask", "question_arrow", "help" };
    static const char *const names_all_resize[]    = { "all-resize", "fleur", "move" };

    switch (shape) {
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT:       *output_count = 2; return names_default;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CONTEXT_MENU:  *output_count = 2; return names_context_menu;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_HELP:          *output_count = 3; return names_help;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER:       *output_count = 3; return names_pointer;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_PROGRESS:      *output_count = 3; return names_progress;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_WAIT:          *output_count = 2; return names_wait;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CELL:          *output_count = 2; return names_cell;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR:     *output_count = 3; return names_crosshair;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT:          *output_count = 3; return names_text;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_VERTICAL_TEXT: *output_count = 3; return names_vertical_text;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALIAS:         *output_count = 3; return names_alias;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COPY:          *output_count = 3; return names_copy;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE:          *output_count = 3; return names_move;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NO_DROP:       *output_count = 3; return names_no_drop;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED:   *output_count = 3; return names_not_allowed;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB:          *output_count = 3; return names_grab;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING:      *output_count = 3; return names_grabbing;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE:      *output_count = 3; return names_e_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE:      *output_count = 3; return names_n_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE:     *output_count = 3; return names_ne_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE:     *output_count = 3; return names_nw_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE:      *output_count = 3; return names_s_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE:     *output_count = 3; return names_se_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE:     *output_count = 3; return names_sw_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE:      *output_count = 3; return names_w_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE:     *output_count = 3; return names_ew_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE:     *output_count = 3; return names_ns_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE:   *output_count = 3; return names_nesw_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE:   *output_count = 3; return names_nwse_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COL_RESIZE:    *output_count = 3; return names_col_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ROW_RESIZE:    *output_count = 3; return names_row_resize;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_SCROLL:    *output_count = 3; return names_all_scroll;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_IN:       *output_count = 2; return names_zoom_in;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_OUT:      *output_count = 2; return names_zoom_out;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DND_ASK:       *output_count = 3; return names_dnd_ask;
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_RESIZE:    *output_count = 3; return names_all_resize;
        default:                                            *output_count = 2; return names_default;
    }
}

static bool wayland_cursor_shape_try_load_from_theme(u32 shape, int target_pixel_size, Wayland_Cursor_Shape_Slot *output_slot) {
    char directories[8][256];
    int directory_count = wayland_cursor_shape_collect_search_directories(directories, 8);

    int candidate_count                  = 0;
    const char *const *candidate_names   = wayland_cursor_shape_get_candidate_names(shape, &candidate_count);

    const char *initial_theme = getenv("XCURSOR_THEME");
    char current_theme[128];

    if (initial_theme != NULL && initial_theme[0] != '\0') {
        snprintf(current_theme, sizeof(current_theme), "%s", initial_theme);
    } else {
        snprintf(current_theme, sizeof(current_theme), "default");
    }

    bool tried_default = (strcmp(current_theme, "default") == 0);

    for (int depth = 0; depth < 5; depth++) {
        char next_theme[128] = "";
        bool has_next_theme  = false;

        for (int directory_index = 0; directory_index < directory_count; directory_index++) {
            char theme_directory[512];
            int theme_directory_length = snprintf(theme_directory, sizeof(theme_directory), "%.255s/%.127s", directories[directory_index], current_theme);

            if (theme_directory_length <= 0 || (size_t)theme_directory_length >= sizeof(theme_directory)) {
                continue;
            }

            for (int name_index = 0; name_index < candidate_count; name_index++) {
                char cursor_path[768];
                int cursor_path_length = snprintf(cursor_path, sizeof(cursor_path), "%s/cursors/%s", theme_directory, candidate_names[name_index]);

                if (cursor_path_length <= 0 || (size_t)cursor_path_length >= sizeof(cursor_path)) {
                    continue;
                }

                if (wayland_cursor_shape_load_xcursor_file(cursor_path, target_pixel_size, output_slot)) {
                    return true;
                }
            }

            if (!has_next_theme) {
                has_next_theme = wayland_cursor_shape_read_theme_inherits(theme_directory, next_theme, sizeof(next_theme));
            }
        }

        if (has_next_theme && strcmp(next_theme, current_theme) != 0) {
            snprintf(current_theme, sizeof(current_theme), "%s", next_theme);
            if (strcmp(current_theme, "default") == 0) tried_default = true;
            continue;
        }

        if (!tried_default) {
            snprintf(current_theme, sizeof(current_theme), "default");
            tried_default = true;
            continue;
        }

        break;
    }

    return false;
}

static void wayland_cursor_shape_plot_pixel(u8 *pixels, int width, int height, int x, int y, u8 red, u8 green, u8 blue, u8 alpha) {
    if (x < 0 || y < 0 || x >= width || y >= height) return;

    u8 *target = pixels + ((size_t)y * (size_t)width + (size_t)x) * 4;
    target[0]  = blue;
    target[1]  = green;
    target[2]  = red;
    target[3]  = alpha;
}

static void wayland_cursor_shape_fill_outlined_rectangle(u8 *pixels, int width, int height, int left, int top, int rectangle_width, int rectangle_height) {
    for (int y = top - 1; y <= top + rectangle_height; y++) {
        for (int x = left - 1; x <= left + rectangle_width; x++) {
            wayland_cursor_shape_plot_pixel(pixels, width, height, x, y, 0, 0, 0, 235);
        }
    }

    for (int y = top; y < top + rectangle_height; y++) {
        for (int x = left; x < left + rectangle_width; x++) {
            wayland_cursor_shape_plot_pixel(pixels, width, height, x, y, 255, 255, 255, 255);
        }
    }
}

static void wayland_cursor_shape_draw_outlined_line(u8 *pixels, int width, int height, int start_x, int start_y, int end_x, int end_y) {
    int delta_x = abs(end_x - start_x);
    int delta_y = abs(end_y - start_y);
    int step_x  = (start_x < end_x) ? 1 : -1;
    int step_y  = (start_y < end_y) ? 1 : -1;
    int error   = delta_x - delta_y;
    int x       = start_x;
    int y       = start_y;

    for (int pass = 0; pass < 2; pass++) {
        x     = start_x;
        y     = start_y;
        error = delta_x - delta_y;

        for (;;) {
            if (pass == 0) {
                for (int offset_y = -1; offset_y <= 1; offset_y++) {
                    for (int offset_x = -1; offset_x <= 1; offset_x++) {
                        wayland_cursor_shape_plot_pixel(pixels, width, height, x + offset_x, y + offset_y, 0, 0, 0, 235);
                    }
                }
            } else {
                wayland_cursor_shape_plot_pixel(pixels, width, height, x, y, 255, 255, 255, 255);
            }

            if (x == end_x && y == end_y) break;

            int doubled_error = error * 2;

            if (doubled_error > -delta_y) {
                error -= delta_y;
                x += step_x;
            }

            if (doubled_error < delta_x) {
                error += delta_x;
                y += step_y;
            }
        }
    }
}

static void wayland_cursor_shape_draw_arrow(u8 *pixels, int width, int height) {
    static const int row_widths[] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 6, 4, 3 };
    int row_count                 = (int)(sizeof(row_widths) / sizeof(row_widths[0]));

    for (int row = 0; row < row_count; row++) {
        for (int x = 1; x <= row_widths[row] + 2; x++) {
            wayland_cursor_shape_plot_pixel(pixels, width, height, x, row + 1, 0, 0, 0, 235);
        }
    }

    for (int row = 1; row < row_count - 1; row++) {
        for (int x = 2; x <= row_widths[row]; x++) {
            wayland_cursor_shape_plot_pixel(pixels, width, height, x, row + 1, 255, 255, 255, 255);
        }
    }
}

static void wayland_cursor_shape_build_fallback(u32 shape, Wayland_Cursor_Shape_Slot *output_slot) {
    int width     = WAYLAND_CURSOR_SHAPE_FALLBACK_DIMENSION;
    int height    = WAYLAND_CURSOR_SHAPE_FALLBACK_DIMENSION;
    size_t bytes  = (size_t)width * (size_t)height * 4;
    u8 *pixels    = memory_allocate(default_allocator, (s64)bytes);
    int hotspot_x = 2;
    int hotspot_y = 2;

    switch (shape) {
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 12, 20);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 9, 4, 15, 4);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 9, 20, 15, 20);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_VERTICAL_TEXT:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 20, 12);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 9, 4, 15);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 20, 9, 20, 15);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CELL:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 20, 12);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 12, 20);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COL_RESIZE:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 20, 12);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 7, 9);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 7, 15);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 20, 12, 17, 9);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 20, 12, 17, 15);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ROW_RESIZE:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 12, 20);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 9, 7);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 15, 7);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 20, 9, 17);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 20, 15, 17);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 6, 18, 18, 6);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 6, 18, 10, 18);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 6, 18, 6, 14);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 18, 6, 14, 6);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 18, 6, 18, 10);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 6, 6, 18, 18);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 6, 6, 10, 6);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 6, 6, 6, 10);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 18, 18, 14, 18);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 18, 18, 18, 14);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_SCROLL:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_RESIZE:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 20, 12);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 12, 20);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 7, 9);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 4, 12, 7, 15);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 20, 12, 17, 9);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 20, 12, 17, 15);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 9, 7);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 4, 15, 7);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 20, 9, 17);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 12, 20, 15, 17);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NO_DROP:
            hotspot_x = 12;
            hotspot_y = 12;
            for (int y = 4; y <= 20; y++) {
                for (int x = 4; x <= 20; x++) {
                    int delta_x = x - 12;
                    int delta_y = y - 12;
                    int distance_squared = delta_x * delta_x + delta_y * delta_y;

                    if (distance_squared >= 36 && distance_squared <= 64) {
                        wayland_cursor_shape_plot_pixel(pixels, width, height, x, y, 220, 50, 50, 255);
                    }
                }
            }
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 7, 17, 17, 7);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_WAIT:
            hotspot_x = 12;
            hotspot_y = 12;
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 7, 5, 17, 5);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 7, 19, 17, 19);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 8, 6, 16, 18);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 16, 6, 8, 18);
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_IN:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_OUT:
            hotspot_x = 10;
            hotspot_y = 10;
            wayland_cursor_shape_fill_outlined_rectangle(pixels, width, height, 6, 6, 9, 9);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 15, 15, 20, 20);
            wayland_cursor_shape_draw_outlined_line(pixels, width, height, 8, 10, 12, 10);
            if (shape == WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_IN) {
                wayland_cursor_shape_draw_outlined_line(pixels, width, height, 10, 8, 10, 12);
            }
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING:
            hotspot_x = 8;
            hotspot_y = 4;
            wayland_cursor_shape_fill_outlined_rectangle(pixels, width, height, 7, 9, 9, 9);
            if (shape == WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER) {
                wayland_cursor_shape_fill_outlined_rectangle(pixels, width, height, 7, 4, 2, 6);
            } else if (shape == WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB) {
                wayland_cursor_shape_fill_outlined_rectangle(pixels, width, height, 7, 5, 2, 4);
                wayland_cursor_shape_fill_outlined_rectangle(pixels, width, height, 10, 4, 2, 5);
                wayland_cursor_shape_fill_outlined_rectangle(pixels, width, height, 13, 5, 2, 4);
            }
            break;

        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_HELP:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CONTEXT_MENU:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_PROGRESS:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALIAS:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COPY:
        case WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DND_ASK:
            wayland_cursor_shape_draw_arrow(pixels, width, height);
            wayland_cursor_shape_fill_outlined_rectangle(pixels, width, height, 14, 14, 6, 6);
            break;

        default:
            wayland_cursor_shape_draw_arrow(pixels, width, height);
            break;
    }

    output_slot->pixels_argb8888 = pixels;
    output_slot->pixel_width     = width;
    output_slot->pixel_height    = height;
    output_slot->pixel_hotspot_x = hotspot_x;
    output_slot->pixel_hotspot_y = hotspot_y;
    output_slot->loaded          = true;
}

static Wayland_Cursor_Shape_Slot *wayland_cursor_shape_ensure_slot(u32 shape) {
    Wayland_Cursor_Shape_Cache *cache = wayland_cursor_shape_get_cache();

    if (cache == NULL || shape < WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT || shape > WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_RESIZE) {
        return NULL;
    }

    Output *primary_output = backend_get_primary_output();
    u32 scale_120          = backend_output_get_fractional_scale_120(primary_output);
    float32 scale          = (float32)scale_120 / 120.0f;

    if (cache->cached_scale_120 != scale_120) {
        wayland_cursor_shape_clear_cache_slots(cache);
        cache->cached_scale_120 = scale_120;
    }

    Wayland_Cursor_Shape_Slot *slot = &cache->slots[shape];

    if (!slot->loaded) {
        int target_pixel_size = MAX(WAYLAND_CURSOR_SHAPE_MINIMUM_SIZE, (int)((float32)cache->base_size * scale + 0.5f));

        if (!wayland_cursor_shape_try_load_from_theme(shape, target_pixel_size, slot)) {
            wayland_cursor_shape_build_fallback(shape, slot);
        }

        slot->logical_width     = MAX(1, (int)((float32)slot->pixel_width / scale + 0.5f));
        slot->logical_height    = MAX(1, (int)((float32)slot->pixel_height / scale + 0.5f));
        slot->logical_hotspot_x = (int)((float32)slot->pixel_hotspot_x / scale + 0.5f);
        slot->logical_hotspot_y = (int)((float32)slot->pixel_hotspot_y / scale + 0.5f);
    }

    if (!slot->texture.valid && !slot->texture_attempted && slot->pixels_argb8888 != NULL && active_renderer != NULL) {
        slot->texture_attempted = true;
        renderer_upload_shm_texture(&slot->texture,
                                    slot->pixels_argb8888,
                                    slot->pixel_width,
                                    slot->pixel_height,
                                    slot->pixel_width * 4,
                                    WL_SHM_FORMAT_ARGB8888);
    }

    return slot;
}

bool wayland_cursor_shape_get_capture_info(u32 shape, int *output_width, int *output_height, int *output_hotspot_x, int *output_hotspot_y) {
    Wayland_Cursor_Shape_Slot *slot = wayland_cursor_shape_ensure_slot(shape);

    if (slot == NULL || !slot->loaded) return false;

    if (output_width != NULL) *output_width = MAX(1, slot->logical_width);
    if (output_height != NULL) *output_height = MAX(1, slot->logical_height);
    if (output_hotspot_x != NULL) *output_hotspot_x = slot->logical_hotspot_x;
    if (output_hotspot_y != NULL) *output_hotspot_y = slot->logical_hotspot_y;
    return true;
}

void wayland_cursor_shape_emit_to_scene(Scene_Command_Buffer *output_buffer, u32 shape, float32 cursor_x, float32 cursor_y) {
    if (output_buffer == NULL) return;

    Wayland_Cursor_Shape_Slot *slot = wayland_cursor_shape_ensure_slot(shape);

    if (slot == NULL || !slot->loaded) return;

    float32 draw_x = cursor_x - (float32)slot->logical_hotspot_x;
    float32 draw_y = cursor_y - (float32)slot->logical_hotspot_y;

    if (slot->texture.valid) {
        scene_push_command(output_buffer, (Scene_Command) {
            .kind             = SCENE_COMMAND_SURFACE_TEXTURE,
            .rectangle        = {
                .x      = draw_x,
                .y      = draw_y,
                .width  = (float32)slot->logical_width,
                .height = (float32)slot->logical_height,
            },
            .source_rectangle = { 0.0f, 0.0f, 1.0f, 1.0f },
            .opacity          = 1.0f,
            .buffer_transform = WL_OUTPUT_TRANSFORM_NORMAL,
            .texture          = slot->texture,
        });
        return;
    }

    scene_push_command(output_buffer, (Scene_Command) {
        .kind      = SCENE_COMMAND_SOLID_RECTANGLE,
        .rectangle = {
            .x      = draw_x,
            .y      = draw_y,
            .width  = (float32)MAX(4, slot->logical_width / 2),
            .height = (float32)MAX(4, slot->logical_height / 2),
        },
        .color     = color_rgba_from_hex_u32(0xFFFFFFFF),
        .opacity   = 1.0f,
    });
}

static void wayland_cursor_shape_device_target_destroy_listener(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Cursor_Shape_Device *device = wl_container_of(listener, device, target_destroy_listener);

    if (device->has_target_destroy_listener) {
        wl_list_remove(&device->target_destroy_listener.link);
        device->has_target_destroy_listener = false;
    }

    device->target_resource = NULL;
    device->tablet_tool     = NULL;
    device->inert           = true;
}

static void wayland_cursor_shape_device_destroy_handler(struct wl_resource *resource) {
    Wayland_Cursor_Shape_Device *device = wl_resource_get_user_data(resource);

    if (device == NULL) return;

    if (device->has_target_destroy_listener) {
        wl_list_remove(&device->target_destroy_listener.link);
        device->has_target_destroy_listener = false;
    }

    wl_list_remove(&device->link);
    memory_free(default_allocator, device);
}

static void wayland_cursor_shape_device_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_cursor_shape_device_set_shape_request(struct wl_client *client, struct wl_resource *resource, uint32_t serial, uint32_t shape) {
    Wayland_Cursor_Shape_Device *device = wl_resource_get_user_data(resource);

    if (device == NULL) return;

    uint32_t version  = wl_resource_get_version(resource);
    u32 maximum_shape = (version >= 2U) ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ALL_RESIZE : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ZOOM_OUT;

    if (shape < WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT || shape > maximum_shape) {
        wl_resource_post_error(resource, WP_CURSOR_SHAPE_DEVICE_V1_ERROR_INVALID_SHAPE, "invalid cursor shape %u for version %u", shape, version);
        return;
    }

    if (device->inert) return;

    if (device->kind == WAYLAND_CURSOR_SHAPE_DEVICE_KIND_POINTER) {
        Wayland_Pointer_Client *pointer = (device->target_resource != NULL) ? wl_resource_get_user_data(device->target_resource) : NULL;

        if (pointer != NULL && pointer->is_transient_seat) return;

        if (!wayland_seat_pointer_serial_is_valid_for_client(client, serial)) return;

        if (lock_screen_is_locked() || (wayland_session_lock_is_locked() && !wayland_session_lock_is_lock_client(client))) {
            return;
        }

        wayland_state->cursor_surface   = NULL;
        wayland_state->cursor_hotspot_x = 0;
        wayland_state->cursor_hotspot_y = 0;
        wayland_state->has_cursor_shape = true;
        wayland_state->cursor_shape     = shape;

        wayland_image_copy_capture_handle_cursor_changed();
        backend_schedule_all_outputs();
        return;
    }

    if (device->kind == WAYLAND_CURSOR_SHAPE_DEVICE_KIND_TABLET_TOOL) {
        wayland_tablet_tool_apply_cursor_shape(client, device->tablet_tool, serial, shape);
    }
}

static const struct wp_cursor_shape_device_v1_interface wayland_cursor_shape_device_implementation = {
    .destroy   = wayland_cursor_shape_device_destroy_request,
    .set_shape = wayland_cursor_shape_device_set_shape_request,
};

static void wayland_cursor_shape_create_device(struct wl_client *client, struct wl_resource *manager_resource, uint32_t identifier, Wayland_Cursor_Shape_Device_Kind kind, struct wl_resource *target_resource, Wayland_Tablet_Tool *tablet_tool) {
    uint32_t version                    = wl_resource_get_version(manager_resource);
    struct wl_resource *device_resource = wl_resource_create(client, &wp_cursor_shape_device_v1_interface, version, identifier);

    if (device_resource == NULL) {
        wl_resource_post_no_memory(manager_resource);
        return;
    }

    Wayland_Cursor_Shape_Device *device = memory_allocate(default_allocator, sizeof(Wayland_Cursor_Shape_Device));
    device->resource                    = device_resource;
    device->kind                        = kind;
    device->target_resource             = target_resource;
    device->tablet_tool                 = tablet_tool;
    device->inert                       = (target_resource == NULL);

    if (target_resource != NULL) {
        device->target_destroy_listener.notify = wayland_cursor_shape_device_target_destroy_listener;
        wl_resource_add_destroy_listener(target_resource, &device->target_destroy_listener);
        device->has_target_destroy_listener = true;
    }

    wl_list_insert(&wayland_state->cursor_shape_devices, &device->link);
    wl_resource_set_implementation(device_resource, &wayland_cursor_shape_device_implementation, device, wayland_cursor_shape_device_destroy_handler);
}

static void wayland_cursor_shape_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_cursor_shape_manager_get_pointer_request(struct wl_client *client, struct wl_resource *resource, uint32_t identifier, struct wl_resource *pointer_resource) {
    wayland_cursor_shape_create_device(client, resource, identifier, WAYLAND_CURSOR_SHAPE_DEVICE_KIND_POINTER, pointer_resource, NULL);
}

static void wayland_cursor_shape_manager_get_tablet_tool_request(struct wl_client *client, struct wl_resource *resource, uint32_t identifier, struct wl_resource *tablet_tool_resource) {
    Wayland_Tablet_Tool *tool = NULL;

    if (tablet_tool_resource != NULL) {
        Wayland_Tablet_Tool_Resource *tool_resource = wl_resource_get_user_data(tablet_tool_resource);

        if (tool_resource != NULL && tool_resource->tool != NULL && !tool_resource->tool->removed) {
            tool = tool_resource->tool;
        }
    }

    wayland_cursor_shape_create_device(client, resource, identifier, WAYLAND_CURSOR_SHAPE_DEVICE_KIND_TABLET_TOOL, tablet_tool_resource, tool);
}

static const struct wp_cursor_shape_manager_v1_interface wayland_cursor_shape_manager_implementation = {
    .destroy            = wayland_cursor_shape_manager_destroy_request,
    .get_pointer        = wayland_cursor_shape_manager_get_pointer_request,
    .get_tablet_tool_v2 = wayland_cursor_shape_manager_get_tablet_tool_request,
};

static void wayland_cursor_shape_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 2U);
    struct wl_resource *resource = wl_resource_create(client, &wp_cursor_shape_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_cursor_shape_manager_implementation, NULL, NULL);
}

bool wayland_cursor_shape_initialize(void) {
    if (wayland_state->display == NULL) return false;

    Wayland_Cursor_Shape_Cache *cache = memory_allocate(default_allocator, sizeof(Wayland_Cursor_Shape_Cache));
    cache->base_size                  = wayland_cursor_shape_read_base_size();
    cache->cached_scale_120           = 0;
    wayland_state->cursor_shape_cache = cache;

    wayland_state->cursor_shape_manager_global = wl_global_create(wayland_state->display,
                                                                  &wp_cursor_shape_manager_v1_interface,
                                                                  2,
                                                                  NULL,
                                                                  wayland_cursor_shape_manager_bind);
    return wayland_state->cursor_shape_manager_global != NULL;
}

void wayland_cursor_shape_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->cursor_shape_manager_global != NULL) {
        wl_global_destroy(wayland_state->cursor_shape_manager_global);
        wayland_state->cursor_shape_manager_global = NULL;
    }

    Wayland_Cursor_Shape_Cache *cache = wayland_cursor_shape_get_cache();

    if (cache != NULL) {
        wayland_cursor_shape_clear_cache_slots(cache);
        memory_free(default_allocator, cache);
        wayland_state->cursor_shape_cache = NULL;
    }
}
