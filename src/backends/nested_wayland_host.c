#if defined(__linux__)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#elif defined(__OpenBSD__)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _BSD_SOURCE
#define _BSD_SOURCE
#endif
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef __BSD_VISIBLE
#define __BSD_VISIBLE 1
#endif
#elif defined(__APPLE__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#endif

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#include "xdg-shell-client-protocol.h"
#include "tablet-v2-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"

#define NESTED_MAXIMUM_TABLET_PATHS 4
#define NESTED_MAXIMUM_TABLET_PAD_GROUPS 16
#define NESTED_MAXIMUM_TABLET_PAD_BUTTONS 64
#define NESTED_MAXIMUM_TABLET_PAD_CONTROLS 16

typedef struct nested_tablet_tool_frame {
    uint32_t time_milliseconds;
    bool has_proximity_change;
    bool proximity_in;
    bool has_tip_change;
    bool tip_down;
    bool has_position;
    double global_x;
    double global_y;
    bool has_pressure;
    uint32_t pressure_value;
    bool has_distance;
    uint32_t distance_value;
    bool has_tilt;
    double tilt_x;
    double tilt_y;
    bool has_rotation;
    double rotation_degrees;
    bool has_slider;
    int32_t slider_value;
    bool has_wheel;
    double wheel_degrees;
    int32_t wheel_clicks;
    bool has_button;
    uint32_t button_code;
    bool button_pressed;
} Nested_Tablet_Tool_Frame;

typedef struct nested_tablet_pad_group_info {
    uint32_t mode_count;
    uint32_t buttons[NESTED_MAXIMUM_TABLET_PAD_BUTTONS];
    int button_count;
    uint32_t rings[NESTED_MAXIMUM_TABLET_PAD_CONTROLS];
    int ring_count;
    uint32_t strips[NESTED_MAXIMUM_TABLET_PAD_CONTROLS];
    int strip_count;
    uint32_t dials[NESTED_MAXIMUM_TABLET_PAD_CONTROLS];
    int dial_count;
} Nested_Tablet_Pad_Group_Info;

typedef struct nested_tablet_pad_info {
    char path[256];
    uint32_t button_count;
    uint32_t ring_count;
    uint32_t strip_count;
    uint32_t dial_count;
    Nested_Tablet_Pad_Group_Info groups[NESTED_MAXIMUM_TABLET_PAD_GROUPS];
    int group_count;
} Nested_Tablet_Pad_Info;

typedef struct nested_wayland_host_callbacks {
    void *user_data;
    void (*on_resize)(void *user_data, int physical_width, int physical_height, float scale);
    void (*on_close)(void *user_data);
    void (*on_key)(void *user_data, uint32_t time_milliseconds, uint32_t evdev_keycode, bool pressed);
    void (*on_keyboard_leave)(void *user_data);
    void (*on_modifiers)(void *user_data, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group);
    void (*on_pointer_motion)(void *user_data, uint32_t time_milliseconds, double x, double y);
    void (*on_pointer_button)(void *user_data, uint32_t time_milliseconds, uint32_t button_code, bool pressed);
    void (*on_pointer_axis)(void *user_data, uint32_t time_milliseconds, bool horizontal, double delta_value);
    void (*on_frame_ready)(void *user_data);
    void (*on_tablet_added)(void *user_data, void *host_tablet, const char *name, uint32_t vendor_identifier, uint32_t product_identifier, bool has_vendor_product_identifier, uint32_t bus_type, bool has_bus_type, const char *const *paths, int path_count);
    void (*on_tablet_removed)(void *user_data, void *host_tablet);
    void (*on_tablet_tool_added)(void *user_data, void *host_tool, uint32_t tool_type, uint64_t hardware_serial, bool has_hardware_serial, uint64_t hardware_identifier_wacom, bool has_hardware_identifier_wacom, uint32_t capability_mask);
    void (*on_tablet_tool_removed)(void *user_data, void *host_tool);
    void (*on_tablet_tool_frame)(void *user_data, void *host_tablet, void *host_tool, const Nested_Tablet_Tool_Frame *frame);
    void (*on_tablet_pad_added)(void *user_data, void *host_pad, const Nested_Tablet_Pad_Info *info);
    void (*on_tablet_pad_removed)(void *user_data, void *host_pad);
    void (*on_tablet_pad_button)(void *user_data, void *host_pad, uint32_t time_milliseconds, uint32_t button_index, bool pressed);
    void (*on_tablet_pad_mode_switch)(void *user_data, void *host_pad, uint32_t time_milliseconds, uint32_t group_index, uint32_t mode);
    void (*on_tablet_pad_ring)(void *user_data, void *host_pad, uint32_t time_milliseconds, uint32_t ring_index, bool has_angle, double angle_degrees, bool is_stop, bool is_finger_source);
    void (*on_tablet_pad_strip)(void *user_data, void *host_pad, uint32_t time_milliseconds, uint32_t strip_index, bool has_position, uint32_t position_value, bool is_stop, bool is_finger_source);
    void (*on_tablet_pad_dial)(void *user_data, void *host_pad, uint32_t time_milliseconds, uint32_t dial_index, int32_t delta_value120);
} Nested_Wayland_Host_Callbacks;

typedef struct host_tablet_entry {
    struct wl_list link;
    struct nested_wayland_host *host;
    struct zwp_tablet_v2 *proxy;
    char name[256];
    uint32_t vendor_identifier;
    uint32_t product_identifier;
    bool has_vendor_product_identifier;
    uint32_t bus_type;
    bool has_bus_type;
    char paths[NESTED_MAXIMUM_TABLET_PATHS][256];
    int path_count;
} Host_Tablet_Entry;

typedef struct host_tablet_tool_entry {
    struct wl_list link;
    struct nested_wayland_host *host;
    struct zwp_tablet_tool_v2 *proxy;
    uint32_t tool_type;
    uint64_t hardware_serial;
    bool has_hardware_serial;
    uint64_t hardware_identifier_wacom;
    bool has_hardware_identifier_wacom;
    uint32_t capability_mask;
    Host_Tablet_Entry *current_tablet;
    Nested_Tablet_Tool_Frame pending_frame;
} Host_Tablet_Tool_Entry;

struct host_tablet_pad_entry;

typedef struct host_tablet_pad_ring_entry {
    struct wl_list link;
    struct host_tablet_pad_entry *pad;
    struct zwp_tablet_pad_ring_v2 *proxy;
    uint32_t ring_index;
    bool pending_has_angle;
    double pending_angle;
    bool pending_is_stop;
    bool pending_is_finger_source;
} Host_Tablet_Pad_Ring_Entry;

typedef struct host_tablet_pad_strip_entry {
    struct wl_list link;
    struct host_tablet_pad_entry *pad;
    struct zwp_tablet_pad_strip_v2 *proxy;
    uint32_t strip_index;
    bool pending_has_position;
    uint32_t pending_position;
    bool pending_is_stop;
    bool pending_is_finger_source;
} Host_Tablet_Pad_Strip_Entry;

typedef struct host_tablet_pad_dial_entry {
    struct wl_list link;
    struct host_tablet_pad_entry *pad;
    struct zwp_tablet_pad_dial_v2 *proxy;
    uint32_t dial_index;
    bool pending_has_delta;
    int32_t pending_delta;
} Host_Tablet_Pad_Dial_Entry;

typedef struct host_tablet_pad_group_entry {
    struct wl_list link;
    struct host_tablet_pad_entry *pad;
    struct zwp_tablet_pad_group_v2 *proxy;
    uint32_t group_index;
    struct wl_list rings;
    struct wl_list strips;
    struct wl_list dials;
} Host_Tablet_Pad_Group_Entry;

typedef struct host_tablet_pad_entry {
    struct wl_list link;
    struct nested_wayland_host *host;
    struct zwp_tablet_pad_v2 *proxy;
    Nested_Tablet_Pad_Info info;
    struct wl_list groups;
} Host_Tablet_Pad_Entry;

typedef struct nested_wayland_host {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct xdg_wm_base *xdg_wm_base;
    struct wl_seat *seat;
    struct wl_keyboard *keyboard;
    struct wl_pointer *pointer;
    struct zwp_tablet_manager_v2 *tablet_manager;
    struct zwp_tablet_seat_v2 *tablet_seat;
    struct wp_viewporter *viewporter;
    struct wp_fractional_scale_manager_v1 *fractional_scale_manager;
    struct wp_viewport *viewport;
    struct wp_fractional_scale_v1 *fractional_scale;
    struct wl_list host_tablets;
    struct wl_list host_tablet_tools;
    struct wl_list host_tablet_pads;

    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *xdg_toplevel;
    struct wl_egl_window *egl_window;
    struct wl_callback *frame_callback;

    EGLDisplay egl_display;
    EGLConfig egl_config;
    EGLContext egl_context;
    EGLSurface egl_surface;

    int width;
    int height;
    int physical_width;
    int physical_height;
    float override_scale;
    float host_scale;
    float effective_scale;
    int pending_width;
    int pending_height;
    bool configured;
    bool frame_callback_pending;

    Nested_Wayland_Host_Callbacks callbacks;
} Nested_Wayland_Host;

static void host_load_extension_symbol(const char *symbol_name, void *output_pointer) {
    __eglMustCastToProperFunctionPointerType address = eglGetProcAddress(symbol_name);
    memcpy(output_pointer, &address, sizeof(address));
}

static void host_xdg_wm_base_ping(void *data, struct xdg_wm_base *xdg_wm_base, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(xdg_wm_base, serial);
}

static const struct xdg_wm_base_listener host_xdg_wm_base_listener = {
    .ping = host_xdg_wm_base_ping,
};

static void host_keyboard_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int32_t file_descriptor, uint32_t size) {
    (void)data;
    (void)keyboard;
    (void)format;
    (void)size;

    if (file_descriptor >= 0) {
        close(file_descriptor);
    }
}

static void host_keyboard_enter(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface, struct wl_array *keys) {
    (void)data;
    (void)keyboard;
    (void)serial;
    (void)surface;
    (void)keys;
}

static void host_keyboard_leave(void *data, struct wl_keyboard *keyboard, uint32_t serial, struct wl_surface *surface) {
    (void)keyboard;
    (void)serial;
    (void)surface;

    Nested_Wayland_Host *host = data;

    if (host->callbacks.on_keyboard_leave != NULL) {
        host->callbacks.on_keyboard_leave(host->callbacks.user_data);
    }
}

static void host_keyboard_key(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t time_milliseconds, uint32_t keycode, uint32_t state) {
    (void)keyboard;
    (void)serial;

    Nested_Wayland_Host *host = data;

    if (host->callbacks.on_key != NULL) {
        host->callbacks.on_key(host->callbacks.user_data, time_milliseconds, keycode, state == WL_KEYBOARD_KEY_STATE_PRESSED);
    }
}

static void host_keyboard_modifiers(void *data, struct wl_keyboard *keyboard, uint32_t serial, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    (void)keyboard;
    (void)serial;

    Nested_Wayland_Host *host = data;

    if (host->callbacks.on_modifiers != NULL) {
        host->callbacks.on_modifiers(host->callbacks.user_data, depressed, latched, locked, group);
    }
}

static void host_keyboard_repeat_info(void *data, struct wl_keyboard *keyboard, int32_t rate, int32_t delay) {
    (void)data;
    (void)keyboard;
    (void)rate;
    (void)delay;
}

static const struct wl_keyboard_listener host_keyboard_listener = {
    .keymap      = host_keyboard_keymap,
    .enter       = host_keyboard_enter,
    .leave       = host_keyboard_leave,
    .key         = host_keyboard_key,
    .modifiers   = host_keyboard_modifiers,
    .repeat_info = host_keyboard_repeat_info,
};

static void host_pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface, wl_fixed_t surface_x, wl_fixed_t surface_y) {
    (void)serial;
    (void)surface;

    Nested_Wayland_Host *host = data;
    wl_pointer_set_cursor(pointer, serial, NULL, 0, 0);

    if (host->callbacks.on_pointer_motion != NULL) {
        host->callbacks.on_pointer_motion(host->callbacks.user_data, 0, wl_fixed_to_double(surface_x), wl_fixed_to_double(surface_y));
    }
}

static void host_pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial, struct wl_surface *surface) {
    (void)data;
    (void)pointer;
    (void)serial;
    (void)surface;
}

static void host_pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time_milliseconds, wl_fixed_t surface_x, wl_fixed_t surface_y) {
    (void)pointer;

    Nested_Wayland_Host *host = data;

    if (host->callbacks.on_pointer_motion != NULL) {
        host->callbacks.on_pointer_motion(host->callbacks.user_data, time_milliseconds, wl_fixed_to_double(surface_x), wl_fixed_to_double(surface_y));
    }
}

static void host_pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial, uint32_t time_milliseconds, uint32_t button_code, uint32_t state) {
    (void)pointer;
    (void)serial;

    Nested_Wayland_Host *host = data;

    if (host->callbacks.on_pointer_button != NULL) {
        host->callbacks.on_pointer_button(host->callbacks.user_data, time_milliseconds, button_code, state == WL_POINTER_BUTTON_STATE_PRESSED);
    }
}

static void host_pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time_milliseconds, uint32_t axis, wl_fixed_t value) {
    (void)pointer;

    Nested_Wayland_Host *host = data;

    if (host->callbacks.on_pointer_axis != NULL) {
        bool horizontal = (axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL);
        host->callbacks.on_pointer_axis(host->callbacks.user_data, time_milliseconds, horizontal, wl_fixed_to_double(value));
    }
}

static void host_pointer_frame(void *data, struct wl_pointer *pointer) {
    (void)data;
    (void)pointer;
}

static void host_pointer_axis_source(void *data, struct wl_pointer *pointer, uint32_t axis_source) {
    (void)data;
    (void)pointer;
    (void)axis_source;
}

static void host_pointer_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time_milliseconds, uint32_t axis) {
    (void)data;
    (void)pointer;
    (void)time_milliseconds;
    (void)axis;
}

static void host_pointer_axis_discrete(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t discrete) {
    (void)data;
    (void)pointer;
    (void)axis;
    (void)discrete;
}

static void host_pointer_axis_value120(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t value120) {
    (void)data;
    (void)pointer;
    (void)axis;
    (void)value120;
}

static void host_pointer_axis_relative_direction(void *data, struct wl_pointer *pointer, uint32_t axis, uint32_t direction) {
    (void)data;
    (void)pointer;
    (void)axis;
    (void)direction;
}

static const struct wl_pointer_listener host_pointer_listener = {
    .enter                   = host_pointer_enter,
    .leave                   = host_pointer_leave,
    .motion                  = host_pointer_motion,
    .button                  = host_pointer_button,
    .axis                    = host_pointer_axis,
    .frame                   = host_pointer_frame,
    .axis_source             = host_pointer_axis_source,
    .axis_stop               = host_pointer_axis_stop,
    .axis_discrete           = host_pointer_axis_discrete,
    .axis_value120           = host_pointer_axis_value120,
    .axis_relative_direction = host_pointer_axis_relative_direction,
};

static void host_seat_capabilities(void *data, struct wl_seat *seat, uint32_t capabilities) {
    Nested_Wayland_Host *host = data;

    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && host->keyboard == NULL) {
        host->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(host->keyboard, &host_keyboard_listener, host);
    } else if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD) && host->keyboard != NULL) {
        wl_keyboard_destroy(host->keyboard);
        host->keyboard = NULL;
    }

    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) && host->pointer == NULL) {
        host->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(host->pointer, &host_pointer_listener, host);
    } else if (!(capabilities & WL_SEAT_CAPABILITY_POINTER) && host->pointer != NULL) {
        wl_pointer_destroy(host->pointer);
        host->pointer = NULL;
    }
}

static void host_seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener host_seat_listener = {
    .capabilities = host_seat_capabilities,
    .name         = host_seat_name,
};

static void host_ensure_tablet_seat(Nested_Wayland_Host *host);

static void host_tablet_entry_destroy(Host_Tablet_Entry *entry) {
    if (entry == NULL) return;

    if (entry->proxy != NULL) {
        zwp_tablet_v2_destroy(entry->proxy);
        entry->proxy = NULL;
    }

    wl_list_remove(&entry->link);
    free(entry);
}

static void host_tablet_tool_entry_destroy(Host_Tablet_Tool_Entry *entry) {
    if (entry == NULL) return;

    if (entry->proxy != NULL) {
        zwp_tablet_tool_v2_destroy(entry->proxy);
        entry->proxy = NULL;
    }

    wl_list_remove(&entry->link);
    free(entry);
}

static void host_tablet_pad_entry_destroy(Host_Tablet_Pad_Entry *entry) {
    if (entry == NULL) return;

    Host_Tablet_Pad_Group_Entry *group           = NULL;
    Host_Tablet_Pad_Group_Entry *temporary_group = NULL;

    wl_list_for_each_safe(group, temporary_group, &entry->groups, link) {
        Host_Tablet_Pad_Ring_Entry *ring           = NULL;
        Host_Tablet_Pad_Ring_Entry *temporary_ring = NULL;

        wl_list_for_each_safe(ring, temporary_ring, &group->rings, link) {
            if (ring->proxy != NULL) zwp_tablet_pad_ring_v2_destroy(ring->proxy);
            wl_list_remove(&ring->link);
            free(ring);
        }

        Host_Tablet_Pad_Strip_Entry *strip           = NULL;
        Host_Tablet_Pad_Strip_Entry *temporary_strip = NULL;

        wl_list_for_each_safe(strip, temporary_strip, &group->strips, link) {
            if (strip->proxy != NULL) zwp_tablet_pad_strip_v2_destroy(strip->proxy);
            wl_list_remove(&strip->link);
            free(strip);
        }

        Host_Tablet_Pad_Dial_Entry *dial           = NULL;
        Host_Tablet_Pad_Dial_Entry *temporary_dial = NULL;

        wl_list_for_each_safe(dial, temporary_dial, &group->dials, link) {
            if (dial->proxy != NULL) zwp_tablet_pad_dial_v2_destroy(dial->proxy);
            wl_list_remove(&dial->link);
            free(dial);
        }

        if (group->proxy != NULL) zwp_tablet_pad_group_v2_destroy(group->proxy);
        wl_list_remove(&group->link);
        free(group);
    }

    if (entry->proxy != NULL) {
        zwp_tablet_pad_v2_destroy(entry->proxy);
        entry->proxy = NULL;
    }

    wl_list_remove(&entry->link);
    free(entry);
}

static void host_tablet_name(void *data, struct zwp_tablet_v2 *proxy, const char *name) {
    (void)proxy;

    Host_Tablet_Entry *entry = data;

    if (name != NULL) {
        snprintf(entry->name, sizeof(entry->name), "%s", name);
    }
}

static void host_tablet_id(void *data, struct zwp_tablet_v2 *proxy, uint32_t vendor_identifier, uint32_t product_identifier) {
    (void)proxy;

    Host_Tablet_Entry *entry             = data;
    entry->vendor_identifier             = vendor_identifier;
    entry->product_identifier            = product_identifier;
    entry->has_vendor_product_identifier = true;
}

static void host_tablet_path(void *data, struct zwp_tablet_v2 *proxy, const char *path) {
    (void)proxy;

    Host_Tablet_Entry *entry = data;

    if (path != NULL && path[0] != '\0' && entry->path_count < NESTED_MAXIMUM_TABLET_PATHS) {
        snprintf(entry->paths[entry->path_count], sizeof(entry->paths[0]), "%s", path);
        entry->path_count += 1;
    }
}

static void host_tablet_bustype(void *data, struct zwp_tablet_v2 *proxy, uint32_t bus_type) {
    (void)proxy;

    Host_Tablet_Entry *entry = data;
    entry->bus_type          = bus_type;
    entry->has_bus_type      = true;
}

static void host_tablet_done(void *data, struct zwp_tablet_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Entry *entry = data;

    if (entry->host->callbacks.on_tablet_added != NULL) {
        const char *path_pointers[NESTED_MAXIMUM_TABLET_PATHS];

        for (int i = 0; i < entry->path_count; i++) {
            path_pointers[i] = entry->paths[i];
        }

        entry->host->callbacks.on_tablet_added(entry->host->callbacks.user_data,
                                                 entry,
                                                 entry->name,
                                                 entry->vendor_identifier,
                                                 entry->product_identifier,
                                                 entry->has_vendor_product_identifier,
                                                 entry->bus_type,
                                                 entry->has_bus_type,
                                                 path_pointers,
                                                 entry->path_count);
    }
}

static void host_tablet_removed(void *data, struct zwp_tablet_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Entry *entry = data;

    if (entry->host->callbacks.on_tablet_removed != NULL) {
        entry->host->callbacks.on_tablet_removed(entry->host->callbacks.user_data, entry);
    }

    host_tablet_entry_destroy(entry);
}

static const struct zwp_tablet_v2_listener host_tablet_listener = {
    .name    = host_tablet_name,
    .id      = host_tablet_id,
    .path    = host_tablet_path,
    .done    = host_tablet_done,
    .removed = host_tablet_removed,
    .bustype = host_tablet_bustype,
};

static void host_tablet_tool_type(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t tool_type) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry = data;
    entry->tool_type              = tool_type;
}

static void host_tablet_tool_hardware_serial(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t serial_high, uint32_t serial_low) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry = data;
    entry->hardware_serial        = ((uint64_t)serial_high << 32) | (uint64_t)serial_low;
    entry->has_hardware_serial    = true;
}

static void host_tablet_tool_hardware_id_wacom(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t identifier_high, uint32_t identifier_low) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry        = data;
    entry->hardware_identifier_wacom     = ((uint64_t)identifier_high << 32) | (uint64_t)identifier_low;
    entry->has_hardware_identifier_wacom = true;
}

static void host_tablet_tool_capability(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t capability) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry = data;

    if (capability < 32U) {
        entry->capability_mask |= (1U << capability);
    }
}

static void host_tablet_tool_done(void *data, struct zwp_tablet_tool_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry = data;

    if (entry->host->callbacks.on_tablet_tool_added != NULL) {
        entry->host->callbacks.on_tablet_tool_added(entry->host->callbacks.user_data,
                                                      entry,
                                                      entry->tool_type,
                                                      entry->hardware_serial,
                                                      entry->has_hardware_serial,
                                                      entry->hardware_identifier_wacom,
                                                      entry->has_hardware_identifier_wacom,
                                                      entry->capability_mask);
    }
}

static void host_tablet_tool_removed(void *data, struct zwp_tablet_tool_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry = data;

    if (entry->host->callbacks.on_tablet_tool_removed != NULL) {
        entry->host->callbacks.on_tablet_tool_removed(entry->host->callbacks.user_data, entry);
    }

    host_tablet_tool_entry_destroy(entry);
}

static void host_tablet_tool_proximity_in(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t serial, struct zwp_tablet_v2 *tablet_proxy, struct wl_surface *surface) {
    (void)surface;

    Host_Tablet_Tool_Entry *entry = data;
    zwp_tablet_tool_v2_set_cursor(proxy, serial, NULL, 0, 0);

    entry->current_tablet                     = (tablet_proxy != NULL) ? zwp_tablet_v2_get_user_data(tablet_proxy) : NULL;
    entry->pending_frame.has_proximity_change = true;
    entry->pending_frame.proximity_in         = true;
}

static void host_tablet_tool_proximity_out(void *data, struct zwp_tablet_tool_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry             = data;
    entry->pending_frame.has_proximity_change = true;
    entry->pending_frame.proximity_in         = false;
}

static void host_tablet_tool_down(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t serial) {
    (void)proxy;
    (void)serial;

    Host_Tablet_Tool_Entry *entry       = data;
    entry->pending_frame.has_tip_change = true;
    entry->pending_frame.tip_down       = true;
}

static void host_tablet_tool_up(void *data, struct zwp_tablet_tool_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry       = data;
    entry->pending_frame.has_tip_change = true;
    entry->pending_frame.tip_down       = false;
}

static void host_tablet_tool_motion(void *data, struct zwp_tablet_tool_v2 *proxy, wl_fixed_t x, wl_fixed_t y) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry     = data;
    entry->pending_frame.has_position = true;
    entry->pending_frame.global_x     = wl_fixed_to_double(x);
    entry->pending_frame.global_y     = wl_fixed_to_double(y);
}

static void host_tablet_tool_pressure(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t pressure) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry       = data;
    entry->pending_frame.has_pressure   = true;
    entry->pending_frame.pressure_value = pressure;
}

static void host_tablet_tool_distance(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t distance) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry       = data;
    entry->pending_frame.has_distance   = true;
    entry->pending_frame.distance_value = distance;
}

static void host_tablet_tool_tilt(void *data, struct zwp_tablet_tool_v2 *proxy, wl_fixed_t tilt_x, wl_fixed_t tilt_y) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry = data;
    entry->pending_frame.has_tilt = true;
    entry->pending_frame.tilt_x   = wl_fixed_to_double(tilt_x);
    entry->pending_frame.tilt_y   = wl_fixed_to_double(tilt_y);
}

static void host_tablet_tool_rotation(void *data, struct zwp_tablet_tool_v2 *proxy, wl_fixed_t degrees) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry         = data;
    entry->pending_frame.has_rotation     = true;
    entry->pending_frame.rotation_degrees = wl_fixed_to_double(degrees);
}

static void host_tablet_tool_slider(void *data, struct zwp_tablet_tool_v2 *proxy, int32_t position) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry     = data;
    entry->pending_frame.has_slider   = true;
    entry->pending_frame.slider_value = position;
}

static void host_tablet_tool_wheel(void *data, struct zwp_tablet_tool_v2 *proxy, wl_fixed_t degrees, int32_t clicks) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry      = data;
    entry->pending_frame.has_wheel     = true;
    entry->pending_frame.wheel_degrees = wl_fixed_to_double(degrees);
    entry->pending_frame.wheel_clicks  = clicks;
}

static void host_tablet_tool_button(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t serial, uint32_t button, uint32_t state) {
    (void)proxy;
    (void)serial;

    Host_Tablet_Tool_Entry *entry       = data;
    entry->pending_frame.has_button     = true;
    entry->pending_frame.button_code    = button;
    entry->pending_frame.button_pressed = (state == ZWP_TABLET_TOOL_V2_BUTTON_STATE_PRESSED);
}

static void host_tablet_tool_frame(void *data, struct zwp_tablet_tool_v2 *proxy, uint32_t time_milliseconds) {
    (void)proxy;

    Host_Tablet_Tool_Entry *entry          = data;
    entry->pending_frame.time_milliseconds = time_milliseconds;

    if (entry->host->callbacks.on_tablet_tool_frame != NULL) {
        entry->host->callbacks.on_tablet_tool_frame(entry->host->callbacks.user_data,
                                                      entry->current_tablet,
                                                      entry,
                                                      &entry->pending_frame);
    }

    if (entry->pending_frame.has_proximity_change && !entry->pending_frame.proximity_in) {
        entry->current_tablet = NULL;
    }

    memset(&entry->pending_frame, 0, sizeof(entry->pending_frame));
}

static const struct zwp_tablet_tool_v2_listener host_tablet_tool_listener = {
    .type              = host_tablet_tool_type,
    .hardware_serial   = host_tablet_tool_hardware_serial,
    .hardware_id_wacom = host_tablet_tool_hardware_id_wacom,
    .capability        = host_tablet_tool_capability,
    .done              = host_tablet_tool_done,
    .removed           = host_tablet_tool_removed,
    .proximity_in      = host_tablet_tool_proximity_in,
    .proximity_out     = host_tablet_tool_proximity_out,
    .down              = host_tablet_tool_down,
    .up                = host_tablet_tool_up,
    .motion            = host_tablet_tool_motion,
    .pressure          = host_tablet_tool_pressure,
    .distance          = host_tablet_tool_distance,
    .tilt              = host_tablet_tool_tilt,
    .rotation          = host_tablet_tool_rotation,
    .slider            = host_tablet_tool_slider,
    .wheel             = host_tablet_tool_wheel,
    .button            = host_tablet_tool_button,
    .frame             = host_tablet_tool_frame,
};

static void host_tablet_pad_ring_source(void *data, struct zwp_tablet_pad_ring_v2 *proxy, uint32_t source) {
    (void)proxy;

    Host_Tablet_Pad_Ring_Entry *ring = data;
    ring->pending_is_finger_source   = (source == ZWP_TABLET_PAD_RING_V2_SOURCE_FINGER);
}

static void host_tablet_pad_ring_angle(void *data, struct zwp_tablet_pad_ring_v2 *proxy, wl_fixed_t degrees) {
    (void)proxy;

    Host_Tablet_Pad_Ring_Entry *ring = data;
    ring->pending_has_angle          = true;
    ring->pending_angle              = wl_fixed_to_double(degrees);
}

static void host_tablet_pad_ring_stop(void *data, struct zwp_tablet_pad_ring_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Pad_Ring_Entry *ring = data;
    ring->pending_is_stop            = true;
}

static void host_tablet_pad_ring_frame(void *data, struct zwp_tablet_pad_ring_v2 *proxy, uint32_t time_milliseconds) {
    (void)proxy;

    Host_Tablet_Pad_Ring_Entry *ring = data;

    if (ring->pad != NULL && ring->pad->host->callbacks.on_tablet_pad_ring != NULL) {
        ring->pad->host->callbacks.on_tablet_pad_ring(ring->pad->host->callbacks.user_data,
                                                      ring->pad,
                                                      time_milliseconds,
                                                      ring->ring_index,
                                                      ring->pending_has_angle,
                                                      ring->pending_angle,
                                                      ring->pending_is_stop,
                                                      ring->pending_is_finger_source);
    }

    ring->pending_has_angle        = false;
    ring->pending_angle            = 0.0;
    ring->pending_is_stop          = false;
    ring->pending_is_finger_source = false;
}

static const struct zwp_tablet_pad_ring_v2_listener host_tablet_pad_ring_listener = {
    .source = host_tablet_pad_ring_source,
    .angle  = host_tablet_pad_ring_angle,
    .stop   = host_tablet_pad_ring_stop,
    .frame  = host_tablet_pad_ring_frame,
};

static void host_tablet_pad_strip_source(void *data, struct zwp_tablet_pad_strip_v2 *proxy, uint32_t source) {
    (void)proxy;

    Host_Tablet_Pad_Strip_Entry *strip = data;
    strip->pending_is_finger_source    = (source == ZWP_TABLET_PAD_STRIP_V2_SOURCE_FINGER);
}

static void host_tablet_pad_strip_position(void *data, struct zwp_tablet_pad_strip_v2 *proxy, uint32_t position) {
    (void)proxy;

    Host_Tablet_Pad_Strip_Entry *strip = data;
    strip->pending_has_position        = true;
    strip->pending_position            = position;
}

static void host_tablet_pad_strip_stop(void *data, struct zwp_tablet_pad_strip_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Pad_Strip_Entry *strip = data;
    strip->pending_is_stop             = true;
}

static void host_tablet_pad_strip_frame(void *data, struct zwp_tablet_pad_strip_v2 *proxy, uint32_t time_milliseconds) {
    (void)proxy;

    Host_Tablet_Pad_Strip_Entry *strip = data;

    if (strip->pad != NULL && strip->pad->host->callbacks.on_tablet_pad_strip != NULL) {
        strip->pad->host->callbacks.on_tablet_pad_strip(strip->pad->host->callbacks.user_data,
                                                        strip->pad,
                                                        time_milliseconds,
                                                        strip->strip_index,
                                                        strip->pending_has_position,
                                                        strip->pending_position,
                                                        strip->pending_is_stop,
                                                        strip->pending_is_finger_source);
    }

    strip->pending_has_position     = false;
    strip->pending_position         = 0;
    strip->pending_is_stop          = false;
    strip->pending_is_finger_source = false;
}

static const struct zwp_tablet_pad_strip_v2_listener host_tablet_pad_strip_listener = {
    .source   = host_tablet_pad_strip_source,
    .position = host_tablet_pad_strip_position,
    .stop     = host_tablet_pad_strip_stop,
    .frame    = host_tablet_pad_strip_frame,
};

static void host_tablet_pad_dial_delta(void *data, struct zwp_tablet_pad_dial_v2 *proxy, int32_t value120) {
    (void)proxy;

    Host_Tablet_Pad_Dial_Entry *dial = data;
    dial->pending_has_delta          = true;
    dial->pending_delta             += value120;
}

static void host_tablet_pad_dial_frame(void *data, struct zwp_tablet_pad_dial_v2 *proxy, uint32_t time_milliseconds) {
    (void)proxy;

    Host_Tablet_Pad_Dial_Entry *dial = data;

    if (dial->pending_has_delta && dial->pad != NULL && dial->pad->host->callbacks.on_tablet_pad_dial != NULL) {
        dial->pad->host->callbacks.on_tablet_pad_dial(dial->pad->host->callbacks.user_data,
                                                      dial->pad,
                                                      time_milliseconds,
                                                      dial->dial_index,
                                                      dial->pending_delta);
    }

    dial->pending_has_delta = false;
    dial->pending_delta     = 0;
}

static const struct zwp_tablet_pad_dial_v2_listener host_tablet_pad_dial_listener = {
    .delta = host_tablet_pad_dial_delta,
    .frame = host_tablet_pad_dial_frame,
};

static void host_tablet_pad_group_buttons(void *data, struct zwp_tablet_pad_group_v2 *proxy, struct wl_array *buttons) {
    (void)proxy;

    Host_Tablet_Pad_Group_Entry *group = data;

    if (group->group_index >= NESTED_MAXIMUM_TABLET_PAD_GROUPS || buttons == NULL) return;

    Nested_Tablet_Pad_Group_Info *group_info = &group->pad->info.groups[group->group_index];
    group_info->button_count                 = 0;

    uint32_t *button_pointer = NULL;
    wl_array_for_each(button_pointer, buttons) {
        if (group_info->button_count < NESTED_MAXIMUM_TABLET_PAD_BUTTONS) {
            group_info->buttons[group_info->button_count++] = *button_pointer;
        }
    }
}

static void host_tablet_pad_group_ring(void *data, struct zwp_tablet_pad_group_v2 *proxy, struct zwp_tablet_pad_ring_v2 *ring_proxy) {
    (void)proxy;

    Host_Tablet_Pad_Group_Entry *group = data;
    Host_Tablet_Pad_Ring_Entry *ring   = calloc(1, sizeof(Host_Tablet_Pad_Ring_Entry));

    if (ring == NULL) {
        zwp_tablet_pad_ring_v2_destroy(ring_proxy);
        return;
    }

    ring->pad        = group->pad;
    ring->proxy      = ring_proxy;
    ring->ring_index = group->pad->info.ring_count++;

    if (group->group_index < NESTED_MAXIMUM_TABLET_PAD_GROUPS) {
        Nested_Tablet_Pad_Group_Info *group_info = &group->pad->info.groups[group->group_index];

        if (group_info->ring_count < NESTED_MAXIMUM_TABLET_PAD_CONTROLS) {
            group_info->rings[group_info->ring_count++] = ring->ring_index;
        }
    }

    wl_list_insert(&group->rings, &ring->link);
    zwp_tablet_pad_ring_v2_add_listener(ring_proxy, &host_tablet_pad_ring_listener, ring);
}

static void host_tablet_pad_group_strip(void *data, struct zwp_tablet_pad_group_v2 *proxy, struct zwp_tablet_pad_strip_v2 *strip_proxy) {
    (void)proxy;

    Host_Tablet_Pad_Group_Entry *group = data;
    Host_Tablet_Pad_Strip_Entry *strip = calloc(1, sizeof(Host_Tablet_Pad_Strip_Entry));

    if (strip == NULL) {
        zwp_tablet_pad_strip_v2_destroy(strip_proxy);
        return;
    }

    strip->pad         = group->pad;
    strip->proxy       = strip_proxy;
    strip->strip_index = group->pad->info.strip_count++;

    if (group->group_index < NESTED_MAXIMUM_TABLET_PAD_GROUPS) {
        Nested_Tablet_Pad_Group_Info *group_info = &group->pad->info.groups[group->group_index];

        if (group_info->strip_count < NESTED_MAXIMUM_TABLET_PAD_CONTROLS) {
            group_info->strips[group_info->strip_count++] = strip->strip_index;
        }
    }

    wl_list_insert(&group->strips, &strip->link);
    zwp_tablet_pad_strip_v2_add_listener(strip_proxy, &host_tablet_pad_strip_listener, strip);
}

static void host_tablet_pad_group_modes(void *data, struct zwp_tablet_pad_group_v2 *proxy, uint32_t modes) {
    (void)proxy;

    Host_Tablet_Pad_Group_Entry *group = data;

    if (group->group_index < NESTED_MAXIMUM_TABLET_PAD_GROUPS) {
        group->pad->info.groups[group->group_index].mode_count = (modes > 0U) ? modes : 1U;
    }
}

static void host_tablet_pad_group_done(void *data, struct zwp_tablet_pad_group_v2 *proxy) {
    (void)data;
    (void)proxy;
}

static void host_tablet_pad_group_mode_switch(void *data, struct zwp_tablet_pad_group_v2 *proxy, uint32_t time_milliseconds, uint32_t serial, uint32_t mode) {
    (void)proxy;
    (void)serial;

    Host_Tablet_Pad_Group_Entry *group = data;

    if (group->pad != NULL && group->pad->host->callbacks.on_tablet_pad_mode_switch != NULL) {
        group->pad->host->callbacks.on_tablet_pad_mode_switch(group->pad->host->callbacks.user_data,
                                                              group->pad,
                                                              time_milliseconds,
                                                              group->group_index,
                                                              mode);
    }
}

static void host_tablet_pad_group_dial(void *data, struct zwp_tablet_pad_group_v2 *proxy, struct zwp_tablet_pad_dial_v2 *dial_proxy) {
    (void)proxy;

    Host_Tablet_Pad_Group_Entry *group = data;
    Host_Tablet_Pad_Dial_Entry *dial   = calloc(1, sizeof(Host_Tablet_Pad_Dial_Entry));

    if (dial == NULL) {
        zwp_tablet_pad_dial_v2_destroy(dial_proxy);
        return;
    }

    dial->pad        = group->pad;
    dial->proxy      = dial_proxy;
    dial->dial_index = group->pad->info.dial_count++;

    if (group->group_index < NESTED_MAXIMUM_TABLET_PAD_GROUPS) {
        Nested_Tablet_Pad_Group_Info *group_info = &group->pad->info.groups[group->group_index];

        if (group_info->dial_count < NESTED_MAXIMUM_TABLET_PAD_CONTROLS) {
            group_info->dials[group_info->dial_count++] = dial->dial_index;
        }
    }

    wl_list_insert(&group->dials, &dial->link);
    zwp_tablet_pad_dial_v2_add_listener(dial_proxy, &host_tablet_pad_dial_listener, dial);
}

static const struct zwp_tablet_pad_group_v2_listener host_tablet_pad_group_listener = {
    .buttons     = host_tablet_pad_group_buttons,
    .ring        = host_tablet_pad_group_ring,
    .strip       = host_tablet_pad_group_strip,
    .modes       = host_tablet_pad_group_modes,
    .done        = host_tablet_pad_group_done,
    .mode_switch = host_tablet_pad_group_mode_switch,
    .dial        = host_tablet_pad_group_dial,
};

static void host_tablet_pad_group(void *data, struct zwp_tablet_pad_v2 *proxy, struct zwp_tablet_pad_group_v2 *group_proxy) {
    (void)proxy;

    Host_Tablet_Pad_Entry *pad         = data;
    Host_Tablet_Pad_Group_Entry *group = calloc(1, sizeof(Host_Tablet_Pad_Group_Entry));

    if (group == NULL) {
        zwp_tablet_pad_group_v2_destroy(group_proxy);
        return;
    }

    group->pad         = pad;
    group->proxy       = group_proxy;
    group->group_index = (uint32_t)pad->info.group_count;
    wl_list_init(&group->rings);
    wl_list_init(&group->strips);
    wl_list_init(&group->dials);

    if (pad->info.group_count < NESTED_MAXIMUM_TABLET_PAD_GROUPS) {
        pad->info.groups[pad->info.group_count].mode_count = 1U;
        pad->info.group_count += 1;
    }

    wl_list_insert(&pad->groups, &group->link);
    zwp_tablet_pad_group_v2_add_listener(group_proxy, &host_tablet_pad_group_listener, group);
}

static void host_tablet_pad_path(void *data, struct zwp_tablet_pad_v2 *proxy, const char *path) {
    (void)proxy;

    Host_Tablet_Pad_Entry *pad = data;

    if (path != NULL) {
        snprintf(pad->info.path, sizeof(pad->info.path), "%s", path);
    }
}

static void host_tablet_pad_buttons(void *data, struct zwp_tablet_pad_v2 *proxy, uint32_t buttons) {
    (void)proxy;

    Host_Tablet_Pad_Entry *pad = data;
    pad->info.button_count     = buttons;
}

static void host_tablet_pad_done(void *data, struct zwp_tablet_pad_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Pad_Entry *pad = data;

    if (pad->host->callbacks.on_tablet_pad_added != NULL) {
        pad->host->callbacks.on_tablet_pad_added(pad->host->callbacks.user_data, pad, &pad->info);
    }
}

static void host_tablet_pad_button(void *data, struct zwp_tablet_pad_v2 *proxy, uint32_t time_milliseconds, uint32_t button_index, uint32_t state) {
    (void)proxy;

    Host_Tablet_Pad_Entry *pad = data;

    if (pad->host->callbacks.on_tablet_pad_button != NULL) {
        pad->host->callbacks.on_tablet_pad_button(pad->host->callbacks.user_data,
                                                  pad,
                                                  time_milliseconds,
                                                  button_index,
                                                  state == ZWP_TABLET_PAD_V2_BUTTON_STATE_PRESSED);
    }
}

static void host_tablet_pad_enter(void *data, struct zwp_tablet_pad_v2 *proxy, uint32_t serial, struct zwp_tablet_v2 *tablet_proxy, struct wl_surface *surface) {
    (void)data;
    (void)proxy;
    (void)serial;
    (void)tablet_proxy;
    (void)surface;
}

static void host_tablet_pad_leave(void *data, struct zwp_tablet_pad_v2 *proxy, uint32_t serial, struct wl_surface *surface) {
    (void)data;
    (void)proxy;
    (void)serial;
    (void)surface;
}

static void host_tablet_pad_removed(void *data, struct zwp_tablet_pad_v2 *proxy) {
    (void)proxy;

    Host_Tablet_Pad_Entry *pad = data;

    if (pad->host->callbacks.on_tablet_pad_removed != NULL) {
        pad->host->callbacks.on_tablet_pad_removed(pad->host->callbacks.user_data, pad);
    }

    host_tablet_pad_entry_destroy(pad);
}

static const struct zwp_tablet_pad_v2_listener host_tablet_pad_listener = {
    .group   = host_tablet_pad_group,
    .path    = host_tablet_pad_path,
    .buttons = host_tablet_pad_buttons,
    .done    = host_tablet_pad_done,
    .button  = host_tablet_pad_button,
    .enter   = host_tablet_pad_enter,
    .leave   = host_tablet_pad_leave,
    .removed = host_tablet_pad_removed,
};

static void host_tablet_seat_tablet_added(void *data, struct zwp_tablet_seat_v2 *tablet_seat, struct zwp_tablet_v2 *tablet_proxy) {
    (void)tablet_seat;

    Nested_Wayland_Host *host = data;
    Host_Tablet_Entry *entry  = calloc(1, sizeof(Host_Tablet_Entry));

    if (entry == NULL) {
        zwp_tablet_v2_destroy(tablet_proxy);
        return;
    }

    entry->host  = host;
    entry->proxy = tablet_proxy;
    wl_list_insert(&host->host_tablets, &entry->link);
    zwp_tablet_v2_add_listener(tablet_proxy, &host_tablet_listener, entry);
}

static void host_tablet_seat_tool_added(void *data, struct zwp_tablet_seat_v2 *tablet_seat, struct zwp_tablet_tool_v2 *tool_proxy) {
    (void)tablet_seat;

    Nested_Wayland_Host *host      = data;
    Host_Tablet_Tool_Entry *entry  = calloc(1, sizeof(Host_Tablet_Tool_Entry));

    if (entry == NULL) {
        zwp_tablet_tool_v2_destroy(tool_proxy);
        return;
    }

    entry->host  = host;
    entry->proxy = tool_proxy;
    wl_list_insert(&host->host_tablet_tools, &entry->link);
    zwp_tablet_tool_v2_add_listener(tool_proxy, &host_tablet_tool_listener, entry);
}

static void host_tablet_seat_pad_added(void *data, struct zwp_tablet_seat_v2 *tablet_seat, struct zwp_tablet_pad_v2 *pad_proxy) {
    (void)tablet_seat;

    Nested_Wayland_Host *host     = data;
    Host_Tablet_Pad_Entry *entry  = calloc(1, sizeof(Host_Tablet_Pad_Entry));

    if (entry == NULL) {
        zwp_tablet_pad_v2_destroy(pad_proxy);
        return;
    }

    entry->host  = host;
    entry->proxy = pad_proxy;
    wl_list_init(&entry->groups);
    wl_list_insert(&host->host_tablet_pads, &entry->link);
    zwp_tablet_pad_v2_add_listener(pad_proxy, &host_tablet_pad_listener, entry);
}

static const struct zwp_tablet_seat_v2_listener host_tablet_seat_listener = {
    .tablet_added = host_tablet_seat_tablet_added,
    .tool_added   = host_tablet_seat_tool_added,
    .pad_added    = host_tablet_seat_pad_added,
};

static void host_ensure_tablet_seat(Nested_Wayland_Host *host) {
    if (host == NULL || host->tablet_seat != NULL) return;
    if (host->tablet_manager == NULL || host->seat == NULL) return;

    host->tablet_seat = zwp_tablet_manager_v2_get_tablet_seat(host->tablet_manager, host->seat);

    if (host->tablet_seat != NULL) {
        zwp_tablet_seat_v2_add_listener(host->tablet_seat, &host_tablet_seat_listener, host);
    }
}

static void host_registry_global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    Nested_Wayland_Host *host = data;

    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        uint32_t bind_version = (version < 4U) ? version : 4U;
        host->compositor      = wl_registry_bind(registry, name, &wl_compositor_interface, bind_version);
    } else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
        uint32_t bind_version = (version < 2U) ? version : 2U;
        host->xdg_wm_base     = wl_registry_bind(registry, name, &xdg_wm_base_interface, bind_version);
        xdg_wm_base_add_listener(host->xdg_wm_base, &host_xdg_wm_base_listener, host);
    } else if (strcmp(interface, wl_seat_interface.name) == 0 && host->seat == NULL) {
        uint32_t bind_version = (version < 5U) ? version : 5U;
        host->seat            = wl_registry_bind(registry, name, &wl_seat_interface, bind_version);
        wl_seat_add_listener(host->seat, &host_seat_listener, host);
        host_ensure_tablet_seat(host);
    } else if (strcmp(interface, zwp_tablet_manager_v2_interface.name) == 0 && host->tablet_manager == NULL) {
        uint32_t bind_version = (version < 2U) ? version : 2U;
        host->tablet_manager  = wl_registry_bind(registry, name, &zwp_tablet_manager_v2_interface, bind_version);
        host_ensure_tablet_seat(host);
    } else if (strcmp(interface, wp_viewporter_interface.name) == 0 && host->viewporter == NULL) {
        uint32_t bind_version = (version < 1U) ? version : 1U;
        host->viewporter      = wl_registry_bind(registry, name, &wp_viewporter_interface, bind_version);
    } else if (strcmp(interface, wp_fractional_scale_manager_v1_interface.name) == 0 && host->fractional_scale_manager == NULL) {
        uint32_t bind_version          = (version < 1U) ? version : 1U;
        host->fractional_scale_manager = wl_registry_bind(registry, name, &wp_fractional_scale_manager_v1_interface, bind_version);
    }
}

static void host_apply_output_geometry(Nested_Wayland_Host *host, bool notify_callback) {
    if (host == NULL) return;

    float scale = (host->override_scale > 0.0f) ? host->override_scale : host->host_scale;

    if (scale <= 0.0f) {
        scale = 1.0f;
    }

    int next_physical_width  = host->width;
    int next_physical_height = host->height;

    if (host->viewport != NULL) {
        next_physical_width  = (int)((float)host->width * scale + 0.5f);
        next_physical_height = (int)((float)host->height * scale + 0.5f);

        if (next_physical_width < 1) next_physical_width = 1;
        if (next_physical_height < 1) next_physical_height = 1;

        wp_viewport_set_destination(host->viewport, host->width, host->height);
    } else {
        scale = 1.0f;
    }

    bool changed = (next_physical_width != host->physical_width ||
                    next_physical_height != host->physical_height ||
                    scale != host->effective_scale);

    host->physical_width  = next_physical_width;
    host->physical_height = next_physical_height;
    host->effective_scale = scale;

    if (host->egl_window != NULL) {
        wl_egl_window_resize(host->egl_window, host->physical_width, host->physical_height, 0, 0);
    }

    if (notify_callback && changed && host->callbacks.on_resize != NULL) {
        host->callbacks.on_resize(host->callbacks.user_data, host->physical_width, host->physical_height, host->effective_scale);
    }
}

static void host_fractional_scale_preferred_scale(void *data, struct wp_fractional_scale_v1 *fractional_scale, uint32_t scale) {
    (void)fractional_scale;

    Nested_Wayland_Host *host = data;
    host->host_scale          = (scale > 0U) ? ((float)scale / 120.0f) : 1.0f;

    if (host->configured) {
        host_apply_output_geometry(host, true);
    }
}

static const struct wp_fractional_scale_v1_listener host_fractional_scale_listener = {
    .preferred_scale = host_fractional_scale_preferred_scale,
};

static void host_registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener host_registry_listener = {
    .global        = host_registry_global,
    .global_remove = host_registry_global_remove,
};

static void host_xdg_surface_configure(void *data, struct xdg_surface *xdg_surface, uint32_t serial) {
    Nested_Wayland_Host *host = data;

    xdg_surface_ack_configure(xdg_surface, serial);
    host->configured = true;

    if (host->pending_width > 0 && host->pending_height > 0 &&
        (host->pending_width != host->width || host->pending_height != host->height)) {
        host->width  = host->pending_width;
        host->height = host->pending_height;

        host_apply_output_geometry(host, true);
    }
}

static const struct xdg_surface_listener host_xdg_surface_listener = {
    .configure = host_xdg_surface_configure,
};

static void host_xdg_toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height, struct wl_array *states) {
    (void)toplevel;
    (void)states;

    Nested_Wayland_Host *host = data;

    if (width > 0 && height > 0) {
        host->pending_width  = width;
        host->pending_height = height;
    }
}

static void host_xdg_toplevel_close(void *data, struct xdg_toplevel *toplevel) {
    (void)toplevel;

    Nested_Wayland_Host *host = data;

    if (host->callbacks.on_close != NULL) {
        host->callbacks.on_close(host->callbacks.user_data);
    }
}

static void host_xdg_toplevel_configure_bounds(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height) {
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
}

static void host_xdg_toplevel_wm_capabilities(void *data, struct xdg_toplevel *toplevel, struct wl_array *capabilities) {
    (void)data;
    (void)toplevel;
    (void)capabilities;
}

static const struct xdg_toplevel_listener host_xdg_toplevel_listener = {
    .configure        = host_xdg_toplevel_configure,
    .close            = host_xdg_toplevel_close,
    .configure_bounds = host_xdg_toplevel_configure_bounds,
    .wm_capabilities  = host_xdg_toplevel_wm_capabilities,
};

static void host_frame_callback_done(void *data, struct wl_callback *callback, uint32_t time_milliseconds) {
    (void)time_milliseconds;

    Nested_Wayland_Host *host = data;

    if (host->frame_callback == callback) {
        host->frame_callback = NULL;
    }

    wl_callback_destroy(callback);
    host->frame_callback_pending = false;

    if (host->callbacks.on_frame_ready != NULL) {
        host->callbacks.on_frame_ready(host->callbacks.user_data);
    }
}

static const struct wl_callback_listener host_frame_callback_listener = {
    .done = host_frame_callback_done,
};

static bool host_initialize_egl(Nested_Wayland_Host *host) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display = NULL;
    PFNEGLCREATEPLATFORMWINDOWSURFACEEXTPROC create_platform_window_surface = NULL;

    host_load_extension_symbol("eglGetPlatformDisplayEXT", &get_platform_display);
    host_load_extension_symbol("eglCreatePlatformWindowSurfaceEXT", &create_platform_window_surface);

    if (get_platform_display != NULL) {
        host->egl_display = get_platform_display(EGL_PLATFORM_WAYLAND_KHR, host->display, NULL);
    }

    if (host->egl_display == EGL_NO_DISPLAY) {
        host->egl_display = eglGetDisplay((EGLNativeDisplayType)host->display);
    }

    if (host->egl_display == EGL_NO_DISPLAY) {
        fprintf(stderr, "Error: nested backend failed to get EGLDisplay\n");
        return false;
    }

    EGLint major_version = 0;
    EGLint minor_version = 0;

    if (!eglInitialize(host->egl_display, &major_version, &minor_version)) {
        fprintf(stderr, "Error: nested backend failed to initialize EGL\n");
        return false;
    }

    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "Error: nested backend failed to bind OpenGL ES API\n");
        return false;
    }

    static const EGLint config_attributes[] = {
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_ALPHA_SIZE,      8,
        EGL_NONE,
    };

    EGLint config_count = 0;

    if (!eglChooseConfig(host->egl_display, config_attributes, &host->egl_config, 1, &config_count) || config_count <= 0) {
        fprintf(stderr, "Error: nested backend failed to choose EGLConfig\n");
        return false;
    }

    static const EGLint context_attributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE,
    };

    host->egl_context = eglCreateContext(host->egl_display, host->egl_config, EGL_NO_CONTEXT, context_attributes);

    if (host->egl_context == EGL_NO_CONTEXT) {
        fprintf(stderr, "Error: nested backend failed to create EGLContext\n");
        return false;
    }

    host->egl_window = wl_egl_window_create(host->surface, host->physical_width, host->physical_height);

    if (host->egl_window == NULL) {
        fprintf(stderr, "Error: nested backend failed to create wl_egl_window\n");
        return false;
    }

    if (create_platform_window_surface != NULL) {
        host->egl_surface = create_platform_window_surface(host->egl_display, host->egl_config, host->egl_window, NULL);
    }

    if (host->egl_surface == EGL_NO_SURFACE) {
        host->egl_surface = eglCreateWindowSurface(host->egl_display, host->egl_config, (EGLNativeWindowType)host->egl_window, NULL);
    }

    if (host->egl_surface == EGL_NO_SURFACE) {
        fprintf(stderr, "Error: nested backend failed to create EGLSurface\n");
        return false;
    }

    if (!eglMakeCurrent(host->egl_display, host->egl_surface, host->egl_surface, host->egl_context)) {
        fprintf(stderr, "Error: nested backend failed to make EGLContext current\n");
        return false;
    }

    eglSwapInterval(host->egl_display, 0);
    return true;
}

void nested_wayland_host_destroy(Nested_Wayland_Host *host);

Nested_Wayland_Host *nested_wayland_host_create(const char *window_title, int width, int height, float override_scale, Nested_Wayland_Host_Callbacks callbacks) {
    Nested_Wayland_Host *host = calloc(1, sizeof(Nested_Wayland_Host));

    if (host == NULL) return NULL;

    host->width           = (width > 0) ? width : 1280;
    host->height          = (height > 0) ? height : 720;
    host->physical_width  = host->width;
    host->physical_height = host->height;
    host->override_scale  = override_scale;
    host->host_scale      = 1.0f;
    host->effective_scale = 1.0f;
    host->egl_display     = EGL_NO_DISPLAY;
    host->egl_context     = EGL_NO_CONTEXT;
    host->egl_surface     = EGL_NO_SURFACE;
    host->callbacks       = callbacks;
    wl_list_init(&host->host_tablets);
    wl_list_init(&host->host_tablet_tools);
    wl_list_init(&host->host_tablet_pads);

    host->display = wl_display_connect(NULL);

    if (host->display == NULL) {
        fprintf(stderr, "Error: nested backend failed to connect to host Wayland display\n");
        free(host);
        return NULL;
    }

    host->registry = wl_display_get_registry(host->display);
    wl_registry_add_listener(host->registry, &host_registry_listener, host);
    wl_display_roundtrip(host->display);
    wl_display_roundtrip(host->display);

    if (host->compositor == NULL || host->xdg_wm_base == NULL) {
        fprintf(stderr, "Error: host Wayland compositor missing wl_compositor or xdg_wm_base\n");
        nested_wayland_host_destroy(host);
        return NULL;
    }

    host->surface = wl_compositor_create_surface(host->compositor);

    if (host->viewporter != NULL) {
        host->viewport = wp_viewporter_get_viewport(host->viewporter, host->surface);
    }

    if (host->fractional_scale_manager != NULL) {
        host->fractional_scale = wp_fractional_scale_manager_v1_get_fractional_scale(host->fractional_scale_manager, host->surface);

        if (host->fractional_scale != NULL) {
            wp_fractional_scale_v1_add_listener(host->fractional_scale, &host_fractional_scale_listener, host);
        }
    }

    host->xdg_surface = xdg_wm_base_get_xdg_surface(host->xdg_wm_base, host->surface);
    xdg_surface_add_listener(host->xdg_surface, &host_xdg_surface_listener, host);

    host->xdg_toplevel = xdg_surface_get_toplevel(host->xdg_surface);
    xdg_toplevel_add_listener(host->xdg_toplevel, &host_xdg_toplevel_listener, host);
    xdg_toplevel_set_title(host->xdg_toplevel, (window_title != NULL) ? window_title : "window_manager");
    xdg_toplevel_set_app_id(host->xdg_toplevel, "window_manager");

    wl_surface_commit(host->surface);

    while (!host->configured) {
        if (wl_display_dispatch(host->display) < 0) {
            nested_wayland_host_destroy(host);
            return NULL;
        }
    }

    host_apply_output_geometry(host, false);

    if (!host_initialize_egl(host)) {
        nested_wayland_host_destroy(host);
        return NULL;
    }

    return host;
}

void nested_wayland_host_destroy(Nested_Wayland_Host *host) {
    if (host == NULL) return;

    if (host->frame_callback != NULL) {
        wl_callback_destroy(host->frame_callback);
        host->frame_callback = NULL;
    }

    if (host->egl_display != EGL_NO_DISPLAY) {
        eglMakeCurrent(host->egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);

        if (host->egl_surface != EGL_NO_SURFACE) eglDestroySurface(host->egl_display, host->egl_surface);
        if (host->egl_context != EGL_NO_CONTEXT) eglDestroyContext(host->egl_display, host->egl_context);

        eglTerminate(host->egl_display);
    }

    if (host->egl_window != NULL) wl_egl_window_destroy(host->egl_window);
    if (host->fractional_scale != NULL) wp_fractional_scale_v1_destroy(host->fractional_scale);
    if (host->viewport != NULL) wp_viewport_destroy(host->viewport);
    if (host->xdg_toplevel != NULL) xdg_toplevel_destroy(host->xdg_toplevel);
    if (host->xdg_surface != NULL) xdg_surface_destroy(host->xdg_surface);
    if (host->surface != NULL) wl_surface_destroy(host->surface);

    Host_Tablet_Pad_Entry *pad_entry           = NULL;
    Host_Tablet_Pad_Entry *temporary_pad_entry = NULL;
    wl_list_for_each_safe(pad_entry, temporary_pad_entry, &host->host_tablet_pads, link) {
        host_tablet_pad_entry_destroy(pad_entry);
    }

    Host_Tablet_Tool_Entry *tool_entry           = NULL;
    Host_Tablet_Tool_Entry *temporary_tool_entry = NULL;
    wl_list_for_each_safe(tool_entry, temporary_tool_entry, &host->host_tablet_tools, link) {
        host_tablet_tool_entry_destroy(tool_entry);
    }

    Host_Tablet_Entry *tablet_entry           = NULL;
    Host_Tablet_Entry *temporary_tablet_entry = NULL;
    wl_list_for_each_safe(tablet_entry, temporary_tablet_entry, &host->host_tablets, link) {
        host_tablet_entry_destroy(tablet_entry);
    }

    if (host->fractional_scale_manager != NULL) wp_fractional_scale_manager_v1_destroy(host->fractional_scale_manager);
    if (host->viewporter != NULL) wp_viewporter_destroy(host->viewporter);
    if (host->tablet_seat != NULL) zwp_tablet_seat_v2_destroy(host->tablet_seat);
    if (host->tablet_manager != NULL) zwp_tablet_manager_v2_destroy(host->tablet_manager);
    if (host->keyboard != NULL) wl_keyboard_destroy(host->keyboard);
    if (host->pointer != NULL) wl_pointer_destroy(host->pointer);
    if (host->seat != NULL) wl_seat_destroy(host->seat);
    if (host->xdg_wm_base != NULL) xdg_wm_base_destroy(host->xdg_wm_base);
    if (host->compositor != NULL) wl_compositor_destroy(host->compositor);
    if (host->registry != NULL) wl_registry_destroy(host->registry);
    if (host->display != NULL) wl_display_disconnect(host->display);

    free(host);
}

int nested_wayland_host_get_file_descriptor(Nested_Wayland_Host *host) {
    return (host != NULL && host->display != NULL) ? wl_display_get_fd(host->display) : -1;
}

void *nested_wayland_host_get_egl_display(Nested_Wayland_Host *host) {
    return (host != NULL) ? host->egl_display : NULL;
}

void *nested_wayland_host_get_egl_context(Nested_Wayland_Host *host) {
    return (host != NULL) ? host->egl_context : NULL;
}

int nested_wayland_host_get_width(Nested_Wayland_Host *host) {
    return (host != NULL) ? host->width : 0;
}

int nested_wayland_host_get_height(Nested_Wayland_Host *host) {
    return (host != NULL) ? host->height : 0;
}

int nested_wayland_host_get_physical_width(Nested_Wayland_Host *host) {
    return (host != NULL) ? host->physical_width : 0;
}

int nested_wayland_host_get_physical_height(Nested_Wayland_Host *host) {
    return (host != NULL) ? host->physical_height : 0;
}

float nested_wayland_host_get_scale(Nested_Wayland_Host *host) {
    return (host != NULL) ? host->effective_scale : 1.0f;
}

bool nested_wayland_host_dispatch(Nested_Wayland_Host *host) {
    if (host == NULL || host->display == NULL) return false;

    while (wl_display_prepare_read(host->display) != 0) {
        if (wl_display_dispatch_pending(host->display) < 0) return false;
    }

    wl_display_flush(host->display);

    if (wl_display_read_events(host->display) < 0) return false;

    return wl_display_dispatch_pending(host->display) >= 0;
}

bool nested_wayland_host_begin_frame(Nested_Wayland_Host *host) {
    if (host == NULL || host->egl_display == EGL_NO_DISPLAY) return false;

    return eglMakeCurrent(host->egl_display, host->egl_surface, host->egl_surface, host->egl_context) == EGL_TRUE;
}

bool nested_wayland_host_end_frame(Nested_Wayland_Host *host) {
    if (host == NULL || host->egl_display == EGL_NO_DISPLAY) return false;

    if (!host->frame_callback_pending && host->surface != NULL) {
        host->frame_callback = wl_surface_frame(host->surface);
        wl_callback_add_listener(host->frame_callback, &host_frame_callback_listener, host);
        host->frame_callback_pending = true;
    }

    bool swapped = (eglSwapBuffers(host->egl_display, host->egl_surface) == EGL_TRUE);
    wl_display_flush(host->display);

    return swapped;
}

void nested_wayland_host_flush(Nested_Wayland_Host *host) {
    if (host != NULL && host->display != NULL) {
        wl_display_flush(host->display);
    }
}
