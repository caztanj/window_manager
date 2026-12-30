#include "core.c"

static const Display_Backend *const available_display_backends[] = {
#if defined(WINDOW_MANAGER_ENABLE_NESTED_WAYLAND_BACKEND)
    &nested_wayland_backend,
#endif
#if defined(WINDOW_MANAGER_ENABLE_DRM_KMS_BACKEND)
    &drm_kms_backend,
#endif
};

static const int available_display_backend_count = (int)(sizeof(available_display_backends) / sizeof(available_display_backends[0]));

static const Display_Backend *find_display_backend_by_name(const char *name) {
    if (name == NULL || name[0] == '\0') return NULL;

    for (int i = 0; i < available_display_backend_count; i++) {
        if (strcmp(available_display_backends[i]->name, name) == 0) {
            return available_display_backends[i];
        }
    }

    return NULL;
}

typedef enum {
    CLI_PARSE_CONTINUE = 0,
    CLI_PARSE_EXIT_OK,
    CLI_PARSE_EXIT_ERROR,
} Cli_Parse_Status;

typedef struct cli_options {
    const char *backend_name;
    Modifier_Choice modifier_choice;
    const char *terminal_command;
    const char *startup_command;
    float32 output_scale;
    bool has_output_scale;
} Cli_Options;

static int signal_handler_quit_callback(int signal_number, void *user_data) {
    UNUSED(signal_number);
    UNUSED(user_data);

    quit = true;
    return 0;
}

static void print_available_backends(FILE *stream) {
    if (available_display_backend_count == 0) {
        fprintf(stream, "none");
        return;
    }

    for (int i = 0; i < available_display_backend_count; i++) {
        if (i > 0) fprintf(stream, ", ");
        fprintf(stream, "%s", available_display_backends[i]->name);
    }
}

static void print_cli_usage(const char *program_name) {
    const char *display_name = (program_name != NULL && program_name[0] != '\0') ? program_name : "window_manager";

    printf("Usage: %s [options]\n\n", display_name);
    printf("Platform: %s (compiled backends: ", platform_get_operating_system_name());
    print_available_backends(stdout);
    printf(")\n\n");
    printf("Options:\n");
    printf("  -h, --help                Show this help message and exit\n");
    printf("  -v, --version             Show version information and exit\n");
    printf("  --backend <name>          Select display backend: auto");

    for (int i = 0; i < available_display_backend_count; i++) {
        printf("|%s", available_display_backends[i]->name);
    }

    printf(" (default: auto)\n");
    printf("  --mod super|alt           Override compositor modifier key\n");
    printf("  --terminal <command>      Override terminal command\n");
    printf("  --startup <command>       Spawn command after Wayland socket starts\n");
    printf("  --scale <factor>          Override output scale factor (0.5..4.0)\n\n");
    printf("Keybindings (Mod = Alt when nested, Super on DRM/KMS):\n");
    printf("  Mod + Return              Spawn terminal\n");
    printf("  Mod + Q                   Close focused window\n");
    printf("  Mod + Shift + L           Lock screen\n");
    printf("  Mod + D                   Toggle application launcher\n");
    printf("  Mod + Shift + E           Quit compositor\n");
    printf("  Mod + J / K               Focus next / previous window\n");
    printf("  Mod + Shift + J / K       Swap tiled window down / up\n");
    printf("  Mod + Shift + Return      Promote focused window to master\n");
    printf("  Mod + H / L               Shrink / grow master split ratio\n");
    printf("  Mod + Space               Toggle floating mode\n");
    printf("  Mod + F                   Toggle fullscreen\n");
    printf("  Mod + 1..9                Switch workspace\n");
    printf("  Mod + Shift + 1..9        Move focused window to workspace\n");
    printf("  Mod + Left/Right drag     Move / resize floating window\n");
    printf("  Ctrl + Alt + F1..F12      Switch virtual terminal (DRM/KMS)\n");
}

static Cli_Parse_Status parse_cli_arguments(int argc, char *argv[], Cli_Options *output_options) {
    const char *display_name = (argc > 0 && argv[0] != NULL && argv[0][0] != '\0') ? argv[0] : "window_manager";

    *output_options = (Cli_Options) {
        .backend_name = "auto",
    };

    for (int i = 1; i < argc; i++) {
        const char *argument = argv[i];

        if (argument == NULL) continue;

        if (strcmp(argument, "-h") == 0 || strcmp(argument, "--help") == 0) {
            print_cli_usage(display_name);
            return CLI_PARSE_EXIT_OK;
        }

        if (strcmp(argument, "-v") == 0 || strcmp(argument, "--version") == 0) {
            printf("window_manager version %s (%s)\n", WINDOW_MANAGER_VERSION, platform_get_operating_system_name());
            return CLI_PARSE_EXIT_OK;
        }

        if (strcmp(argument, "--backend") == 0 && i + 1 < argc) {
            const char *value = argv[++i];

            if (strcmp(value, "auto") != 0 && find_display_backend_by_name(value) == NULL) {
                fprintf(stderr, "Error: backend '%s' is not available in this build (available: ", value);
                print_available_backends(stderr);
                fprintf(stderr, ")\n");
                return CLI_PARSE_EXIT_ERROR;
            }

            output_options->backend_name = value;
            continue;
        }

        if (strcmp(argument, "--mod") == 0 && i + 1 < argc) {
            const char *value = argv[++i];

            if (strcmp(value, "super") == 0) {
                output_options->modifier_choice = MODIFIER_CHOICE_SUPER;
            } else if (strcmp(value, "alt") == 0) {
                output_options->modifier_choice = MODIFIER_CHOICE_ALT;
            } else {
                fprintf(stderr, "Error: invalid modifier '%s' (expected super or alt)\n", value);
                return CLI_PARSE_EXIT_ERROR;
            }

            continue;
        }

        if (strcmp(argument, "--terminal") == 0 && i + 1 < argc) {
            output_options->terminal_command = argv[++i];
            continue;
        }

        if (strcmp(argument, "--startup") == 0 && i + 1 < argc) {
            output_options->startup_command = argv[++i];
            continue;
        }

        if (strcmp(argument, "--scale") == 0 && i + 1 < argc) {
            const char *value    = argv[++i];
            String value_string  = string_from_cstring(value);
            float32 parsed_scale = 0.0f;

            if (!parse_strict_float(value_string, &parsed_scale) || parsed_scale < 0.5f || parsed_scale > 4.0f) {
                fprintf(stderr, "Error: invalid scale '%s' (expected number between 0.5 and 4.0)\n", value);
                return CLI_PARSE_EXIT_ERROR;
            }

            output_options->output_scale     = parsed_scale;
            output_options->has_output_scale = true;
            continue;
        }

        fprintf(stderr, "Error: unknown option '%s'\n", argument);
        fprintf(stderr, "Try '%s --help' for more information.\n", display_name);
        return CLI_PARSE_EXIT_ERROR;
    }

    return CLI_PARSE_CONTINUE;
}

static const Display_Backend *select_display_backend(const char *requested_name) {
    if (requested_name != NULL && strcmp(requested_name, "auto") != 0) {
        return find_display_backend_by_name(requested_name);
    }

    const char *wayland_display = getenv("WAYLAND_DISPLAY");

    if (wayland_display != NULL && wayland_display[0] != '\0') {
        const Display_Backend *nested = find_display_backend_by_name("nested");

        if (nested != NULL) return nested;
    }

    const Display_Backend *drm = find_display_backend_by_name("drm");

    if (drm != NULL) return drm;

    if (available_display_backend_count > 0) {
        return available_display_backends[0];
    }

    return NULL;
}

int main(int argc, char *argv[]) {
    Cli_Options cli_options     = { 0 };
    Cli_Parse_Status cli_status = parse_cli_arguments(argc, argv, &cli_options);

    if (cli_status == CLI_PARSE_EXIT_OK) return 0;
    if (cli_status == CLI_PARSE_EXIT_ERROR) return 1;

    platform_install_child_reaper();

    Window_Manager_Context *context = window_manager_context_create_internal();

    if (context == NULL) {
        fprintf(stderr, "Error: out of memory initializing window manager context\n");
        return 1;
    }

    active_window_manager_context = context;
    thread_temporary_storage      = context->temporary_storage;

    load_settings();
    load_user_keybindings();
    window_state->active_workspace_index = clamp_integer(window_state->active_workspace_index, 0, settings.workspace_count - 1);

    if (cli_options.modifier_choice != MODIFIER_CHOICE_AUTO) {
        settings.modifier_choice = cli_options.modifier_choice;
    }

    if (cli_options.terminal_command != NULL && cli_options.terminal_command[0] != '\0') {
        snprintf(settings.terminal_command, sizeof(settings.terminal_command), "%s", cli_options.terminal_command);
    }

    if (cli_options.has_output_scale) {
        settings.output_scale = cli_options.output_scale;
    }

    const Display_Backend *selected_backend = select_display_backend(cli_options.backend_name);

    if (selected_backend == NULL) {
        fprintf(stderr, "Error: no display backends are compiled into this build\n");
        window_manager_context_destroy_internal(context);
        return 1;
    }

    if (settings.modifier_choice == MODIFIER_CHOICE_AUTO) {
        settings.use_alt_modifier = selected_backend->default_modifier_is_alt;
    } else {
        settings.use_alt_modifier = (settings.modifier_choice == MODIFIER_CHOICE_ALT);
    }

    reset_temporary_storage();

    if (!wayland_server_initialize()) {
        window_manager_context_destroy_internal(context);
        return 1;
    }

    struct wl_event_source *sigint_source  = wl_event_loop_add_signal(wayland_state->event_loop, SIGINT, signal_handler_quit_callback, NULL);
    struct wl_event_source *sigterm_source = wl_event_loop_add_signal(wayland_state->event_loop, SIGTERM, signal_handler_quit_callback, NULL);

    if (!backend_initialize(selected_backend, wayland_state->event_loop)) {
        if (sigint_source != NULL) wl_event_source_remove(sigint_source);
        if (sigterm_source != NULL) wl_event_source_remove(sigterm_source);
        window_manager_context_destroy_internal(context);
        return 1;
    }

    if (!renderer_initialize(&gles2_renderer, backend_get_egl_display(), backend_get_egl_context())) {
        fprintf(stderr, "Error: failed to initialize GLES2 renderer\n");
        if (sigint_source != NULL) wl_event_source_remove(sigint_source);
        if (sigterm_source != NULL) wl_event_source_remove(sigterm_source);
        window_manager_context_destroy_internal(context);
        return 1;
    }

    if (!wayland_dmabuf_initialize()) {
        fprintf(stderr, "Warning: failed to initialize zwp_linux_dmabuf_v1\n");
    }

    wayland_drm_lease_initialize();
    wayland_drm_syncobj_initialize();
    xwayland_initialize();

    fprintf(stderr, "window_manager %s running on %s (%s backend, WAYLAND_DISPLAY=%s, terminal=%s)\n",
            WINDOW_MANAGER_VERSION, platform_get_operating_system_name(), selected_backend->name,
            wayland_state->socket_name, settings.terminal_command);

    if (cli_options.startup_command != NULL && cli_options.startup_command[0] != '\0') {
        char activation_token[ACTIVATION_TOKEN_STRING_LENGTH];
        bool has_token = wayland_activation_create_compositor_token(window_state->active_workspace_index, NULL, activation_token, sizeof(activation_token));
        platform_spawn_client_process_with_activation_token(cli_options.startup_command, wayland_state->socket_name, has_token ? activation_token : NULL);
    }

    reset_temporary_storage();
    wayland_server_run();

    if (sigint_source != NULL) wl_event_source_remove(sigint_source);
    if (sigterm_source != NULL) wl_event_source_remove(sigterm_source);

    window_manager_context_destroy_internal(context);

    return 0;
}
