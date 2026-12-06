#ifdef NDEBUG
#undef NDEBUG
#endif /* NDEBUG */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openconf.h"

/*
 * Expected statuses, lines, columns, and codes below are derived from the
 * normative grammar and the column rules in docs/DESIGN.md. They
 * are not copied from the implementation output.
 */

static int failures;
static char sentinel_document_storage;

#define CHECK(condition)                                               \
    do {                                                               \
        if (!(condition)) {                                            \
            fprintf(stderr, "check failed: %s at %s:%d\n", #condition, \
                    __FILE__, __LINE__);                               \
            failures++;                                                \
        }                                                              \
    } while (0)

struct diag_case {
    const char *name;
    const char *input;
    size_t size;
    size_t line;
    size_t column;
    enum openconf_status status;
    enum openconf_error_code code;
};

#define DIAG(name, input, status, line, column, code) \
    { name, input, sizeof(input) - 1, line, column, status, code }

/*
 * A value outside every enum range. It is read through a volatile object so
 * that static analysis does not treat the out-of-range cast as a constant.
 */
static volatile int invalid_enum_value;

static const struct diag_case diag_cases[] = {
    /*
     * Lines are validated in order (see docs/DESIGN.md), so a line 1 grammar
     * error is reported before an invalid byte that appears later in the input.
     */
    DIAG("line 1 grammar before later nul", "k v\nx = \0\n", OC_SYNTAX_ERROR, 1,
         3, OC_ERROR_MISSING_EQUALS),
    /* Invalid bytes are reported at the byte itself. */
    DIAG("nul in value", "k = v\0\n", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_BYTE),
    DIAG("nul at start of line 2", "a=1\n\0", OC_SYNTAX_ERROR, 2, 1,
         OC_ERROR_INVALID_BYTE),
    DIAG("del in key", "k\x7f=1\n", OC_SYNTAX_ERROR, 1, 2,
         OC_ERROR_INVALID_BYTE),
    DIAG("control in value", "k=a\x01", OC_SYNTAX_ERROR, 1, 4,
         OC_ERROR_INVALID_BYTE),
    DIAG("nul inside quotes", "k=\"a\0\"\n", OC_SYNTAX_ERROR, 1, 5,
         OC_ERROR_INVALID_BYTE),
    DIAG("control in comment", "; \x01\n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_INVALID_BYTE),
    DIAG("bare cr at end", "k = v\r", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_LINE_ENDING),
    DIAG("bare cr on line 2", "a=1\nb\rc=2\n", OC_SYNTAX_ERROR, 2, 2,
         OC_ERROR_LINE_ENDING),
    DIAG("cr cr lf", "a=1\r\r\n", OC_SYNTAX_ERROR, 1, 4, OC_ERROR_LINE_ENDING),

    /* Section headers. */
    DIAG("empty section", "[]\n", OC_SYNTAX_ERROR, 1, 2, OC_ERROR_SECTION_NAME),
    DIAG("unterminated section", "[a\n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_SECTION_NAME),
    DIAG("bare bracket", "[\n", OC_SYNTAX_ERROR, 1, 2, OC_ERROR_SECTION_NAME),
    DIAG("space in section", "[a b]\n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_SECTION_NAME),
    DIAG("slash in section", "[a/b]\n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_SECTION_NAME),
    DIAG("space before close bracket", "[s  \n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_SECTION_NAME),
    DIAG("trailing text after section", "[a]x\n", OC_SYNTAX_ERROR, 1, 4,
         OC_ERROR_SECTION_NAME),

    /* Keys and the equals sign. */
    DIAG("key starts with equals", "=x\n", OC_SYNTAX_ERROR, 1, 1,
         OC_ERROR_INVALID_KEY),
    DIAG("bang in key", "ke!y=1\n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_INVALID_KEY),
    DIAG("high byte after key",
         "a\xff"
         "b=1\n",
         OC_SYNTAX_ERROR, 1, 2, OC_ERROR_INVALID_KEY),
    DIAG("key without equals at end", "key\n", OC_SYNTAX_ERROR, 1, 4,
         OC_ERROR_MISSING_EQUALS),
    DIAG("key then word", "key value\n", OC_SYNTAX_ERROR, 1, 5,
         OC_ERROR_MISSING_EQUALS),
    DIAG("key then tab at end", "key\t\n", OC_SYNTAX_ERROR, 1, 5,
         OC_ERROR_MISSING_EQUALS),
    DIAG("key then letter", "k a=1\n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_MISSING_EQUALS),

    /* Unquoted and quoted values. */
    DIAG("text after closing quote", "k = \"abc\" x\n", OC_SYNTAX_ERROR, 1, 11,
         OC_ERROR_INVALID_VALUE),
    DIAG("unterminated quote", "k = \"abc\n", OC_SYNTAX_ERROR, 1, 5,
         OC_ERROR_INVALID_VALUE),
    DIAG("quote ends at cr lf", "k=\"a\r\n", OC_SYNTAX_ERROR, 1, 3,
         OC_ERROR_INVALID_VALUE),
    DIAG("unknown escape", "k = \"\\q\"\n", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_ESCAPE),
    DIAG("escape decodes to nul", "k = \"\\x00\"\n", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_ESCAPE),
    DIAG("non hex escape digit", "k = \"\\x4g\"\n", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_ESCAPE),
    DIAG("short hex escape", "k = \"\\x4\"\n", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_ESCAPE),
    /* The input ends inside the escape, so nothing may be read past it. */
    DIAG("hex escape cut after x", "k = \"\\x", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_ESCAPE),
    DIAG("hex escape cut after one digit", "k = \"\\x4", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_ESCAPE),
    DIAG("escape at end of line", "k = \"ab\\\n", OC_SYNTAX_ERROR, 1, 8,
         OC_ERROR_INVALID_ESCAPE),
    DIAG("raw tab in quotes", "k = \"a\tb\"\n", OC_SYNTAX_ERROR, 1, 7,
         OC_ERROR_INVALID_VALUE),
    DIAG("raw tab in unquoted", "k = a\tb\n", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_VALUE),
    DIAG("inline quote in unquoted", "k = a\"b\n", OC_SYNTAX_ERROR, 1, 6,
         OC_ERROR_INVALID_VALUE),

    /* Duplicate keys under the default policy. */
    DIAG("duplicate in global", "k=1\nk=2\n", OC_DUPLICATE_KEY, 2, 1,
         OC_ERROR_DUPLICATE_KEY),
    DIAG("duplicate after merged section", "[s]\nk=1\n[s]\nk=2\n",
         OC_DUPLICATE_KEY, 4, 1, OC_ERROR_DUPLICATE_KEY),
    DIAG("duplicate indented", "  k=1\n  k=2\n", OC_DUPLICATE_KEY, 2, 3,
         OC_ERROR_DUPLICATE_KEY),

    /* Line endings and byte order mark. */
    DIAG("missing equals after crlf", "a=1\r\nkey\r\n", OC_SYNTAX_ERROR, 2, 4,
         OC_ERROR_MISSING_EQUALS),
    DIAG("control after bom", "\xEF\xBB\xBF\x01", OC_SYNTAX_ERROR, 1, 1,
         OC_ERROR_INVALID_BYTE),
    DIAG("partial bom is not skipped", "\xEF\xBBk=1\n", OC_SYNTAX_ERROR, 1, 1,
         OC_ERROR_INVALID_KEY),
};

static const char *accept_escape_input = "k = \"\\\\ \\\" \\n\\r\\t\\x41\"\n";

static void run_diagnostic_table(void)
{
    size_t count = sizeof(diag_cases) / sizeof(diag_cases[0]);
    for (size_t i = 0; i < count; i++) {
        const struct diag_case *c = &diag_cases[i];
        static char storage_guard;
        struct openconf_document *doc =
            (struct openconf_document *)&storage_guard;
        struct openconf_error err;
        memset(&err, 0xAA, sizeof(err));

        /*
         * The input is copied into a heap block of exactly its length, with no
         * terminator. Any read past the end of the input is then reported by
         * AddressSanitizer rather than going unnoticed.
         */
        unsigned char *exact = malloc(c->size > 0u ? c->size : 1u);
        CHECK(exact != NULL);
        if (exact == NULL) {
            failures++;
            continue;
        }
        if (c->size > 0u) {
            memcpy(exact, c->input, c->size);
        }
        enum openconf_status status =
            openconf_parse((const char *)exact, c->size, NULL, &doc, &err);
        if (status != c->status || doc != NULL || err.line != c->line ||
            err.column != c->column || err.code != c->code) {
            fprintf(stderr,
                    "diagnostic case '%s': status=%s line=%zu column=%zu "
                    "code=%s expected status=%s line=%zu column=%zu code=%s\n",
                    c->name, openconf_status_string(status), err.line,
                    err.column, openconf_error_code_string(err.code),
                    openconf_status_string(c->status), c->line, c->column,
                    openconf_error_code_string(c->code));
            failures++;
        }
        CHECK(err.message[0] != '\0');
        free(exact);
    }
}

static void parse_ok(const char *data, size_t size,
                     struct openconf_document **doc)
{
    struct openconf_error err;
    memset(&err, 0x55, sizeof(err));
    enum openconf_status status = openconf_parse(data, size, NULL, doc, &err);
    CHECK(status == OC_OK);
    CHECK(*doc != NULL);
    CHECK(err.line == 0 && err.column == 0 && err.code == OC_ERROR_NONE);
    CHECK(err.message[0] == '\0');
}

static void expect_value(const struct openconf_document *doc,
                         const char *section, const char *key,
                         const char *expected)
{
    const char *value = NULL;
    enum openconf_status status = openconf_get(doc, section, key, &value);
    CHECK(status == OC_OK);
    if (status == OC_OK) {
        CHECK(value != NULL && strcmp(value, expected) == 0);
    }
}

static void expect_absent(const struct openconf_document *doc,
                          const char *section, const char *key)
{
    const char *value = (const char *)&sentinel_document_storage;
    enum openconf_status status = openconf_get(doc, section, key, &value);
    CHECK(status == OC_NOT_FOUND);
    CHECK(value == (const char *)&sentinel_document_storage);
}

static void test_empty_and_comments(void)
{
    struct openconf_document *doc = NULL;
    parse_ok("", 0, &doc);
    CHECK(openconf_entry_count(doc) == 0);
    openconf_destroy(doc);

    const char *only_comments = " \t \n;c\n#d\n\n   \t\n";
    parse_ok(only_comments, strlen(only_comments), &doc);
    CHECK(openconf_entry_count(doc) == 0);
    openconf_destroy(doc);

    parse_ok("\xEF\xBB\xBF", 3, &doc);
    CHECK(openconf_entry_count(doc) == 0);
    openconf_destroy(doc);
}

static void test_bom_crlf_and_final_line(void)
{
    struct openconf_document *doc = NULL;
    const char *bom = "\xEF\xBB\xBFk=1\n";
    parse_ok(bom, strlen(bom), &doc);
    CHECK(openconf_entry_count(doc) == 1);
    expect_value(doc, NULL, "k", "1");
    openconf_destroy(doc);

    const char *crlf = "a=1\r\nb=2\r\n";
    parse_ok(crlf, strlen(crlf), &doc);
    CHECK(openconf_entry_count(doc) == 2);
    expect_value(doc, NULL, "a", "1");
    expect_value(doc, NULL, "b", "2");
    openconf_destroy(doc);

    const char *no_newline = "a=1";
    parse_ok(no_newline, strlen(no_newline), &doc);
    CHECK(openconf_entry_count(doc) == 1);
    expect_value(doc, NULL, "a", "1");
    openconf_destroy(doc);
}

static void test_sections_and_global_scope(void)
{
    struct openconf_document *doc = NULL;
    const char *global_then_section = "g=1\n[s]\ng=2\n";
    parse_ok(global_then_section, strlen(global_then_section), &doc);
    CHECK(openconf_entry_count(doc) == 2);
    expect_value(doc, NULL, "g", "1");
    expect_value(doc, "s", "g", "2");
    expect_absent(doc, "s", "missing");
    expect_absent(doc, "t", "g");
    openconf_destroy(doc);

    const char *merged = "[s]\na=1\n[s]\nb=2";
    parse_ok(merged, strlen(merged), &doc);
    CHECK(openconf_entry_count(doc) == 2);
    expect_value(doc, "s", "a", "1");
    expect_value(doc, "s", "b", "2");
    openconf_destroy(doc);

    const char *names = "[Az_.09-]\nA.b-c_D9=1\n";
    parse_ok(names, strlen(names), &doc);
    expect_value(doc, "Az_.09-", "A.b-c_D9", "1");
    openconf_destroy(doc);

    const char *independent = "[a]\nk=1\n[b]\nk=2\n";
    parse_ok(independent, strlen(independent), &doc);
    CHECK(openconf_entry_count(doc) == 2);
    expect_value(doc, "a", "k", "1");
    expect_value(doc, "b", "k", "2");
    openconf_destroy(doc);

    const char *header_spacing = "  [s]  \n\tx=1\n";
    parse_ok(header_spacing, strlen(header_spacing), &doc);
    expect_value(doc, "s", "x", "1");
    openconf_destroy(doc);
}

static void test_values(void)
{
    struct openconf_document *doc = NULL;

    const char *empty_values = "k =\nq=   \nz=\"\"\n";
    parse_ok(empty_values, strlen(empty_values), &doc);
    expect_value(doc, NULL, "k", "");
    expect_value(doc, NULL, "q", "");
    expect_value(doc, NULL, "z", "");
    openconf_destroy(doc);

    const char *trimming = "k = a b  \n  j  =  1  \n";
    parse_ok(trimming, strlen(trimming), &doc);
    expect_value(doc, NULL, "k", "a b");
    expect_value(doc, NULL, "j", "1");
    openconf_destroy(doc);

    const char *literal_marks = "k = a;b #c\nv=a=b\nq=\"#;\"\n";
    parse_ok(literal_marks, strlen(literal_marks), &doc);
    expect_value(doc, NULL, "k", "a;b #c");
    expect_value(doc, NULL, "v", "a=b");
    expect_value(doc, NULL, "q", "#;");
    openconf_destroy(doc);

    const char *trailing_quote_space = "k = \"a\"   \n";
    parse_ok(trailing_quote_space, strlen(trailing_quote_space), &doc);
    expect_value(doc, NULL, "k", "a");
    openconf_destroy(doc);

    const char *escapes = accept_escape_input;
    parse_ok(escapes, strlen(escapes), &doc);
    const char *value = NULL;
    CHECK(openconf_get(doc, NULL, "k", &value) == OC_OK);
    static const char expected_escapes[] = { '\\', ' ',  '"',  ' ',
                                             '\n', '\r', '\t', 'A' };
    if (value != NULL) {
        CHECK(strlen(value) == sizeof(expected_escapes));
        CHECK(memcmp(value, expected_escapes, sizeof(expected_escapes)) == 0);
    }
    openconf_destroy(doc);

    const char *high_bytes = "k = \"\xff\x80\"\nj=\xc3\xa9\n";
    parse_ok(high_bytes, strlen(high_bytes), &doc);
    CHECK(openconf_get(doc, NULL, "k", &value) == OC_OK);
    if (value != NULL) {
        CHECK(strlen(value) == 2);
        CHECK((unsigned char)value[0] == 0xFF);
        CHECK((unsigned char)value[1] == 0x80);
    }
    CHECK(openconf_get(doc, NULL, "j", &value) == OC_OK);
    if (value != NULL) {
        CHECK(strlen(value) == 2);
        CHECK((unsigned char)value[0] == 0xC3);
        CHECK((unsigned char)value[1] == 0xA9);
    }
    openconf_destroy(doc);

    const char *hex_escape = "k=\"\\x7e\"\n";
    parse_ok(hex_escape, strlen(hex_escape), &doc);
    expect_value(doc, NULL, "k", "~");
    openconf_destroy(doc);

    const char *case_sensitive = "K=1\nk=2\n";
    parse_ok(case_sensitive, strlen(case_sensitive), &doc);
    CHECK(openconf_entry_count(doc) == 2);
    expect_value(doc, NULL, "K", "1");
    expect_value(doc, NULL, "k", "2");
    openconf_destroy(doc);
}

static void test_long_values_and_keys(void)
{
    enum { LONG_VALUE = 70000, LONG_KEY = 4000 };
    char *text = malloc((size_t)LONG_KEY + (size_t)LONG_VALUE + 8u);
    CHECK(text != NULL);
    if (text == NULL) {
        return;
    }
    size_t pos = 0;
    for (int i = 0; i < LONG_KEY; i++) {
        text[pos++] = 'k';
    }
    text[pos++] = '=';
    for (int i = 0; i < LONG_VALUE; i++) {
        text[pos++] = 'v';
    }
    text[pos++] = '\n';

    struct openconf_document *doc = NULL;
    parse_ok(text, pos, &doc);
    CHECK(openconf_entry_count(doc) == 1);
    char *key = malloc((size_t)LONG_KEY + 1u);
    CHECK(key != NULL);
    if (key != NULL) {
        memset(key, 'k', LONG_KEY);
        key[LONG_KEY] = '\0';
        const char *value = NULL;
        CHECK(openconf_get(doc, NULL, key, &value) == OC_OK);
        if (value != NULL) {
            CHECK(strlen(value) == LONG_VALUE);
        }
        free(key);
    }
    openconf_destroy(doc);
    free(text);
}

static void test_duplicate_policies(void)
{
    struct openconf_document *doc = NULL;
    const char *dup = "a=1\nb=5\na=2\na=3\n";
    struct openconf_error err;

    enum openconf_status status =
        openconf_parse(dup, strlen(dup), NULL, &doc, &err);
    CHECK(status == OC_DUPLICATE_KEY);
    CHECK(doc == NULL);
    CHECK(err.line == 3 && err.column == 1);
    CHECK(err.code == OC_ERROR_DUPLICATE_KEY);

    struct openconf_options options;
    options.duplicate_policy = OPENCONF_DUPLICATES_LAST_WINS;
    status = openconf_parse(dup, strlen(dup), &options, &doc, &err);
    CHECK(status == OC_OK);
    CHECK(doc != NULL);
    CHECK(openconf_entry_count(doc) == 2);
    expect_value(doc, NULL, "a", "3");
    expect_value(doc, NULL, "b", "5");
    openconf_destroy(doc);
    doc = NULL;

    const char *across = "[a]\nk=1\n[b]\nk=2\n[a]\nk=3\n";
    options.duplicate_policy = OPENCONF_DUPLICATES_ERROR;
    status = openconf_parse(across, strlen(across), &options, &doc, &err);
    CHECK(status == OC_DUPLICATE_KEY);
    CHECK(err.line == 6 && err.column == 1);
    CHECK(doc == NULL);
}

static void visit_count(const char *section, const char *key, const char *value,
                        void *context)
{
    int *count = context;
    (void)section;
    (void)key;
    (void)value;
    (*count)++;
}

struct visit_state {
    int count;
    int saw_global_k;
    int saw_s_k;
};

static void visit_state_fn(const char *section, const char *key,
                           const char *value, void *context)
{
    struct visit_state *state = context;
    state->count++;
    if (section[0] == '\0' && strcmp(key, "k") == 0 &&
        strcmp(value, "g") == 0) {
        state->saw_global_k++;
    }
    if (strcmp(section, "s") == 0 && strcmp(key, "k") == 0 &&
        strcmp(value, "x") == 0) {
        state->saw_s_k++;
    }
}

static void test_foreach_and_lookup_lifetime(void)
{
    struct openconf_document *doc = NULL;
    const char *text = "k=g\n[s]\nk=x\nm=1\n";
    parse_ok(text, strlen(text), &doc);

    struct visit_state state = { 0, 0, 0 };
    CHECK(openconf_foreach(doc, visit_state_fn, &state) == OC_OK);
    CHECK(state.count == 3);
    CHECK(state.saw_global_k == 1);
    CHECK(state.saw_s_k == 1);

    int count = 0;
    CHECK(openconf_foreach(doc, visit_count, &count) == OC_OK);
    CHECK(count == 3);
    CHECK(openconf_entry_count(doc) == 3);

    const char *first = NULL;
    const char *second = NULL;
    CHECK(openconf_get(doc, NULL, "k", &first) == OC_OK);
    CHECK(openconf_get(doc, NULL, "k", &second) == OC_OK);
    CHECK(first == second);
    openconf_destroy(doc);
}

static void test_public_argument_handling(void)
{
    struct openconf_document *doc = NULL;
    struct openconf_error err;
    char sentinel_data = 'a';

    CHECK(openconf_parse(NULL, 0, NULL, &doc, &err) == OC_OK);
    CHECK(doc != NULL);
    CHECK(openconf_entry_count(doc) == 0);
    openconf_destroy(doc);
    doc = NULL;

    CHECK(openconf_parse(NULL, 5, NULL, &doc, &err) == OC_INVALID_ARGUMENT);
    CHECK(doc == NULL);

    struct openconf_options bad_options;
    bad_options.duplicate_policy =
        (enum openconf_duplicate_policy)invalid_enum_value;
    CHECK(openconf_parse(&sentinel_data, 1, &bad_options, &doc, &err) ==
          OC_INVALID_ARGUMENT);
    CHECK(doc == NULL);

    /* out_document may be NULL to validate without keeping the document. */
    CHECK(openconf_parse("a=1\n", 4, NULL, NULL, NULL) == OC_OK);
    CHECK(openconf_parse("a=1\na=2\n", 8, NULL, NULL, &err) ==
          OC_DUPLICATE_KEY);
    CHECK(err.line == 2 && err.column == 1);
    CHECK(err.code == OC_ERROR_DUPLICATE_KEY);

    /* A failed parse overwrites an earlier document pointer with NULL. */
    doc = (struct openconf_document *)&sentinel_data;
    CHECK(openconf_parse("=", 1, NULL, &doc, &err) == OC_SYNTAX_ERROR);
    CHECK(doc == NULL);

    parse_ok("k=1\n", 4, &doc);
    const char *value = (const char *)&sentinel_data;
    CHECK(openconf_get(NULL, NULL, "k", &value) == OC_INVALID_ARGUMENT);
    CHECK(openconf_get(doc, NULL, NULL, &value) == OC_INVALID_ARGUMENT);
    CHECK(openconf_get(doc, NULL, "k", NULL) == OC_INVALID_ARGUMENT);
    CHECK(openconf_get(doc, NULL, "", &value) == OC_INVALID_ARGUMENT);
    CHECK(openconf_get(doc, "", "k", &value) == OC_INVALID_ARGUMENT);
    CHECK(value == (const char *)&sentinel_data);
    CHECK(openconf_foreach(NULL, visit_count, NULL) == OC_INVALID_ARGUMENT);
    CHECK(openconf_foreach(doc, NULL, NULL) == OC_INVALID_ARGUMENT);
    CHECK(openconf_entry_count(NULL) == 0);
    openconf_destroy(NULL);
    openconf_destroy(doc);
}

static void test_status_strings(void)
{
    CHECK(strcmp(openconf_status_string(OC_OK), "ok") == 0);
    CHECK(strcmp(openconf_status_string(OC_NOT_FOUND), "not found") == 0);
    CHECK(strcmp(openconf_status_string(OC_INVALID_ARGUMENT),
                 "invalid argument") == 0);
    CHECK(strcmp(openconf_status_string(OC_OUT_OF_MEMORY), "out of memory") ==
          0);
    CHECK(strcmp(openconf_status_string(OC_SYNTAX_ERROR), "syntax error") == 0);
    CHECK(strcmp(openconf_status_string(OC_DUPLICATE_KEY), "duplicate key") ==
          0);
    CHECK(strncmp(
              openconf_status_string((enum openconf_status)invalid_enum_value),
              "unknown", 7) == 0);

    CHECK(strcmp(openconf_error_code_string(OC_ERROR_NONE), "none") == 0);
    CHECK(strcmp(openconf_error_code_string(OC_ERROR_DUPLICATE_KEY),
                 "duplicate key") == 0);
    CHECK(strncmp(openconf_error_code_string(
                      (enum openconf_error_code)invalid_enum_value),
                  "unknown", 7) == 0);
}

static void test_success_clears_error(void)
{
    struct openconf_document *doc = NULL;
    struct openconf_error err;
    memset(&err, 0x7A, sizeof(err));
    CHECK(openconf_parse("a=1\n", 4, NULL, &doc, &err) == OC_OK);
    CHECK(err.line == 0 && err.column == 0);
    CHECK(err.code == OC_ERROR_NONE);
    CHECK(err.message[0] == '\0');
    openconf_destroy(doc);
}

/*
 * The lookup index joins section and key with a separator byte that no name
 * can contain. These two entries have the same text when joined with '.', so a
 * separator that could appear in names would merge them.
 */
static void test_dotted_names_stay_distinct(void)
{
    const char *text = "[a]\nb.c = 1\n[a.b]\nc = 2\n";
    for (int policy = 0; policy < 2; policy++) {
        struct openconf_options options;
        options.duplicate_policy = policy == 0 ? OPENCONF_DUPLICATES_ERROR
                                               : OPENCONF_DUPLICATES_LAST_WINS;
        struct openconf_document *doc = NULL;
        struct openconf_error err;
        enum openconf_status status =
            openconf_parse(text, strlen(text), &options, &doc, &err);
        CHECK(status == OC_OK);
        if (status != OC_OK) {
            continue;
        }
        CHECK(openconf_entry_count(doc) == 2);
        expect_value(doc, "a", "b.c", "1");
        expect_value(doc, "a.b", "c", "2");
        expect_absent(doc, "a.b", "b.c");
        expect_absent(doc, "a", "c");
        openconf_destroy(doc);
    }
}

/*
 * Every non-zero byte value is written as \xHH in all four letter-case
 * combinations of its two digits. The expected byte is the value itself.
 */
static void test_hex_escapes_all_values_and_cases(void)
{
    static const char digits_lower[] = "0123456789abcdef";
    static const char digits_upper[] = "0123456789ABCDEF";
    for (unsigned int v = 1u; v <= 255u; v++) {
        for (unsigned int mask = 0u; mask < 4u; mask++) {
            char text[] = "k = \"\\xHH\"\n";
            if ((mask & 2u) != 0u) {
                text[7] = digits_upper[v >> 4];
            } else {
                text[7] = digits_lower[v >> 4];
            }
            if ((mask & 1u) != 0u) {
                text[8] = digits_upper[v & 15u];
            } else {
                text[8] = digits_lower[v & 15u];
            }
            struct openconf_document *doc = NULL;
            parse_ok(text, strlen(text), &doc);
            const char *value = NULL;
            CHECK(openconf_get(doc, NULL, "k", &value) == OC_OK);
            if (value != NULL) {
                CHECK((unsigned char)value[0] == (unsigned char)v);
                CHECK(value[1] == '\0');
            }
            openconf_destroy(doc);
        }
    }
}

/*
 * Builds a document with one entry whose section and key have the given
 * lengths, then looks it up. The lookup form is section + key + 2 bytes, so
 * the call sites see 256 bytes (stack buffer) or 257 bytes (heap) at the
 * boundary. A key one byte shorter must not match.
 */
static void check_key_length_at(size_t section_len, size_t key_len)
{
    size_t text_cap = section_len + key_len + 16u;
    char *section = malloc(section_len + 1u);
    char *key = malloc(key_len + 1u);
    char *text = malloc(text_cap);
    if (section == NULL || key == NULL || text == NULL) {
        CHECK(0);
        free(section);
        free(key);
        free(text);
        return;
    }
    memset(section, 's', section_len);
    section[section_len] = '\0';
    memset(key, 'k', key_len);
    key[key_len] = '\0';

    int written = section_len == 0u
                      ? snprintf(text, text_cap, "%s=v\n", key)
                      : snprintf(text, text_cap, "[%s]\n%s=v\n", section, key);
    CHECK(written > 0 && (size_t)written < text_cap);
    size_t length = written > 0 ? (size_t)written : 0u;

    const char *lookup_section = section_len == 0u ? NULL : section;
    struct openconf_document *doc = NULL;
    parse_ok(text, length, &doc);
    CHECK(openconf_entry_count(doc) == 1);
    expect_value(doc, lookup_section, key, "v");
    if (key_len > 1u) {
        key[key_len - 1u] = '\0';
        expect_absent(doc, lookup_section, key);
    }
    openconf_destroy(doc);
    free(section);
    free(key);
    free(text);
}

static void test_lookup_key_stack_boundary(void)
{
    check_key_length_at(0u, 254u);   /* lookup form 256 bytes */
    check_key_length_at(0u, 255u);   /* lookup form 257 bytes */
    check_key_length_at(100u, 154u); /* lookup form 256 bytes */
    check_key_length_at(100u, 155u); /* lookup form 257 bytes */
}

/*
 * Each defined error code has a description of its own, and an unknown code
 * gets one that no defined code uses. The wording is not part of the
 * interface, so the check is presence and distinctness, not exact text.
 */
static void test_error_code_strings_are_distinct(void)
{
    static const enum openconf_error_code codes[] = {
        OC_ERROR_NONE,          OC_ERROR_INVALID_BYTE,   OC_ERROR_LINE_ENDING,
        OC_ERROR_SECTION_NAME,  OC_ERROR_MISSING_EQUALS, OC_ERROR_INVALID_KEY,
        OC_ERROR_INVALID_VALUE, OC_ERROR_INVALID_ESCAPE, OC_ERROR_DUPLICATE_KEY
    };
    const size_t count = sizeof(codes) / sizeof(codes[0]);
    const char *unknown = openconf_error_code_string(
        (enum openconf_error_code)invalid_enum_value);
    CHECK(unknown != NULL && unknown[0] != '\0');
    for (size_t i = 0; i < count; i++) {
        const char *text = openconf_error_code_string(codes[i]);
        CHECK(text != NULL && text[0] != '\0');
        CHECK(text != NULL && unknown != NULL && strcmp(text, unknown) != 0);
        if (text == NULL) {
            continue;
        }
        for (size_t j = 0; j < i; j++) {
            CHECK(strcmp(text, openconf_error_code_string(codes[j])) != 0);
        }
    }
}

/*
 * A caller may pass no error struct. A failing parse must still return its
 * status and store NULL in the document, without writing through the missing
 * error pointer. Each case below reaches a different error helper.
 */
static void test_failures_without_error_struct(void)
{
    static const struct {
        const char *text;
        size_t size;
        enum openconf_status status;
    } cases[] = {
        { "k = a\x01", 6u, OC_SYNTAX_ERROR },
        { "k\n", 2u, OC_SYNTAX_ERROR },
        { "k = 1\nk = 2\n", 12u, OC_DUPLICATE_KEY },
    };
    const size_t count = sizeof(cases) / sizeof(cases[0]);
    for (size_t i = 0; i < count; i++) {
        struct openconf_document *doc =
            (struct openconf_document *)&sentinel_document_storage;
        enum openconf_status status =
            openconf_parse(cases[i].text, cases[i].size, NULL, &doc, NULL);
        CHECK(status == cases[i].status);
        CHECK(doc == NULL);
    }
}

int main(void)
{
    invalid_enum_value = 99;
    run_diagnostic_table();
    test_empty_and_comments();
    test_bom_crlf_and_final_line();
    test_sections_and_global_scope();
    test_values();
    test_long_values_and_keys();
    test_duplicate_policies();
    test_foreach_and_lookup_lifetime();
    test_public_argument_handling();
    test_status_strings();
    test_error_code_strings_are_distinct();
    test_failures_without_error_struct();
    test_success_clears_error();
    test_dotted_names_stay_distinct();
    test_hex_escapes_all_values_and_cases();
    test_lookup_key_stack_boundary();

    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    puts("all openconf unit tests passed");
    return 0;
}
