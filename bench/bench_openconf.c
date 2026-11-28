#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "openconf.h"

/*
 * Benchmark runner for the openconf public API. Inputs are generated before
 * the timed region. Each benchmark returns a checksum so the optimizer cannot
 * remove the work. The reported median is taken over the requested runs.
 *
 * Usage: bench_openconf [runs]   (runs: 1..100, default 5)
 */

#define MAX_RUNS 100
#define ENTRIES_PER_SECTION 97u
#define SMALL_ENTRIES 10u
#define MEDIUM_ENTRIES 1000u
#define LARGE_ENTRIES 100000u

#define OPENCONF_BENCH_STRINGIFY_IMPL(value) #value
#define OPENCONF_BENCH_STRINGIFY(value) OPENCONF_BENCH_STRINGIFY_IMPL(value)

struct bench_result {
    double seconds;
    unsigned long long operations;
    unsigned long long bytes;
    unsigned long long checksum;
};

struct benchmark {
    const char *name;
    struct bench_result (*run)(void);
};

struct text_buffer {
    char *data;
    size_t length;
    size_t capacity;
};

static void fail(const char *message)
{
    fprintf(stderr, "benchmark failure: %s\n", message);
    exit(1);
}

static void *xmalloc(size_t size)
{
    void *ptr = malloc(size);
    if (ptr == NULL) {
        fail("out of memory");
    }
    return ptr;
}

static double now_seconds(void)
{
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != TIME_UTC) {
        fail("timespec_get failed");
    }
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void text_append(struct text_buffer *buffer, const char *text,
                        size_t count)
{
    size_t needed = buffer->length + count + 1u;
    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity == 0 ? 65536u : buffer->capacity;
        while (capacity < needed) {
            capacity *= 2u;
        }
        char *grown = realloc(buffer->data, capacity);
        if (grown == NULL) {
            fail("out of memory");
        }
        buffer->data = grown;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->length, text, count);
    buffer->length += count;
    buffer->data[buffer->length] = '\0';
}

static void text_puts(struct text_buffer *buffer, const char *text)
{
    text_append(buffer, text, strlen(text));
}

/*
 * Builds a document with the given entry count split into sections of 97
 * keys. With duplicates set, each key is written first with a placeholder
 * value and then with its final value inside the same section.
 */
static struct text_buffer build_document(size_t entries, int duplicates)
{
    struct text_buffer buffer = { NULL, 0, 0 };
    for (size_t start = 0; start < entries; start += ENTRIES_PER_SECTION) {
        size_t end = start + ENTRIES_PER_SECTION;
        if (end > entries) {
            end = entries;
        }
        char line[96];
        snprintf(line, sizeof(line), "[sec-%zu]\n",
                 start / ENTRIES_PER_SECTION);
        text_puts(&buffer, line);

        if (duplicates) {
            for (size_t i = start; i < end; i++) {
                snprintf(line, sizeof(line), "key.%zu = placeholder\n", i);
                text_puts(&buffer, line);
            }
        }
        for (size_t i = start; i < end; i++) {
            snprintf(line, sizeof(line), "key.%zu = \"value-%zu\"\n", i, i);
            text_puts(&buffer, line);
        }
    }
    if (buffer.data == NULL) {
        text_append(&buffer, "", 0);
    }
    return buffer;
}

static struct bench_result parse_benchmark(size_t entries, int duplicates,
                                           unsigned repetitions)
{
    struct text_buffer text = build_document(entries, duplicates);
    struct openconf_options options;
    options.duplicate_policy =
        duplicates ? OPENCONF_DUPLICATES_LAST_WINS : OPENCONF_DUPLICATES_ERROR;

    unsigned long long checksum = 0;
    double start = now_seconds();
    for (unsigned r = 0; r < repetitions; r++) {
        struct openconf_document *doc = NULL;
        struct openconf_error error;
        if (openconf_parse(text.data, text.length, &options, &doc, &error) !=
            OC_OK) {
            fail("parse benchmark input was rejected");
        }
        checksum += openconf_entry_count(doc);
        openconf_destroy(doc);
    }
    double elapsed = now_seconds() - start;

    free(text.data);
    struct bench_result result = { elapsed, repetitions,
                                   (unsigned long long)text.length *
                                       repetitions,
                                   checksum };
    return result;
}

static struct bench_result bench_parse_small(void)
{
    return parse_benchmark(SMALL_ENTRIES, 0, 20000u);
}

static struct bench_result bench_parse_medium(void)
{
    return parse_benchmark(MEDIUM_ENTRIES, 0, 200u);
}

static struct bench_result bench_parse_large(void)
{
    return parse_benchmark(LARGE_ENTRIES, 0, 3u);
}

static struct bench_result bench_parse_medium_last_wins(void)
{
    return parse_benchmark(MEDIUM_ENTRIES, 1, 200u);
}

/* Prepared section and key names for lookups over the large document. */
struct lookup_fixture {
    char (*sections)[24];
    char (*keys)[32];
    char (*missing_keys)[32];
    struct text_buffer text;
    struct openconf_document *doc;
};

static struct lookup_fixture make_lookup_fixture(void)
{
    struct lookup_fixture fixture;
    fixture.sections = xmalloc(LARGE_ENTRIES * sizeof(*fixture.sections));
    fixture.keys = xmalloc(LARGE_ENTRIES * sizeof(*fixture.keys));
    fixture.missing_keys =
        xmalloc(LARGE_ENTRIES * sizeof(*fixture.missing_keys));
    for (size_t i = 0; i < LARGE_ENTRIES; i++) {
        snprintf(fixture.sections[i], sizeof(fixture.sections[i]), "sec-%zu",
                 i / ENTRIES_PER_SECTION);
        snprintf(fixture.keys[i], sizeof(fixture.keys[i]), "key.%zu", i);
        snprintf(fixture.missing_keys[i], sizeof(fixture.missing_keys[i]),
                 "miss.%zu", i);
    }
    fixture.text = build_document(LARGE_ENTRIES, 0);

    struct openconf_error error;
    fixture.doc = NULL;
    if (openconf_parse(fixture.text.data, fixture.text.length, NULL,
                       &fixture.doc, &error) != OC_OK) {
        fail("lookup fixture was rejected");
    }
    return fixture;
}

static void destroy_lookup_fixture(struct lookup_fixture *fixture)
{
    openconf_destroy(fixture->doc);
    free(fixture->text.data);
    free(fixture->sections);
    free(fixture->keys);
    free(fixture->missing_keys);
}

static struct bench_result bench_lookup_hit_large(void)
{
    struct lookup_fixture fixture = make_lookup_fixture();
    unsigned long long checksum = 0;

    double start = now_seconds();
    for (size_t i = 0; i < LARGE_ENTRIES; i++) {
        const char *value = NULL;
        if (openconf_get(fixture.doc, fixture.sections[i], fixture.keys[i],
                         &value) != OC_OK) {
            fail("hit lookup did not find a present key");
        }
        checksum += strlen(value);
    }
    double elapsed = now_seconds() - start;

    destroy_lookup_fixture(&fixture);
    struct bench_result result = { elapsed, LARGE_ENTRIES, 0, checksum };
    return result;
}

static struct bench_result bench_lookup_miss_large(void)
{
    struct lookup_fixture fixture = make_lookup_fixture();
    unsigned long long checksum = 0;

    double start = now_seconds();
    for (size_t i = 0; i < LARGE_ENTRIES; i++) {
        const char *value = NULL;
        if (openconf_get(fixture.doc, fixture.sections[i],
                         fixture.missing_keys[i], &value) != OC_NOT_FOUND) {
            fail("miss lookup found an absent key");
        }
        checksum += 1u;
    }
    double elapsed = now_seconds() - start;

    destroy_lookup_fixture(&fixture);
    struct bench_result result = { elapsed, LARGE_ENTRIES, 0, checksum };
    return result;
}

static int compare_double(const void *left, const void *right)
{
    double a = *(const double *)left;
    double b = *(const double *)right;
    return (a > b) - (a < b);
}

static const char *compiler_description(void)
{
#if defined(__clang__)
    return "Clang " __clang_version__;
#elif defined(_MSC_VER)
    return "MSVC " OPENCONF_BENCH_STRINGIFY(_MSC_VER);
#elif defined(__GNUC__)
    return "GCC " __VERSION__;
#else
    return "unknown";
#endif
}

static const char *optimization_status(void)
{
#if defined(__OPTIMIZE__)
    return "enabled";
#elif defined(__GNUC__) || defined(__clang__)
    return "disabled";
#else
    return "not reported";
#endif
}

int main(int argc, char **argv)
{
    int runs = 5;

    if (argc > 2) {
        fprintf(stderr, "usage: %s [runs]\n", argv[0]);
        return 1;
    }
    if (argc == 2) {
        char *end = NULL;
        long value = strtol(argv[1], &end, 10);
        if (argv[1][0] == '\0' || end == NULL || *end != '\0' || value < 1 ||
            value > MAX_RUNS) {
            fprintf(stderr, "invalid run count: %s\n", argv[1]);
            return 1;
        }
        runs = (int)value;
    }

    static const struct benchmark benchmarks[] = {
        { "parse_small_10", bench_parse_small },
        { "parse_medium_1000", bench_parse_medium },
        { "parse_large_100000", bench_parse_large },
        { "parse_medium_last_wins", bench_parse_medium_last_wins },
        { "lookup_hit_large", bench_lookup_hit_large },
        { "lookup_miss_large", bench_lookup_miss_large },
    };

    printf("compiler: %s\n", compiler_description());
    printf("optimization: %s\n", optimization_status());
    printf("runs: %d (median)\n", runs);
    printf("%-24s %12s %12s %14s %12s\n", "benchmark", "median_ms",
           "operations", "ns_per_op", "MB_per_s");

    for (size_t b = 0; b < sizeof(benchmarks) / sizeof(benchmarks[0]); b++) {
        double times[MAX_RUNS];
        struct bench_result last = { 0.0, 0, 0, 0 };
        for (int run = 0; run < runs; run++) {
            last = benchmarks[b].run();
            times[run] = last.seconds;
        }
        qsort(times, (size_t)runs, sizeof(times[0]), compare_double);
        double median = times[runs / 2];
        double ns_per_op =
            last.operations == 0 ? 0.0 : median * 1e9 / (double)last.operations;
        if (last.bytes == 0 || median == 0.0) {
            printf("%-24s %12.3f %12llu %14.2f %12s\n", benchmarks[b].name,
                   median * 1000.0, last.operations, ns_per_op, "n/a");
        } else {
            printf("%-24s %12.3f %12llu %14.2f %12.2f\n", benchmarks[b].name,
                   median * 1000.0, last.operations, ns_per_op,
                   (double)last.bytes / median / 1e6);
        }
    }

    return 0;
}
