#include <cstdio>
#include <cstring>

#include <openconf.h>

// C++11 consumer of the installed openconf package.

static int check_parse_and_lookup()
{
    static const char text[] = "[server]\nname = \"value\"\nport=8080\n";
    struct openconf_document *document = nullptr;
    struct openconf_error error;
    if (openconf_parse(text, sizeof(text) - 1u, nullptr, &document, &error) !=
            OC_OK ||
        document == nullptr) {
        return 1;
    }

    bool failed = false;
    const char *value = nullptr;
    failed =
        failed || openconf_get(document, "server", "name", &value) != OC_OK;
    failed = failed || value == nullptr || std::strcmp(value, "value") != 0;
    failed = failed || openconf_get(document, "server", "missing", &value) !=
                           OC_NOT_FOUND;
    failed = failed || openconf_entry_count(document) != 2;
    openconf_destroy(document);
    return failed ? 1 : 0;
}

static int check_syntax_error()
{
    struct openconf_document *document = nullptr;
    struct openconf_error error;
    enum openconf_status status =
        openconf_parse("k v\n", 4, nullptr, &document, &error);
    bool failed = status != OC_SYNTAX_ERROR || document != nullptr;
    failed = failed || error.line != 1 || error.column != 3;
    failed = failed || error.code != OC_ERROR_MISSING_EQUALS;
    return failed ? 1 : 0;
}

int main()
{
    if (check_parse_and_lookup() != 0 || check_syntax_error() != 0) {
        std::fprintf(stderr, "openconf C++ consumer failed\n");
        return 1;
    }
    std::puts("openconf C++ consumer passed");
    return 0;
}
