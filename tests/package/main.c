#include <stdio.h>
#include <string.h>

#include <openconf.h>

/* C11 consumer of the installed openconf package. */

static int check_parse_and_lookup(void)
{
    static const char text[] = "[server]\nname = \"value\"\nport=8080\n";
    struct openconf_document *document = NULL;
    struct openconf_error error;
    if (openconf_parse(text, sizeof(text) - 1u, NULL, &document, &error) !=
            OC_OK ||
        document == NULL) {
        return 1;
    }

    int failed = 0;
    const char *value = NULL;
    failed |= openconf_get(document, "server", "name", &value) != OC_OK;
    failed |= value == NULL || strcmp(value, "value") != 0;
    failed |=
        openconf_get(document, "server", "missing", &value) != OC_NOT_FOUND;
    failed |= openconf_entry_count(document) != 2;
    openconf_destroy(document);
    return failed;
}

static int check_syntax_error(void)
{
    struct openconf_document *document = (struct openconf_document *)&document;
    struct openconf_error error;
    enum openconf_status status =
        openconf_parse("k v\n", 4, NULL, &document, &error);
    int failed = status != OC_SYNTAX_ERROR || document != NULL;
    failed |= error.line != 1 || error.column != 3;
    failed |= error.code != OC_ERROR_MISSING_EQUALS;
    return failed;
}

int main(void)
{
    if (check_parse_and_lookup() != 0 || check_syntax_error() != 0) {
        fprintf(stderr, "openconf C consumer failed\n");
        return 1;
    }
    puts("openconf C consumer passed");
    return 0;
}
