#define DEFAULT_TEMPORARY_STORAGE_SIZE (64 * 1024)

typedef enum {
    ALLOCATOR_ALLOCATE,
    ALLOCATOR_ALLOCATE_UNINITIALIZED,
    ALLOCATOR_RESIZE,
    ALLOCATOR_FREE,
    ALLOCATOR_FREE_ALL,
} Allocator_Mode;

typedef void *(*Allocator_Procedure)(Allocator_Mode mode, s64 size, s64 old_size, void *old_memory, void *allocator_data);

typedef struct allocator {
    Allocator_Procedure procedure;
    void *data;
} Allocator;

void *memory_allocate(Allocator allocator, s64 size) {
    assert(allocator.procedure != NULL);
    return allocator.procedure(ALLOCATOR_ALLOCATE, size, 0, NULL, allocator.data);
}

void *memory_allocate_uninitialized(Allocator allocator, s64 size) {
    assert(allocator.procedure != NULL);
    return allocator.procedure(ALLOCATOR_ALLOCATE_UNINITIALIZED, size, 0, NULL, allocator.data);
}

void *memory_resize(Allocator allocator, void *pointer, s64 old_size, s64 new_size) {
    assert(allocator.procedure != NULL);
    return allocator.procedure(ALLOCATOR_RESIZE, new_size, old_size, pointer, allocator.data);
}

void memory_free(Allocator allocator, void *pointer) {
    assert(allocator.procedure != NULL);
    allocator.procedure(ALLOCATOR_FREE, 0, 0, pointer, allocator.data);
}

void memory_free_all(Allocator allocator) {
    assert(allocator.procedure != NULL);
    allocator.procedure(ALLOCATOR_FREE_ALL, 0, 0, NULL, allocator.data);
}

static void handle_out_of_memory(s64 requested_bytes) {
    fprintf(stderr, "Fatal error: out of memory allocating %lld bytes\n", (long long)requested_bytes);
    abort();
}

void *default_allocator_procedure(Allocator_Mode mode, s64 size, s64 old_size, void *old_memory, void *allocator_data) {
    UNUSED(allocator_data);

    switch (mode) {
        case ALLOCATOR_ALLOCATE: {
            if (size <= 0) return NULL;

            void *memory = calloc(1, (size_t)size);

            if (!memory) handle_out_of_memory(size);

            return memory;
        }

        case ALLOCATOR_ALLOCATE_UNINITIALIZED: {
            if (size <= 0) return NULL;

            void *memory = malloc((size_t)size);

            if (!memory) handle_out_of_memory(size);

            return memory;
        }

        case ALLOCATOR_RESIZE: {
            if (size <= 0) {
                free(old_memory);
                return NULL;
            }

            void *new_memory = realloc(old_memory, (size_t)size);

            if (!new_memory) handle_out_of_memory(size);

            if (size > old_size) {
                memset((u8 *)new_memory + old_size, 0, (size_t)(size - old_size));
            }

            return new_memory;
        }

        case ALLOCATOR_FREE: {
            free(old_memory);
            return NULL;
        }

        case ALLOCATOR_FREE_ALL: {
            return NULL;
        }
    }

    UNREACHABLE;

    return NULL;
}

Allocator default_allocator = {
    .procedure = default_allocator_procedure,
    .data      = NULL,
};

typedef struct temporary_overflow_page {
    struct temporary_overflow_page *next;
    u8 *data;
    s64 occupied;
    s64 total_size;
} Temporary_Overflow_Page;

typedef struct temporary_storage {
    u8 *data;
    s64 occupied;
    s64 total_size;
    Temporary_Overflow_Page *overflow_pages;
} Temporary_Storage;

static _Alignas(max_align_t) u8 default_temporary_storage_data[DEFAULT_TEMPORARY_STORAGE_SIZE];

Temporary_Storage main_temporary_storage = {
    .data       = default_temporary_storage_data,
    .occupied   = 0,
    .total_size = DEFAULT_TEMPORARY_STORAGE_SIZE,
};

static _Thread_local Temporary_Storage *thread_temporary_storage = NULL;

Temporary_Storage *get_thread_temporary_storage(void) {
    if (thread_temporary_storage != NULL) return thread_temporary_storage;
    if (active_window_manager_context != NULL && active_window_manager_context->temporary_storage != NULL) {
        return active_window_manager_context->temporary_storage;
    }

    return &main_temporary_storage;
}

void set_thread_temporary_storage(Temporary_Storage *storage) {
    thread_temporary_storage = storage;
}

void reset_temporary_storage_instance(Temporary_Storage *storage) {
    assert(storage != NULL);

    storage->occupied = 0;

    Temporary_Overflow_Page *page = storage->overflow_pages;

    while (page) {
        Temporary_Overflow_Page *next_page = page->next;
        free(page);
        page = next_page;
    }

    storage->overflow_pages = NULL;
}

void reset_temporary_storage(void) {
    reset_temporary_storage_instance(get_thread_temporary_storage());
}

typedef struct temporary_storage_mark {
    s64 occupied;
    Temporary_Overflow_Page *overflow_page;
    s64 overflow_occupied;
} Temporary_Storage_Mark;

Temporary_Storage_Mark temporary_storage_mark(void) {
    Temporary_Storage *storage = get_thread_temporary_storage();

    return (Temporary_Storage_Mark) {
        .occupied          = storage->occupied,
        .overflow_page     = storage->overflow_pages,
        .overflow_occupied = storage->overflow_pages ? storage->overflow_pages->occupied : 0,
    };
}

void temporary_storage_restore(Temporary_Storage_Mark mark) {
    Temporary_Storage *storage = get_thread_temporary_storage();

    while (storage->overflow_pages != NULL && storage->overflow_pages != mark.overflow_page) {
        Temporary_Overflow_Page *next_page = storage->overflow_pages->next;
        free(storage->overflow_pages);
        storage->overflow_pages = next_page;
    }

    if (mark.overflow_page != NULL) {
        mark.overflow_page->occupied = mark.overflow_occupied;
    }

    storage->occupied = mark.occupied;
}

Temporary_Storage create_temporary_storage(s64 byte_size) {
    s64 resolved_size = (byte_size > 0) ? byte_size : DEFAULT_TEMPORARY_STORAGE_SIZE;
    u8 *data          = malloc((size_t)resolved_size);

    if (!data) handle_out_of_memory(resolved_size);

    return (Temporary_Storage) {
        .data       = data,
        .occupied   = 0,
        .total_size = resolved_size,
    };
}

void destroy_temporary_storage(Temporary_Storage *storage) {
    if (!storage) return;

    reset_temporary_storage_instance(storage);
    free(storage->data);

    *storage = (Temporary_Storage) { 0 };
}

void *temporary_allocate_internal(Temporary_Storage *storage, s64 size, bool zero_memory) {
    if (size <= 0) return NULL;

    s64 alignment = (s64)_Alignof(max_align_t);
    s64 aligned   = (storage->occupied + alignment - 1) & ~(alignment - 1);

    if (aligned + size <= storage->total_size) {
        void *pointer = storage->data + aligned;

        storage->occupied = aligned + size;

        if (zero_memory) memset(pointer, 0, (size_t)size);

        return pointer;
    }

    Temporary_Overflow_Page *page = storage->overflow_pages;

    while (page) {
        s64 page_aligned = (page->occupied + alignment - 1) & ~(alignment - 1);

        if (page_aligned + size <= page->total_size) {
            void *pointer = page->data + page_aligned;

            page->occupied = page_aligned + size;

            if (zero_memory) memset(pointer, 0, (size_t)size);

            return pointer;
        }

        page = page->next;
    }

    s64 page_size                     = MAX(DEFAULT_TEMPORARY_STORAGE_SIZE, size + alignment);
    Temporary_Overflow_Page *new_page = malloc(sizeof(Temporary_Overflow_Page) + (size_t)page_size);

    if (!new_page) handle_out_of_memory((s64)sizeof(Temporary_Overflow_Page) + page_size);

    uintptr_t raw_data_address     = (uintptr_t)(new_page + 1);
    uintptr_t aligned_data_address = (raw_data_address + (uintptr_t)(alignment - 1)) & ~(uintptr_t)(alignment - 1);
    s64 alignment_padding          = (s64)(aligned_data_address - raw_data_address);

    new_page->data          = (u8 *)aligned_data_address;
    new_page->occupied      = size;
    new_page->total_size    = page_size - alignment_padding;
    new_page->next          = storage->overflow_pages;
    storage->overflow_pages = new_page;

    if (zero_memory) memset(new_page->data, 0, (size_t)size);

    return new_page->data;
}

void *temporary_allocator_procedure(Allocator_Mode mode, s64 size, s64 old_size, void *old_memory, void *allocator_data) {
    Temporary_Storage *storage = (allocator_data != NULL) ? (Temporary_Storage *)allocator_data : get_thread_temporary_storage();

    switch (mode) {
        case ALLOCATOR_ALLOCATE: {
            return temporary_allocate_internal(storage, size, true);
        }

        case ALLOCATOR_ALLOCATE_UNINITIALIZED: {
            return temporary_allocate_internal(storage, size, false);
        }

        case ALLOCATOR_RESIZE: {
            if (size <= 0)        return NULL;
            if (!old_memory)      return temporary_allocate_internal(storage, size, true);
            if (size <= old_size) return old_memory;

            void *new_memory = temporary_allocate_internal(storage, size, false);

            if (new_memory) {
                if (old_size > 0) memcpy(new_memory, old_memory, (size_t)old_size);
                memset((u8 *)new_memory + old_size, 0, (size_t)(size - old_size));
            }

            return new_memory;
        }

        case ALLOCATOR_FREE: {
            return NULL;
        }

        case ALLOCATOR_FREE_ALL: {
            reset_temporary_storage_instance(storage);
            return NULL;
        }
    }

    UNREACHABLE;

    return NULL;
}

Allocator temporary_allocator = {
    .procedure = temporary_allocator_procedure,
    .data      = NULL,
};
