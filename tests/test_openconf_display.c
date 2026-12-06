#ifdef NDEBUG
#undef NDEBUG
#endif /* NDEBUG */
#include <stdio.h>
#include <string.h>

#include "openconf_display.h"

/*
 * Expected display forms are written from the rules in openconf_display.h, not
 * from the implementation's output. Each row is one input name.
 */

static int failures;

#define CHECK(condition)                                               \
    do {                                                               \
        if (!(condition)) {                                            \
            fprintf(stderr, "check failed: %s at %s:%d\n", #condition, \
                    __FILE__, __LINE__);                               \
            failures++;                                                \
        }                                                              \
    } while (0)

struct display_case {
    const char *name;
    const char *display;
};

static const struct display_case display_cases[] = {
    /* Plain names are printed unchanged. */
    { "plain.ini", "plain.ini" },
    { "dir name/a b.ini", "dir name/a b.ini" },
    { "C:\\dir\\file.ini", "C:\\dir\\file.ini" },
    { "caf\xc3\xa9.ini", "caf\xc3\xa9.ini" },
    { "emoji \xf0\x9f\x98\x80.ini", "emoji \xf0\x9f\x98\x80.ini" },
    { "x\xc2\xa0y", "x\xc2\xa0y" },
    { "mid\"quote.ini", "mid\"quote.ini" },
    { "back\\slash", "back\\slash" },

    /* Empty names and names that start with a double quote are quoted. */
    { "", "\"\"" },
    { "\"quoted.ini", "\"\\\"quoted.ini\"" },

    /* ASCII controls are escaped, with named escapes for LF, CR and TAB. */
    { "a\nb", "\"a\\nb\"" },
    { "a\rb", "\"a\\rb\"" },
    { "a\tb", "\"a\\tb\"" },
    { "ok.ini\n[x]", "\"ok.ini\\n[x]\"" },
    { "a\x1b[2Kb", "\"a\\x1B[2Kb\"" },
    { "a\x7f"
      "b",
      "\"a\\x7Fb\"" },
    { "a\x01"
      "b",
      "\"a\\x01b\"" },

    /* A backslash is doubled only inside quotes. */
    { "back\\slash\nx", "\"back\\\\slash\\nx\"" },

    /* UTF-8 encoded C1 controls are escaped one byte at a time. */
    { "c1\xc2\x85x", "\"c1\\xC2\\x85x\"" },
    { "\xc2\x80", "\"\\xC2\\x80\"" },
    { "\xc2\x9f", "\"\\xC2\\x9F\"" },

    /* Bytes that are not well-formed UTF-8 are escaped one byte at a time. */
    { "\xff", "\"\\xFF\"" },
    { "a\xc3", "\"a\\xC3\"" },
    { "\x80", "\"\\x80\"" },
    { "\xc0\xaf", "\"\\xC0\\xAF\"" },
    { "\xe0\x80\x80", "\"\\xE0\\x80\\x80\"" },
    { "\xed\xa0\x80", "\"\\xED\\xA0\\x80\"" },
    { "\xf4\x90\x80\x80", "\"\\xF4\\x90\\x80\\x80\"" },

    /*
     * Edges of the valid ranges. Overlong forms of ESC, U+FFFF and U+07FF, and
     * code points above U+10FFFF are escaped. The smallest and largest valid
     * values in each range stay plain.
     */
    { "\xf0\x80\x80\x9b", "\"\\xF0\\x80\\x80\\x9B\"" },
    { "\xf0\x8f\xbf\xbf", "\"\\xF0\\x8F\\xBF\\xBF\"" },
    { "\xf0\x90\x80\x80", "\xf0\x90\x80\x80" },
    { "\xf4\x8f\xbf\xbf", "\xf4\x8f\xbf\xbf" },
    { "\xe0\x9f\xbf", "\"\\xE0\\x9F\\xBF\"" },
    { "\xe0\xa0\x80", "\xe0\xa0\x80" },
    { "\xed\x9f\xbf", "\xed\x9f\xbf" },
    { "tab\there\xff", "\"tab\\there\\xFF\"" },
};

static void check_every_case(void)
{
    size_t count = sizeof(display_cases) / sizeof(display_cases[0]);
    char buffer[256];
    for (size_t i = 0; i < count; i++) {
        const struct display_case *c = &display_cases[i];
        size_t expected_length = strlen(c->display);

        size_t length = openconf_display_name_format(c->name, NULL, 0u);
        CHECK(length == expected_length);

        size_t written =
            openconf_display_name_format(c->name, buffer, sizeof(buffer));
        CHECK(written == expected_length);
        CHECK(strcmp(buffer, c->display) == 0);
        if (strcmp(buffer, c->display) != 0) {
            fprintf(stderr, "display of case %zu: got '%s', want '%s'\n", i,
                    buffer, c->display);
        }
    }
}

/* The output is cut to fit, still terminated, and the full length is returned.
 */
static void check_truncation(void)
{
    char small[4];
    size_t length = openconf_display_name_format("abc\n", small, sizeof(small));
    CHECK(length == 7u);
    CHECK(strcmp(small, "\"ab") == 0);

    char exact[8];
    length = openconf_display_name_format("abc\n", exact, sizeof(exact));
    CHECK(length == 7u);
    CHECK(strcmp(exact, "\"abc\\n\"") == 0);

    char one[1];
    one[0] = 'x';
    length = openconf_display_name_format("abc\n", one, sizeof(one));
    CHECK(length == 7u);
    CHECK(one[0] == '\0');
}

int main(void)
{
    check_every_case();
    check_truncation();

    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    puts("all display name tests passed");
    return 0;
}
