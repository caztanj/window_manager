#define DEFAULT_ARRAY_CAPACITY 8

#define ARRAY_OF(type, name, Name)                                                                           \
    typedef struct array_##name {                                                                            \
        type *data;                                                                                          \
                                                                                                             \
        int count;                                                                                           \
        int capacity;                                                                                        \
                                                                                                             \
        Allocator allocator;                                                                                 \
    } Array_##Name;                                                                                          \
                                                                                                             \
    static inline Array_##Name array_##name##_new_with_allocator(Allocator allocator) {                      \
        Array_##Name array = { 0 };                                                                          \
                                                                                                             \
        array.data      = memory_allocate(allocator, DEFAULT_ARRAY_CAPACITY * (s64)sizeof(type));            \
        array.count     = 0;                                                                                 \
        array.capacity  = DEFAULT_ARRAY_CAPACITY;                                                            \
        array.allocator = allocator;                                                                         \
                                                                                                             \
        return array;                                                                                        \
    }                                                                                                        \
                                                                                                             \
    static inline Array_##Name array_##name##_new(void) {                                                    \
        return array_##name##_new_with_allocator(default_allocator);                                         \
    }                                                                                                        \
                                                                                                             \
    static inline void array_##name##_free(Array_##Name *array) {                                            \
        if (array->allocator.procedure == NULL) array->allocator = default_allocator;                        \
                                                                                                             \
        memory_free(array->allocator, array->data);                                                          \
        array->data     = NULL;                                                                              \
        array->count    = 0;                                                                                 \
        array->capacity = 0;                                                                                 \
    }                                                                                                        \
                                                                                                             \
    static inline void array_##name##_ensure_capacity(Array_##Name *array, int minimum_capacity) {           \
        if (minimum_capacity <= array->capacity) return;                                                     \
        if (array->allocator.procedure == NULL) array->allocator = default_allocator;                        \
                                                                                                             \
        int new_capacity = array->capacity > 0 ? array->capacity : DEFAULT_ARRAY_CAPACITY;                   \
        while (new_capacity < minimum_capacity) {                                                            \
            if (new_capacity > INT32_MAX / 2) {                                                              \
                new_capacity = minimum_capacity;                                                             \
                break;                                                                                       \
            }                                                                                                \
            new_capacity *= 2;                                                                               \
        }                                                                                                    \
                                                                                                             \
        s64 old_bytes   = (s64)array->capacity * (s64)sizeof(type);                                          \
        s64 new_bytes   = (s64)new_capacity * (s64)sizeof(type);                                             \
                                                                                                             \
        array->data     = memory_resize(array->allocator, array->data, old_bytes, new_bytes);                \
        array->capacity = new_capacity;                                                                      \
    }                                                                                                        \
                                                                                                             \
    static inline void array_##name##_add(Array_##Name *array, type item) {                                  \
        array_##name##_ensure_capacity(array, array->count + 1);                                             \
                                                                                                             \
        *(array->data + array->count) = item;                                                                \
        array->count += 1;                                                                                   \
    }                                                                                                        \
                                                                                                             \
    static inline void array_##name##_insert(Array_##Name *array, type item, int at) {                       \
        assert(at >= 0 && at <= array->count);                                                               \
                                                                                                             \
        array_##name##_ensure_capacity(array, array->count + 1);                                             \
                                                                                                             \
        memmove(array->data + at + 1, array->data + at, sizeof(type) * (size_t)(array->count - at));         \
                                                                                                             \
        *(array->data + at) = item;                                                                          \
        array->count += 1;                                                                                   \
    }                                                                                                        \
                                                                                                             \
    static inline void array_##name##_remove(Array_##Name *array, int index) {                               \
        assert(index >= 0 && index < array->count);                                                          \
                                                                                                             \
        memmove(array->data + index, array->data + index + 1, sizeof(type) * (size_t)(array->count - index - 1)); \
        array->count -= 1;                                                                                   \
    }

ARRAY_OF(int, int, Int)
