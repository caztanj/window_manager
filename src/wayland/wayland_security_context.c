#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

const Wayland_Security_Context_Client *wayland_security_context_lookup_client(const struct wl_client *client) {
    if (wayland_state == NULL || client == NULL) return NULL;

    Wayland_Security_Context_Client *client_record = NULL;

    wl_list_for_each(client_record, &wayland_state->security_context_clients, link) {
        if (client_record->client == client) {
            return client_record;
        }
    }

    return NULL;
}

bool wayland_security_context_client_is_sandboxed(const struct wl_client *client) {
    return wayland_security_context_lookup_client(client) != NULL;
}

static bool wayland_security_context_set_close_on_exec(int file_descriptor) {
    if (file_descriptor < 0) return false;

    int flags = fcntl(file_descriptor, F_GETFD);

    if (flags < 0) return false;

    return fcntl(file_descriptor, F_SETFD, flags | FD_CLOEXEC) == 0;
}

static bool wayland_security_context_set_nonblocking(int file_descriptor) {
    if (file_descriptor < 0) return false;

    int flags = fcntl(file_descriptor, F_GETFL);

    if (flags < 0) return false;

    return fcntl(file_descriptor, F_SETFL, flags | O_NONBLOCK) == 0;
}

static bool wayland_security_context_listen_file_descriptor_is_valid(int listen_file_descriptor) {
    if (listen_file_descriptor < 0) return false;

    int socket_type          = 0;
    socklen_t option_length  = sizeof(socket_type);

    if (getsockopt(listen_file_descriptor, SOL_SOCKET, SO_TYPE, &socket_type, &option_length) != 0) {
        return false;
    }

    if (socket_type != SOCK_STREAM) return false;

    int accept_connections = 0;
    option_length          = sizeof(accept_connections);

    if (getsockopt(listen_file_descriptor, SOL_SOCKET, SO_ACCEPTCONN, &accept_connections, &option_length) != 0) {
        return false;
    }

    if (accept_connections == 0) return false;

    struct sockaddr_storage address;
    socklen_t address_length = sizeof(address);
    memset(&address, 0, sizeof(address));

    if (getsockname(listen_file_descriptor, (struct sockaddr *)&address, &address_length) != 0) {
        return false;
    }

    if (address.ss_family != AF_UNIX) return false;

    if (address_length <= (socklen_t)offsetof(struct sockaddr_un, sun_path)) {
        return false;
    }

    return true;
}

static bool wayland_security_context_metadata_is_valid(const char *value, size_t maximum_capacity) {
    if (value == NULL || value[0] == '\0') return false;

    size_t length = strlen(value);

    if (length >= maximum_capacity) return false;

    return utf8_bytes_are_valid(value, length);
}

static void wayland_security_context_client_destroy_handler(struct wl_listener *listener, void *data) {
    UNUSED(data);

    Wayland_Security_Context_Client *client_record = wl_container_of(listener, client_record, destroy_listener);

    wl_list_remove(&client_record->destroy_listener.link);
    wl_list_remove(&client_record->link);
    memory_free(default_allocator, client_record);
}

static void wayland_security_context_listener_destroy(Wayland_Security_Context_Listener *listener) {
    if (listener == NULL) return;

    if (listener->listen_event_source != NULL) {
        wl_event_source_remove(listener->listen_event_source);
        listener->listen_event_source = NULL;
    }

    if (listener->close_event_source != NULL) {
        wl_event_source_remove(listener->close_event_source);
        listener->close_event_source = NULL;
    }

    if (listener->listen_file_descriptor >= 0) {
        close(listener->listen_file_descriptor);
        listener->listen_file_descriptor = -1;
    }

    if (listener->close_file_descriptor >= 0) {
        close(listener->close_file_descriptor);
        listener->close_file_descriptor = -1;
    }

    wl_list_remove(&listener->link);
    memory_free(default_allocator, listener);
}

static int wayland_security_context_close_callback(int file_descriptor, uint32_t mask, void *user_data) {
    Wayland_Security_Context_Listener *listener = user_data;

    if (listener == NULL) return 0;

    if ((mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) != 0) {
        wayland_security_context_listener_destroy(listener);
        return 0;
    }

    if ((mask & WL_EVENT_READABLE) != 0) {
        u8 byte        = 0;
        ssize_t result = read(file_descriptor, &byte, 1);

        if (result == 0 || (result < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR && errno != EBADF)) {
            wayland_security_context_listener_destroy(listener);
        }
    }

    return 0;
}

static int wayland_security_context_listen_callback(int file_descriptor, uint32_t mask, void *user_data) {
    Wayland_Security_Context_Listener *listener = user_data;

    if (listener == NULL) return 0;

    if ((mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) != 0) {
        wayland_security_context_listener_destroy(listener);
        return 0;
    }

    for (;;) {
        int client_file_descriptor = accept(file_descriptor, NULL, NULL);

        if (client_file_descriptor < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;

            fprintf(stderr, "Warning: failed to accept security context client: %s\n", strerror(errno));
            break;
        }

        if (!wayland_security_context_set_close_on_exec(client_file_descriptor)) {
            close(client_file_descriptor);
            continue;
        }

        struct wl_client *client = wl_client_create(wayland_state->display, client_file_descriptor);

        if (client == NULL) {
            close(client_file_descriptor);
            continue;
        }

        Wayland_Security_Context_Client *client_record = memory_allocate(default_allocator, sizeof(Wayland_Security_Context_Client));
        client_record->client                          = client;
        client_record->has_sandbox_engine              = listener->has_sandbox_engine;
        client_record->has_application_id              = listener->has_application_id;
        client_record->has_instance_id                 = listener->has_instance_id;

        if (listener->has_sandbox_engine) {
            memcpy(client_record->sandbox_engine, listener->sandbox_engine, sizeof(client_record->sandbox_engine));
        }

        if (listener->has_application_id) {
            memcpy(client_record->application_id, listener->application_id, sizeof(client_record->application_id));
        }

        if (listener->has_instance_id) {
            memcpy(client_record->instance_id, listener->instance_id, sizeof(client_record->instance_id));
        }

        client_record->destroy_listener.notify = wayland_security_context_client_destroy_handler;
        wl_client_add_destroy_listener(client, &client_record->destroy_listener);
        wl_list_insert(&wayland_state->security_context_clients, &client_record->link);
    }

    return 0;
}

static void wayland_security_context_destroy_handler(struct wl_resource *resource) {
    Wayland_Security_Context *context = wl_resource_get_user_data(resource);

    if (context == NULL) return;

    if (!context->committed) {
        if (context->listen_file_descriptor >= 0) {
            close(context->listen_file_descriptor);
            context->listen_file_descriptor = -1;
        }

        if (context->close_file_descriptor >= 0) {
            close(context->close_file_descriptor);
            context->close_file_descriptor = -1;
        }
    }

    memory_free(default_allocator, context);
}

static void wayland_security_context_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_security_context_set_sandbox_engine_request(struct wl_client *client, struct wl_resource *resource, const char *name) {
    UNUSED(client);

    Wayland_Security_Context *context = wl_resource_get_user_data(resource);

    if (context == NULL) return;

    if (context->committed) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_ALREADY_USED, "security context has already been committed");
        return;
    }

    if (context->has_sandbox_engine) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_ALREADY_SET, "sandbox engine has already been set");
        return;
    }

    if (!wayland_security_context_metadata_is_valid(name, sizeof(context->sandbox_engine))) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_INVALID_METADATA, "sandbox engine name is invalid");
        return;
    }

    snprintf(context->sandbox_engine, sizeof(context->sandbox_engine), "%s", name);
    context->has_sandbox_engine = true;
}

static void wayland_security_context_set_app_id_request(struct wl_client *client, struct wl_resource *resource, const char *application_id) {
    UNUSED(client);

    Wayland_Security_Context *context = wl_resource_get_user_data(resource);

    if (context == NULL) return;

    if (context->committed) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_ALREADY_USED, "security context has already been committed");
        return;
    }

    if (context->has_application_id) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_ALREADY_SET, "application ID has already been set");
        return;
    }

    if (!wayland_security_context_metadata_is_valid(application_id, sizeof(context->application_id))) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_INVALID_METADATA, "application ID is invalid");
        return;
    }

    snprintf(context->application_id, sizeof(context->application_id), "%s", application_id);
    context->has_application_id = true;
}

static void wayland_security_context_set_instance_id_request(struct wl_client *client, struct wl_resource *resource, const char *instance_id) {
    UNUSED(client);

    Wayland_Security_Context *context = wl_resource_get_user_data(resource);

    if (context == NULL) return;

    if (context->committed) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_ALREADY_USED, "security context has already been committed");
        return;
    }

    if (context->has_instance_id) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_ALREADY_SET, "instance ID has already been set");
        return;
    }

    if (!wayland_security_context_metadata_is_valid(instance_id, sizeof(context->instance_id))) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_INVALID_METADATA, "instance ID is invalid");
        return;
    }

    snprintf(context->instance_id, sizeof(context->instance_id), "%s", instance_id);
    context->has_instance_id = true;
}

static void wayland_security_context_commit_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);

    Wayland_Security_Context *context = wl_resource_get_user_data(resource);

    if (context == NULL) return;

    if (context->committed) {
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_V1_ERROR_ALREADY_USED, "security context has already been committed");
        return;
    }

    context->committed = true;

    int listen_file_descriptor      = context->listen_file_descriptor;
    int close_file_descriptor       = context->close_file_descriptor;
    context->listen_file_descriptor = -1;
    context->close_file_descriptor  = -1;

    struct pollfd close_poll_descriptor = {
        .fd      = close_file_descriptor,
        .events  = 0,
        .revents = 0,
    };

    if (poll(&close_poll_descriptor, 1, 0) > 0 && (close_poll_descriptor.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) {
        close(listen_file_descriptor);
        close(close_file_descriptor);
        return;
    }

    if (!wayland_security_context_set_close_on_exec(listen_file_descriptor) ||
        !wayland_security_context_set_nonblocking(listen_file_descriptor) ||
        !wayland_security_context_set_close_on_exec(close_file_descriptor) ||
        !wayland_security_context_set_nonblocking(close_file_descriptor)) {
        close(listen_file_descriptor);
        close(close_file_descriptor);
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Security_Context_Listener *listener = memory_allocate(default_allocator, sizeof(Wayland_Security_Context_Listener));
    listener->listen_file_descriptor            = listen_file_descriptor;
    listener->close_file_descriptor             = close_file_descriptor;
    listener->has_sandbox_engine                = context->has_sandbox_engine;
    listener->has_application_id                = context->has_application_id;
    listener->has_instance_id                   = context->has_instance_id;

    if (context->has_sandbox_engine) {
        memcpy(listener->sandbox_engine, context->sandbox_engine, sizeof(listener->sandbox_engine));
    }

    if (context->has_application_id) {
        memcpy(listener->application_id, context->application_id, sizeof(listener->application_id));
    }

    if (context->has_instance_id) {
        memcpy(listener->instance_id, context->instance_id, sizeof(listener->instance_id));
    }

    listener->listen_event_source = wl_event_loop_add_fd(wayland_state->event_loop,
                                                         listen_file_descriptor,
                                                         WL_EVENT_READABLE,
                                                         wayland_security_context_listen_callback,
                                                         listener);
    listener->close_event_source = wl_event_loop_add_fd(wayland_state->event_loop,
                                                        close_file_descriptor,
                                                        WL_EVENT_READABLE,
                                                        wayland_security_context_close_callback,
                                                        listener);

    if (listener->listen_event_source == NULL || listener->close_event_source == NULL) {
        if (listener->listen_event_source != NULL) {
            wl_event_source_remove(listener->listen_event_source);
            listener->listen_event_source = NULL;
        }

        if (listener->close_event_source != NULL) {
            wl_event_source_remove(listener->close_event_source);
            listener->close_event_source = NULL;
        }

        close(listen_file_descriptor);
        close(close_file_descriptor);
        memory_free(default_allocator, listener);
        wl_resource_post_no_memory(resource);
        return;
    }

    wl_list_insert(&wayland_state->security_context_listeners, &listener->link);
}

static const struct wp_security_context_v1_interface wayland_security_context_implementation = {
    .destroy            = wayland_security_context_destroy_request,
    .set_sandbox_engine = wayland_security_context_set_sandbox_engine_request,
    .set_app_id         = wayland_security_context_set_app_id_request,
    .set_instance_id    = wayland_security_context_set_instance_id_request,
    .commit             = wayland_security_context_commit_request,
};

static void wayland_security_context_manager_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_security_context_manager_create_listener_request(struct wl_client *client, struct wl_resource *resource, uint32_t context_identifier, int32_t listen_file_descriptor, int32_t close_file_descriptor) {
    if (wayland_security_context_client_is_sandboxed(client)) {
        if (listen_file_descriptor >= 0) close(listen_file_descriptor);
        if (close_file_descriptor >= 0) close(close_file_descriptor);
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_MANAGER_V1_ERROR_NESTED, "nested security contexts are forbidden");
        return;
    }

    if (!wayland_security_context_listen_file_descriptor_is_valid(listen_file_descriptor)) {
        if (listen_file_descriptor >= 0) close(listen_file_descriptor);
        if (close_file_descriptor >= 0) close(close_file_descriptor);
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_MANAGER_V1_ERROR_INVALID_LISTEN_FD, "listening socket file descriptor is invalid");
        return;
    }

    if (close_file_descriptor < 0) {
        close(listen_file_descriptor);
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_MANAGER_V1_ERROR_INVALID_LISTEN_FD, "close file descriptor is invalid");
        return;
    }

    if (!wayland_security_context_set_close_on_exec(listen_file_descriptor) ||
        !wayland_security_context_set_close_on_exec(close_file_descriptor)) {
        close(listen_file_descriptor);
        close(close_file_descriptor);
        wl_resource_post_error(resource, WP_SECURITY_CONTEXT_MANAGER_V1_ERROR_INVALID_LISTEN_FD, "failed to configure security context file descriptors");
        return;
    }

    uint32_t version                     = wl_resource_get_version(resource);
    struct wl_resource *context_resource = wl_resource_create(client, &wp_security_context_v1_interface, version, context_identifier);

    if (context_resource == NULL) {
        close(listen_file_descriptor);
        close(close_file_descriptor);
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Security_Context *context = memory_allocate(default_allocator, sizeof(Wayland_Security_Context));
    context->resource                 = context_resource;
    context->listen_file_descriptor   = listen_file_descriptor;
    context->close_file_descriptor    = close_file_descriptor;

    wl_resource_set_implementation(context_resource, &wayland_security_context_implementation, context, wayland_security_context_destroy_handler);
}

static const struct wp_security_context_manager_v1_interface wayland_security_context_manager_implementation = {
    .destroy         = wayland_security_context_manager_destroy_request,
    .create_listener = wayland_security_context_manager_create_listener_request,
};

static void wayland_security_context_manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t identifier) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_security_context_manager_v1_interface, bound_version, identifier);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_security_context_manager_implementation, NULL, NULL);
}

bool wayland_security_context_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->security_context_manager_global = wl_global_create(wayland_state->display,
                                                                      &wp_security_context_manager_v1_interface,
                                                                      1,
                                                                      NULL,
                                                                      wayland_security_context_manager_bind);
    return wayland_state->security_context_manager_global != NULL;
}

void wayland_security_context_shutdown(void) {
    if (wayland_state == NULL) return;

    if (wayland_state->security_context_manager_global != NULL) {
        wl_global_destroy(wayland_state->security_context_manager_global);
        wayland_state->security_context_manager_global = NULL;
    }

    Wayland_Security_Context_Listener *listener = NULL;
    Wayland_Security_Context_Listener *next     = NULL;

    wl_list_for_each_safe(listener, next, &wayland_state->security_context_listeners, link) {
        wayland_security_context_listener_destroy(listener);
    }
}
