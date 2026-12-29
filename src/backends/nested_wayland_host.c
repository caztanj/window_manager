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

typedef struct nested_wayland_host_callbacks {
    void *user_data;
    void (*on_resize)(void *user_data, int width, int height);
    void (*on_close)(void *user_data);
    void (*on_key)(void *user_data, uint32_t time_milliseconds, uint32_t evdev_keycode, bool pressed);
    void (*on_keyboard_leave)(void *user_data);
    void (*on_modifiers)(void *user_data, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group);
    void (*on_pointer_motion)(void *user_data, uint32_t time_milliseconds, double x, double y);
    void (*on_pointer_button)(void *user_data, uint32_t time_milliseconds, uint32_t button_code, bool pressed);
    void (*on_pointer_axis)(void *user_data, uint32_t time_milliseconds, bool horizontal, double delta_value);
    void (*on_frame_ready)(void *user_data);
} Nested_Wayland_Host_Callbacks;

typedef struct nested_wayland_host {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct xdg_wm_base *xdg_wm_base;
    struct wl_seat *seat;
    struct wl_keyboard *keyboard;
    struct wl_pointer *pointer;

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
    }
}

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

        if (host->egl_window != NULL) {
            wl_egl_window_resize(host->egl_window, host->width, host->height, 0, 0);
        }

        if (host->callbacks.on_resize != NULL) {
            host->callbacks.on_resize(host->callbacks.user_data, host->width, host->height);
        }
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

    host->egl_window = wl_egl_window_create(host->surface, host->width, host->height);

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

Nested_Wayland_Host *nested_wayland_host_create(const char *window_title, int width, int height, Nested_Wayland_Host_Callbacks callbacks) {
    Nested_Wayland_Host *host = calloc(1, sizeof(Nested_Wayland_Host));

    if (host == NULL) return NULL;

    host->width       = (width > 0) ? width : 1280;
    host->height      = (height > 0) ? height : 720;
    host->egl_display = EGL_NO_DISPLAY;
    host->egl_context = EGL_NO_CONTEXT;
    host->egl_surface = EGL_NO_SURFACE;
    host->callbacks   = callbacks;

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
    if (host->xdg_toplevel != NULL) xdg_toplevel_destroy(host->xdg_toplevel);
    if (host->xdg_surface != NULL) xdg_surface_destroy(host->xdg_surface);
    if (host->surface != NULL) wl_surface_destroy(host->surface);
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
