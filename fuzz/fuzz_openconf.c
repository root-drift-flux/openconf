#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openconf.h"

/*
 * libFuzzer harness. Each input is parsed under both duplicate policies. The
 * harness checks that failed parses return no document and a located error,
 * that the two policies agree on syntax errors and on success, and that on
 * success every foreach entry is visited once and looks up to the same value.
 * It never writes files.
 */

#define FUZZ_CHECK(condition)                                               \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "fuzz check failed: %s at %s:%d\n", #condition, \
                    __FILE__, __LINE__);                                    \
            abort();                                                        \
        }                                                                   \
    } while (0)

struct visit_state {
    const struct openconf_document *document;
    size_t visited;
};

static void visit_entry(const char *section, const char *key, const char *value,
                        void *context)
{
    struct visit_state *state = context;
    const char *found = NULL;
    FUZZ_CHECK(section != NULL && key != NULL && value != NULL);
    FUZZ_CHECK(key[0] != '\0');

    const char *query_section = section[0] == '\0' ? NULL : section;
    FUZZ_CHECK(openconf_get(state->document, query_section, key, &found) ==
               OC_OK);
    FUZZ_CHECK(found != NULL);
    FUZZ_CHECK(strcmp(found, value) == 0);
    state->visited++;
}

static void check_success(const struct openconf_document *document,
                          size_t count)
{
    FUZZ_CHECK(openconf_entry_count(document) == count);
    struct visit_state state;
    state.document = document;
    state.visited = 0;
    FUZZ_CHECK(openconf_foreach(document, visit_entry, &state) == OC_OK);
    FUZZ_CHECK(state.visited == count);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const char *text = (const char *)data;
    struct openconf_options error_policy;
    struct openconf_options last_wins;
    error_policy.duplicate_policy = OPENCONF_DUPLICATES_ERROR;
    last_wins.duplicate_policy = OPENCONF_DUPLICATES_LAST_WINS;

    struct openconf_document *error_doc = NULL;
    struct openconf_error error_info;
    enum openconf_status error_status =
        openconf_parse(text, size, &error_policy, &error_doc, &error_info);

    struct openconf_document *last_doc = NULL;
    struct openconf_error last_info;
    enum openconf_status last_status =
        openconf_parse(text, size, &last_wins, &last_doc, &last_info);

    if (error_status == OC_OUT_OF_MEMORY || last_status == OC_OUT_OF_MEMORY) {
        FUZZ_CHECK(error_doc == NULL && last_doc == NULL);
        return 0;
    }

    /*
     * LAST_WINS never reports duplicates. The default policy stops at the
     * first duplicate, so it can miss a syntax error that LAST_WINS reports
     * later in the input. A syntax error found by the default policy is found
     * at the same position by LAST_WINS.
     */
    FUZZ_CHECK(last_status != OC_DUPLICATE_KEY);
    if (error_status == OC_OK) {
        FUZZ_CHECK(last_status == OC_OK);
    }
    if (error_status == OC_SYNTAX_ERROR) {
        FUZZ_CHECK(last_status == OC_SYNTAX_ERROR);
        FUZZ_CHECK(error_doc == NULL && last_doc == NULL);
        FUZZ_CHECK(error_info.line >= 1 && error_info.column >= 1);
        FUZZ_CHECK(error_info.code != OC_ERROR_NONE);
        FUZZ_CHECK(last_info.line == error_info.line);
        FUZZ_CHECK(last_info.column == error_info.column);
        FUZZ_CHECK(last_info.code == error_info.code);
        return 0;
    }

    if (error_status == OC_DUPLICATE_KEY) {
        FUZZ_CHECK(error_doc == NULL);
        FUZZ_CHECK(error_info.line >= 1 && error_info.column >= 1);
        FUZZ_CHECK(error_info.code == OC_ERROR_DUPLICATE_KEY);
        if (last_status == OC_SYNTAX_ERROR) {
            FUZZ_CHECK(last_doc == NULL);
            FUZZ_CHECK(last_info.line > error_info.line);
            return 0;
        }
        FUZZ_CHECK(last_status == OC_OK && last_doc != NULL);
        check_success(last_doc, openconf_entry_count(last_doc));
        openconf_destroy(last_doc);
        return 0;
    }

    FUZZ_CHECK(error_status == OC_OK && error_doc != NULL);
    FUZZ_CHECK(last_status == OC_OK && last_doc != NULL);
    FUZZ_CHECK(openconf_entry_count(error_doc) ==
               openconf_entry_count(last_doc));
    check_success(error_doc, openconf_entry_count(error_doc));
    check_success(last_doc, openconf_entry_count(last_doc));
    openconf_destroy(error_doc);
    openconf_destroy(last_doc);
    return 0;
}
