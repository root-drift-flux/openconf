#ifdef NDEBUG
#undef NDEBUG
#endif /* NDEBUG */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hashmap_internal.h"
#include "openconf.h"
#include "openconf_internal.h"

/*
 * Allocation-failure sweep. This target compiles openconf.c and the pinned
 * openhash source with test hooks enabled. Each sweep fails the Nth allocation
 * of one layer, for every N until the parse succeeds, then checks that the
 * failure is reported as OC_OUT_OF_MEMORY with no document. Leaks are caught
 * by ASan and Valgrind in the sanitizer and memcheck targets.
 */

static int failures;

#define REQUIRE(condition)                                                  \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "alloc test failed: %s at %s:%d\n", #condition, \
                    __FILE__, __LINE__);                                    \
            abort();                                                        \
        }                                                                   \
    } while (0)

static const char sweep_text[] = "top = 1\n"
                                 "[alpha]\n"
                                 "k = \"x\\x41\"\n"
                                 "long = \"abc\"\n"
                                 "[beta]\n"
                                 "q =\n"
                                 "z =  y  \n";

static const char last_wins_text[] = "a=1\nb=2\na=3\n[s]\na=4\n";

enum sweep_layer { SWEEP_OPENCONF, SWEEP_OPENHASH };

static void arm(enum sweep_layer layer, size_t allowed)
{
    if (layer == SWEEP_OPENCONF) {
        hm_test_allow_all_allocations();
        openconf_test_fail_allocation_after(allowed);
    } else {
        openconf_test_allow_all_allocations();
        hm_test_fail_allocation_after(allowed);
    }
}

static void disarm(void)
{
    openconf_test_allow_all_allocations();
    hm_test_allow_all_allocations();
}

static size_t sweep_parse(enum sweep_layer layer, const char *text, size_t size,
                          const struct openconf_options *options,
                          size_t expected_entries)
{
    size_t failed_runs = 0;
    for (size_t allowed = 0;; allowed++) {
        REQUIRE(allowed < 100000u);
        arm(layer, allowed);

        struct openconf_document *doc = NULL;
        struct openconf_error error;
        enum openconf_status status =
            openconf_parse(text, size, options, &doc, &error);
        disarm();

        if (status == OC_OK) {
            REQUIRE(doc != NULL);
            REQUIRE(openconf_entry_count(doc) == expected_entries);
            openconf_destroy(doc);
            break;
        }

        REQUIRE(status == OC_OUT_OF_MEMORY);
        REQUIRE(doc == NULL);
        REQUIRE(error.code == OC_ERROR_NONE);
        REQUIRE(error.line == 0 && error.column == 0);
        failed_runs++;
    }
    return failed_runs;
}

static void test_parse_sweeps(void)
{
    struct openconf_options error_policy;
    error_policy.duplicate_policy = OPENCONF_DUPLICATES_ERROR;
    struct openconf_options last_wins;
    last_wins.duplicate_policy = OPENCONF_DUPLICATES_LAST_WINS;

    size_t layer_failures = 0;
    layer_failures += sweep_parse(SWEEP_OPENCONF, sweep_text,
                                  sizeof(sweep_text) - 1u, &error_policy, 5);
    layer_failures += sweep_parse(SWEEP_OPENHASH, sweep_text,
                                  sizeof(sweep_text) - 1u, &error_policy, 5);
    REQUIRE(layer_failures > 0);

    size_t duplicate_failures = 0;
    /* Effective entries: global a, global b, and s.a. */
    duplicate_failures +=
        sweep_parse(SWEEP_OPENCONF, last_wins_text, sizeof(last_wins_text) - 1u,
                    &last_wins, 3);
    duplicate_failures +=
        sweep_parse(SWEEP_OPENHASH, last_wins_text, sizeof(last_wins_text) - 1u,
                    &last_wins, 3);
    REQUIRE(duplicate_failures > 0);
}

static void test_get_long_key_allocation(void)
{
    struct openconf_document *doc = NULL;
    struct openconf_error error;
    const char text[] = "k=1\n";
    REQUIRE(openconf_parse(text, sizeof(text) - 1u, NULL, &doc, &error) ==
            OC_OK);

    char long_key[400];
    memset(long_key, 'q', sizeof(long_key) - 1u);
    long_key[sizeof(long_key) - 1u] = '\0';

    const char *value = NULL;
    disarm();
    openconf_test_fail_allocation_after(0);
    REQUIRE(openconf_get(doc, NULL, long_key, &value) == OC_OUT_OF_MEMORY);
    disarm();
    REQUIRE(openconf_get(doc, NULL, long_key, &value) == OC_NOT_FOUND);

    /* Short keys use the stack buffer and must not allocate. */
    openconf_test_fail_allocation_after(0);
    REQUIRE(openconf_get(doc, NULL, "k", &value) == OC_OK);
    REQUIRE(strcmp(value, "1") == 0);
    disarm();

    openconf_destroy(doc);
}

static void test_entry_limit(void)
{
    struct openconf_document *doc = NULL;
    struct openconf_error error;
    const char three[] = "a=1\nb=2\nc=3\n";

    openconf_test_set_max_entries(2);
    REQUIRE(openconf_parse(three, sizeof(three) - 1u, NULL, &doc, &error) ==
            OC_OUT_OF_MEMORY);
    REQUIRE(doc == NULL);
    REQUIRE(error.code == OC_ERROR_NONE);

    /* A repeated key under LAST_WINS does not add an entry. */
    const char repeated[] = "a=1\nb=2\na=3\n";
    struct openconf_options last_wins;
    last_wins.duplicate_policy = OPENCONF_DUPLICATES_LAST_WINS;
    REQUIRE(openconf_parse(repeated, sizeof(repeated) - 1u, &last_wins, &doc,
                           &error) == OC_OK);
    REQUIRE(openconf_entry_count(doc) == 2);
    openconf_destroy(doc);
    doc = NULL;

    openconf_test_set_max_entries(3);
    REQUIRE(openconf_parse(three, sizeof(three) - 1u, NULL, &doc, &error) ==
            OC_OK);
    REQUIRE(openconf_entry_count(doc) == 3);
    openconf_destroy(doc);

    openconf_test_set_max_entries(0);
    REQUIRE(openconf_parse("", 0, NULL, &doc, &error) == OC_OK);
    REQUIRE(openconf_entry_count(doc) == 0);
    openconf_destroy(doc);
    REQUIRE(openconf_parse("a=1\n", 4, NULL, &doc, &error) == OC_OUT_OF_MEMORY);
    openconf_test_reset_max_entries();
}

int main(void)
{
    test_parse_sweeps();
    test_get_long_key_allocation();
    test_entry_limit();
    disarm();
    openconf_test_reset_max_entries();

    if (failures != 0) {
        return 1;
    }
    puts("all allocation failure tests passed");
    return 0;
}
