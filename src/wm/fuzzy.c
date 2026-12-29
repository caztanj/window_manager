#define FUZZY_MAXIMUM_HIGHLIGHT_POSITIONS 128
#define FUZZY_MAXIMUM_DYNAMIC_QUERY       64
#define FUZZY_MAXIMUM_DYNAMIC_TEXT        512
#define FUZZY_SCORE_NEGATIVE_INFINITY     (-1000000000)

typedef struct fuzzy_match_result {
    bool matched;
    int start;
    int length;
    int score;
} Fuzzy_Match_Result;

typedef struct fuzzy_match_positions {
    int byte_offsets[FUZZY_MAXIMUM_HIGHLIGHT_POSITIONS];
    int count;
} Fuzzy_Match_Positions;

static bool fuzzy_validate_utf8_sequence(const u8 *bytes, int length, int offset, int *output_byte_length) {
    if (bytes == NULL || offset < 0 || offset >= length) {
        if (output_byte_length != NULL) *output_byte_length = 0;
        return false;
    }

    u8 first_byte = bytes[offset];

    if (first_byte < 0x80) {
        if (output_byte_length != NULL) *output_byte_length = 1;
        return true;
    }

    if ((first_byte & 0xE0) == 0xC0) {
        if (first_byte < 0xC2 || offset + 1 >= length || (bytes[offset + 1] & 0xC0) != 0x80) {
            if (output_byte_length != NULL) *output_byte_length = 1;
            return false;
        }

        if (output_byte_length != NULL) *output_byte_length = 2;
        return true;
    }

    if ((first_byte & 0xF0) == 0xE0) {
        if (offset + 2 >= length) {
            if (output_byte_length != NULL) *output_byte_length = 1;
            return false;
        }

        u8 second_byte = bytes[offset + 1];
        u8 third_byte  = bytes[offset + 2];

        if ((second_byte & 0xC0) != 0x80 || (third_byte & 0xC0) != 0x80 ||
            (first_byte == 0xE0 && second_byte < 0xA0) ||
            (first_byte == 0xED && second_byte >= 0xA0)) {
            if (output_byte_length != NULL) *output_byte_length = 1;
            return false;
        }

        if (output_byte_length != NULL) *output_byte_length = 3;
        return true;
    }

    if ((first_byte & 0xF8) == 0xF0) {
        if (first_byte > 0xF4 || offset + 3 >= length) {
            if (output_byte_length != NULL) *output_byte_length = 1;
            return false;
        }

        u8 second_byte = bytes[offset + 1];
        u8 third_byte  = bytes[offset + 2];
        u8 fourth_byte = bytes[offset + 3];

        if ((second_byte & 0xC0) != 0x80 || (third_byte & 0xC0) != 0x80 || (fourth_byte & 0xC0) != 0x80 ||
            (first_byte == 0xF0 && second_byte < 0x90) ||
            (first_byte == 0xF4 && second_byte >= 0x90)) {
            if (output_byte_length != NULL) *output_byte_length = 1;
            return false;
        }

        if (output_byte_length != NULL) *output_byte_length = 4;
        return true;
    }

    if (output_byte_length != NULL) *output_byte_length = 1;
    return false;
}

static int fuzzy_utf8_character_byte_count(const u8 *bytes, int length, int byte_index) {
    if (bytes == NULL || byte_index < 0 || byte_index >= length) return 0;

    if (bytes[byte_index] < 0x80) return 1;

    int sequence_length = 1;

    if (fuzzy_validate_utf8_sequence(bytes, length, byte_index, &sequence_length)) {
        return sequence_length;
    }

    return 1;
}

static u32 fuzzy_utf8_decode_codepoint(const u8 *bytes, int length, int byte_index, int span) {
    if (bytes == NULL || byte_index < 0 || span <= 0 || byte_index + span > length) {
        return 0xFFFDu;
    }

    u8 first_byte = bytes[byte_index];

    if (span == 1) {
        return (first_byte < 0x80) ? (u32)first_byte : 0xFFFDu;
    }

    if (span == 2) {
        u8 second_byte = bytes[byte_index + 1];

        if (first_byte < 0xC2 || first_byte > 0xDF || (second_byte & 0xC0) != 0x80) {
            return 0xFFFDu;
        }

        return ((u32)(first_byte & 0x1F) << 6) | (u32)(second_byte & 0x3F);
    }

    if (span == 3) {
        u8 second_byte = bytes[byte_index + 1];
        u8 third_byte  = bytes[byte_index + 2];

        if ((first_byte & 0xF0) != 0xE0 || (second_byte & 0xC0) != 0x80 || (third_byte & 0xC0) != 0x80 ||
            (first_byte == 0xE0 && second_byte < 0xA0) ||
            (first_byte == 0xED && second_byte >= 0xA0)) {
            return 0xFFFDu;
        }

        return ((u32)(first_byte & 0x0F) << 12) | ((u32)(second_byte & 0x3F) << 6) | (u32)(third_byte & 0x3F);
    }

    if (span == 4) {
        u8 second_byte = bytes[byte_index + 1];
        u8 third_byte  = bytes[byte_index + 2];
        u8 fourth_byte = bytes[byte_index + 3];

        if (first_byte < 0xF0 || first_byte > 0xF4 || (second_byte & 0xC0) != 0x80 ||
            (third_byte & 0xC0) != 0x80 || (fourth_byte & 0xC0) != 0x80 ||
            (first_byte == 0xF0 && second_byte < 0x90) ||
            (first_byte == 0xF4 && second_byte >= 0x90)) {
            return 0xFFFDu;
        }

        return ((u32)(first_byte & 0x07) << 18) | ((u32)(second_byte & 0x3F) << 12) |
               ((u32)(third_byte & 0x3F) << 6) | (u32)(fourth_byte & 0x3F);
    }

    return 0xFFFDu;
}

static void fuzzy_match_positions_add(Fuzzy_Match_Positions *positions, int byte_offset) {
    if (positions == NULL || byte_offset < 0 || positions->count >= FUZZY_MAXIMUM_HIGHLIGHT_POSITIONS) return;

    for (int i = 0; i < positions->count; i++) {
        if (positions->byte_offsets[i] == byte_offset) return;
    }

    positions->byte_offsets[positions->count++] = byte_offset;
}

static bool fuzzy_match_positions_contains(const Fuzzy_Match_Positions *positions, int byte_offset) {
    if (positions == NULL) return false;

    for (int i = 0; i < positions->count; i++) {
        if (positions->byte_offsets[i] == byte_offset) return true;
    }

    return false;
}

static bool is_fuzzy_word_separator_codepoint(u32 codepoint) {
    return codepoint == ' ' || codepoint == '\t' || codepoint == '_' || codepoint == '-' ||
           codepoint == '.' || codepoint == '/' || codepoint == '\\' || codepoint == ':' ||
           codepoint == '(' || codepoint == '[';
}

static bool is_fuzzy_uppercase_codepoint(u32 codepoint) {
    return (codepoint >= 'A' && codepoint <= 'Z') ||
           (codepoint >= 0x00C0 && codepoint <= 0x00D6) ||
           (codepoint >= 0x00D8 && codepoint <= 0x00DE);
}

static bool is_fuzzy_lowercase_codepoint(u32 codepoint) {
    return (codepoint >= 'a' && codepoint <= 'z') ||
           (codepoint >= 0x00E0 && codepoint <= 0x00F6) ||
           (codepoint >= 0x00F8 && codepoint <= 0x00FE);
}

static bool is_fuzzy_digit_codepoint(u32 codepoint) {
    return codepoint >= '0' && codepoint <= '9';
}

static u32 fold_fuzzy_codepoint_lower(u32 codepoint) {
    if (is_fuzzy_uppercase_codepoint(codepoint)) {
        return codepoint + 32;
    }

    return codepoint;
}

static int fuzzy_ascii_bit_index(u8 byte) {
    if (byte >= 'A' && byte <= 'Z') return byte - 'A';
    if (byte >= 'a' && byte <= 'z') return byte - 'a';
    if (byte >= '0' && byte <= '9') return 26 + (byte - '0');
    if (byte == '/' || byte == '\\') return 36;
    if (byte == '.') return 37;
    if (byte == '_') return 38;
    if (byte == '-') return 39;
    if (byte == ':') return 40;
    if (byte == ' ') return 41;
    if (byte == '+') return 42;
    if (byte == '#') return 43;
    if (byte == '(') return 44;
    if (byte == ')') return 45;
    if (byte == '[') return 46;
    if (byte == ']') return 47;
    if (byte >= 0x80) return 63;

    return -1;
}

static u64 compute_fuzzy_ascii_bitmask(const u8 *bytes, int length) {
    if (bytes == NULL || length <= 0) return 0;

    u64 mask = 0;

    for (int i = 0; i < length; i++) {
        int bit = fuzzy_ascii_bit_index(bytes[i]);

        if (bit >= 0) {
            mask |= (1ULL << bit);
        }
    }

    return mask;
}

static u64 compute_fuzzy_query_ascii_bitmask(const char *query, int query_length) {
    if (query == NULL || query_length <= 0) return 0;

    u64 mask = 0;

    for (int i = 0; i < query_length; i++) {
        u8 byte = (u8)query[i];

        if (byte == ' ' || byte == '\t') continue;

        int bit = fuzzy_ascii_bit_index(byte);

        if (bit >= 0) {
            mask |= (1ULL << bit);
        }
    }

    return mask;
}

static int decode_fuzzy_codepoints(const u8 *bytes, int length, u32 *output_codepoints, int *output_byte_offsets, int maximum_codepoints) {
    int count = 0;
    int index = 0;

    while (index < length) {
        if (count >= maximum_codepoints) return -1;

        u8 byte = bytes[index];

        if (byte < 0x80) {
            output_codepoints[count]   = (u32)byte;
            output_byte_offsets[count] = index;
            count += 1;
            index += 1;
            continue;
        }

        int span = fuzzy_utf8_character_byte_count(bytes, length, index);

        if (span <= 0) {
            span = 1;
        }

        output_codepoints[count]   = fuzzy_utf8_decode_codepoint(bytes, length, index, span);
        output_byte_offsets[count] = index;
        count += 1;
        index += span;
    }

    return count;
}

static int compute_fuzzy_codepoint_position_bonus(const u32 *codepoints, int index) {
    if (index == 0) return 32;

    u32 previous = codepoints[index - 1];
    u32 current  = codepoints[index];

    if (previous == '/' || previous == '\\') return 28;
    if (is_fuzzy_word_separator_codepoint(previous)) return 24;

    if (is_fuzzy_lowercase_codepoint(previous) && is_fuzzy_uppercase_codepoint(current)) {
        return 20;
    }

    bool previous_is_digit = is_fuzzy_digit_codepoint(previous);
    bool current_is_digit  = is_fuzzy_digit_codepoint(current);

    if ((previous_is_digit && (is_fuzzy_lowercase_codepoint(current) || is_fuzzy_uppercase_codepoint(current))) ||
        (current_is_digit && (is_fuzzy_lowercase_codepoint(previous) || is_fuzzy_uppercase_codepoint(previous)))) {
        return 12;
    }

    return 0;
}

static int compute_fuzzy_end_boundary_bonus(const u32 *codepoints, int codepoint_count, int index) {
    if (index == codepoint_count - 1) return 10;

    u32 next = codepoints[index + 1];

    if (next == '.') return 10;
    if (is_fuzzy_word_separator_codepoint(next)) return 6;

    if (is_fuzzy_lowercase_codepoint(codepoints[index]) && is_fuzzy_uppercase_codepoint(next)) {
        return 4;
    }

    return 0;
}

static int compute_fuzzy_character_case_adjustment(u32 text_codepoint, u32 query_codepoint, bool smart_case_sensitive) {
    if (text_codepoint == query_codepoint) {
        return smart_case_sensitive ? 6 : 2;
    }

    if (smart_case_sensitive && is_fuzzy_uppercase_codepoint(query_codepoint)) {
        return -8;
    }

    return 0;
}

static Fuzzy_Match_Result fuzzy_match_single_term_greedy(const u8 *text, int text_length, const u8 *query, int query_length, Fuzzy_Match_Positions *output_positions) {
    Fuzzy_Match_Result result = { 0 };
    bool smart_case_sensitive = false;

    for (int query_byte_index = 0; query_byte_index < query_length; ) {
        int query_span      = (query[query_byte_index] < 0x80) ? 1 : MAX(1, fuzzy_utf8_character_byte_count(query, query_length, query_byte_index));
        u32 query_codepoint = (query_span == 1 && query[query_byte_index] < 0x80)
            ? (u32)query[query_byte_index]
            : fuzzy_utf8_decode_codepoint(query, query_length, query_byte_index, query_span);

        if (is_fuzzy_uppercase_codepoint(query_codepoint)) {
            smart_case_sensitive = true;
            break;
        }

        query_byte_index += query_span;
    }

    int start                = -1;
    int end_byte             = -1;
    int score                = 0;
    int previous_match_index = -1;
    int previous_codepoint   = -1;
    int text_codepoint_index = 0;
    int query_byte_index     = 0;
    int consecutive_bonus    = 0;

    Fuzzy_Match_Positions local_positions = { 0 };

    for (int text_byte_index = 0; text_byte_index < text_length && query_byte_index < query_length; ) {
        int text_span      = (text[text_byte_index] < 0x80) ? 1 : MAX(1, fuzzy_utf8_character_byte_count(text, text_length, text_byte_index));
        u32 text_codepoint = (text_span == 1 && text[text_byte_index] < 0x80)
            ? (u32)text[text_byte_index]
            : fuzzy_utf8_decode_codepoint(text, text_length, text_byte_index, text_span);

        int query_span      = (query[query_byte_index] < 0x80) ? 1 : MAX(1, fuzzy_utf8_character_byte_count(query, query_length, query_byte_index));
        u32 query_codepoint = (query_span == 1 && query[query_byte_index] < 0x80)
            ? (u32)query[query_byte_index]
            : fuzzy_utf8_decode_codepoint(query, query_length, query_byte_index, query_span);

        if (fold_fuzzy_codepoint_lower(text_codepoint) == fold_fuzzy_codepoint_lower(query_codepoint)) {
            int position_bonus = 0;

            if (text_codepoint_index == 0) {
                position_bonus = 32;
            } else if (previous_codepoint == '/' || previous_codepoint == '\\') {
                position_bonus = 28;
            } else if (previous_codepoint >= 0 && is_fuzzy_word_separator_codepoint((u32)previous_codepoint)) {
                position_bonus = 24;
            } else if (previous_codepoint >= 0 && is_fuzzy_lowercase_codepoint((u32)previous_codepoint) && is_fuzzy_uppercase_codepoint(text_codepoint)) {
                position_bonus = 20;
            }

            if (start == -1) {
                start             = text_byte_index;
                consecutive_bonus = MAX(position_bonus, 16);
                score            += position_bonus - MIN(text_codepoint_index, 12);
            } else if (text_codepoint_index == previous_match_index + 1) {
                consecutive_bonus = MAX(consecutive_bonus, MAX(position_bonus, 18));
                score            += consecutive_bonus;
            } else {
                int gap           = text_codepoint_index - previous_match_index - 1;
                consecutive_bonus = MAX(position_bonus, 16);
                score            += position_bonus - (3 + gap);
            }

            score += compute_fuzzy_character_case_adjustment(text_codepoint, query_codepoint, smart_case_sensitive);

            if (output_positions != NULL) {
                fuzzy_match_positions_add(&local_positions, text_byte_index);
            }

            previous_match_index = text_codepoint_index;
            end_byte             = text_byte_index + text_span;
            query_byte_index    += query_span;
        }

        previous_codepoint    = (int)text_codepoint;
        text_byte_index      += text_span;
        text_codepoint_index += 1;
    }

    if (query_byte_index >= query_length && start >= 0 && end_byte >= start) {
        if (output_positions != NULL) {
            for (int i = 0; i < local_positions.count; i++) {
                fuzzy_match_positions_add(output_positions, local_positions.byte_offsets[i]);
            }
        }

        result.matched = true;
        result.start   = start;
        result.length  = end_byte - start;
        result.score   = score - (MIN(text_codepoint_index, 64) + MAX(0, text_codepoint_index - 64) / 4);
    }

    return result;
}

static Fuzzy_Match_Result fuzzy_match_single_term_bytes(const u8 *text, int text_length, const u8 *query, int query_length, Fuzzy_Match_Positions *output_positions) {
    Fuzzy_Match_Result result = { 0 };

    if (query_length <= 0 || text_length < 1 || text == NULL || query == NULL) {
        return result;
    }

    u32 query_codepoints[FUZZY_MAXIMUM_DYNAMIC_QUERY];
    int query_byte_offsets[FUZZY_MAXIMUM_DYNAMIC_QUERY];
    int query_count = decode_fuzzy_codepoints(query, query_length, query_codepoints, query_byte_offsets, FUZZY_MAXIMUM_DYNAMIC_QUERY);

    if (query_count <= 0) {
        return fuzzy_match_single_term_greedy(text, text_length, query, query_length, output_positions);
    }

    u32 text_codepoints[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int text_byte_offsets[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int text_count = decode_fuzzy_codepoints(text, text_length, text_codepoints, text_byte_offsets, FUZZY_MAXIMUM_DYNAMIC_TEXT);

    if (text_count < 0) {
        return fuzzy_match_single_term_greedy(text, text_length, query, query_length, output_positions);
    }

    if (text_count < query_count) {
        return result;
    }

    bool smart_case_sensitive = false;
    u32 query_lower[FUZZY_MAXIMUM_DYNAMIC_QUERY];

    for (int query_index = 0; query_index < query_count; query_index++) {
        if (is_fuzzy_uppercase_codepoint(query_codepoints[query_index])) {
            smart_case_sensitive = true;
        }

        query_lower[query_index] = fold_fuzzy_codepoint_lower(query_codepoints[query_index]);
    }

    u32 text_lower[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int query_position = 0;

    for (int text_index = 0; text_index < text_count; text_index++) {
        u32 folded             = fold_fuzzy_codepoint_lower(text_codepoints[text_index]);
        text_lower[text_index] = folded;

        if (query_position < query_count && folded == query_lower[query_position]) {
            query_position += 1;
        }
    }

    if (query_position < query_count) {
        return result;
    }

    if (query_count == 1) {
        int best_index = -1;
        int best_score = FUZZY_SCORE_NEGATIVE_INFINITY;

        for (int text_index = 0; text_index < text_count; text_index++) {
            if (text_lower[text_index] != query_lower[0]) continue;

            int score = compute_fuzzy_codepoint_position_bonus(text_codepoints, text_index) +
                        compute_fuzzy_end_boundary_bonus(text_codepoints, text_count, text_index) +
                        compute_fuzzy_character_case_adjustment(text_codepoints[text_index], query_codepoints[0], smart_case_sensitive) -
                        MIN(text_index, 12);

            if (score > best_score) {
                best_score = score;
                best_index = text_index;
            }
        }

        if (best_index >= 0) {
            int start_byte = text_byte_offsets[best_index];
            int end_byte   = (best_index + 1 < text_count) ? text_byte_offsets[best_index + 1] : text_length;

            if (output_positions != NULL) {
                fuzzy_match_positions_add(output_positions, start_byte);
            }

            result.matched = true;
            result.start   = start_byte;
            result.length  = end_byte - start_byte;
            result.score   = best_score - (MIN(text_count, 64) + MAX(0, text_count - 64) / 4);
        }

        return result;
    }

    int score_buffer_a[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int score_buffer_b[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int start_buffer_a[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int start_buffer_b[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int bonus_buffer_a[FUZZY_MAXIMUM_DYNAMIC_TEXT];
    int bonus_buffer_b[FUZZY_MAXIMUM_DYNAMIC_TEXT];

    int *previous_score = score_buffer_a;
    int *current_score  = score_buffer_b;
    int *previous_start = start_buffer_a;
    int *current_start  = start_buffer_b;
    int *previous_bonus = bonus_buffer_a;
    int *current_bonus  = bonus_buffer_b;

    s16 *choice_table = NULL;

    if (output_positions != NULL) {
        choice_table = memory_allocate_uninitialized(temporary_allocator, (s64)query_count * (s64)text_count * (s64)sizeof(s16));
    }

    for (int text_index = 0; text_index < text_count; text_index++) {
        if (text_lower[text_index] == query_lower[0]) {
            int position_bonus = compute_fuzzy_codepoint_position_bonus(text_codepoints, text_index);
            int score          = position_bonus +
                                 compute_fuzzy_character_case_adjustment(text_codepoints[text_index], query_codepoints[0], smart_case_sensitive) -
                                 MIN(text_index, 12);

            previous_score[text_index] = score;
            previous_start[text_index] = text_index;
            previous_bonus[text_index] = MAX(position_bonus, 16);
        } else {
            previous_score[text_index] = FUZZY_SCORE_NEGATIVE_INFINITY;
            previous_start[text_index] = -1;
            previous_bonus[text_index] = 0;
        }
    }

    for (int query_index = 1; query_index < query_count; query_index++) {
        u32 target_lower      = query_lower[query_index];
        u32 target_codepoint  = query_codepoints[query_index];
        int best_gap_adjusted = FUZZY_SCORE_NEGATIVE_INFINITY;
        int best_gap_start    = -1;
        int best_gap_index    = -1;
        int row_offset        = query_index * text_count;

        for (int text_index = 0; text_index < text_count; text_index++) {
            if (text_index >= 2 && previous_score[text_index - 2] > FUZZY_SCORE_NEGATIVE_INFINITY / 2) {
                int candidate_gap = previous_score[text_index - 2] + (text_index - 2);

                if (candidate_gap > best_gap_adjusted) {
                    best_gap_adjusted = candidate_gap;
                    best_gap_start    = previous_start[text_index - 2];
                    best_gap_index    = text_index - 2;
                }
            }

            if (text_index < query_index || text_lower[text_index] != target_lower) {
                current_score[text_index] = FUZZY_SCORE_NEGATIVE_INFINITY;
                current_start[text_index] = -1;
                current_bonus[text_index] = 0;

                if (choice_table != NULL) {
                    choice_table[row_offset + text_index] = -1;
                }

                continue;
            }

            int position_bonus      = compute_fuzzy_codepoint_position_bonus(text_codepoints, text_index);
            int case_adjustment     = compute_fuzzy_character_case_adjustment(text_codepoints[text_index], target_codepoint, smart_case_sensitive);
            int best_previous_score = FUZZY_SCORE_NEGATIVE_INFINITY;
            int best_previous_start = -1;
            int best_previous_bonus = 0;
            int best_previous_index = -1;

            if (previous_score[text_index - 1] > FUZZY_SCORE_NEGATIVE_INFINITY / 2) {
                int inherited_bonus = MAX(previous_bonus[text_index - 1], MAX(position_bonus, 18));
                best_previous_score = previous_score[text_index - 1] + inherited_bonus + case_adjustment;
                best_previous_start = previous_start[text_index - 1];
                best_previous_bonus = inherited_bonus;
                best_previous_index = text_index - 1;
            }

            if (best_gap_adjusted > FUZZY_SCORE_NEGATIVE_INFINITY / 2) {
                int gapped_score = best_gap_adjusted - text_index - 2 + position_bonus + case_adjustment;

                if (gapped_score > best_previous_score) {
                    best_previous_score = gapped_score;
                    best_previous_start = best_gap_start;
                    best_previous_bonus = MAX(position_bonus, 16);
                    best_previous_index = best_gap_index;
                }
            }

            if (best_previous_score <= FUZZY_SCORE_NEGATIVE_INFINITY / 2) {
                current_score[text_index] = FUZZY_SCORE_NEGATIVE_INFINITY;
                current_start[text_index] = -1;
                current_bonus[text_index] = 0;

                if (choice_table != NULL) {
                    choice_table[row_offset + text_index] = -1;
                }

                continue;
            }

            current_score[text_index] = best_previous_score;
            current_start[text_index] = best_previous_start;
            current_bonus[text_index] = best_previous_bonus;

            if (choice_table != NULL) {
                choice_table[row_offset + text_index] = (s16)best_previous_index;
            }
        }

        int *temporary_score = previous_score;
        previous_score       = current_score;
        current_score        = temporary_score;

        int *temporary_start = previous_start;
        previous_start       = current_start;
        current_start        = temporary_start;

        int *temporary_bonus = previous_bonus;
        previous_bonus       = current_bonus;
        current_bonus        = temporary_bonus;
    }

    int best_score = FUZZY_SCORE_NEGATIVE_INFINITY;
    int best_start = -1;
    int best_end   = -1;

    for (int text_index = query_count - 1; text_index < text_count; text_index++) {
        if (previous_score[text_index] <= FUZZY_SCORE_NEGATIVE_INFINITY / 2) continue;

        int candidate_score = previous_score[text_index] + compute_fuzzy_end_boundary_bonus(text_codepoints, text_count, text_index);

        if (candidate_score > best_score) {
            best_score = candidate_score;
            best_start = previous_start[text_index];
            best_end   = text_index;
        }
    }

    if (best_start >= 0 && best_end >= best_start) {
        if (output_positions != NULL && choice_table != NULL) {
            int trace_index = best_end;

            for (int query_index = query_count - 1; query_index >= 0 && trace_index >= 0; query_index--) {
                fuzzy_match_positions_add(output_positions, text_byte_offsets[trace_index]);

                if (query_index > 0) {
                    trace_index = (int)choice_table[query_index * text_count + trace_index];
                }
            }
        }

        int start_byte = text_byte_offsets[best_start];
        int end_byte   = (best_end + 1 < text_count) ? text_byte_offsets[best_end + 1] : text_length;

        result.matched = true;
        result.start   = start_byte;
        result.length  = end_byte - start_byte;
        result.score   = best_score - (MIN(text_count, 64) + MAX(0, text_count - 64) / 4);
    }

    return result;
}

static Fuzzy_Match_Result fuzzy_match_bytes_with_positions(const u8 *text, int text_length, const u8 *query, int query_length, Fuzzy_Match_Positions *output_positions) {
    Fuzzy_Match_Result result = { 0 };

    if (query_length <= 0 || text_length <= 0 || text == NULL || query == NULL) {
        return result;
    }

    int index               = 0;
    int term_count          = 0;
    int total_score         = 0;
    int minimum_start       = text_length;
    int maximum_end         = 0;
    int previous_term_start = -1;

    Fuzzy_Match_Positions collected_positions = { 0 };

    while (index < query_length) {
        while (index < query_length && (query[index] == ' ' || query[index] == '\t')) {
            index += 1;
        }

        if (index >= query_length) break;

        int term_start = index;

        while (index < query_length && query[index] != ' ' && query[index] != '\t') {
            index += 1;
        }

        int term_length                = index - term_start;
        Fuzzy_Match_Result term_result = fuzzy_match_single_term_bytes(text, text_length, query + term_start, term_length, output_positions != NULL ? &collected_positions : NULL);

        if (!term_result.matched) {
            return (Fuzzy_Match_Result) { 0 };
        }

        total_score += term_result.score;

        if (term_count > 0 && term_result.start >= previous_term_start) {
            total_score += 8;
        }

        if (term_result.start < minimum_start) {
            minimum_start = term_result.start;
        }

        if (term_result.start + term_result.length > maximum_end) {
            maximum_end = term_result.start + term_result.length;
        }

        previous_term_start = term_result.start;
        term_count         += 1;
    }

    if (term_count == 0) {
        return result;
    }

    if (output_positions != NULL) {
        for (int i = 0; i < collected_positions.count; i++) {
            fuzzy_match_positions_add(output_positions, collected_positions.byte_offsets[i]);
        }
    }

    result.matched = true;
    result.start   = minimum_start;
    result.length  = MAX(0, maximum_end - minimum_start);
    result.score   = total_score;

    return result;
}

static Fuzzy_Match_Result fuzzy_match_bytes(const u8 *text, int text_length, const u8 *query, int query_length) {
    return fuzzy_match_bytes_with_positions(text, text_length, query, query_length, NULL);
}

static Fuzzy_Match_Result fuzzy_match_cstring(const char *text, const char *query, int query_length) {
    if (text == NULL || text[0] == '\0') return (Fuzzy_Match_Result) { 0 };

    return fuzzy_match_bytes((const u8 *)text, (int)strlen(text), (const u8 *)query, query_length);
}

static Fuzzy_Match_Result fuzzy_match_cstring_with_positions(const char *text, const char *query, int query_length, Fuzzy_Match_Positions *output_positions) {
    if (text == NULL || text[0] == '\0') return (Fuzzy_Match_Result) { 0 };

    return fuzzy_match_bytes_with_positions((const u8 *)text, (int)strlen(text), (const u8 *)query, query_length, output_positions);
}
