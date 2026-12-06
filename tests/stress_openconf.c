#ifdef NDEBUG
#undef NDEBUG
#endif /* NDEBUG */
#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "openconf.h"

/*
 * Stress harness. Builds a large generated document with many sections and
 * entries, parses it, and verifies every lookup, the entry count, and the
 * foreach totals against values recorded by the generator. A second document
 * writes every key twice inside its section and checks that the later value
 * wins under the LAST_WINS policy.
 *
 * Usage: test_openconf_stress [seed [entries]]
 */

#define STRESS_DEFAULT_ENTRIES 100000ul
#define STRESS_MAX_ENTRIES 5000000ul
#define STRESS_DEFAULT_SEED UINT32_C(0x9e3779b9)
#define ENTRIES_PER_SECTION 97u
#define VALUE_CAPACITY 64u
#define ABSENT_LOOKUPS 1000u

static uint32_t stress_seed;

#define CHECK(condition)                                                \
    do {                                                                \
        if (!(condition)) {                                             \
            fprintf(stderr,                                             \
                    "stress test failed (seed 0x%08" PRIx32 "): %s at " \
                    "%s:%d\n",                                          \
                    stress_seed, #condition, __FILE__, __LINE__);       \
            abort();                                                    \
        }                                                               \
    } while (0)

struct text_buffer {
    char *data;
    size_t length;
    size_t capacity;
};

struct totals {
    size_t count;
    size_t value_bytes;
    unsigned long long checksum;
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

static void text_append(struct text_buffer *buffer, const char *text,
                        size_t count)
{
    if (count > SIZE_MAX - buffer->length - 1u) {
        abort();
    }
    size_t needed = buffer->length + count + 1u;
    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity == 0 ? 65536u : buffer->capacity;
        while (capacity < needed) {
            CHECK(capacity <= SIZE_MAX / 2u);
            capacity *= 2u;
        }
        char *grown = realloc(buffer->data, capacity);
        CHECK(grown != NULL);
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    if (count > 0) {
        memcpy(buffer->data + buffer->length, text, count);
    }
    buffer->length += count;
    buffer->data[buffer->length] = '\0';
}

static void text_puts(struct text_buffer *buffer, const char *text)
{
    text_append(buffer, text, strlen(text));
}

/*
 * Entry i uses an unquoted value when i % 7 != 0. Quoted values contain one
 * tab, which the writer escapes as \t and the parser must decode back.
 */
static void fill_expected(uint32_t seed, size_t entries,
                          char (*expected)[VALUE_CAPACITY])
{
    uint32_t rng = seed;
    for (size_t i = 0; i < entries; i++) {
        uint32_t tag = next_random(&rng);
        if (i % 7u == 0) {
            snprintf(expected[i], VALUE_CAPACITY, "%08" PRIx32 "\t%zu", tag, i);
        } else {
            snprintf(expected[i], VALUE_CAPACITY, "v%08" PRIx32 "-%zu", tag, i);
        }
    }
}

static void write_entry(struct text_buffer *buffer, size_t index,
                        const char *value)
{
    char key[32];
    snprintf(key, sizeof(key), "key.%zu", index);
    text_puts(buffer, key);
    text_puts(buffer, " = ");
    if (index % 7u == 0) {
        text_puts(buffer, "\"");
        for (const char *p = value; *p != '\0'; p++) {
            if (*p == '\t') {
                text_puts(buffer, "\\t");
            } else {
                text_append(buffer, p, 1u);
            }
        }
        text_puts(buffer, "\"");
    } else {
        text_puts(buffer, value);
    }
    text_puts(buffer, "\n");
}

static void write_header(struct text_buffer *buffer, size_t block)
{
    char header[32];
    snprintf(header, sizeof(header), "[sec-%zu]\n", block);
    text_puts(buffer, header);
}

static struct text_buffer build_document(size_t entries,
                                         char (*expected)[VALUE_CAPACITY],
                                         int with_decoys)
{
    struct text_buffer buffer = { NULL, 0, 0 };
    text_append(&buffer, "", 0);

    for (size_t start = 0; start < entries; start += ENTRIES_PER_SECTION) {
        size_t end = start + ENTRIES_PER_SECTION;
        if (end > entries) {
            end = entries;
        }
        write_header(&buffer, start / ENTRIES_PER_SECTION);

        if (with_decoys) {
            for (size_t i = start; i < end; i++) {
                char key[32];
                char decoy[32];
                snprintf(key, sizeof(key), "key.%zu", i);
                snprintf(decoy, sizeof(decoy), "decoy-%zu", i);
                text_puts(&buffer, key);
                text_puts(&buffer, " = ");
                text_puts(&buffer, decoy);
                text_puts(&buffer, "\n");
            }
        }
        for (size_t i = start; i < end; i++) {
            write_entry(&buffer, i, expected[i]);
        }
    }
    return buffer;
}

static void visit_totals(const char *section, const char *key,
                         const char *value, void *context)
{
    struct totals *sum = context;
    CHECK(section != NULL && key != NULL && value != NULL);
    sum->count++;
    size_t length = strlen(value);
    sum->value_bytes += length;
    for (size_t i = 0; i < length; i++) {
        sum->checksum += (unsigned char)value[i];
    }
}

static struct totals expected_totals(size_t entries,
                                     char (*expected)[VALUE_CAPACITY])
{
    struct totals sum = { 0, 0, 0 };
    for (size_t i = 0; i < entries; i++) {
        size_t length = strlen(expected[i]);
        sum.count++;
        sum.value_bytes += length;
        for (size_t b = 0; b < length; b++) {
            sum.checksum += (unsigned char)expected[i][b];
        }
    }
    return sum;
}

static void verify_document(const struct openconf_document *doc, size_t entries,
                            char (*expected)[VALUE_CAPACITY])
{
    CHECK(openconf_entry_count(doc) == entries);

    for (size_t i = 0; i < entries; i++) {
        char section[32];
        char key[32];
        const char *value = NULL;
        snprintf(section, sizeof(section), "sec-%zu", i / ENTRIES_PER_SECTION);
        snprintf(key, sizeof(key), "key.%zu", i);
        CHECK(openconf_get(doc, section, key, &value) == OC_OK);
        CHECK(value != NULL && strcmp(value, expected[i]) == 0);
    }

    /* Keys exist only in their own section, never in the global section. */
    const char *unused = NULL;
    CHECK(openconf_get(doc, NULL, "key.0", &unused) == OC_NOT_FOUND);
    for (size_t j = 0; j < ABSENT_LOOKUPS; j++) {
        char key[32];
        snprintf(key, sizeof(key), "absent.%zu", j);
        CHECK(openconf_get(doc, "sec-0", key, &unused) == OC_NOT_FOUND);
    }

    struct totals observed = { 0, 0, 0 };
    CHECK(openconf_foreach(doc, visit_totals, &observed) == OC_OK);
    struct totals expected_sum = expected_totals(entries, expected);
    CHECK(observed.count == expected_sum.count);
    CHECK(observed.value_bytes == expected_sum.value_bytes);
    CHECK(observed.checksum == expected_sum.checksum);
}

static int parse_u32(const char *text, uint32_t *out_value)
{
    char *end = NULL;
    unsigned long long value = strtoull(text, &end, 0);
    if (text[0] == '\0' || end == NULL || *end != '\0' || value == 0 ||
        value > UINT32_MAX) {
        return -1;
    }
    *out_value = (uint32_t)value;
    return 0;
}

static int parse_entries(const char *text, size_t *out_entries)
{
    char *end = NULL;
    unsigned long long value = strtoull(text, &end, 10);
    if (text[0] == '\0' || end == NULL || *end != '\0' || value == 0 ||
        value > STRESS_MAX_ENTRIES) {
        return -1;
    }
    *out_entries = (size_t)value;
    return 0;
}

int main(int argc, char **argv)
{
    uint32_t seed = STRESS_DEFAULT_SEED;
    size_t entries = STRESS_DEFAULT_ENTRIES;

    if (argc > 3) {
        fprintf(stderr, "usage: %s [seed [entries]]\n", argv[0]);
        return 1;
    }
    if (argc >= 2 && parse_u32(argv[1], &seed) != 0) {
        fprintf(stderr, "invalid seed: %s\n", argv[1]);
        return 1;
    }
    if (argc >= 3 && parse_entries(argv[2], &entries) != 0) {
        fprintf(stderr, "invalid entry count: %s\n", argv[2]);
        return 1;
    }

    stress_seed = seed;
    char (*expected)[VALUE_CAPACITY] = malloc(entries * sizeof(*expected));
    CHECK(expected != NULL);
    fill_expected(seed, entries, expected);

    clock_t start = clock();

    struct text_buffer plain = build_document(entries, expected, 0);
    struct openconf_document *doc = NULL;
    struct openconf_error error;
    CHECK(openconf_parse(plain.data, plain.length, NULL, &doc, &error) ==
          OC_OK);
    CHECK(doc != NULL);
    verify_document(doc, entries, expected);
    openconf_destroy(doc);

    struct text_buffer decoys = build_document(entries, expected, 1);
    struct openconf_options last_wins;
    last_wins.duplicate_policy = OPENCONF_DUPLICATES_LAST_WINS;
    doc = NULL;
    CHECK(openconf_parse(decoys.data, decoys.length, &last_wins, &doc,
                         &error) == OC_OK);
    CHECK(doc != NULL);
    verify_document(doc, entries, expected);
    openconf_destroy(doc);

    double seconds = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    printf("stress test passed (seed 0x%08" PRIx32
           ", entries %zu, bytes %zu, duplicate-pass bytes %zu, cpu %.3f s)\n",
           seed, entries, plain.length, decoys.length, seconds);

    free(plain.data);
    free(decoys.data);
    free(expected);
    return 0;
}
