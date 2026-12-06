#ifdef NDEBUG
#undef NDEBUG
#endif /* NDEBUG */
#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openconf.h"

/*
 * Reference-model test. A deterministic generator writes valid INI documents
 * and, in parallel, records the expected effective entries in a fixed table.
 * Every lookup, the entry count, and foreach are compared against that model.
 * A second generator inserts a byte that the grammar always rejects and checks
 * the exact line and column, which are computed here from the byte offset and
 * not from the parser.
 */

enum {
    SECTION_COUNT = 5,
    KEY_COUNT = 8,
    VALUE_MAX = 24,
    DOCS_PER_SEED = 120,
    MUTATIONS_PER_SEED = 160
};

static const char *section_names[SECTION_COUNT] = { "", "alpha", "beta.1",
                                                    "g-2", "x_y" };
static const char *key_names[KEY_COUNT] = { "k",   "key", "K",  "a.b",
                                            "c-d", "e_f", "g9", "h" };

struct model_cell {
    int present;
    size_t length;
    unsigned char bytes[VALUE_MAX];
};

static struct model_cell model[SECTION_COUNT][KEY_COUNT];
static uint32_t current_seed;

#define REQUIRE(condition)                                                     \
    do {                                                                       \
        if (!(condition)) {                                                    \
            fprintf(stderr,                                                    \
                    "model test failed (seed 0x%08" PRIx32 "): %s at %s:%d\n", \
                    current_seed, #condition, __FILE__, __LINE__);             \
            abort();                                                           \
        }                                                                      \
    } while (0)

struct buffer {
    char *data;
    size_t length;
    size_t capacity;
};

static uint32_t next_random(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void buffer_reserve(struct buffer *b, size_t extra)
{
    if (extra > SIZE_MAX - b->length - 1u) {
        abort();
    }
    size_t needed = b->length + extra + 1u;
    if (needed <= b->capacity) {
        return;
    }
    size_t capacity = b->capacity == 0 ? 256u : b->capacity;
    while (capacity < needed) {
        if (capacity > SIZE_MAX / 2u) {
            abort();
        }
        capacity *= 2u;
    }
    char *grown = realloc(b->data, capacity);
    REQUIRE(grown != NULL);
    b->data = grown;
    b->capacity = capacity;
}

static void buffer_append(struct buffer *b, const void *src, size_t count)
{
    buffer_reserve(b, count);
    if (count > 0) {
        memcpy(b->data + b->length, src, count);
    }
    b->length += count;
}

static void buffer_text(struct buffer *b, const char *text)
{
    buffer_append(b, text, strlen(text));
}

static void buffer_byte(struct buffer *b, unsigned char byte)
{
    buffer_append(b, &byte, 1u);
}

static void model_reset(void)
{
    memset(model, 0, sizeof(model));
}

static size_t model_count(void)
{
    size_t count = 0;
    for (int s = 0; s < SECTION_COUNT; s++) {
        for (int k = 0; k < KEY_COUNT; k++) {
            count += model[s][k].present ? 1u : 0u;
        }
    }
    return count;
}

static size_t random_value(uint32_t *rng, unsigned char *out)
{
    size_t length = next_random(rng) % (VALUE_MAX + 1u);
    for (size_t i = 0; i < length; i++) {
        uint32_t choice = next_random(rng) % 10u;
        unsigned char byte;
        if (choice < 5) {
            byte = (unsigned char)(0x20u + next_random(rng) % 95u);
        } else if (choice < 6) {
            static const unsigned char specials[] = { '"', '\\', ';', '#',
                                                      '=', ' ',  '\t' };
            byte = specials[next_random(rng) % sizeof(specials)];
        } else if (choice < 8) {
            byte = (unsigned char)(0x80u + next_random(rng) % 128u);
        } else if (choice < 9) {
            byte = (unsigned char)(1u + next_random(rng) % 31u);
        } else {
            byte = 0x7Fu;
        }
        out[i] = byte;
    }
    return length;
}

static int unquoted_legal(const unsigned char *value, size_t length)
{
    if (length == 0) {
        return 1;
    }
    if (value[0] == ' ' || value[0] == '\t' || value[length - 1] == ' ' ||
        value[length - 1] == '\t') {
        return 0;
    }
    for (size_t i = 0; i < length; i++) {
        unsigned char byte = value[i];
        if (byte == '"' || byte == '\t' || byte < 0x20u || byte == 0x7Fu) {
            return 0;
        }
    }
    return 1;
}

static void emit_quoted(struct buffer *b, const unsigned char *value,
                        size_t length)
{
    buffer_byte(b, '"');
    for (size_t i = 0; i < length; i++) {
        unsigned char byte = value[i];
        char escape[8];
        switch (byte) {
        case '\\':
            buffer_text(b, "\\\\");
            break;
        case '"':
            buffer_text(b, "\\\"");
            break;
        case '\n':
            buffer_text(b, "\\n");
            break;
        case '\r':
            buffer_text(b, "\\r");
            break;
        case '\t':
            buffer_text(b, "\\t");
            break;
        default:
            if (byte < 0x20u || byte == 0x7Fu) {
                snprintf(escape, sizeof(escape), "\\x%02x", (unsigned)byte);
                buffer_text(b, escape);
            } else {
                buffer_byte(b, byte);
            }
            break;
        }
    }
    buffer_byte(b, '"');
}

static void emit_separator(struct buffer *b, uint32_t *rng)
{
    switch (next_random(rng) % 4u) {
    case 0:
        break;
    case 1:
        buffer_text(b, " ");
        break;
    case 2:
        buffer_text(b, "\t");
        break;
    default:
        buffer_text(b, "  ");
        break;
    }
}

static void emit_eol(struct buffer *b, int crlf)
{
    if (crlf) {
        buffer_text(b, "\r\n");
    } else {
        buffer_byte(b, '\n');
    }
}

/*
 * Builds a document. When allow_duplicates is 0 each (section, key) pair is
 * written at most once, which is valid under the default error policy. When it
 * is 1 duplicates appear and the model keeps the last written value.
 */
static void generate_document(uint32_t *rng, int allow_duplicates, int crlf,
                              struct buffer *out)
{
    int order[SECTION_COUNT];
    for (int i = 0; i < SECTION_COUNT; i++) {
        order[i] = i;
    }
    for (int i = SECTION_COUNT - 1; i > 1; i--) {
        int j = 1 + (int)(next_random(rng) % (uint32_t)i);
        int tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
    }

    model_reset();
    out->length = 0;

    for (int pos = 0; pos < SECTION_COUNT; pos++) {
        int s = order[pos];
        if (s != 0) {
            buffer_byte(out, '[');
            buffer_text(out, section_names[s]);
            buffer_byte(out, ']');
            emit_eol(out, crlf);
            if (next_random(rng) % 3u == 0) {
                buffer_text(out, "; repeated header merges\n");
                buffer_byte(out, '[');
                buffer_text(out, section_names[s]);
                buffer_text(out, "]  ");
                emit_eol(out, crlf);
            }
        }

        uint32_t entries = next_random(rng) % (KEY_COUNT + 3u);
        for (uint32_t e = 0; e < entries; e++) {
            uint32_t kind = next_random(rng) % 8u;
            if (kind == 0) {
                buffer_text(out, "; generated # comment = \"x\"");
                emit_eol(out, crlf);
                continue;
            }
            if (kind == 1) {
                buffer_text(out, "   \t");
                emit_eol(out, crlf);
                continue;
            }

            int k = (int)(next_random(rng) % KEY_COUNT);
            if (!allow_duplicates && model[s][k].present) {
                continue;
            }

            unsigned char value[VALUE_MAX];
            size_t length = random_value(rng, value);

            if (next_random(rng) % 3u == 0) {
                buffer_text(out, next_random(rng) % 2u ? "  " : "\t");
            }
            buffer_text(out, key_names[k]);
            emit_separator(out, rng);
            buffer_byte(out, '=');
            emit_separator(out, rng);
            if (unquoted_legal(value, length) && next_random(rng) % 2u == 0) {
                buffer_append(out, value, length);
            } else {
                emit_quoted(out, value, length);
            }
            emit_separator(out, rng);
            emit_eol(out, crlf);

            model[s][k].present = 1;
            model[s][k].length = length;
            memcpy(model[s][k].bytes, value, length);
        }
    }
}

static void verify_document(const struct openconf_document *doc)
{
    size_t expected_count = model_count();
    REQUIRE(openconf_entry_count(doc) == expected_count);

    for (int s = 0; s < SECTION_COUNT; s++) {
        const char *section = s == 0 ? NULL : section_names[s];
        for (int k = 0; k < KEY_COUNT; k++) {
            const char *value = NULL;
            enum openconf_status status =
                openconf_get(doc, section, key_names[k], &value);
            if (model[s][k].present) {
                REQUIRE(status == OC_OK);
                REQUIRE(value != NULL);
                REQUIRE(strlen(value) == model[s][k].length);
                REQUIRE(memcmp(value, model[s][k].bytes, model[s][k].length) ==
                        0);
            } else {
                REQUIRE(status == OC_NOT_FOUND);
            }
        }
    }
}

struct foreach_state {
    int seen[SECTION_COUNT][KEY_COUNT];
    size_t visited;
};

static int section_index(const char *section)
{
    for (int s = 0; s < SECTION_COUNT; s++) {
        if (strcmp(section, section_names[s]) == 0) {
            return s;
        }
    }
    return -1;
}

static int key_index(const char *key)
{
    for (int k = 0; k < KEY_COUNT; k++) {
        if (strcmp(key, key_names[k]) == 0) {
            return k;
        }
    }
    return -1;
}

static void visit_entry(const char *section, const char *key, const char *value,
                        void *context)
{
    struct foreach_state *state = context;
    int s = section_index(section);
    int k = key_index(key);
    REQUIRE(s >= 0 && k >= 0);
    REQUIRE(model[s][k].present);
    REQUIRE(!state->seen[s][k]);
    REQUIRE(strlen(value) == model[s][k].length);
    REQUIRE(memcmp(value, model[s][k].bytes, model[s][k].length) == 0);
    state->seen[s][k] = 1;
    state->visited++;
}

static void verify_foreach(const struct openconf_document *doc)
{
    struct foreach_state state;
    memset(&state, 0, sizeof(state));
    REQUIRE(openconf_foreach(doc, visit_entry, &state) == OC_OK);
    REQUIRE(state.visited == model_count());
}

static void run_valid_documents(uint32_t seed)
{
    uint32_t rng = seed;
    struct buffer text = { NULL, 0, 0 };

    for (int doc_index = 0; doc_index < DOCS_PER_SEED; doc_index++) {
        int allow_duplicates = doc_index % 2;
        int crlf = (doc_index / 2) % 3 == 0;
        generate_document(&rng, allow_duplicates, crlf, &text);

        struct openconf_options options;
        options.duplicate_policy = allow_duplicates
                                       ? OPENCONF_DUPLICATES_LAST_WINS
                                       : OPENCONF_DUPLICATES_ERROR;

        struct openconf_document *doc = NULL;
        struct openconf_error error;
        enum openconf_status status =
            openconf_parse(text.data, text.length, &options, &doc, &error);
        REQUIRE(status == OC_OK);
        REQUIRE(doc != NULL);
        verify_document(doc);
        verify_foreach(doc);
        openconf_destroy(doc);
    }
    free(text.data);
}

static void run_mutated_documents(uint32_t seed)
{
    uint32_t rng = seed ^ UINT32_C(0xA5A5A5A5);
    struct buffer base = { NULL, 0, 0 };
    struct buffer text = { NULL, 0, 0 };
    static const unsigned char insert_bytes[] = { 0x00u, 0x7Fu, 0x01u, 0x1Fu,
                                                  0x0Du };

    for (int mut = 0; mut < MUTATIONS_PER_SEED; mut++) {
        /* LF only, so that line numbers are unambiguous in the base text. */
        generate_document(&rng, mut % 2, 0, &base);

        size_t position = next_random(&rng) % (base.length + 1u);
        unsigned char inserted =
            insert_bytes[next_random(&rng) % sizeof(insert_bytes)];
        if (inserted == 0x0Du && position < base.length &&
            base.data[position] == '\n') {
            /* CR followed by LF is a legal CRLF, so skip this position. */
            continue;
        }

        text.length = 0;
        buffer_append(&text, base.data, position);
        buffer_byte(&text, inserted);
        buffer_append(&text, base.data + position, base.length - position);

        size_t line = 1;
        size_t last_newline_end = 0;
        for (size_t i = 0; i < position; i++) {
            if (base.data[i] == '\n') {
                line++;
                last_newline_end = i + 1u;
            }
        }
        size_t expected_column = position - last_newline_end + 1u;
        enum openconf_error_code expected_code =
            inserted == 0x0Du ? OC_ERROR_LINE_ENDING : OC_ERROR_INVALID_BYTE;

        struct openconf_options options;
        options.duplicate_policy = (mut % 2) ? OPENCONF_DUPLICATES_LAST_WINS
                                             : OPENCONF_DUPLICATES_ERROR;
        struct openconf_document *doc = (struct openconf_document *)&line;
        struct openconf_error error;
        enum openconf_status status =
            openconf_parse(text.data, text.length, &options, &doc, &error);

        REQUIRE(status == OC_SYNTAX_ERROR);
        REQUIRE(doc == NULL);
        REQUIRE(error.code == expected_code);
        REQUIRE(error.line == line);
        REQUIRE(error.column == expected_column);
    }
    free(base.data);
    free(text.data);
}

static int parse_seed(const char *text, uint32_t *out_seed)
{
    char *end = NULL;
    unsigned long long value = strtoull(text, &end, 0);
    if (text[0] == '\0' || end == NULL || *end != '\0' || value == 0 ||
        value > UINT32_MAX) {
        return -1;
    }
    *out_seed = (uint32_t)value;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "usage: %s [seed]\n", argv[0]);
        return 1;
    }

    uint32_t seeds[] = { UINT32_C(0x6d2b79f5), UINT32_C(0x1b873593),
                         UINT32_C(0x85ebca6b), UINT32_C(0x9e3779b9) };
    size_t seed_count = sizeof(seeds) / sizeof(seeds[0]);

    if (argc == 2) {
        if (parse_seed(argv[1], &seeds[0]) != 0) {
            fprintf(stderr, "invalid seed: %s\n", argv[1]);
            return 1;
        }
        seed_count = 1;
    }

    for (size_t i = 0; i < seed_count; i++) {
        current_seed = seeds[i];
        run_valid_documents(seeds[i]);
        run_mutated_documents(seeds[i]);
    }

    puts("all model tests passed");
    return 0;
}
