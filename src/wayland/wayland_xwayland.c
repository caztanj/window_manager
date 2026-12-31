#if defined(WINDOW_MANAGER_ENABLE_XWAYLAND)

#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <xcb/composite.h>
#include <xcb/xcb.h>

#define XWAYLAND_MAXIMUM_DISPLAY_NUMBER 32
#define XWAYLAND_WM_STATE_WITHDRAWN 0
#define XWAYLAND_WM_STATE_NORMAL 1
#define XWAYLAND_NET_WM_STATE_REMOVE 0
#define XWAYLAND_NET_WM_STATE_ADD 1
#define XWAYLAND_NET_WM_STATE_TOGGLE 2

#define XWAYLAND_NORMAL_HINTS_POSITION_MINIMUM_SIZE (1U << 4)
#define XWAYLAND_NORMAL_HINTS_POSITION_MAXIMUM_SIZE (1U << 5)

#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_TOPLEFT     0
#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_TOP         1
#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_TOPRIGHT    2
#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_RIGHT       3
#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_BOTTOMRIGHT 4
#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_BOTTOM      5
#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_BOTTOMLEFT  6
#define XWAYLAND_NET_WM_MOVERESIZE_SIZE_LEFT        7
#define XWAYLAND_NET_WM_MOVERESIZE_MOVE             8

typedef struct xwayland_atoms {
    xcb_atom_t wl_surface_serial;
    xcb_atom_t wl_surface_id;
    xcb_atom_t wm_protocols;
    xcb_atom_t wm_delete_window;
    xcb_atom_t wm_take_focus;
    xcb_atom_t wm_state;
    xcb_atom_t wm_change_state;
    xcb_atom_t wm_s0;
    xcb_atom_t wm_name;
    xcb_atom_t wm_class;
    xcb_atom_t wm_transient_for;
    xcb_atom_t wm_normal_hints;
    xcb_atom_t utf8_string;
    xcb_atom_t net_supported;
    xcb_atom_t net_supporting_wm_check;
    xcb_atom_t net_wm_name;
    xcb_atom_t net_wm_pid;
    xcb_atom_t net_wm_state;
    xcb_atom_t net_wm_state_fullscreen;
    xcb_atom_t net_wm_state_maximized_vertical;
    xcb_atom_t net_wm_state_maximized_horizontal;
    xcb_atom_t net_wm_state_focused;
    xcb_atom_t net_wm_state_modal;
    xcb_atom_t net_wm_window_type;
    xcb_atom_t net_wm_window_type_normal;
    xcb_atom_t net_wm_window_type_dialog;
    xcb_atom_t net_wm_window_type_utility;
    xcb_atom_t net_wm_window_type_toolbar;
    xcb_atom_t net_wm_window_type_splash;
    xcb_atom_t net_wm_window_type_menu;
    xcb_atom_t net_wm_window_type_dropdown_menu;
    xcb_atom_t net_wm_window_type_popup_menu;
    xcb_atom_t net_wm_window_type_tooltip;
    xcb_atom_t net_wm_window_type_notification;
    xcb_atom_t net_active_window;
    xcb_atom_t net_client_list;
    xcb_atom_t net_client_list_stacking;
    xcb_atom_t net_wm_moveresize;
    xcb_atom_t net_close_window;
} Xwayland_Atoms;

typedef struct xwayland_runtime_state {
    bool initialized;
    bool ready;
    bool shutdown_in_progress;
    int display_number;
    char display_name[32];
    char lock_file_path[64];
    char socket_file_path[64];
    int listen_unix_file_descriptor;
    int listen_abstract_file_descriptor;
    int ready_read_file_descriptor;
    int wm_socket_file_descriptor;
    pid_t child_process_id;
    struct wl_client *wayland_client;
    struct wl_listener client_destroy_listener;
    bool has_client_destroy_listener;
    struct wl_event_source *ready_event_source;
    struct wl_event_source *xcb_event_source;
    xcb_connection_t *connection;
    xcb_screen_t *screen;
    xcb_window_t root_window;
    xcb_window_t wm_check_window;
    xcb_window_t focused_window_id;
    Xwayland_Atoms atoms;
} Xwayland_Runtime_State;

static Xwayland_Runtime_State *xwayland_get_runtime(void) {
    if (wayland_state == NULL) return NULL;

    return (Xwayland_Runtime_State *)wayland_state->xwayland_runtime_state;
}

static bool xwayland_set_close_on_exec(int file_descriptor, bool enabled) {
    if (file_descriptor < 0) return false;

    int flags = fcntl(file_descriptor, F_GETFD);

    if (flags < 0) return false;

    if (enabled) {
        flags |= FD_CLOEXEC;
    } else {
        flags &= ~FD_CLOEXEC;
    }

    return fcntl(file_descriptor, F_SETFD, flags) == 0;
}

static void xwayland_close_descriptor(int *file_descriptor) {
    if (file_descriptor != NULL && *file_descriptor >= 0) {
        close(*file_descriptor);
        *file_descriptor = -1;
    }
}

static Xwayland_Window *xwayland_find_window_by_id(u32 window_id) {
    if (window_id == 0 || wayland_state == NULL) return NULL;

    Xwayland_Window *window = NULL;

    wl_list_for_each(window, &wayland_state->xwayland_windows, link) {
        if (window->window_id == window_id) {
            return window;
        }
    }

    return NULL;
}

static Xwayland_Window *xwayland_find_window_by_surface(const Wayland_Surface *surface) {
    if (surface == NULL || wayland_state == NULL) return NULL;

    Xwayland_Window *window = NULL;

    wl_list_for_each(window, &wayland_state->xwayland_windows, link) {
        if (window->surface == surface) {
            return window;
        }
    }

    return NULL;
}

static bool xwayland_window_is_in_list(const Xwayland_Window *target) {
    if (target == NULL || wayland_state == NULL) return false;

    Xwayland_Window *window = NULL;

    wl_list_for_each(window, &wayland_state->xwayland_windows, link) {
        if (window == target) return true;
    }

    return false;
}

static bool xwayland_lock_file_process_id_is_stale(const char *lock_file_path) {
    int file_descriptor = open(lock_file_path, O_RDONLY | O_CLOEXEC);

    if (file_descriptor < 0) return false;

    char buffer[64];
    ssize_t bytes_read = read(file_descriptor, buffer, sizeof(buffer) - 1);
    close(file_descriptor);

    if (bytes_read <= 0) return true;

    buffer[bytes_read] = '\0';

    char *end_pointer     = NULL;
    long parsed_process_id = strtol(buffer, &end_pointer, 10);

    if (parsed_process_id <= 0 || end_pointer == buffer) return true;

    if (kill((pid_t)parsed_process_id, 0) < 0 && errno == ESRCH) {
        return true;
    }

    return false;
}

static int xwayland_open_unix_socket(const char *socket_path, bool is_abstract) {
    int file_descriptor = socket(AF_UNIX, SOCK_STREAM, 0);

    if (file_descriptor < 0) return -1;

    xwayland_set_close_on_exec(file_descriptor, true);

    struct sockaddr_un address;
    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;

    size_t path_length = strlen(socket_path);
    socklen_t address_length = 0;

    if (is_abstract) {
        if (path_length + 1 >= sizeof(address.sun_path)) {
            close(file_descriptor);
            return -1;
        }

        address.sun_path[0] = '\0';
        memcpy(address.sun_path + 1, socket_path, path_length);
        address_length = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + path_length);
    } else {
        if (path_length >= sizeof(address.sun_path)) {
            close(file_descriptor);
            return -1;
        }

        memcpy(address.sun_path, socket_path, path_length + 1);
        address_length = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + path_length + 1);
        unlink(socket_path);
    }

    if (bind(file_descriptor, (struct sockaddr *)&address, address_length) < 0) {
        close(file_descriptor);
        return -1;
    }

    if (listen(file_descriptor, 128) < 0) {
        close(file_descriptor);

        if (!is_abstract) {
            unlink(socket_path);
        }

        return -1;
    }

    return file_descriptor;
}

static bool xwayland_open_display_sockets(Xwayland_Runtime_State *runtime) {
    if (mkdir("/tmp/.X11-unix", 01777) < 0 && errno != EEXIST) {
        fprintf(stderr, "Warning: failed to create /tmp/.X11-unix: %s\n", strerror(errno));
        return false;
    }

    for (int display_number = 0; display_number < XWAYLAND_MAXIMUM_DISPLAY_NUMBER; display_number++) {
        char lock_path[64];
        char socket_path[64];

        snprintf(lock_path, sizeof(lock_path), "/tmp/.X%d-lock", display_number);
        snprintf(socket_path, sizeof(socket_path), "/tmp/.X11-unix/X%d", display_number);

        int lock_file_descriptor = open(lock_path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0444);

        if (lock_file_descriptor < 0 && errno == EEXIST && xwayland_lock_file_process_id_is_stale(lock_path)) {
            unlink(lock_path);
            lock_file_descriptor = open(lock_path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0444);
        }

        if (lock_file_descriptor < 0) continue;

        char process_id_buffer[32];
        int process_id_length = snprintf(process_id_buffer, sizeof(process_id_buffer), "%10d\n", (int)getpid());

        if (process_id_length > 0) {
            ssize_t written = write(lock_file_descriptor, process_id_buffer, (size_t)process_id_length);
            UNUSED(written);
        }

        close(lock_file_descriptor);

        int abstract_file_descriptor = -1;
#if defined(__linux__)
        abstract_file_descriptor = xwayland_open_unix_socket(socket_path, true);

        if (abstract_file_descriptor < 0) {
            unlink(lock_path);
            continue;
        }
#endif

        int unix_file_descriptor = xwayland_open_unix_socket(socket_path, false);

        if (unix_file_descriptor < 0) {
            xwayland_close_descriptor(&abstract_file_descriptor);
            unlink(lock_path);
            continue;
        }

        runtime->display_number                  = display_number;
        runtime->listen_unix_file_descriptor     = unix_file_descriptor;
        runtime->listen_abstract_file_descriptor = abstract_file_descriptor;
        snprintf(runtime->display_name, sizeof(runtime->display_name), ":%d", display_number);
        snprintf(runtime->lock_file_path, sizeof(runtime->lock_file_path), "%s", lock_path);
        snprintf(runtime->socket_file_path, sizeof(runtime->socket_file_path), "%s", socket_path);
        return true;
    }

    fprintf(stderr, "Warning: no free X11 display slot found (0..%d)\n", XWAYLAND_MAXIMUM_DISPLAY_NUMBER - 1);
    return false;
}

static void xwayland_update_client_list_properties(Xwayland_Runtime_State *runtime) {
    if (runtime == NULL || runtime->connection == NULL || runtime->root_window == XCB_NONE) return;

    u32 window_ids[256];
    int count = 0;

    if (window_state != NULL) {
        for (int i = 0; i < window_state->windows.count && count < 256; i++) {
            Managed_Window *managed_window = window_state->windows.data[i];

            if (managed_window->mapped && managed_window->xwayland_window != NULL) {
                window_ids[count++] = managed_window->xwayland_window->window_id;
            }
        }
    }

    xcb_change_property(runtime->connection,
                        XCB_PROP_MODE_REPLACE,
                        runtime->root_window,
                        runtime->atoms.net_client_list,
                        XCB_ATOM_WINDOW,
                        32,
                        (u32)count,
                        window_ids);
    xcb_change_property(runtime->connection,
                        XCB_PROP_MODE_REPLACE,
                        runtime->root_window,
                        runtime->atoms.net_client_list_stacking,
                        XCB_ATOM_WINDOW,
                        32,
                        (u32)count,
                        window_ids);
}

static void xwayland_set_wm_state(Xwayland_Runtime_State *runtime, u32 window_id, u32 state_value) {
    if (runtime == NULL || runtime->connection == NULL) return;

    u32 values[2] = { state_value, XCB_NONE };

    xcb_change_property(runtime->connection,
                        XCB_PROP_MODE_REPLACE,
                        window_id,
                        runtime->atoms.wm_state,
                        runtime->atoms.wm_state,
                        32,
                        2,
                        values);
}

static void xwayland_write_net_wm_state_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    if (runtime == NULL || runtime->connection == NULL || window == NULL) return;

    xcb_atom_t states[4];
    int state_count = 0;

    if (window->fullscreen) {
        states[state_count++] = runtime->atoms.net_wm_state_fullscreen;
    }

    if (window->maximized) {
        states[state_count++] = runtime->atoms.net_wm_state_maximized_vertical;
        states[state_count++] = runtime->atoms.net_wm_state_maximized_horizontal;
    }

    if (runtime->focused_window_id == window->window_id) {
        states[state_count++] = runtime->atoms.net_wm_state_focused;
    }

    xcb_change_property(runtime->connection,
                        XCB_PROP_MODE_REPLACE,
                        window->window_id,
                        runtime->atoms.net_wm_state,
                        XCB_ATOM_ATOM,
                        32,
                        (u32)state_count,
                        states);
}

static void xwayland_send_client_message(Xwayland_Runtime_State *runtime, u32 window_id, xcb_atom_t type, u32 data0, u32 data1, u32 data2, u32 data3, u32 data4) {
    if (runtime == NULL || runtime->connection == NULL) return;

    xcb_client_message_event_t message;
    memset(&message, 0, sizeof(message));

    message.response_type  = XCB_CLIENT_MESSAGE;
    message.format         = 32;
    message.window         = window_id;
    message.type           = type;
    message.data.data32[0] = data0;
    message.data.data32[1] = data1;
    message.data.data32[2] = data2;
    message.data.data32[3] = data3;
    message.data.data32[4] = data4;

    xcb_send_event(runtime->connection, 0, window_id, XCB_EVENT_MASK_NO_EVENT, (const char *)&message);
}

static void xwayland_sync_window_mapped_state(Xwayland_Window *window) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (window == NULL || window->override_redirect) return;

    bool should_be_mapped = window->x11_mapped && window->surface != NULL && window->surface->mapped;

    if (should_be_mapped) {
        if (window->managed_window == NULL) {
            window_create_xwayland(window, window->surface);
        } else {
            window->managed_window->surface = window->surface;
        }

        if (window->managed_window != NULL && !window->managed_window->mapped) {
            window_map(window->managed_window);
            xwayland_update_client_list_properties(runtime);
        }
    } else if (window->managed_window != NULL && window->managed_window->mapped) {
        window_unmap(window->managed_window);
        xwayland_update_client_list_properties(runtime);
    }
}

static void xwayland_associate_surface_with_window(Xwayland_Window *window, Wayland_Surface *surface) {
    if (window == NULL || surface == NULL) return;

    if (window->surface == surface) return;

    Xwayland_Window *previous_owner = xwayland_find_window_by_surface(surface);

    if (previous_owner != NULL && previous_owner != window) {
        previous_owner->surface = NULL;

        if (previous_owner->managed_window != NULL) {
            if (previous_owner->managed_window->mapped) {
                window_unmap(previous_owner->managed_window);
            }

            previous_owner->managed_window->surface = NULL;
        }
    }

    window->surface = surface;

    if (surface->role == WAYLAND_SURFACE_ROLE_NONE) {
        surface->role = WAYLAND_SURFACE_ROLE_XWAYLAND;
    }

    if (surface->xwayland_surface != NULL) {
        surface->xwayland_surface->window = window;
    }

    if (window->managed_window != NULL) {
        window->managed_window->surface = surface;
    }

    if (!window->override_redirect) {
        xwayland_sync_window_mapped_state(window);
    } else {
        backend_schedule_all_outputs();
    }
}

static void xwayland_try_associate_window(Xwayland_Window *window) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || window == NULL || window->surface != NULL || runtime->wayland_client == NULL) {
        return;
    }

    if (window->has_surface_serial) {
        Wayland_Surface *surface = NULL;

        wl_list_for_each(surface, &wayland_state->surfaces, link) {
            if (surface->resource == NULL) continue;
            if (wl_resource_get_client(surface->resource) != runtime->wayland_client) continue;

            if (surface->has_xwayland_serial && surface->xwayland_serial == window->surface_serial) {
                xwayland_associate_surface_with_window(window, surface);
                return;
            }
        }
    }

    if (window->has_legacy_surface_id) {
        struct wl_resource *surface_resource = wl_client_get_object(runtime->wayland_client, window->legacy_surface_id);

        if (surface_resource != NULL) {
            Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

            if (surface != NULL && surface->resource == surface_resource) {
                xwayland_associate_surface_with_window(window, surface);
            }
        }
    }
}

static bool xwayland_read_string_property(Xwayland_Runtime_State *runtime, u32 window_id, xcb_atom_t property, char *output, size_t output_capacity, bool *output_exists) {
    if (output_exists != NULL) *output_exists = false;

    if (output == NULL || output_capacity == 0) return false;

    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window_id, property, XCB_GET_PROPERTY_TYPE_ANY, 0, 128);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply == NULL) return false;

    if (reply->type != XCB_ATOM_NONE && reply->format == 8) {
        if (output_exists != NULL) *output_exists = true;

        int value_length = xcb_get_property_value_length(reply);

        if (value_length > 0) {
            const char *value = (const char *)xcb_get_property_value(reply);

            if (reply->type == runtime->atoms.utf8_string) {
                cstring_copy_sanitized_utf8(output, output_capacity, value, (size_t)value_length);
            } else {
                cstring_copy_utf8_or_latin1(output, output_capacity, value, (size_t)value_length);
            }
        } else {
            output[0] = '\0';
        }
    }

    free(reply);
    return true;
}

static bool xwayland_read_wm_class_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window->window_id, runtime->atoms.wm_class, XCB_GET_PROPERTY_TYPE_ANY, 0, 128);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply == NULL) return false;

    bool previous_has_application_id = window->has_application_id;
    char previous_application_id[sizeof(window->application_id)];
    memcpy(previous_application_id, window->application_id, sizeof(previous_application_id));

    char new_application_id[sizeof(window->application_id)] = { 0 };
    bool new_has_application_id                             = false;

    if (reply->type != XCB_ATOM_NONE && reply->format == 8) {
        int value_length = xcb_get_property_value_length(reply);

        if (value_length > 0) {
            const char *value      = (const char *)xcb_get_property_value(reply);
            const char *first_null = memchr(value, '\0', (size_t)value_length);
            const char *class_string = value;
            size_t class_length      = (first_null != NULL) ? (size_t)(first_null - value) : (size_t)value_length;

            if (first_null != NULL && (first_null + 1) < (value + value_length) && first_null[1] != '\0') {
                class_string              = first_null + 1;
                size_t remaining_length   = (size_t)((value + value_length) - class_string);
                const char *second_null   = memchr(class_string, '\0', remaining_length);
                class_length              = (second_null != NULL) ? (size_t)(second_null - class_string) : remaining_length;
            }

            if (reply->type == runtime->atoms.utf8_string) {
                cstring_copy_sanitized_utf8(new_application_id, sizeof(new_application_id), class_string, class_length);
            } else {
                cstring_copy_utf8_or_latin1(new_application_id, sizeof(new_application_id), class_string, class_length);
            }

            new_has_application_id = (new_application_id[0] != '\0');
        }
    }

    free(reply);

    bool changed = (new_has_application_id && !previous_has_application_id) ||
                   (strcmp(previous_application_id, new_application_id) != 0);

    memcpy(window->application_id, new_application_id, sizeof(window->application_id));
    window->has_application_id = new_has_application_id;

    return changed;
}

static bool xwayland_read_title_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    bool previous_has_title = window->has_title;
    char previous_title[sizeof(window->title)];
    memcpy(previous_title, window->title, sizeof(previous_title));

    char new_title[sizeof(window->title)] = { 0 };
    bool new_has_title                    = false;
    bool utf8_exists                      = false;
    bool utf8_query_succeeded             = xwayland_read_string_property(runtime, window->window_id, runtime->atoms.net_wm_name, new_title, sizeof(new_title), &utf8_exists);

    if (utf8_query_succeeded && utf8_exists) {
        new_has_title = true;
    } else {
        bool legacy_exists          = false;
        bool legacy_query_succeeded = xwayland_read_string_property(runtime, window->window_id, runtime->atoms.wm_name, new_title, sizeof(new_title), &legacy_exists);

        if (!utf8_query_succeeded && !legacy_query_succeeded) {
            return false;
        }

        if (legacy_query_succeeded && legacy_exists) {
            new_has_title = true;
        } else {
            new_has_title = false;
            new_title[0]  = '\0';
        }
    }

    bool changed = (new_has_title && !previous_has_title) ||
                   (strcmp(previous_title, new_title) != 0);

    memcpy(window->title, new_title, sizeof(window->title));
    window->has_title = new_has_title;

    return changed;
}

static void xwayland_read_wm_protocols_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    window->supports_delete_window = false;
    window->supports_take_focus    = false;

    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window->window_id, runtime->atoms.wm_protocols, XCB_ATOM_ATOM, 0, 32);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply == NULL) return;

    int atom_count          = xcb_get_property_value_length(reply) / (int)sizeof(xcb_atom_t);
    const xcb_atom_t *atoms = (const xcb_atom_t *)xcb_get_property_value(reply);

    for (int i = 0; i < atom_count; i++) {
        if (atoms[i] == runtime->atoms.wm_delete_window) {
            window->supports_delete_window = true;
        } else if (atoms[i] == runtime->atoms.wm_take_focus) {
            window->supports_take_focus = true;
        }
    }

    free(reply);
}

static void xwayland_read_wm_normal_hints_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window->window_id, runtime->atoms.wm_normal_hints, XCB_ATOM_WM_SIZE_HINTS, 0, 18);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply == NULL) return;

    int value_length = xcb_get_property_value_length(reply);

    if (value_length >= 11 * (int)sizeof(u32)) {
        const u32 *words = (const u32 *)xcb_get_property_value(reply);
        u32 flags        = words[0];

        if ((flags & XWAYLAND_NORMAL_HINTS_POSITION_MINIMUM_SIZE) != 0) {
            window->minimum_width  = MAX(0, (s32)words[5]);
            window->minimum_height = MAX(0, (s32)words[6]);
        } else {
            window->minimum_width  = 0;
            window->minimum_height = 0;
        }

        if ((flags & XWAYLAND_NORMAL_HINTS_POSITION_MAXIMUM_SIZE) != 0) {
            window->maximum_width  = MAX(0, (s32)words[7]);
            window->maximum_height = MAX(0, (s32)words[8]);
        } else {
            window->maximum_width  = 0;
            window->maximum_height = 0;
        }

        if (window->minimum_width > 0 && window->minimum_width == window->maximum_width &&
            window->minimum_height > 0 && window->minimum_height == window->maximum_height) {
            window->floating_hint = true;
        }

        if (window->managed_window != NULL) {
            window->managed_window->minimum_width  = window->minimum_width;
            window->managed_window->minimum_height = window->minimum_height;
            window->managed_window->maximum_width  = window->maximum_width;
            window->managed_window->maximum_height = window->maximum_height;
        }
    }

    free(reply);
}

static void xwayland_read_transient_for_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window->window_id, runtime->atoms.wm_transient_for, XCB_ATOM_WINDOW, 0, 1);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply == NULL) return;

    if (xcb_get_property_value_length(reply) >= (int)sizeof(u32)) {
        const u32 *value = (const u32 *)xcb_get_property_value(reply);
        window->parent_window_id = value[0];

        if (window->parent_window_id != 0 && window->parent_window_id != runtime->root_window) {
            window->floating_hint = true;
        }
    }

    free(reply);
}

static void xwayland_read_window_type_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window->window_id, runtime->atoms.net_wm_window_type, XCB_ATOM_ATOM, 0, 16);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply == NULL) return;

    int atom_count          = xcb_get_property_value_length(reply) / (int)sizeof(xcb_atom_t);
    const xcb_atom_t *atoms = (const xcb_atom_t *)xcb_get_property_value(reply);

    for (int i = 0; i < atom_count; i++) {
        xcb_atom_t atom = atoms[i];

        if (atom == runtime->atoms.net_wm_window_type_dialog ||
            atom == runtime->atoms.net_wm_window_type_utility ||
            atom == runtime->atoms.net_wm_window_type_toolbar ||
            atom == runtime->atoms.net_wm_window_type_splash ||
            atom == runtime->atoms.net_wm_window_type_menu ||
            atom == runtime->atoms.net_wm_window_type_dropdown_menu ||
            atom == runtime->atoms.net_wm_window_type_popup_menu ||
            atom == runtime->atoms.net_wm_window_type_tooltip ||
            atom == runtime->atoms.net_wm_window_type_notification) {
            window->floating_hint = true;
            break;
        }
    }

    free(reply);
}

static void xwayland_read_net_wm_state_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window->window_id, runtime->atoms.net_wm_state, XCB_ATOM_ATOM, 0, 16);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply == NULL) return;

    bool fullscreen              = false;
    bool maximized_vertical      = false;
    bool maximized_horizontal    = false;
    int atom_count               = xcb_get_property_value_length(reply) / (int)sizeof(xcb_atom_t);
    const xcb_atom_t *atoms      = (const xcb_atom_t *)xcb_get_property_value(reply);

    for (int i = 0; i < atom_count; i++) {
        if (atoms[i] == runtime->atoms.net_wm_state_fullscreen) {
            fullscreen = true;
        } else if (atoms[i] == runtime->atoms.net_wm_state_maximized_vertical) {
            maximized_vertical = true;
        } else if (atoms[i] == runtime->atoms.net_wm_state_maximized_horizontal) {
            maximized_horizontal = true;
        } else if (atoms[i] == runtime->atoms.net_wm_state_modal) {
            window->floating_hint = true;
        }
    }

    window->fullscreen = fullscreen;
    window->maximized  = maximized_vertical && maximized_horizontal;

    free(reply);
}

static void xwayland_read_surface_serial_property(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    xcb_get_property_cookie_t cookie = xcb_get_property(runtime->connection, 0, window->window_id, runtime->atoms.wl_surface_serial, XCB_ATOM_CARDINAL, 0, 2);
    xcb_get_property_reply_t *reply  = xcb_get_property_reply(runtime->connection, cookie, NULL);

    if (reply != NULL && xcb_get_property_value_length(reply) >= 2 * (int)sizeof(u32)) {
        const u32 *words          = (const u32 *)xcb_get_property_value(reply);
        u64 serial                = ((u64)words[1] << 32) | (u64)words[0];

        if (serial != 0) {
            window->has_surface_serial = true;
            window->surface_serial     = serial;
        }
    }

    if (reply != NULL) free(reply);
}

static void xwayland_read_all_window_properties(Xwayland_Runtime_State *runtime, Xwayland_Window *window) {
    if (runtime == NULL || runtime->connection == NULL || window == NULL) return;

    xwayland_read_title_property(runtime, window);
    xwayland_read_wm_class_property(runtime, window);
    xwayland_read_wm_protocols_property(runtime, window);
    xwayland_read_wm_normal_hints_property(runtime, window);
    xwayland_read_transient_for_property(runtime, window);
    xwayland_read_window_type_property(runtime, window);
    xwayland_read_net_wm_state_property(runtime, window);
    xwayland_read_surface_serial_property(runtime, window);
}

static Xwayland_Window *xwayland_create_window(u32 window_id, Rectangle_Integer geometry, bool override_redirect) {
    Xwayland_Window *existing = xwayland_find_window_by_id(window_id);

    if (existing != NULL) return existing;

    Xwayland_Window *window   = memory_allocate(default_allocator, sizeof(Xwayland_Window));
    window->window_id         = window_id;
    window->geometry          = geometry;
    window->override_redirect = override_redirect;

    wl_list_insert(wayland_state->xwayland_windows.prev, &window->link);
    return window;
}

static void xwayland_destroy_window_entry(Xwayland_Window *window) {
    if (window == NULL) return;

    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime != NULL && runtime->focused_window_id == window->window_id) {
        runtime->focused_window_id = XCB_NONE;
    }

    if (window->surface != NULL && window->surface->xwayland_surface != NULL && window->surface->xwayland_surface->window == window) {
        window->surface->xwayland_surface->window = NULL;
    }

    if (window->managed_window != NULL) {
        Managed_Window *managed_window = window->managed_window;
        window->managed_window         = NULL;
        managed_window->xwayland_window = NULL;
        window_destroy(managed_window);
    }

    wl_list_remove(&window->link);
    memory_free(default_allocator, window);
    xwayland_update_client_list_properties(runtime);
}

static void xwayland_handle_create_notify(Xwayland_Runtime_State *runtime, const xcb_create_notify_event_t *event) {
    if (event->window == runtime->wm_check_window || event->parent != runtime->root_window) {
        return;
    }

    Rectangle_Integer geometry = {
        .x      = event->x,
        .y      = event->y,
        .width  = event->width,
        .height = event->height,
    };

    xwayland_create_window(event->window, geometry, event->override_redirect != 0);

    u32 mask   = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(runtime->connection, event->window, XCB_CW_EVENT_MASK, &mask);
}

static void xwayland_handle_map_request(Xwayland_Runtime_State *runtime, const xcb_map_request_event_t *event) {
    Xwayland_Window *window = xwayland_find_window_by_id(event->window);

    if (window == NULL) {
        window = xwayland_create_window(event->window, (Rectangle_Integer) { 0, 0, 1, 1 }, false);
    }

    xwayland_read_all_window_properties(runtime, window);
    xcb_map_window(runtime->connection, event->window);
    xwayland_set_wm_state(runtime, event->window, XWAYLAND_WM_STATE_NORMAL);
    xwayland_write_net_wm_state_property(runtime, window);
}

static void xwayland_handle_map_notify(Xwayland_Runtime_State *runtime, const xcb_map_notify_event_t *event) {
    Xwayland_Window *window = xwayland_find_window_by_id(event->window);

    if (window == NULL) return;

    window->override_redirect = (event->override_redirect != 0);
    window->x11_mapped        = true;

    wl_list_remove(&window->link);
    wl_list_insert(wayland_state->xwayland_windows.prev, &window->link);

    if (window->override_redirect && !window->has_surface_serial) {
        xwayland_read_surface_serial_property(runtime, window);
    }

    xwayland_try_associate_window(window);

    if (!window->override_redirect) {
        xwayland_sync_window_mapped_state(window);
    } else {
        backend_schedule_all_outputs();
    }
}

static void xwayland_handle_unmap_notify(Xwayland_Runtime_State *runtime, const xcb_unmap_notify_event_t *event) {
    Xwayland_Window *window = xwayland_find_window_by_id(event->window);

    if (window == NULL) return;

    window->x11_mapped = false;

    if (!window->override_redirect) {
        xwayland_set_wm_state(runtime, window->window_id, XWAYLAND_WM_STATE_WITHDRAWN);
        xwayland_sync_window_mapped_state(window);
    } else {
        backend_schedule_all_outputs();
    }
}

static void xwayland_handle_configure_request(Xwayland_Runtime_State *runtime, const xcb_configure_request_event_t *event) {
    Xwayland_Window *window = xwayland_find_window_by_id(event->window);

    bool use_managed_geometry = (window != NULL &&
                                 !window->override_redirect &&
                                 window->managed_window != NULL &&
                                 window->managed_window->mapped &&
                                 window->managed_window->mode != WINDOW_MODE_FLOATING);

    if (use_managed_geometry) {
        xwayland_window_configure(window, window->managed_window->logical_geometry, true);
        return;
    }

    u32 values[5];
    u16 value_mask = 0;
    int value_count = 0;

    if ((event->value_mask & XCB_CONFIG_WINDOW_X) != 0) {
        value_mask |= XCB_CONFIG_WINDOW_X;
        values[value_count++] = (u32)(s32)event->x;

        if (window != NULL) window->geometry.x = event->x;
    }

    if ((event->value_mask & XCB_CONFIG_WINDOW_Y) != 0) {
        value_mask |= XCB_CONFIG_WINDOW_Y;
        values[value_count++] = (u32)(s32)event->y;

        if (window != NULL) window->geometry.y = event->y;
    }

    if ((event->value_mask & XCB_CONFIG_WINDOW_WIDTH) != 0) {
        value_mask |= XCB_CONFIG_WINDOW_WIDTH;
        values[value_count++] = (u32)MAX(1, event->width);

        if (window != NULL) window->geometry.width = MAX(1, event->width);
    }

    if ((event->value_mask & XCB_CONFIG_WINDOW_HEIGHT) != 0) {
        value_mask |= XCB_CONFIG_WINDOW_HEIGHT;
        values[value_count++] = (u32)MAX(1, event->height);

        if (window != NULL) window->geometry.height = MAX(1, event->height);
    }

    if ((event->value_mask & XCB_CONFIG_WINDOW_BORDER_WIDTH) != 0) {
        value_mask |= XCB_CONFIG_WINDOW_BORDER_WIDTH;
        values[value_count++] = 0;
    }

    if (value_mask != 0) {
        xcb_configure_window(runtime->connection, event->window, value_mask, values);
    }

    if (window != NULL && window->managed_window != NULL && window->managed_window->mode == WINDOW_MODE_FLOATING) {
        window->managed_window->saved_floating_geometry     = window->geometry;
        window->managed_window->floating_geometry_initialized = true;
        window->managed_window->logical_geometry            = window->geometry;
    }

    backend_schedule_all_outputs();
}

static void xwayland_handle_configure_notify(const xcb_configure_notify_event_t *event) {
    Xwayland_Window *window = xwayland_find_window_by_id(event->window);

    if (window == NULL) return;

    window->override_redirect = (event->override_redirect != 0);

    if (window->override_redirect || window->managed_window == NULL || !window->managed_window->mapped) {
        window->geometry = (Rectangle_Integer) {
            .x      = event->x,
            .y      = event->y,
            .width  = MAX(1, event->width),
            .height = MAX(1, event->height),
        };
    }
}

static void xwayland_handle_property_notify(Xwayland_Runtime_State *runtime, const xcb_property_notify_event_t *event) {
    Xwayland_Window *window = xwayland_find_window_by_id(event->window);

    if (window == NULL) return;

    if (event->atom == runtime->atoms.net_wm_name || event->atom == runtime->atoms.wm_name) {
        if (xwayland_read_title_property(runtime, window) && window->managed_window != NULL && window->managed_window->mapped) {
            wayland_foreign_toplevel_notify_title_changed(window->managed_window);
        }
    } else if (event->atom == runtime->atoms.wm_class) {
        if (xwayland_read_wm_class_property(runtime, window) && window->managed_window != NULL && window->managed_window->mapped) {
            wayland_foreign_toplevel_notify_application_id_changed(window->managed_window);
        }
    } else if (event->atom == runtime->atoms.wm_protocols) {
        xwayland_read_wm_protocols_property(runtime, window);
    } else if (event->atom == runtime->atoms.wm_normal_hints) {
        xwayland_read_wm_normal_hints_property(runtime, window);
    } else if (event->atom == runtime->atoms.wm_transient_for) {
        xwayland_read_transient_for_property(runtime, window);
    } else if (event->atom == runtime->atoms.net_wm_window_type) {
        xwayland_read_window_type_property(runtime, window);
    } else if (event->atom == runtime->atoms.wl_surface_serial) {
        xwayland_read_surface_serial_property(runtime, window);
        xwayland_try_associate_window(window);
    }
}

static void xwayland_apply_net_wm_state_action(bool *state_value, u32 action) {
    if (action == XWAYLAND_NET_WM_STATE_REMOVE) {
        *state_value = false;
    } else if (action == XWAYLAND_NET_WM_STATE_ADD) {
        *state_value = true;
    } else if (action == XWAYLAND_NET_WM_STATE_TOGGLE) {
        *state_value = !(*state_value);
    }
}

static u32 xwayland_moveresize_direction_to_edges(u32 direction) {
    switch (direction) {
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_TOPLEFT:
            return XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT;
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_TOP:
            return XDG_TOPLEVEL_RESIZE_EDGE_TOP;
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_TOPRIGHT:
            return XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT;
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_RIGHT:
            return XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_BOTTOMRIGHT:
            return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT;
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_BOTTOM:
            return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_BOTTOMLEFT:
            return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT;
        case XWAYLAND_NET_WM_MOVERESIZE_SIZE_LEFT:
            return XDG_TOPLEVEL_RESIZE_EDGE_LEFT;
        default:
            return XDG_TOPLEVEL_RESIZE_EDGE_NONE;
    }
}

static void xwayland_handle_client_message(Xwayland_Runtime_State *runtime, const xcb_client_message_event_t *event) {
    Xwayland_Window *window = xwayland_find_window_by_id(event->window);

    if (event->type == runtime->atoms.wl_surface_serial && event->format == 32) {
        if (window == NULL) {
            window = xwayland_create_window(event->window, (Rectangle_Integer) { 0, 0, 1, 1 }, false);
        }

        u64 serial = ((u64)event->data.data32[1] << 32) | (u64)event->data.data32[0];

        if (serial != 0) {
            window->has_surface_serial = true;
            window->surface_serial     = serial;
            xwayland_try_associate_window(window);
        }

        return;
    }

    if (event->type == runtime->atoms.wl_surface_id && event->format == 32) {
        if (window == NULL) {
            window = xwayland_create_window(event->window, (Rectangle_Integer) { 0, 0, 1, 1 }, false);
        }

        u32 legacy_surface_id = event->data.data32[0];

        if (legacy_surface_id != 0) {
            window->has_legacy_surface_id = true;
            window->legacy_surface_id     = legacy_surface_id;
            xwayland_try_associate_window(window);
        }

        return;
    }

    if (window == NULL) return;

    if (event->type == runtime->atoms.net_wm_state && event->format == 32) {
        u32 action    = event->data.data32[0];
        u32 property1 = event->data.data32[1];
        u32 property2 = event->data.data32[2];

        bool old_fullscreen = window->fullscreen;
        bool old_maximized  = window->maximized;

        if (property1 == runtime->atoms.net_wm_state_fullscreen || property2 == runtime->atoms.net_wm_state_fullscreen) {
            xwayland_apply_net_wm_state_action(&window->fullscreen, action);
        }

        if (property1 == runtime->atoms.net_wm_state_maximized_vertical ||
            property1 == runtime->atoms.net_wm_state_maximized_horizontal ||
            property2 == runtime->atoms.net_wm_state_maximized_vertical ||
            property2 == runtime->atoms.net_wm_state_maximized_horizontal) {
            xwayland_apply_net_wm_state_action(&window->maximized, action);
        }

        if (window->managed_window != NULL) {
            if (window->fullscreen != old_fullscreen) {
                window_set_fullscreen(window->managed_window, window->fullscreen, NULL);
            }

            if (window->maximized != old_maximized) {
                window_set_maximized(window->managed_window, window->maximized);
            }
        }

        xwayland_write_net_wm_state_property(runtime, window);
        return;
    }

    if (event->type == runtime->atoms.net_active_window && event->format == 32) {
        if (window->managed_window != NULL && window->managed_window->mapped && !session_is_locked() && !launcher_is_open()) {
            if (window->managed_window->workspace_index != window_state->active_workspace_index) {
                window_switch_workspace(window->managed_window->workspace_index);
            }

            window_focus(window->managed_window);
        }

        return;
    }

    if (event->type == runtime->atoms.net_close_window && event->format == 32) {
        xwayland_window_request_close(window);
        return;
    }

    if (event->type == runtime->atoms.net_wm_moveresize && event->format == 32) {
        if (window->managed_window == NULL || !window->managed_window->mapped) return;

        u32 direction = event->data.data32[2];

        if (direction == XWAYLAND_NET_WM_MOVERESIZE_MOVE) {
            input_begin_interactive_move(window->managed_window);
        } else {
            u32 edges = xwayland_moveresize_direction_to_edges(direction);

            if (edges != XDG_TOPLEVEL_RESIZE_EDGE_NONE) {
                input_begin_interactive_resize_with_edges(window->managed_window, edges);
            }
        }
    }
}

static void xwayland_dispatch_xcb_event(Xwayland_Runtime_State *runtime, xcb_generic_event_t *event) {
    u8 response_type = (u8)(event->response_type & ~0x80U);

    if (response_type == 0) {
        const xcb_generic_error_t *error = (const xcb_generic_error_t *)event;
        fprintf(stderr, "Warning: XWayland X11 error code=%u major=%u minor=%u resource=0x%x\n",
                error->error_code, error->major_code, error->minor_code, error->resource_id);
        return;
    }

    switch (response_type) {
        case XCB_CREATE_NOTIFY:
            xwayland_handle_create_notify(runtime, (const xcb_create_notify_event_t *)event);
            break;
        case XCB_DESTROY_NOTIFY: {
            const xcb_destroy_notify_event_t *destroy_event = (const xcb_destroy_notify_event_t *)event;
            Xwayland_Window *window = xwayland_find_window_by_id(destroy_event->window);

            if (window != NULL) {
                xwayland_destroy_window_entry(window);
            }

            break;
        }
        case XCB_MAP_REQUEST:
            xwayland_handle_map_request(runtime, (const xcb_map_request_event_t *)event);
            break;
        case XCB_MAP_NOTIFY:
            xwayland_handle_map_notify(runtime, (const xcb_map_notify_event_t *)event);
            break;
        case XCB_UNMAP_NOTIFY:
            xwayland_handle_unmap_notify(runtime, (const xcb_unmap_notify_event_t *)event);
            break;
        case XCB_CONFIGURE_REQUEST:
            xwayland_handle_configure_request(runtime, (const xcb_configure_request_event_t *)event);
            break;
        case XCB_CONFIGURE_NOTIFY:
            xwayland_handle_configure_notify((const xcb_configure_notify_event_t *)event);
            break;
        case XCB_PROPERTY_NOTIFY:
            xwayland_handle_property_notify(runtime, (const xcb_property_notify_event_t *)event);
            break;
        case XCB_CLIENT_MESSAGE:
            xwayland_handle_client_message(runtime, (const xcb_client_message_event_t *)event);
            break;
        default:
            break;
    }
}

static int xwayland_xcb_event_handler(int file_descriptor, uint32_t mask, void *user_data) {
    UNUSED(file_descriptor);

    Xwayland_Runtime_State *runtime = user_data;

    if (runtime == NULL || runtime->connection == NULL) return 0;

    if ((mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) != 0) {
        fprintf(stderr, "Warning: XWayland XCB connection closed\n");
        xwayland_shutdown();
        return 0;
    }

    xcb_generic_event_t *event = NULL;

    while ((event = xcb_poll_for_event(runtime->connection)) != NULL) {
        xwayland_dispatch_xcb_event(runtime, event);
        free(event);

        if (xwayland_get_runtime() != runtime || runtime->connection == NULL) {
            return 0;
        }
    }

    while ((event = xcb_poll_for_queued_event(runtime->connection)) != NULL) {
        xwayland_dispatch_xcb_event(runtime, event);
        free(event);

        if (xwayland_get_runtime() != runtime || runtime->connection == NULL) {
            return 0;
        }
    }

    if (xcb_connection_has_error(runtime->connection) != 0) {
        fprintf(stderr, "Warning: XWayland XCB connection error\n");
        xwayland_shutdown();
        return 0;
    }

    xcb_flush(runtime->connection);
    return 0;
}

static void xwayland_intern_all_atoms(Xwayland_Runtime_State *runtime) {
    static const char *const atom_names[] = {
        "WL_SURFACE_SERIAL",
        "WL_SURFACE_ID",
        "WM_PROTOCOLS",
        "WM_DELETE_WINDOW",
        "WM_TAKE_FOCUS",
        "WM_STATE",
        "WM_CHANGE_STATE",
        "WM_NAME",
        "WM_CLASS",
        "WM_TRANSIENT_FOR",
        "WM_NORMAL_HINTS",
        "UTF8_STRING",
        "_NET_SUPPORTED",
        "_NET_SUPPORTING_WM_CHECK",
        "_NET_WM_NAME",
        "_NET_WM_PID",
        "_NET_WM_STATE",
        "_NET_WM_STATE_FULLSCREEN",
        "_NET_WM_STATE_MAXIMIZED_VERT",
        "_NET_WM_STATE_MAXIMIZED_HORZ",
        "_NET_WM_STATE_FOCUSED",
        "_NET_WM_STATE_MODAL",
        "_NET_WM_WINDOW_TYPE",
        "_NET_WM_WINDOW_TYPE_NORMAL",
        "_NET_WM_WINDOW_TYPE_DIALOG",
        "_NET_WM_WINDOW_TYPE_UTILITY",
        "_NET_WM_WINDOW_TYPE_TOOLBAR",
        "_NET_WM_WINDOW_TYPE_SPLASH",
        "_NET_WM_WINDOW_TYPE_MENU",
        "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU",
        "_NET_WM_WINDOW_TYPE_POPUP_MENU",
        "_NET_WM_WINDOW_TYPE_TOOLTIP",
        "_NET_WM_WINDOW_TYPE_NOTIFICATION",
        "_NET_ACTIVE_WINDOW",
        "_NET_CLIENT_LIST",
        "_NET_CLIENT_LIST_STACKING",
        "_NET_WM_MOVERESIZE",
        "_NET_CLOSE_WINDOW",
        "WM_S0",
    };

    enum { ATOM_COUNT = (int)(sizeof(atom_names) / sizeof(atom_names[0])) };

    xcb_intern_atom_cookie_t cookies[ATOM_COUNT];
    xcb_atom_t values[ATOM_COUNT];

    for (int i = 0; i < ATOM_COUNT; i++) {
        cookies[i] = xcb_intern_atom(runtime->connection, 0, (u16)strlen(atom_names[i]), atom_names[i]);
    }

    for (int i = 0; i < ATOM_COUNT; i++) {
        xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(runtime->connection, cookies[i], NULL);
        values[i] = (reply != NULL) ? reply->atom : XCB_ATOM_NONE;
        free(reply);
    }

    runtime->atoms.wl_surface_serial                 = values[0];
    runtime->atoms.wl_surface_id                     = values[1];
    runtime->atoms.wm_protocols                      = values[2];
    runtime->atoms.wm_delete_window                  = values[3];
    runtime->atoms.wm_take_focus                     = values[4];
    runtime->atoms.wm_state                          = values[5];
    runtime->atoms.wm_change_state                   = values[6];
    runtime->atoms.wm_name                           = values[7];
    runtime->atoms.wm_class                          = values[8];
    runtime->atoms.wm_transient_for                  = values[9];
    runtime->atoms.wm_normal_hints                   = values[10];
    runtime->atoms.utf8_string                       = values[11];
    runtime->atoms.net_supported                     = values[12];
    runtime->atoms.net_supporting_wm_check           = values[13];
    runtime->atoms.net_wm_name                       = values[14];
    runtime->atoms.net_wm_pid                        = values[15];
    runtime->atoms.net_wm_state                      = values[16];
    runtime->atoms.net_wm_state_fullscreen           = values[17];
    runtime->atoms.net_wm_state_maximized_vertical   = values[18];
    runtime->atoms.net_wm_state_maximized_horizontal = values[19];
    runtime->atoms.net_wm_state_focused              = values[20];
    runtime->atoms.net_wm_state_modal                = values[21];
    runtime->atoms.net_wm_window_type                = values[22];
    runtime->atoms.net_wm_window_type_normal         = values[23];
    runtime->atoms.net_wm_window_type_dialog         = values[24];
    runtime->atoms.net_wm_window_type_utility        = values[25];
    runtime->atoms.net_wm_window_type_toolbar        = values[26];
    runtime->atoms.net_wm_window_type_splash         = values[27];
    runtime->atoms.net_wm_window_type_menu           = values[28];
    runtime->atoms.net_wm_window_type_dropdown_menu  = values[29];
    runtime->atoms.net_wm_window_type_popup_menu     = values[30];
    runtime->atoms.net_wm_window_type_tooltip        = values[31];
    runtime->atoms.net_wm_window_type_notification   = values[32];
    runtime->atoms.net_active_window                 = values[33];
    runtime->atoms.net_client_list                   = values[34];
    runtime->atoms.net_client_list_stacking          = values[35];
    runtime->atoms.net_wm_moveresize                 = values[36];
    runtime->atoms.net_close_window                  = values[37];
    runtime->atoms.wm_s0                             = values[38];
}

static bool xwayland_connect_window_manager(Xwayland_Runtime_State *runtime) {
    int wm_file_descriptor             = runtime->wm_socket_file_descriptor;
    runtime->wm_socket_file_descriptor = -1;

    runtime->connection = xcb_connect_to_fd(wm_file_descriptor, NULL);

    if (runtime->connection == NULL || xcb_connection_has_error(runtime->connection) != 0) {
        fprintf(stderr, "Warning: failed to connect XCB window manager to XWayland\n");

        if (runtime->connection != NULL) {
            xcb_disconnect(runtime->connection);
            runtime->connection = NULL;
        }

        return false;
    }

    const xcb_setup_t *setup = xcb_get_setup(runtime->connection);
    runtime->screen          = xcb_setup_roots_iterator(setup).data;
    runtime->root_window     = runtime->screen->root;

    xcb_composite_query_version_cookie_t composite_version_cookie = xcb_composite_query_version(runtime->connection, 0, 4);
    xcb_composite_query_version_reply_t *composite_version_reply  = xcb_composite_query_version_reply(runtime->connection, composite_version_cookie, NULL);
    free(composite_version_reply);

    xcb_void_cookie_t composite_cookie = xcb_composite_redirect_subwindows_checked(runtime->connection, runtime->root_window, XCB_COMPOSITE_REDIRECT_MANUAL);
    xcb_generic_error_t *composite_error = xcb_request_check(runtime->connection, composite_cookie);

    if (composite_error != NULL) {
        fprintf(stderr, "Warning: xcb_composite_redirect_subwindows failed (error=%u)\n", composite_error->error_code);
        free(composite_error);
    }

    u32 root_event_mask = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT |
                          XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
                          XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_void_cookie_t attributes_cookie = xcb_change_window_attributes_checked(runtime->connection, runtime->root_window, XCB_CW_EVENT_MASK, &root_event_mask);
    xcb_generic_error_t *attributes_error = xcb_request_check(runtime->connection, attributes_cookie);

    if (attributes_error != NULL) {
        fprintf(stderr, "Warning: failed to set root SubstructureRedirect mask (error=%u)\n", attributes_error->error_code);
        free(attributes_error);
    }

    xwayland_intern_all_atoms(runtime);

    runtime->wm_check_window = xcb_generate_id(runtime->connection);
    u32 override_redirect    = 1;
    xcb_create_window(runtime->connection,
                      XCB_COPY_FROM_PARENT,
                      runtime->wm_check_window,
                      runtime->root_window,
                      -1, -1, 1, 1, 0,
                      XCB_WINDOW_CLASS_INPUT_ONLY,
                      XCB_COPY_FROM_PARENT,
                      XCB_CW_OVERRIDE_REDIRECT,
                      &override_redirect);

    const char *wm_name = "window_manager";

    xcb_change_property(runtime->connection, XCB_PROP_MODE_REPLACE, runtime->root_window, runtime->atoms.net_supporting_wm_check, XCB_ATOM_WINDOW, 32, 1, &runtime->wm_check_window);
    xcb_change_property(runtime->connection, XCB_PROP_MODE_REPLACE, runtime->wm_check_window, runtime->atoms.net_supporting_wm_check, XCB_ATOM_WINDOW, 32, 1, &runtime->wm_check_window);
    xcb_change_property(runtime->connection, XCB_PROP_MODE_REPLACE, runtime->wm_check_window, runtime->atoms.net_wm_name, runtime->atoms.utf8_string, 8, (u32)strlen(wm_name), wm_name);

    if (runtime->atoms.wm_s0 != XCB_ATOM_NONE) {
        xcb_set_selection_owner(runtime->connection, runtime->wm_check_window, runtime->atoms.wm_s0, XCB_CURRENT_TIME);
    }

    xcb_atom_t supported_atoms[] = {
        runtime->atoms.net_supported,
        runtime->atoms.net_supporting_wm_check,
        runtime->atoms.net_wm_name,
        runtime->atoms.net_wm_state,
        runtime->atoms.net_wm_state_fullscreen,
        runtime->atoms.net_wm_state_maximized_vertical,
        runtime->atoms.net_wm_state_maximized_horizontal,
        runtime->atoms.net_wm_state_focused,
        runtime->atoms.net_wm_state_modal,
        runtime->atoms.net_wm_window_type,
        runtime->atoms.net_wm_window_type_normal,
        runtime->atoms.net_wm_window_type_dialog,
        runtime->atoms.net_wm_window_type_utility,
        runtime->atoms.net_wm_window_type_toolbar,
        runtime->atoms.net_wm_window_type_splash,
        runtime->atoms.net_wm_window_type_menu,
        runtime->atoms.net_wm_window_type_dropdown_menu,
        runtime->atoms.net_wm_window_type_popup_menu,
        runtime->atoms.net_wm_window_type_tooltip,
        runtime->atoms.net_wm_window_type_notification,
        runtime->atoms.net_active_window,
        runtime->atoms.net_client_list,
        runtime->atoms.net_client_list_stacking,
        runtime->atoms.net_wm_moveresize,
        runtime->atoms.net_close_window,
    };

    xcb_change_property(runtime->connection,
                        XCB_PROP_MODE_REPLACE,
                        runtime->root_window,
                        runtime->atoms.net_supported,
                        XCB_ATOM_ATOM,
                        32,
                        (u32)(sizeof(supported_atoms) / sizeof(supported_atoms[0])),
                        supported_atoms);

    int xcb_file_descriptor = xcb_get_file_descriptor(runtime->connection);
    runtime->xcb_event_source = wl_event_loop_add_fd(wayland_state->event_loop,
                                                     xcb_file_descriptor,
                                                     WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
                                                     xwayland_xcb_event_handler,
                                                     runtime);

    xcb_query_tree_cookie_t tree_cookie = xcb_query_tree(runtime->connection, runtime->root_window);
    xcb_query_tree_reply_t *tree_reply  = xcb_query_tree_reply(runtime->connection, tree_cookie, NULL);

    if (tree_reply != NULL) {
        int child_count               = xcb_query_tree_children_length(tree_reply);
        const xcb_window_t *children  = xcb_query_tree_children(tree_reply);

        for (int i = 0; i < child_count; i++) {
            xcb_window_t child_window = children[i];

            if (child_window == runtime->wm_check_window) continue;

            xcb_get_geometry_cookie_t geometry_cookie = xcb_get_geometry(runtime->connection, child_window);
            xcb_get_window_attributes_cookie_t child_attributes_cookie = xcb_get_window_attributes(runtime->connection, child_window);
            xcb_get_geometry_reply_t *geometry_reply = xcb_get_geometry_reply(runtime->connection, geometry_cookie, NULL);
            xcb_get_window_attributes_reply_t *child_attributes_reply = xcb_get_window_attributes_reply(runtime->connection, child_attributes_cookie, NULL);

            if (geometry_reply != NULL && child_attributes_reply != NULL) {
                Rectangle_Integer geometry = {
                    .x      = geometry_reply->x,
                    .y      = geometry_reply->y,
                    .width  = geometry_reply->width,
                    .height = geometry_reply->height,
                };
                Xwayland_Window *window = xwayland_create_window(child_window, geometry, child_attributes_reply->override_redirect != 0);
                window->x11_mapped      = (child_attributes_reply->map_state == XCB_MAP_STATE_VIEWABLE);

                u32 mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
                xcb_change_window_attributes(runtime->connection, child_window, XCB_CW_EVENT_MASK, &mask);

                if (window->x11_mapped) {
                    xwayland_read_all_window_properties(runtime, window);
                    xwayland_try_associate_window(window);
                }
            }

            free(geometry_reply);
            free(child_attributes_reply);
        }

        free(tree_reply);
    }

    runtime->ready = true;
    platform_set_xwayland_display_name(runtime->display_name);
    xcb_flush(runtime->connection);

    xcb_generic_event_t *queued_event = NULL;

    while ((queued_event = xcb_poll_for_queued_event(runtime->connection)) != NULL) {
        xwayland_dispatch_xcb_event(runtime, queued_event);
        free(queued_event);
    }

    xcb_flush(runtime->connection);
    fprintf(stderr, "XWayland ready on DISPLAY=%s\n", runtime->display_name);
    return true;
}

static int xwayland_ready_pipe_handler(int file_descriptor, uint32_t mask, void *user_data) {
    Xwayland_Runtime_State *runtime = user_data;

    char buffer[32];
    ssize_t bytes_read = read(file_descriptor, buffer, sizeof(buffer));

    if (runtime->ready_event_source != NULL) {
        wl_event_source_remove(runtime->ready_event_source);
        runtime->ready_event_source = NULL;
    }

    xwayland_close_descriptor(&runtime->ready_read_file_descriptor);

    if (bytes_read <= 0 || (mask & WL_EVENT_ERROR) != 0) {
        fprintf(stderr, "Warning: XWayland failed to signal readiness\n");
        xwayland_shutdown();
        return 0;
    }

    if (!xwayland_connect_window_manager(runtime)) {
        xwayland_shutdown();
    }

    return 0;
}

static void xwayland_client_destroy_listener(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Xwayland_Runtime_State *runtime = wl_container_of(listener, runtime, client_destroy_listener);
    runtime->wayland_client         = NULL;

    if (runtime->has_client_destroy_listener) {
        wl_list_remove(&runtime->client_destroy_listener.link);
        runtime->has_client_destroy_listener = false;
    }

    if (!runtime->shutdown_in_progress) {
        fprintf(stderr, "Warning: XWayland Wayland client disconnected\n");
        xwayland_shutdown();
    }
}

bool xwayland_initialize(void) {
    if (wayland_state == NULL || wayland_state->display == NULL || wayland_state->event_loop == NULL) {
        return false;
    }

    if (wayland_state->xwayland_runtime_state != NULL) {
        return true;
    }

    wayland_xwayland_shell_set_restricted(true);

    if (!platform_command_exists_in_path("Xwayland")) {
        fprintf(stderr, "Info: Xwayland binary not found in PATH; X11 support disabled\n");
        return false;
    }

    Xwayland_Runtime_State *runtime          = memory_allocate(default_allocator, sizeof(Xwayland_Runtime_State));
    runtime->display_number                  = -1;
    runtime->listen_unix_file_descriptor     = -1;
    runtime->listen_abstract_file_descriptor = -1;
    runtime->ready_read_file_descriptor      = -1;
    runtime->wm_socket_file_descriptor       = -1;
    runtime->child_process_id                = -1;

    if (!xwayland_open_display_sockets(runtime)) {
        memory_free(default_allocator, runtime);
        return false;
    }

    int wayland_socket_pair[2] = { -1, -1 };
    int wm_socket_pair[2]      = { -1, -1 };
    int ready_pipe[2]          = { -1, -1 };

    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, wayland_socket_pair) < 0 ||
        socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, wm_socket_pair) < 0 ||
        pipe(ready_pipe) < 0) {
        fprintf(stderr, "Warning: failed to create XWayland IPC sockets: %s\n", strerror(errno));
        xwayland_close_descriptor(&wayland_socket_pair[0]);
        xwayland_close_descriptor(&wayland_socket_pair[1]);
        xwayland_close_descriptor(&wm_socket_pair[0]);
        xwayland_close_descriptor(&wm_socket_pair[1]);
        xwayland_close_descriptor(&ready_pipe[0]);
        xwayland_close_descriptor(&ready_pipe[1]);
        xwayland_close_descriptor(&runtime->listen_unix_file_descriptor);
        xwayland_close_descriptor(&runtime->listen_abstract_file_descriptor);
        unlink(runtime->socket_file_path);
        unlink(runtime->lock_file_path);
        memory_free(default_allocator, runtime);
        return false;
    }

    xwayland_set_close_on_exec(ready_pipe[0], true);
    xwayland_set_close_on_exec(ready_pipe[1], true);

    runtime->wayland_client = wl_client_create(wayland_state->display, wayland_socket_pair[0]);

    if (runtime->wayland_client == NULL) {
        fprintf(stderr, "Warning: failed to create wl_client for XWayland\n");
        xwayland_close_descriptor(&wayland_socket_pair[0]);
        xwayland_close_descriptor(&wayland_socket_pair[1]);
        xwayland_close_descriptor(&wm_socket_pair[0]);
        xwayland_close_descriptor(&wm_socket_pair[1]);
        xwayland_close_descriptor(&ready_pipe[0]);
        xwayland_close_descriptor(&ready_pipe[1]);
        xwayland_close_descriptor(&runtime->listen_unix_file_descriptor);
        xwayland_close_descriptor(&runtime->listen_abstract_file_descriptor);
        unlink(runtime->socket_file_path);
        unlink(runtime->lock_file_path);
        memory_free(default_allocator, runtime);
        return false;
    }

    wayland_xwayland_shell_set_allowed_client(runtime->wayland_client);

    runtime->client_destroy_listener.notify = xwayland_client_destroy_listener;
    wl_client_add_destroy_listener(runtime->wayland_client, &runtime->client_destroy_listener);
    runtime->has_client_destroy_listener = true;

    pid_t process_id = fork();

    if (process_id < 0) {
        fprintf(stderr, "Warning: failed to fork Xwayland: %s\n", strerror(errno));
        runtime->shutdown_in_progress = true;
        wl_list_remove(&runtime->client_destroy_listener.link);
        runtime->has_client_destroy_listener = false;
        wl_client_destroy(runtime->wayland_client);
        runtime->wayland_client = NULL;
        wayland_xwayland_shell_set_allowed_client(NULL);
        wayland_xwayland_shell_set_restricted(true);
        xwayland_close_descriptor(&wayland_socket_pair[1]);
        xwayland_close_descriptor(&wm_socket_pair[0]);
        xwayland_close_descriptor(&wm_socket_pair[1]);
        xwayland_close_descriptor(&ready_pipe[0]);
        xwayland_close_descriptor(&ready_pipe[1]);
        xwayland_close_descriptor(&runtime->listen_unix_file_descriptor);
        xwayland_close_descriptor(&runtime->listen_abstract_file_descriptor);
        unlink(runtime->socket_file_path);
        unlink(runtime->lock_file_path);
        memory_free(default_allocator, runtime);
        return false;
    }

    if (process_id == 0) {
        xwayland_set_close_on_exec(wayland_socket_pair[1], false);
        xwayland_set_close_on_exec(wm_socket_pair[1], false);
        xwayland_set_close_on_exec(ready_pipe[1], false);
        xwayland_set_close_on_exec(runtime->listen_unix_file_descriptor, false);

        if (runtime->listen_abstract_file_descriptor >= 0) {
            xwayland_set_close_on_exec(runtime->listen_abstract_file_descriptor, false);
        }

        char wayland_socket_string[32];
        char wm_socket_string[32];
        char ready_pipe_string[32];
        char unix_listen_string[32];
        char abstract_listen_string[32];

        snprintf(wayland_socket_string, sizeof(wayland_socket_string), "%d", wayland_socket_pair[1]);
        snprintf(wm_socket_string, sizeof(wm_socket_string), "%d", wm_socket_pair[1]);
        snprintf(ready_pipe_string, sizeof(ready_pipe_string), "%d", ready_pipe[1]);
        snprintf(unix_listen_string, sizeof(unix_listen_string), "%d", runtime->listen_unix_file_descriptor);

        setenv("WAYLAND_SOCKET", wayland_socket_string, 1);
        unsetenv("WAYLAND_DISPLAY");
        unsetenv("DISPLAY");

        sigset_t empty_mask;
        sigemptyset(&empty_mask);
        sigprocmask(SIG_SETMASK, &empty_mask, NULL);

        signal(SIGCHLD, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);

        char *arguments[16];
        int argument_count = 0;

        arguments[argument_count++] = "Xwayland";
        arguments[argument_count++] = runtime->display_name;
        arguments[argument_count++] = "-rootless";
        arguments[argument_count++] = "-noreset";
        arguments[argument_count++] = "-listenfd";
        arguments[argument_count++] = unix_listen_string;

        if (runtime->listen_abstract_file_descriptor >= 0) {
            snprintf(abstract_listen_string, sizeof(abstract_listen_string), "%d", runtime->listen_abstract_file_descriptor);
            arguments[argument_count++] = "-listenfd";
            arguments[argument_count++] = abstract_listen_string;
        }

        arguments[argument_count++] = "-wm";
        arguments[argument_count++] = wm_socket_string;
        arguments[argument_count++] = "-displayfd";
        arguments[argument_count++] = ready_pipe_string;
        arguments[argument_count++] = NULL;

        execvp("Xwayland", arguments);
        _exit(127);
    }

    runtime->child_process_id           = process_id;
    runtime->wm_socket_file_descriptor  = wm_socket_pair[0];
    runtime->ready_read_file_descriptor = ready_pipe[0];
    runtime->initialized                = true;

    xwayland_close_descriptor(&wayland_socket_pair[1]);
    xwayland_close_descriptor(&wm_socket_pair[1]);
    xwayland_close_descriptor(&ready_pipe[1]);
    xwayland_close_descriptor(&runtime->listen_unix_file_descriptor);
    xwayland_close_descriptor(&runtime->listen_abstract_file_descriptor);

    wayland_state->xwayland_runtime_state = runtime;
    runtime->ready_event_source           = wl_event_loop_add_fd(wayland_state->event_loop,
                                                                 runtime->ready_read_file_descriptor,
                                                                 WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
                                                                 xwayland_ready_pipe_handler,
                                                                 runtime);
    return true;
}

void xwayland_shutdown(void) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || runtime->shutdown_in_progress) return;

    runtime->shutdown_in_progress = true;
    platform_set_xwayland_display_name(NULL);

    if (runtime->ready_event_source != NULL) {
        wl_event_source_remove(runtime->ready_event_source);
        runtime->ready_event_source = NULL;
    }

    if (runtime->xcb_event_source != NULL) {
        wl_event_source_remove(runtime->xcb_event_source);
        runtime->xcb_event_source = NULL;
    }

    if (runtime->connection != NULL) {
        xcb_disconnect(runtime->connection);
        runtime->connection = NULL;
    }

    Xwayland_Window *window           = NULL;
    Xwayland_Window *temporary_window = NULL;

    wl_list_for_each_safe(window, temporary_window, &wayland_state->xwayland_windows, link) {
        xwayland_destroy_window_entry(window);
    }

    if (runtime->has_client_destroy_listener) {
        wl_list_remove(&runtime->client_destroy_listener.link);
        runtime->has_client_destroy_listener = false;
    }

    if (runtime->wayland_client != NULL) {
        wl_client_destroy(runtime->wayland_client);
        runtime->wayland_client = NULL;
    }

    if (runtime->child_process_id > 0) {
        kill(runtime->child_process_id, SIGTERM);
        runtime->child_process_id = -1;
    }

    xwayland_close_descriptor(&runtime->ready_read_file_descriptor);
    xwayland_close_descriptor(&runtime->wm_socket_file_descriptor);
    xwayland_close_descriptor(&runtime->listen_unix_file_descriptor);
    xwayland_close_descriptor(&runtime->listen_abstract_file_descriptor);

    if (runtime->socket_file_path[0] != '\0') {
        unlink(runtime->socket_file_path);
    }

    if (runtime->lock_file_path[0] != '\0') {
        unlink(runtime->lock_file_path);
    }

    wayland_state->xwayland_runtime_state = NULL;
    wayland_xwayland_shell_set_allowed_client(NULL);
    wayland_xwayland_shell_set_restricted(true);
    memory_free(default_allocator, runtime);
}

const char *xwayland_get_display_name(void) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || !runtime->ready) return NULL;

    return runtime->display_name;
}

void xwayland_handle_surface_serial_committed(Wayland_Surface *surface, u64 serial) {
    if (surface == NULL || serial == 0 || wayland_state == NULL) return;

    Xwayland_Window *window = NULL;

    wl_list_for_each(window, &wayland_state->xwayland_windows, link) {
        if (window->has_surface_serial && window->surface_serial == serial) {
            xwayland_associate_surface_with_window(window, surface);
            return;
        }
    }
}

void xwayland_handle_surface_committed(Wayland_Surface *surface) {
    if (surface == NULL) return;

    Xwayland_Window *window = xwayland_find_window_by_surface(surface);

    if (window == NULL || !xwayland_window_is_in_list(window)) return;

    if (!window->override_redirect) {
        xwayland_sync_window_mapped_state(window);
    } else {
        backend_schedule_all_outputs();
    }
}

void xwayland_handle_surface_destroyed(Wayland_Surface *surface) {
    if (surface == NULL) return;

    Xwayland_Window *window = xwayland_find_window_by_surface(surface);

    if (window == NULL) return;

    if (window->managed_window != NULL) {
        if (window->managed_window->mapped) {
            window_unmap(window->managed_window);
        }

        window->managed_window->surface = NULL;
    }

    window->surface = NULL;
}

void xwayland_window_configure(Xwayland_Window *xwayland_window, Rectangle_Integer geometry, bool force) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || runtime->connection == NULL || xwayland_window == NULL) return;

    int border_width = 0;

    if (xwayland_window->managed_window != NULL &&
        xwayland_window->managed_window->mode != WINDOW_MODE_FULLSCREEN &&
        xwayland_window->managed_window->mode != WINDOW_MODE_MAXIMIZED) {
        border_width = settings.border_width;
    }

    Rectangle_Integer content = rectangle_integer_inset(geometry, border_width);
    content.width             = MAX(1, content.width);
    content.height            = MAX(1, content.height);

    if (!force &&
        xwayland_window->geometry.x == content.x &&
        xwayland_window->geometry.y == content.y &&
        xwayland_window->geometry.width == content.width &&
        xwayland_window->geometry.height == content.height) {
        return;
    }

    xwayland_window->geometry = content;

    u32 values[5] = {
        (u32)(s32)content.x,
        (u32)(s32)content.y,
        (u32)content.width,
        (u32)content.height,
        0,
    };

    xcb_configure_window(runtime->connection,
                         xwayland_window->window_id,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
                             XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT |
                             XCB_CONFIG_WINDOW_BORDER_WIDTH,
                         values);
    xcb_flush(runtime->connection);
}

void xwayland_window_set_focused(Xwayland_Window *xwayland_window) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || runtime->connection == NULL || xwayland_window == NULL) return;

    u32 previous_focused_id    = runtime->focused_window_id;
    runtime->focused_window_id = xwayland_window->window_id;

    if (previous_focused_id != XCB_NONE && previous_focused_id != xwayland_window->window_id) {
        Xwayland_Window *previous_window = xwayland_find_window_by_id(previous_focused_id);

        if (previous_window != NULL) {
            xwayland_write_net_wm_state_property(runtime, previous_window);
        }
    }

    xwayland_write_net_wm_state_property(runtime, xwayland_window);

    if (xwayland_window->supports_take_focus) {
        xwayland_send_client_message(runtime,
                                     xwayland_window->window_id,
                                     runtime->atoms.wm_protocols,
                                     runtime->atoms.wm_take_focus,
                                     XCB_CURRENT_TIME,
                                     0, 0, 0);
    }

    xcb_set_input_focus(runtime->connection, XCB_INPUT_FOCUS_POINTER_ROOT, xwayland_window->window_id, XCB_CURRENT_TIME);
    xcb_change_property(runtime->connection, XCB_PROP_MODE_REPLACE, runtime->root_window, runtime->atoms.net_active_window, XCB_ATOM_WINDOW, 32, 1, &xwayland_window->window_id);
    xcb_flush(runtime->connection);
}

void xwayland_clear_focus(void) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || runtime->connection == NULL) return;

    u32 previous_focused_id    = runtime->focused_window_id;
    runtime->focused_window_id = XCB_NONE;

    if (previous_focused_id != XCB_NONE) {
        Xwayland_Window *previous_window = xwayland_find_window_by_id(previous_focused_id);

        if (previous_window != NULL) {
            xwayland_write_net_wm_state_property(runtime, previous_window);
        }
    }

    xcb_window_t none_window = XCB_NONE;
    xcb_set_input_focus(runtime->connection, XCB_INPUT_FOCUS_POINTER_ROOT, XCB_NONE, XCB_CURRENT_TIME);
    xcb_change_property(runtime->connection, XCB_PROP_MODE_REPLACE, runtime->root_window, runtime->atoms.net_active_window, XCB_ATOM_WINDOW, 32, 1, &none_window);
    xcb_flush(runtime->connection);
}

void xwayland_window_request_close(Xwayland_Window *xwayland_window) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || runtime->connection == NULL || xwayland_window == NULL) return;

    if (xwayland_window->supports_delete_window) {
        xwayland_send_client_message(runtime,
                                     xwayland_window->window_id,
                                     runtime->atoms.wm_protocols,
                                     runtime->atoms.wm_delete_window,
                                     XCB_CURRENT_TIME,
                                     0, 0, 0);
    } else {
        xcb_destroy_window(runtime->connection, xwayland_window->window_id);
    }

    xcb_flush(runtime->connection);
}

void xwayland_window_update_fullscreen_state(Xwayland_Window *xwayland_window, bool fullscreen) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || runtime->connection == NULL || xwayland_window == NULL) return;

    xwayland_window->fullscreen = fullscreen;
    xwayland_write_net_wm_state_property(runtime, xwayland_window);
    xcb_flush(runtime->connection);
}

void xwayland_window_update_maximized_state(Xwayland_Window *xwayland_window, bool maximized) {
    Xwayland_Runtime_State *runtime = xwayland_get_runtime();

    if (runtime == NULL || runtime->connection == NULL || xwayland_window == NULL) return;

    xwayland_window->maximized = maximized;
    xwayland_write_net_wm_state_property(runtime, xwayland_window);
    xcb_flush(runtime->connection);
}

void xwayland_emit_override_redirect_to_scene(Scene_Command_Buffer *output_buffer) {
    if (output_buffer == NULL || wayland_state == NULL) return;

    Xwayland_Window *window = NULL;

    wl_list_for_each(window, &wayland_state->xwayland_windows, link) {
        if (!window->override_redirect || !window->x11_mapped || window->surface == NULL || !window->surface->mapped) {
            continue;
        }

        scene_emit_surface_tree(output_buffer, window->surface, (float32)window->geometry.x, (float32)window->geometry.y, 1.0f);
    }
}

static Wayland_Surface *xwayland_find_surface_in_tree(Wayland_Surface *surface, float64 origin_x, float64 origin_y, float64 target_x, float64 target_y, float64 *output_surface_x, float64 *output_surface_y, int depth) {
    if (surface == NULL || depth > 32) return NULL;

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each_reverse(subsurface, &surface->subsurfaces_above, link) {
        Wayland_Surface *hit = xwayland_find_surface_in_tree(subsurface->surface,
                                                             origin_x + (float64)subsurface->position_x,
                                                             origin_y + (float64)subsurface->position_y,
                                                             target_x, target_y,
                                                             output_surface_x, output_surface_y,
                                                             depth + 1);

        if (hit != NULL) return hit;
    }

    float64 draw_x  = origin_x + (float64)surface->buffer_offset_x;
    float64 draw_y  = origin_y + (float64)surface->buffer_offset_y;
    float64 local_x = target_x - draw_x;
    float64 local_y = target_y - draw_y;

    if (wayland_surface_accepts_input_at(surface, local_x, local_y)) {
        if (output_surface_x != NULL) *output_surface_x = local_x;
        if (output_surface_y != NULL) *output_surface_y = local_y;
        return surface;
    }

    wl_list_for_each_reverse(subsurface, &surface->subsurfaces_below, link) {
        Wayland_Surface *hit = xwayland_find_surface_in_tree(subsurface->surface,
                                                             origin_x + (float64)subsurface->position_x,
                                                             origin_y + (float64)subsurface->position_y,
                                                             target_x, target_y,
                                                             output_surface_x, output_surface_y,
                                                             depth + 1);

        if (hit != NULL) return hit;
    }

    return NULL;
}

Wayland_Surface *xwayland_find_override_redirect_surface_at(float64 x, float64 y, float64 *output_surface_x, float64 *output_surface_y) {
    if (wayland_state == NULL) return NULL;

    Xwayland_Window *window = NULL;

    wl_list_for_each_reverse(window, &wayland_state->xwayland_windows, link) {
        if (!window->override_redirect || !window->x11_mapped || window->surface == NULL || !window->surface->mapped) {
            continue;
        }

        Wayland_Surface *hit = xwayland_find_surface_in_tree(window->surface,
                                                             (float64)window->geometry.x,
                                                             (float64)window->geometry.y,
                                                             x, y,
                                                             output_surface_x, output_surface_y,
                                                             0);

        if (hit != NULL) return hit;
    }

    return NULL;
}

static bool xwayland_find_surface_origin_in_tree(const Wayland_Surface *root, const Wayland_Surface *target, float64 origin_x, float64 origin_y, float64 *output_draw_x, float64 *output_draw_y, int depth) {
    if (root == NULL || target == NULL || depth > 32) return false;

    if (root == target) {
        if (output_draw_x != NULL) *output_draw_x = origin_x + (float64)root->buffer_offset_x;
        if (output_draw_y != NULL) *output_draw_y = origin_y + (float64)root->buffer_offset_y;
        return true;
    }

    Wayland_Subsurface *subsurface = NULL;

    wl_list_for_each(subsurface, &root->subsurfaces_above, link) {
        if (xwayland_find_surface_origin_in_tree(subsurface->surface, target,
                                                 origin_x + (float64)subsurface->position_x,
                                                 origin_y + (float64)subsurface->position_y,
                                                 output_draw_x, output_draw_y,
                                                 depth + 1)) {
            return true;
        }
    }

    wl_list_for_each(subsurface, &root->subsurfaces_below, link) {
        if (xwayland_find_surface_origin_in_tree(subsurface->surface, target,
                                                 origin_x + (float64)subsurface->position_x,
                                                 origin_y + (float64)subsurface->position_y,
                                                 output_draw_x, output_draw_y,
                                                 depth + 1)) {
            return true;
        }
    }

    return false;
}

bool xwayland_find_override_redirect_surface_origin(const Wayland_Surface *target, float64 *output_draw_x, float64 *output_draw_y) {
    if (target == NULL || wayland_state == NULL) return false;

    Xwayland_Window *window = NULL;

    wl_list_for_each(window, &wayland_state->xwayland_windows, link) {
        if (!window->override_redirect || !window->x11_mapped || window->surface == NULL || !window->surface->mapped) {
            continue;
        }

        if (xwayland_find_surface_origin_in_tree(window->surface, target, (float64)window->geometry.x, (float64)window->geometry.y, output_draw_x, output_draw_y, 0)) {
            return true;
        }
    }

    return false;
}

#else

bool xwayland_initialize(void) {
    wayland_xwayland_shell_set_restricted(true);
    return false;
}

void xwayland_shutdown(void) {
}

const char *xwayland_get_display_name(void) {
    return NULL;
}

void xwayland_handle_surface_serial_committed(Wayland_Surface *surface, u64 serial) {
    UNUSED(surface);
    UNUSED(serial);
}

void xwayland_handle_surface_committed(Wayland_Surface *surface) {
    UNUSED(surface);
}

void xwayland_handle_surface_destroyed(Wayland_Surface *surface) {
    UNUSED(surface);
}

void xwayland_window_configure(Xwayland_Window *xwayland_window, Rectangle_Integer geometry, bool force) {
    UNUSED(xwayland_window);
    UNUSED(geometry);
    UNUSED(force);
}

void xwayland_window_set_focused(Xwayland_Window *xwayland_window) {
    UNUSED(xwayland_window);
}

void xwayland_clear_focus(void) {
}

void xwayland_window_request_close(Xwayland_Window *xwayland_window) {
    UNUSED(xwayland_window);
}

void xwayland_window_update_fullscreen_state(Xwayland_Window *xwayland_window, bool fullscreen) {
    UNUSED(xwayland_window);
    UNUSED(fullscreen);
}

void xwayland_window_update_maximized_state(Xwayland_Window *xwayland_window, bool maximized) {
    UNUSED(xwayland_window);
    UNUSED(maximized);
}

void xwayland_emit_override_redirect_to_scene(Scene_Command_Buffer *output_buffer) {
    UNUSED(output_buffer);
}

Wayland_Surface *xwayland_find_override_redirect_surface_at(float64 x, float64 y, float64 *output_surface_x, float64 *output_surface_y) {
    UNUSED(x);
    UNUSED(y);
    UNUSED(output_surface_x);
    UNUSED(output_surface_y);
    return NULL;
}

bool xwayland_find_override_redirect_surface_origin(const Wayland_Surface *target, float64 *output_draw_x, float64 *output_draw_y) {
    UNUSED(target);
    UNUSED(output_draw_x);
    UNUSED(output_draw_y);
    return false;
}

#endif
