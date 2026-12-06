#ifndef OPENCONF_H
#define OPENCONF_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Opaque parsed configuration document. */
struct openconf_document;

enum openconf_status {
    OC_OK = 0,
    OC_NOT_FOUND = 1,
    OC_INVALID_ARGUMENT = -1,
    OC_OUT_OF_MEMORY = -2,
    OC_SYNTAX_ERROR = -3,
    OC_DUPLICATE_KEY = -4
};

enum openconf_error_code {
    OC_ERROR_NONE = 0,
    OC_ERROR_INVALID_BYTE,
    OC_ERROR_LINE_ENDING,
    OC_ERROR_SECTION_NAME,
    OC_ERROR_MISSING_EQUALS,
    OC_ERROR_INVALID_KEY,
    OC_ERROR_INVALID_VALUE,
    OC_ERROR_INVALID_ESCAPE,
    OC_ERROR_DUPLICATE_KEY
};

struct openconf_error {
    size_t line;
    size_t column;
    enum openconf_error_code code;
    char message[160];
};

enum openconf_duplicate_policy {
    OPENCONF_DUPLICATES_ERROR = 0,
    OPENCONF_DUPLICATES_LAST_WINS = 1
};

struct openconf_options {
    enum openconf_duplicate_policy duplicate_policy;
};

/*
 * Parses size bytes from data as a strict INI document. data may be NULL only
 * when size is 0. The input is not modified and does not need to be
 * NUL-terminated. NULL options select OPENCONF_DUPLICATES_ERROR.
 *
 * On success returns OC_OK and stores a newly owned document in *out_document.
 * If out_document is NULL the input is validated only: the document is built
 * and then discarded, and OC_OK is returned on a valid input.
 * If out_error is non-NULL it is zero-initialized on success.
 * On parse failure returns OC_SYNTAX_ERROR or OC_DUPLICATE_KEY, stores NULL in
 * *out_document, and fills *out_error (when provided) with a 1-based line and
 * byte column, an error code, and a NUL-terminated message. Resource failures
 * return OC_OUT_OF_MEMORY with line and column 0 and error code
 * OC_ERROR_NONE. Invalid arguments return OC_INVALID_ARGUMENT and, when
 * out_document is non-NULL, store NULL.
 *
 * The library imposes no size limit. Callers must bound the size of the input
 * themselves before parsing, because the document is built in memory and the
 * input size is not checked against any maximum.
 */
enum openconf_status openconf_parse(const char *data, size_t size,
                                    const struct openconf_options *options,
                                    struct openconf_document **out_document,
                                    struct openconf_error *out_error);

/* Frees a document and every owned string. Passing NULL is allowed. */
void openconf_destroy(struct openconf_document *document);

/*
 * Looks up key in section and stores a borrowed value pointer in *out_value.
 * NULL section selects the global section. Empty section name "" and empty key
 * are invalid arguments. A section or key with characters outside the grammar
 * is well formed as a query and simply not found.
 *
 * Returns OC_OK when found, OC_NOT_FOUND when absent without changing
 * *out_value, OC_INVALID_ARGUMENT for invalid pointers or names, and
 * OC_OUT_OF_MEMORY when a long lookup key cannot be allocated. The returned
 * pointer is owned by document and remains valid until openconf_destroy.
 *
 * A value is a NUL-terminated string. A quoted value can hold any byte except
 * NUL, because \xHH escapes decode to any non-zero byte. That includes control
 * characters, DEL, and bytes that are not valid UTF-8. Raw control bytes are
 * rejected in the input, so these bytes appear only through escapes. Callers
 * must escape such values before printing them or passing them to another
 * system.
 */
enum openconf_status openconf_get(const struct openconf_document *document,
                                  const char *section, const char *key,
                                  const char **out_value);

/* Returns the number of effective entries, or 0 when document is NULL. */
size_t openconf_entry_count(const struct openconf_document *document);

/*
 * Visits one effective entry. section, key, and value are borrowed strings
 * valid for the duration of the callback and until the document is destroyed.
 * Values follow the rule given for openconf_get.
 * Modifying or destroying the document during traversal is invalid.
 */
typedef void (*openconf_visit_fn)(const char *section, const char *key,
                                  const char *value, void *context);

/*
 * Calls visit once for every effective entry in unspecified order. context is
 * passed through unchanged and may be NULL. Returns OC_INVALID_ARGUMENT when
 * document or visit is NULL.
 */
enum openconf_status openconf_foreach(const struct openconf_document *document,
                                      openconf_visit_fn visit, void *context);

/* Returns a stable static description of a status value. */
const char *openconf_status_string(enum openconf_status status);

/* Returns a stable static description of an error code value. */
const char *openconf_error_code_string(enum openconf_error_code code);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* OPENCONF_H */
