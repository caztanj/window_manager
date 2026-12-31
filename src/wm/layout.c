int layout_get_effective_bar_height(const Output *output) {
    if (output == NULL || settings.bar_height <= 0) return 0;

    return clamp_integer(settings.bar_height, 0, MAX(0, output->height - 1));
}

Rectangle_Integer layout_get_usable_work_area(const Output *output) {
    if (output == NULL) {
        return (Rectangle_Integer) { 0, 0, 1, 1 };
    }

    int bar_height = layout_get_effective_bar_height(output);

    return (Rectangle_Integer) {
        .x      = 0,
        .y      = bar_height,
        .width  = MAX(1, output->width),
        .height = MAX(1, output->height - bar_height),
    };
}

static void layout_apply_window_geometry(Managed_Window *window, Rectangle_Integer slot_geometry) {
    window->logical_geometry = slot_geometry;

    if (!window->has_visual_geometry_initialized) {
        window->visual_geometry                 = rectangle_float_from_integer(slot_geometry);
        window->has_visual_geometry_initialized = true;
    }

    bool activated = (window->id == window_state->focused_window_id);
    window_send_configure(window, activated, false);

    if (window->toplevel != NULL) {
        wayland_xdg_reconstrain_reactive_popups_for_toplevel(window->toplevel);
    }
}

void layout_arrange_workspace(Output *output, int workspace_index) {
    if (output == NULL) return;

    int clamped_index    = clamp_integer(workspace_index, 0, settings.workspace_count - 1);
    Workspace *workspace = &window_state->workspaces[clamped_index];

    Rectangle_Integer work_area = layout_get_usable_work_area(output);

    Array_Window_Pointer tiled_windows = array_window_pointer_new_with_allocator(temporary_allocator);

    for (int i = 0; i < window_state->windows.count; i++) {
        Managed_Window *window = window_state->windows.data[i];

        if (!window->mapped || window->workspace_index != clamped_index) continue;

        if (window->mode == WINDOW_MODE_FULLSCREEN) {
            Output *target_output = (window->fullscreen_output != NULL) ? window->fullscreen_output : output;
            Rectangle_Integer output_rectangle = {
                .x      = 0,
                .y      = 0,
                .width  = MAX(1, target_output->width),
                .height = MAX(1, target_output->height),
            };

            layout_apply_window_geometry(window, output_rectangle);
        } else if (window->mode == WINDOW_MODE_MAXIMIZED) {
            layout_apply_window_geometry(window, work_area);
        } else if (window->mode == WINDOW_MODE_FLOATING) {
            if (!window->floating_geometry_initialized) {
                int default_width  = MAX(200, (work_area.width * 2) / 3);
                int default_height = MAX(150, (work_area.height * 2) / 3);

                window->saved_floating_geometry = (Rectangle_Integer) {
                    .x      = work_area.x + (work_area.width - default_width) / 2,
                    .y      = work_area.y + (work_area.height - default_height) / 2,
                    .width  = default_width,
                    .height = default_height,
                };
                window->floating_geometry_initialized = true;
            }

            Rectangle_Integer floating = window->saved_floating_geometry;

            window_clamp_floating_size(window, floating.width, floating.height, &floating.width, &floating.height);
            floating.width  = clamp_integer(floating.width, 64, work_area.width);
            floating.height = clamp_integer(floating.height, 64, work_area.height);

            if (window != wayland_toplevel_drag_get_active_window()) {
                floating.x = clamp_integer(floating.x, work_area.x, work_area.x + work_area.width - floating.width);
                floating.y = clamp_integer(floating.y, work_area.y, work_area.y + work_area.height - floating.height);
            }

            window->saved_floating_geometry = floating;
            layout_apply_window_geometry(window, floating);
        } else {
            array_window_pointer_add(&tiled_windows, window);
        }
    }

    int tiled_count = tiled_windows.count;

    if (tiled_count == 0) return;

    int outer_gap = settings.outer_gap;
    int inner_gap = settings.inner_gap;

    Rectangle_Integer usable = {
        .x      = work_area.x + outer_gap,
        .y      = work_area.y + outer_gap,
        .width  = MAX(1, work_area.width - outer_gap * 2),
        .height = MAX(1, work_area.height - outer_gap * 2),
    };

    if (tiled_count == 1) {
        layout_apply_window_geometry(tiled_windows.data[0], usable);
        return;
    }

    int available_width = MAX(2, usable.width - inner_gap);
    int master_width    = clamp_integer((int)((float32)available_width * workspace->master_ratio + 0.5f), 1, available_width - 1);
    int stack_width     = available_width - master_width;

    Rectangle_Integer master_rectangle = {
        .x      = usable.x,
        .y      = usable.y,
        .width  = master_width,
        .height = usable.height,
    };

    layout_apply_window_geometry(tiled_windows.data[0], master_rectangle);

    int stack_count            = tiled_count - 1;
    int total_stack_gaps       = inner_gap * (stack_count - 1);
    int available_stack_height = MAX(stack_count, usable.height - total_stack_gaps);
    int base_stack_height      = available_stack_height / stack_count;
    int remainder_height       = available_stack_height % stack_count;
    int current_y              = usable.y;

    for (int i = 0; i < stack_count; i++) {
        int pane_height = base_stack_height + (i < remainder_height ? 1 : 0);

        Rectangle_Integer stack_rectangle = {
            .x      = usable.x + master_width + inner_gap,
            .y      = current_y,
            .width  = stack_width,
            .height = pane_height,
        };

        layout_apply_window_geometry(tiled_windows.data[i + 1], stack_rectangle);
        current_y += pane_height + inner_gap;
    }
}

void layout_arrange_all_outputs(void) {
    Output *output = backend_get_primary_output();

    if (output == NULL) return;

    for (int i = 0; i < settings.workspace_count; i++) {
        layout_arrange_workspace(output, i);
    }
}
