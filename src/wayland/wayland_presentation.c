#include <time.h>

static void wayland_presentation_feedback_destroy_handler(struct wl_resource *resource) {
    Wayland_Presentation_Feedback *feedback = wl_resource_get_user_data(resource);

    if (feedback == NULL) return;

    wl_list_remove(&feedback->link);
    memory_free(default_allocator, feedback);
}

void wayland_presentation_discard_feedback_list(struct wl_list *feedback_list) {
    if (feedback_list == NULL) return;

    Wayland_Presentation_Feedback *feedback = NULL;
    Wayland_Presentation_Feedback *temporary_feedback = NULL;

    wl_list_for_each_safe(feedback, temporary_feedback, feedback_list, link) {
        if (feedback->resource != NULL) {
            wp_presentation_feedback_send_discarded(feedback->resource);
            wl_resource_destroy(feedback->resource);
        } else {
            wl_list_remove(&feedback->link);
            memory_free(default_allocator, feedback);
        }
    }
}

void wayland_presentation_queue_rendered_feedbacks(Output *output) {
    if (output == NULL) return;

    Wayland_Surface *surface = NULL;

    wl_list_for_each(surface, &wayland_state->surfaces, link) {
        if (!surface->rendered_in_current_frame) continue;

        surface->rendered_in_current_frame = false;

        if (!wl_list_empty(&surface->committed_presentation_feedbacks)) {
            wl_list_insert_list(output->in_flight_presentation_feedbacks.prev, &surface->committed_presentation_feedbacks);
            wl_list_init(&surface->committed_presentation_feedbacks);
        }
    }
}

void wayland_presentation_finish_output_frame(Output *output, u64 timestamp_nanoseconds, u32 refresh_nanoseconds, u64 sequence, u32 flags) {
    if (output == NULL) return;

    u64 seconds              = timestamp_nanoseconds / 1000000000ULL;
    u32 nanoseconds          = (u32)(timestamp_nanoseconds % 1000000000ULL);
    u32 seconds_high         = (u32)(seconds >> 32);
    u32 seconds_low          = (u32)(seconds & 0xFFFFFFFFULL);
    u32 sequence_high        = (u32)(sequence >> 32);
    u32 sequence_low         = (u32)(sequence & 0xFFFFFFFFULL);

    Wayland_Presentation_Feedback *feedback = NULL;
    Wayland_Presentation_Feedback *temporary_feedback = NULL;

    wl_list_for_each_safe(feedback, temporary_feedback, &output->in_flight_presentation_feedbacks, link) {
        struct wl_resource *feedback_resource = feedback->resource;

        if (feedback_resource == NULL) {
            wl_list_remove(&feedback->link);
            memory_free(default_allocator, feedback);
            continue;
        }

        struct wl_client *target_client      = wl_resource_get_client(feedback_resource);
        Wayland_Output_Client *output_client = NULL;

        wl_list_for_each(output_client, &wayland_state->output_clients, link) {
            if (output_client->output == output && output_client->resource != NULL &&
                wl_resource_get_client(output_client->resource) == target_client) {
                wp_presentation_feedback_send_sync_output(feedback_resource, output_client->resource);
            }
        }

        wp_presentation_feedback_send_presented(feedback_resource,
                                                seconds_high, seconds_low, nanoseconds,
                                                refresh_nanoseconds,
                                                sequence_high, sequence_low,
                                                flags);
        wl_resource_destroy(feedback_resource);
    }

    wayland_session_lock_notify_output_presented(output);
}

void wayland_presentation_discard_output_feedbacks(Output *output) {
    if (output == NULL) return;

    wayland_presentation_discard_feedback_list(&output->in_flight_presentation_feedbacks);
}

static void wayland_presentation_destroy_request(struct wl_client *client, struct wl_resource *resource) {
    UNUSED(client);
    wl_resource_destroy(resource);
}

static void wayland_presentation_feedback_request(struct wl_client *client, struct wl_resource *resource, struct wl_resource *surface_resource, uint32_t callback_id) {
    Wayland_Surface *surface = wl_resource_get_user_data(surface_resource);

    if (surface == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    uint32_t version                      = wl_resource_get_version(resource);
    struct wl_resource *feedback_resource = wl_resource_create(client, &wp_presentation_feedback_interface, version, callback_id);

    if (feedback_resource == NULL) {
        wl_resource_post_no_memory(resource);
        return;
    }

    Wayland_Presentation_Feedback *feedback = memory_allocate(default_allocator, sizeof(Wayland_Presentation_Feedback));
    feedback->resource                      = feedback_resource;

    wl_list_insert(surface->pending.presentation_feedbacks.prev, &feedback->link);
    wl_resource_set_implementation(feedback_resource, NULL, feedback, wayland_presentation_feedback_destroy_handler);
}

static const struct wp_presentation_interface wayland_presentation_implementation = {
    .destroy  = wayland_presentation_destroy_request,
    .feedback = wayland_presentation_feedback_request,
};

static void wayland_presentation_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    UNUSED(data);

    uint32_t bound_version       = MIN(version, 1U);
    struct wl_resource *resource = wl_resource_create(client, &wp_presentation_interface, bound_version, id);

    if (resource == NULL) {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(resource, &wayland_presentation_implementation, NULL, NULL);
    wp_presentation_send_clock_id(resource, (uint32_t)CLOCK_MONOTONIC);
}

bool wayland_presentation_initialize(void) {
    if (wayland_state->display == NULL) return false;

    wayland_state->presentation_global = wl_global_create(wayland_state->display, &wp_presentation_interface, 1, NULL, wayland_presentation_bind);
    return wayland_state->presentation_global != NULL;
}

void wayland_presentation_shutdown(void) {
    if (wayland_state->presentation_global != NULL) {
        wl_global_destroy(wayland_state->presentation_global);
        wayland_state->presentation_global = NULL;
    }
}
