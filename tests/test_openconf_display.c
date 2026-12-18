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
	do {                                                           \
		if (!(condition)) {                                    \
			fprintf(stderr, "check failed: %s at %s:%d\n", \
				#condition, __FILE__, __LINE__);       \
			failures++;                                    \
		}                                                      \
	} while (0)

struct display_case {
	const char *name;
	const char *display;
};

static const struct display_case display_cases[] = {
	/* Plain names are printed unchanged. */
	{"plain.ini", "plain.ini"},
	{"dir name/a b.ini", "dir name/a b.ini"},
	{"C:\\dir\\file.ini", "C:\\dir\\file.ini"},
	{"caf\xc3\xa9.ini", "caf\xc3\xa9.ini"},
	{"emoji \xf0\x9f\x98\x80.ini", "emoji \xf0\x9f\x98\x80.ini"},
	{"x\xc2\xa0y", "x\xc2\xa0y"},
	{"mid\"quote.ini", "mid\"quote.ini"},
	{"back\\slash", "back\\slash"},

	/* Empty names and names that start with a double quote are quoted. */
	{"", "\"\""},
	{"\"quoted.ini", "\"\\\"quoted.ini\""},

	/* ASCII controls are escaped, with named escapes for LF, CR and TAB. */
	{"a\nb", "\"a\\nb\""},
	{"a\rb", "\"a\\rb\""},
	{"a\tb", "\"a\\tb\""},
	{"ok.ini\n[x]", "\"ok.ini\\n[x]\""},
	{"a\x1b[2Kb", "\"a\\x1B[2Kb\""},
	{"a\x7f"
	 "b",
	 "\"a\\x7Fb\""},
	{"a\x01"
	 "b",
	 "\"a\\x01b\""},

	/* A backslash is doubled only inside quotes. */
	{"back\\slash\nx", "\"back\\\\slash\\nx\""},

	/* UTF-8 encoded C1 controls are escaped one byte at a time. */
	{"c1\xc2\x85x", "\"c1\\xC2\\x85x\""},
	{"\xc2\x80", "\"\\xC2\\x80\""},
	{"\xc2\x9f", "\"\\xC2\\x9F\""},

	/* Bytes that are not well-formed UTF-8 are escaped one byte at a time.
	 */
	{"\xff", "\"\\xFF\""},
	{"a\xc3", "\"a\\xC3\""},
	{"\x80", "\"\\x80\""},
	{"\xc0\xaf", "\"\\xC0\\xAF\""},
	{"\xe0\x80\x80", "\"\\xE0\\x80\\x80\""},
	{"\xed\xa0\x80", "\"\\xED\\xA0\\x80\""},
	{"\xf4\x90\x80\x80", "\"\\xF4\\x90\\x80\\x80\""},

	/*
	 * Edges of the valid ranges. Overlong forms of ESC, U+FFFF and U+07FF,
	 * and code points above U+10FFFF are escaped. The smallest and largest
	 * valid values in each range stay plain.
	 */
	{"\xf0\x80\x80\x9b", "\"\\xF0\\x80\\x80\\x9B\""},
	{"\xf0\x8f\xbf\xbf", "\"\\xF0\\x8F\\xBF\\xBF\""},
	{"\xf0\x90\x80\x80", "\xf0\x90\x80\x80"},
	{"\xf4\x8f\xbf\xbf", "\xf4\x8f\xbf\xbf"},
	{"\xe0\x9f\xbf", "\"\\xE0\\x9F\\xBF\""},
	{"\xe0\xa0\x80", "\xe0\xa0\x80"},
	{"\xed\x9f\xbf", "\xed\x9f\xbf"},
	/*
	 * Unicode format characters (general category Cf) and the line and
	 * paragraph separators are escaped one byte at a time. Neighbours
	 * outside the set stay plain.
	 */
	{"\xc2\xad", "\"\\xC2\\xAD\""},
	{"\xc2\xac", "\xc2\xac"},
	{"\xc2\xae", "\xc2\xae"},
	{"\xd8\x80", "\"\\xD8\\x80\""},
	{"\xd8\x85", "\"\\xD8\\x85\""},
	{"\xd7\xbf", "\xd7\xbf"},
	{"\xd8\x86", "\xd8\x86"},
	{"\xd8\x9b", "\xd8\x9b"},
	{"\xd8\x9d", "\xd8\x9d"},
	{"\xdb\x9d", "\"\\xDB\\x9D\""},
	{"\xdb\x9c", "\xdb\x9c"},
	{"\xdb\x9e", "\xdb\x9e"},
	{"\xdc\x8f", "\"\\xDC\\x8F\""},
	{"\xdc\x8e", "\xdc\x8e"},
	{"\xdc\x90", "\xdc\x90"},
	{"\xe0\xa2\x90", "\"\\xE0\\xA2\\x90\""},
	{"\xe0\xa2\x91", "\"\\xE0\\xA2\\x91\""},
	{"\xe0\xa2\x8f", "\xe0\xa2\x8f"},
	{"\xe0\xa2\x92", "\xe0\xa2\x92"},
	{"\xe0\xa3\xa2", "\"\\xE0\\xA3\\xA2\""},
	{"\xe0\xa3\xa1", "\xe0\xa3\xa1"},
	{"\xe0\xa3\xa3", "\xe0\xa3\xa3"},
	{"\xe1\xa0\x8e", "\"\\xE1\\xA0\\x8E\""},
	{"\xe1\xa0\x8d", "\xe1\xa0\x8d"},
	{"\xe1\xa0\x8f", "\xe1\xa0\x8f"},
	{"\xe2\x80\x8b", "\"\\xE2\\x80\\x8B\""},
	{"\xe2\x80\x8a", "\xe2\x80\x8a"},
	{"\xe2\x80\x90", "\xe2\x80\x90"},
	{"\xe2\x80\xa8", "\"\\xE2\\x80\\xA8\""},
	{"\xe2\x80\xa7", "\xe2\x80\xa7"},
	{"\xe2\x80\xaf", "\xe2\x80\xaf"},
	{"\xe2\x81\xa0", "\"\\xE2\\x81\\xA0\""},
	{"\xe2\x81\xa4", "\"\\xE2\\x81\\xA4\""},
	{"\xe2\x81\x9f", "\xe2\x81\x9f"},
	{"\xe2\x81\xa5", "\xe2\x81\xa5"},
	{"\xe2\x81\xaf", "\"\\xE2\\x81\\xAF\""},
	{"\xe2\x81\xb0", "\xe2\x81\xb0"},
	{"\xef\xbb\xbf", "\"\\xEF\\xBB\\xBF\""},
	{"\xef\xbb\xbe", "\xef\xbb\xbe"},
	{"\xef\xbc\x80", "\xef\xbc\x80"},
	{"\xef\xbf\xb9", "\"\\xEF\\xBF\\xB9\""},
	{"\xef\xbf\xbb", "\"\\xEF\\xBF\\xBB\""},
	{"\xef\xbf\xb8", "\xef\xbf\xb8"},
	{"\xef\xbf\xbc", "\xef\xbf\xbc"},
	{"\xf0\x91\x82\xbd", "\"\\xF0\\x91\\x82\\xBD\""},
	{"\xf0\x91\x82\xbc", "\xf0\x91\x82\xbc"},
	{"\xf0\x91\x82\xbe", "\xf0\x91\x82\xbe"},
	{"\xf0\x91\x83\x8d", "\"\\xF0\\x91\\x83\\x8D\""},
	{"\xf0\x91\x83\x8c", "\xf0\x91\x83\x8c"},
	{"\xf0\x91\x83\x8e", "\xf0\x91\x83\x8e"},
	{"\xf0\x93\x90\xb0", "\"\\xF0\\x93\\x90\\xB0\""},
	{"\xf0\x93\x90\xbf", "\"\\xF0\\x93\\x90\\xBF\""},
	{"\xf0\x93\x90\xaf", "\xf0\x93\x90\xaf"},
	{"\xf0\x93\x91\x80", "\xf0\x93\x91\x80"},
	{"\xf0\x9b\xb2\xa0", "\"\\xF0\\x9B\\xB2\\xA0\""},
	{"\xf0\x9b\xb2\xa3", "\"\\xF0\\x9B\\xB2\\xA3\""},
	{"\xf0\x9b\xb2\x9f", "\xf0\x9b\xb2\x9f"},
	{"\xf0\x9b\xb2\xa4", "\xf0\x9b\xb2\xa4"},
	{"\xf0\x9d\x85\xb3", "\"\\xF0\\x9D\\x85\\xB3\""},
	{"\xf0\x9d\x85\xba", "\"\\xF0\\x9D\\x85\\xBA\""},
	{"\xf0\x9d\x85\xb2", "\xf0\x9d\x85\xb2"},
	{"\xf0\x9d\x85\xbb", "\xf0\x9d\x85\xbb"},
	{"\xf3\xa0\x80\x81", "\"\\xF3\\xA0\\x80\\x81\""},
	{"\xf3\xa0\x80\x80", "\xf3\xa0\x80\x80"},
	{"\xf3\xa0\x80\x82", "\xf3\xa0\x80\x82"},
	{"\xf3\xa0\x80\xa0", "\"\\xF3\\xA0\\x80\\xA0\""},
	{"\xf3\xa0\x81\xbf", "\"\\xF3\\xA0\\x81\\xBF\""},
	{"\xf3\xa0\x80\x9f", "\xf3\xa0\x80\x9f"},
	{"\xf3\xa0\x82\x80", "\xf3\xa0\x82\x80"},
	{"\xe2\x80\xa9", "\"\\xE2\\x80\\xA9\""},
	{"tab\there\xff", "\"tab\\there\\xFF\""},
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

		size_t written = openconf_display_name_format(c->name, buffer,
							      sizeof(buffer));
		CHECK(written == expected_length);
		CHECK(strcmp(buffer, c->display) == 0);
		if (strcmp(buffer, c->display) != 0) {
			fprintf(stderr,
				"display of case %zu: got '%s', want '%s'\n", i,
				buffer, c->display);
		}
	}
}

/* The output is cut to fit, still terminated, and the full length is returned.
 */
static void check_truncation(void)
{
	char small[4];
	size_t length =
		openconf_display_name_format("abc\n", small, sizeof(small));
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
