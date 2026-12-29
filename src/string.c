#define DEFAULT_STRING_CAPACITY 8

#define STRING_CONSTANT  0x01
#define STRING_BORROWED  0x02
#define STRING_TEMPORARY 0x04

typedef struct string {
    u8 *data;

    int count;
    int capacity;

    u8 flags;
} String;

ARRAY_OF(String, string, String)

u8 string_flags_for_allocator(Allocator allocator) {
    assert(allocator.procedure == NULL || allocator.procedure == default_allocator_procedure || allocator.procedure == temporary_allocator_procedure);
    assert(allocator.data == NULL);

    if (allocator.procedure == temporary_allocator_procedure) {
        return STRING_TEMPORARY;
    }

    return 0;
}

Allocator string_get_allocator(const String *string) {
    if (string->flags & STRING_TEMPORARY) {
        return temporary_allocator;
    }

    return default_allocator;
}

String string_new_with_allocator(Allocator allocator) {
    String string = { 0 };

    string.data     = memory_allocate(allocator, DEFAULT_STRING_CAPACITY * (s64)sizeof(u8));
    string.count    = 0;
    string.capacity = DEFAULT_STRING_CAPACITY;
    string.flags    = string_flags_for_allocator(allocator);

    return string;
}

String string_new(void) {
    return string_new_with_allocator(default_allocator);
}

char *to_cstring_with_allocator(String string, Allocator allocator) {
    char *cstring = memory_allocate_uninitialized(allocator, (s64)sizeof(char) * string.count + 1);

    if (string.count > 0) memcpy(cstring, string.data, (size_t)string.count);

    cstring[string.count] = '\0';

    return cstring;
}

char *to_cstring(String string) {
    return to_cstring_with_allocator(string, default_allocator);
}

String string_new_uninitialized_with_capacity_and_allocator(int capacity, Allocator allocator) {
    String string = { 0 };

    string.capacity = MAX(DEFAULT_STRING_CAPACITY, capacity);
    string.data     = memory_allocate_uninitialized(allocator, string.capacity * (s64)sizeof(u8));
    string.count    = 0;
    string.flags    = string_flags_for_allocator(allocator);

    return string;
}

String string_new_with_capacity_and_allocator(int capacity, Allocator allocator) {
    String string = { 0 };

    string.capacity = MAX(DEFAULT_STRING_CAPACITY, capacity);
    string.data     = memory_allocate(allocator, string.capacity * (s64)sizeof(u8));
    string.count    = 0;
    string.flags    = string_flags_for_allocator(allocator);

    return string;
}

String string_new_with_capacity(int capacity) {
    return string_new_with_capacity_and_allocator(capacity, default_allocator);
}

String string_from_constant_cstring(const char *cstring) {
    String string = { 0 };

    string.data   = (u8 *)(uintptr_t)cstring;
    string.count  = (int)strlen(cstring);
    string.flags |= STRING_CONSTANT;

    return string;
}

String string_from_cstring_with_allocator(const char *cstring, Allocator allocator) {
    int length = (int)strlen(cstring);

    String string = string_new_uninitialized_with_capacity_and_allocator(length, allocator);

    if (length > 0) memcpy(string.data, cstring, (size_t)length);

    string.count = length;

    return string;
}

String string_from_cstring(const char *cstring) {
    return string_from_cstring_with_allocator(cstring, default_allocator);
}

String string_clone_with_allocator(String source, Allocator allocator) {
    String clone = string_new_uninitialized_with_capacity_and_allocator(source.count, allocator);

    if (source.count > 0) {
        memcpy(clone.data, source.data, (size_t)source.count);
        clone.count = source.count;
    }

    return clone;
}

String string_clone(String source) {
    return string_clone_with_allocator(source, default_allocator);
}

void string_ensure_capacity(String *string, int minimum_capacity) {
    assert(!(string->flags & STRING_CONSTANT));
    assert(!(string->flags & STRING_BORROWED));
    assert(!(string->data != NULL && string->capacity == 0));

    if (minimum_capacity <= string->capacity) return;

    int new_capacity = string->capacity > 0 ? string->capacity : DEFAULT_STRING_CAPACITY;

    while (new_capacity < minimum_capacity) {
        if (new_capacity > INT32_MAX / 2) {
            new_capacity = minimum_capacity;
            break;
        }

        new_capacity *= 2;
    }

    string->data     = memory_resize(string_get_allocator(string), string->data, string->capacity * (s64)sizeof(u8), new_capacity * (s64)sizeof(u8));
    string->capacity = new_capacity;
}

void string_append_bytes(String *destination, const void *bytes, int count) {
    if (count <= 0) return;

    const u8 *source_bytes  = (const u8 *)bytes;
    bool overlaps_self      = (destination->data != NULL && source_bytes >= destination->data && source_bytes < destination->data + destination->capacity);
    ptrdiff_t source_offset = overlaps_self ? (source_bytes - destination->data) : 0;

    string_ensure_capacity(destination, destination->count + count);

    if (overlaps_self) {
        source_bytes = destination->data + source_offset;
    }

    memmove(destination->data + destination->count, source_bytes, (size_t)count);

    destination->count += count;
}

void string_append_byte(String *destination, u8 byte) {
    string_ensure_capacity(destination, destination->count + 1);
    destination->data[destination->count] = byte;
    destination->count += 1;
}

void string_append_cstring(String *destination, const char *cstring) {
    string_append_bytes(destination, cstring, (int)strlen(cstring));
}

void string_append(String *destination, String source) {
    if (source.count == 0) return;

    string_append_bytes(destination, source.data, source.count);
}

void string_insert_bytes(String *string, const u8 *bytes, int count, int at) {
    assert(!(string->flags & STRING_CONSTANT));
    assert(!(string->flags & STRING_BORROWED));
    assert(!(string->data != NULL && string->capacity == 0));
    assert(at >= 0 && at <= string->count);

    if (count <= 0) return;

    bool overlaps_self      = (string->data != NULL && bytes >= string->data && bytes < string->data + string->capacity);
    ptrdiff_t source_offset = overlaps_self ? (bytes - string->data) : 0;

    string_ensure_capacity(string, string->count + count);

    if (overlaps_self) {
        bytes = string->data + source_offset;
    }

    memmove(string->data + at + count, string->data + at, sizeof(u8) * (size_t)(string->count - at));
    memmove(string->data + at, bytes, (size_t)count);

    string->count += count;
}

void string_insert(String *string, u8 byte, int at) {
    string_insert_bytes(string, &byte, 1, at);
}

void string_remove(String *string, int index) {
    assert(!(string->flags & STRING_CONSTANT));
    assert(!(string->flags & STRING_BORROWED));
    assert(!(string->data != NULL && string->capacity == 0));
    assert(index >= 0 && index < string->count);

    memmove(string->data + index, string->data + index + 1, sizeof(u8) * (size_t)(string->count - index - 1));

    string->count -= 1;
}

void string_free(String *string) {
    if (string->flags & STRING_CONSTANT) return;

    if (string->flags & STRING_BORROWED) {
        string->data     = NULL;
        string->count    = 0;
        string->capacity = 0;
        string->flags    = 0;
        return;
    }

    assert(!(string->data != NULL && string->capacity == 0));

    memory_free(string_get_allocator(string), string->data);

    string->data     = NULL;
    string->count    = 0;
    string->capacity = 0;
    string->flags    = 0;
}

String slice(String string, int index, int count) {
    assert(index >= 0);
    assert(count >= 0);

    if (index >= string.count) return (String) { 0 };

    if (index + count > string.count) {
        count = string.count - index;
    }

    String result = {
        .data  = string.data + index,
        .count = count,
        .flags = STRING_BORROWED,
    };

    return result;
}

bool strings_equal(String left, String right) {
    if (left.count != right.count) return false;
    if (left.count == 0) return true;

    return memcmp(left.data, right.data, (size_t)left.count) == 0;
}

bool string_equals_cstring(String string, const char *cstring) {
    return strings_equal(string, string_from_constant_cstring(cstring));
}

static bool is_ascii_whitespace(u8 byte) {
    return byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n';
}

String string_trim_ascii_whitespace(String input) {
    int start = 0;
    int end   = input.count;

    while (start < end && is_ascii_whitespace(input.data[start])) {
        start += 1;
    }

    while (end > start && is_ascii_whitespace(input.data[end - 1])) {
        end -= 1;
    }

    return slice(input, start, end - start);
}

int find_index_from_left(String string, u8 separator) {
    if (string.count <= 0) return -1;

    u8 *match = memchr(string.data, separator, (size_t)string.count);

    if (!match) return -1;

    return (int)(match - string.data);
}

typedef struct split_from_left_result {
    bool found;
    String left;
    String right;
} Split_From_Left_Result;

Split_From_Left_Result split_from_left(String string, u8 byte) {
    int index = find_index_from_left(string, byte);

    if (index == -1) {
        return (Split_From_Left_Result) {
            .found = false,
        };
    }

    return (Split_From_Left_Result) {
        .found = true,
        .left  = slice(string, 0, index),
        .right = slice(string, index + 1, string.count - index - 1),
    };
}

Array_String split_with_allocator(String string, u8 separator, Allocator allocator) {
    Array_String results = array_string_new_with_allocator(allocator);
    String remainder     = string;

    while (remainder.count > 0) {
        Split_From_Left_Result result = split_from_left(remainder, separator);

        if (result.found) {
            array_string_add(&results, result.left);
        } else {
            array_string_add(&results, remainder);
            break;
        }

        remainder = result.right;
    }

    if (remainder.count == 0) array_string_add(&results, (String) { 0 });

    return results;
}

Array_String split(String string, u8 separator) {
    return split_with_allocator(string, separator, default_allocator);
}
