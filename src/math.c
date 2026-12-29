typedef struct rectangle_integer {
    int x;
    int y;
    int width;
    int height;
} Rectangle_Integer;

typedef struct rectangle_float {
    float32 x;
    float32 y;
    float32 width;
    float32 height;
} Rectangle_Float;

typedef struct point_float {
    float32 x;
    float32 y;
} Point_Float;

typedef struct color_rgba {
    float32 red;
    float32 green;
    float32 blue;
    float32 alpha;
} Color_Rgba;

static inline Rectangle_Float rectangle_float_from_integer(Rectangle_Integer rectangle) {
    return (Rectangle_Float) {
        .x      = (float32)rectangle.x,
        .y      = (float32)rectangle.y,
        .width  = (float32)rectangle.width,
        .height = (float32)rectangle.height,
    };
}

static inline Rectangle_Integer rectangle_integer_from_float(Rectangle_Float rectangle) {
    return (Rectangle_Integer) {
        .x      = (int)(rectangle.x + (rectangle.x >= 0.0f ? 0.5f : -0.5f)),
        .y      = (int)(rectangle.y + (rectangle.y >= 0.0f ? 0.5f : -0.5f)),
        .width  = (int)(rectangle.width + 0.5f),
        .height = (int)(rectangle.height + 0.5f),
    };
}

static inline bool rectangle_integer_contains_point(Rectangle_Integer rectangle, int x, int y) {
    return x >= rectangle.x && x < rectangle.x + rectangle.width &&
           y >= rectangle.y && y < rectangle.y + rectangle.height;
}

static inline bool rectangle_float_contains_point(Rectangle_Float rectangle, float32 x, float32 y) {
    return x >= rectangle.x && x < rectangle.x + rectangle.width &&
           y >= rectangle.y && y < rectangle.y + rectangle.height;
}

static inline Rectangle_Integer rectangle_integer_inset(Rectangle_Integer rectangle, int amount) {
    int width  = MAX(0, rectangle.width - amount * 2);
    int height = MAX(0, rectangle.height - amount * 2);

    return (Rectangle_Integer) {
        .x      = rectangle.x + amount,
        .y      = rectangle.y + amount,
        .width  = width,
        .height = height,
    };
}

static inline Rectangle_Float rectangle_float_inset(Rectangle_Float rectangle, float32 amount) {
    float32 width  = MAX(0.0f, rectangle.width - amount * 2.0f);
    float32 height = MAX(0.0f, rectangle.height - amount * 2.0f);

    return (Rectangle_Float) {
        .x      = rectangle.x + amount,
        .y      = rectangle.y + amount,
        .width  = width,
        .height = height,
    };
}

static inline bool rectangle_integer_equals(Rectangle_Integer left, Rectangle_Integer right) {
    return left.x == right.x &&
           left.y == right.y &&
           left.width == right.width &&
           left.height == right.height;
}

static inline bool rectangle_float_equals(Rectangle_Float left, Rectangle_Float right) {
    return left.x == right.x &&
           left.y == right.y &&
           left.width == right.width &&
           left.height == right.height;
}

static inline Color_Rgba color_rgba_from_hex_u32(u32 hex_value) {
    return (Color_Rgba) {
        .red   = (float32)((hex_value >> 24) & 0xFF) / 255.0f,
        .green = (float32)((hex_value >> 16) & 0xFF) / 255.0f,
        .blue  = (float32)((hex_value >> 8) & 0xFF) / 255.0f,
        .alpha = (float32)(hex_value & 0xFF) / 255.0f,
    };
}

static inline float32 clamp_float32(float32 value, float32 minimum_value, float32 maximum_value) {
    if (value < minimum_value) return minimum_value;
    if (value > maximum_value) return maximum_value;

    return value;
}

static inline int clamp_integer(int value, int minimum_value, int maximum_value) {
    if (value < minimum_value) return minimum_value;
    if (value > maximum_value) return maximum_value;

    return value;
}
