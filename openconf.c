#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hashmap.h"
#include "openconf.h"

#if CHAR_BIT != 8
#error "openconf requires 8-bit bytes"
#endif

#if !defined(UINT64_MAX)
#error "openconf requires an exact 64-bit unsigned integer type"
#endif

#define OC_LOOKUP_SEPARATOR '\x1f'
#define OC_LOOKUP_STACK_SIZE 256u
#define OC_INITIAL_ENTRY_CAPACITY 8u

#define OC_MALLOC(size) malloc(size)

#define OC_FREE(ptr) free(ptr)

typedef struct {
    char *section;
    char *key;
    char *value;
    size_t line;
} oc_entry;

struct openconf_document {
    oc_entry *entries;
    size_t count;
    size_t capacity;
    hashmap *index;
};

typedef struct {
    const char *data;
    size_t size;
    openconf_document *document;
    openconf_duplicate_policy duplicate_policy;
    openconf_error *error;
} oc_parser;

static void set_error(openconf_error *error, size_t line, size_t column,
                      openconf_error_code code, const char *message)
{
    if (error == NULL) {
        return;
    }
    memset(error, 0, sizeof(*error));
    error->line = line;
    error->column = column;
    error->code = code;
    if (message != NULL) {
        snprintf(error->message, sizeof(error->message), "%s", message);
    }
}

static void set_resource_error(openconf_error *error, const char *message)
{
    set_error(error, 0, 0, OC_ERROR_NONE, message);
}

static int is_whitespace(char byte)
{
    return byte == ' ' || byte == '\t';
}

static int is_name_char(unsigned char byte)
{
    return (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') ||
           (byte >= '0' && byte <= '9') || byte == '_' || byte == '.' ||
           byte == '-';
}

static openconf_status build_lookup_key(const char *section, size_t section_len,
                                        const char *key, size_t key_len,
                                        char *stack_buffer, size_t stack_size,
                                        char **out_key, int *out_allocated)
{
    if (section_len > SIZE_MAX - key_len) {
        return OC_OUT_OF_MEMORY;
    }
    size_t combined = section_len + key_len;
    if (combined > SIZE_MAX - 2u) {
        return OC_OUT_OF_MEMORY;
    }
    size_t total = combined + 2u;
    char *buffer = stack_buffer;
    int allocated = 0;

    if (total > stack_size) {
        buffer = OC_MALLOC(total);
        if (buffer == NULL) {
            return OC_OUT_OF_MEMORY;
        }
        allocated = 1;
    }

    if (section_len > 0) {
        memcpy(buffer, section, section_len);
    }
    buffer[section_len] = OC_LOOKUP_SEPARATOR;
    if (key_len > 0) {
        memcpy(buffer + section_len + 1u, key, key_len);
    }
    buffer[total - 1u] = '\0';

    *out_key = buffer;
    *out_allocated = allocated;
    return OC_OK;
}

static void free_lookup_key(char *lookup, int allocated)
{
    if (allocated) {
        OC_FREE(lookup);
    }
}

static openconf_status parse_value(oc_parser *parser, size_t line_start,
                                   size_t line_end, size_t line_number,
                                   size_t value_start, char **out_value)
{
    const char *data = parser->data;
    openconf_error *error = parser->error;
    size_t pos = value_start;
    size_t end = line_end;

    while (pos < line_end && is_whitespace(data[pos])) {
        pos++;
    }
    while (end > pos && is_whitespace(data[end - 1u])) {
        end--;
    }

    for (size_t i = pos; i < end; i++) {
        unsigned char byte = (unsigned char)data[i];
        if (byte == '"') {
            set_error(error, line_number, i - line_start + 1u,
                      OC_ERROR_INVALID_VALUE, "double quote in unquoted value");
            return OC_SYNTAX_ERROR;
        }
        if (byte == '\t') {
            set_error(error, line_number, i - line_start + 1u,
                      OC_ERROR_INVALID_VALUE, "tab in unquoted value");
            return OC_SYNTAX_ERROR;
        }
    }

    size_t length = end - pos;
    char *value = OC_MALLOC(length + 1u);
    if (value == NULL) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    if (length > 0) {
        memcpy(value, data + pos, length);
    }
    value[length] = '\0';
    *out_value = value;
    return OC_OK;
}

static openconf_status ensure_entry_capacity(openconf_document *document)
{
    if (document->count < document->capacity) {
        return OC_OK;
    }

    size_t new_capacity;
    if (document->capacity == 0) {
        new_capacity = OC_INITIAL_ENTRY_CAPACITY;
    } else {
        if (document->capacity > SIZE_MAX / 2u) {
            return OC_OUT_OF_MEMORY;
        }
        new_capacity = document->capacity * 2u;
    }
    if (new_capacity > SIZE_MAX / sizeof(oc_entry)) {
        return OC_OUT_OF_MEMORY;
    }

    oc_entry *new_entries = OC_MALLOC(new_capacity * sizeof(oc_entry));
    if (new_entries == NULL) {
        return OC_OUT_OF_MEMORY;
    }
    if (document->count > 0) {
        memcpy(new_entries, document->entries,
               document->count * sizeof(oc_entry));
    }
    OC_FREE(document->entries);
    document->entries = new_entries;
    document->capacity = new_capacity;
    return OC_OK;
}

static openconf_status parse_entry(oc_parser *parser, size_t line_start,
                                   size_t line_end, size_t line_number,
                                   const char *section, size_t section_len,
                                   size_t key_offset, size_t key_len,
                                   size_t value_start)
{
    openconf_error *error = parser->error;
    openconf_document *document = parser->document;
    const char *key = parser->data + key_offset;
    char *value = NULL;

    openconf_status status = parse_value(parser, line_start, line_end,
                                         line_number, value_start, &value);
    if (status != OC_OK) {
        return status;
    }

    char stack_key[OC_LOOKUP_STACK_SIZE];
    char *lookup = NULL;
    int lookup_allocated = 0;
    status = build_lookup_key(section, section_len, key, key_len, stack_key,
                              sizeof(stack_key), &lookup, &lookup_allocated);
    if (status != OC_OK) {
        OC_FREE(value);
        set_resource_error(error, "out of memory");
        return status;
    }

    size_t key_column = key_offset - line_start + 1u;
    int entry_index = 0;
    hm_status lookup_status = hm_get(document->index, lookup, &entry_index);

    if (lookup_status == HM_OK) {
        if (entry_index < 0 || (size_t)entry_index >= document->count) {
            free_lookup_key(lookup, lookup_allocated);
            OC_FREE(value);
            set_resource_error(error, "internal index error");
            return OC_OUT_OF_MEMORY;
        }
        free_lookup_key(lookup, lookup_allocated);
        OC_FREE(value);
        set_error(error, line_number, key_column, OC_ERROR_DUPLICATE_KEY,
                  "duplicate key");
        return OC_DUPLICATE_KEY;
    }

    if (lookup_status != HM_NOT_FOUND) {
        free_lookup_key(lookup, lookup_allocated);
        OC_FREE(value);
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }

    status = ensure_entry_capacity(document);
    if (status != OC_OK) {
        free_lookup_key(lookup, lookup_allocated);
        OC_FREE(value);
        set_resource_error(error, "out of memory");
        return status;
    }

    if (section_len > SIZE_MAX - 1u || key_len > SIZE_MAX - 1u) {
        free_lookup_key(lookup, lookup_allocated);
        OC_FREE(value);
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }

    char *section_copy = OC_MALLOC(section_len + 1u);
    if (section_copy == NULL) {
        free_lookup_key(lookup, lookup_allocated);
        OC_FREE(value);
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    if (section_len > 0) {
        memcpy(section_copy, section, section_len);
    }
    section_copy[section_len] = '\0';

    char *key_copy = OC_MALLOC(key_len + 1u);
    if (key_copy == NULL) {
        OC_FREE(section_copy);
        free_lookup_key(lookup, lookup_allocated);
        OC_FREE(value);
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    if (key_len > 0) {
        memcpy(key_copy, key, key_len);
    }
    key_copy[key_len] = '\0';

    int new_index = (int)document->count;
    hm_status put_status = hm_put(document->index, lookup, new_index);
    if (put_status != HM_OK) {
        OC_FREE(section_copy);
        OC_FREE(key_copy);
        free_lookup_key(lookup, lookup_allocated);
        OC_FREE(value);
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }

    oc_entry *entry = &document->entries[document->count];
    entry->section = section_copy;
    entry->key = key_copy;
    entry->value = value;
    entry->line = line_number;
    document->count++;
    free_lookup_key(lookup, lookup_allocated);
    return OC_OK;
}

static openconf_status parse_line(oc_parser *parser, size_t line_start,
                                  size_t line_end, size_t line_number,
                                  const char **section, size_t *section_len)
{
    const char *data = parser->data;
    openconf_error *error = parser->error;
    size_t pos = line_start;

    while (pos < line_end && is_whitespace(data[pos])) {
        pos++;
    }
    if (pos == line_end) {
        return OC_OK;
    }

    unsigned char first = (unsigned char)data[pos];
    if (first == ';' || first == '#') {
        return OC_OK;
    }

    if (first == '[') {
        size_t name_start = pos + 1u;
        if (name_start >= line_end) {
            set_error(error, line_number, name_start - line_start + 1u,
                      OC_ERROR_SECTION_NAME, "unterminated section header");
            return OC_SYNTAX_ERROR;
        }
        if (data[name_start] == ']') {
            set_error(error, line_number, name_start - line_start + 1u,
                      OC_ERROR_SECTION_NAME, "empty section name");
            return OC_SYNTAX_ERROR;
        }

        size_t scan = name_start;
        while (scan < line_end && data[scan] != ']') {
            if (!is_name_char((unsigned char)data[scan])) {
                set_error(error, line_number, scan - line_start + 1u,
                          OC_ERROR_SECTION_NAME,
                          "invalid section name character");
                return OC_SYNTAX_ERROR;
            }
            scan++;
        }
        if (scan >= line_end) {
            set_error(error, line_number, line_end - line_start + 1u,
                      OC_ERROR_SECTION_NAME, "unterminated section header");
            return OC_SYNTAX_ERROR;
        }

        size_t after = scan + 1u;
        while (after < line_end && is_whitespace(data[after])) {
            after++;
        }
        if (after < line_end) {
            set_error(error, line_number, after - line_start + 1u,
                      OC_ERROR_SECTION_NAME,
                      "unexpected characters after section header");
            return OC_SYNTAX_ERROR;
        }

        *section = data + name_start;
        *section_len = scan - name_start;
        return OC_OK;
    }

    if (!is_name_char(first)) {
        set_error(error, line_number, pos - line_start + 1u,
                  OC_ERROR_INVALID_KEY, "invalid key");
        return OC_SYNTAX_ERROR;
    }

    size_t key_start = pos;
    size_t scan = key_start;
    while (scan < line_end && is_name_char((unsigned char)data[scan])) {
        scan++;
    }
    size_t key_len = scan - key_start;
    size_t after = scan;

    if (after < line_end && !is_whitespace(data[after]) && data[after] != '=') {
        set_error(error, line_number, after - line_start + 1u,
                  OC_ERROR_INVALID_KEY, "invalid key character");
        return OC_SYNTAX_ERROR;
    }

    while (after < line_end && is_whitespace(data[after])) {
        after++;
    }
    if (after >= line_end) {
        set_error(error, line_number, line_end - line_start + 1u,
                  OC_ERROR_MISSING_EQUALS, "missing '='");
        return OC_SYNTAX_ERROR;
    }
    if (data[after] != '=') {
        set_error(error, line_number, after - line_start + 1u,
                  OC_ERROR_MISSING_EQUALS, "missing '='");
        return OC_SYNTAX_ERROR;
    }

    return parse_entry(parser, line_start, line_end, line_number, *section,
                       *section_len, key_start, key_len, after + 1u);
}

openconf_status openconf_parse(const char *data, size_t size,
                               const openconf_options *options,
                               openconf_document **out_document,
                               openconf_error *out_error)
{
    if (out_error != NULL) {
        memset(out_error, 0, sizeof(*out_error));
    }
    if (out_document != NULL) {
        *out_document = NULL;
    }

    (void)options;
    openconf_duplicate_policy policy = OPENCONF_DUPLICATES_ERROR;
    if (data == NULL && size != 0) {
        set_error(out_error, 0, 0, OC_ERROR_NONE, "invalid argument");
        return OC_INVALID_ARGUMENT;
    }

    size_t start_offset = 0;
    if (size >= 3u && (unsigned char)data[0] == 0xEFu &&
        (unsigned char)data[1] == 0xBBu && (unsigned char)data[2] == 0xBFu) {
        start_offset = 3u;
    }

    openconf_status status = OC_OK;
    openconf_document *document = OC_MALLOC(sizeof(*document));
    if (document == NULL) {
        set_resource_error(out_error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    memset(document, 0, sizeof(*document));

    document->index = hm_create();
    if (document->index == NULL) {
        OC_FREE(document);
        set_resource_error(out_error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }

    oc_parser parser;
    parser.data = data;
    parser.size = size;
    parser.document = document;
    parser.duplicate_policy = policy;
    parser.error = out_error;

    const char *current_section = "";
    size_t current_section_len = 0;
    size_t offset = start_offset;
    size_t line_number = 1;

    while (offset < size) {
        size_t line_start = offset;
        size_t line_end = offset;

        while (line_end < size && data[line_end] != '\n' &&
               data[line_end] != '\r') {
            line_end++;
        }

        size_t next = line_end;
        if (next < size) {
            if (data[next] == '\r') {
                next += 2u;
            } else {
                next += 1u;
            }
        }

        status = parse_line(&parser, line_start, line_end, line_number,
                            &current_section, &current_section_len);
        if (status != OC_OK) {
            openconf_destroy(document);
            return status;
        }

        offset = next;
        line_number++;
    }

    if (out_document == NULL) {
        openconf_destroy(document);
        return OC_OK;
    }
    *out_document = document;
    return OC_OK;
}

void openconf_destroy(openconf_document *document)
{
    if (document == NULL) {
        return;
    }
    for (size_t i = 0; i < document->count; i++) {
        OC_FREE(document->entries[i].section);
        OC_FREE(document->entries[i].key);
        OC_FREE(document->entries[i].value);
    }
    OC_FREE(document->entries);
    hm_free(document->index);
    OC_FREE(document);
}

openconf_status openconf_get(const openconf_document *document,
                             const char *section, const char *key,
                             const char **out_value)
{
    if (document == NULL || key == NULL || out_value == NULL) {
        return OC_INVALID_ARGUMENT;
    }
    if (key[0] == '\0') {
        return OC_INVALID_ARGUMENT;
    }
    if (section != NULL && section[0] == '\0') {
        return OC_INVALID_ARGUMENT;
    }

    const char *query_section = section == NULL ? "" : section;
    size_t section_len = strlen(query_section);
    size_t key_len = strlen(key);

    char stack_key[OC_LOOKUP_STACK_SIZE];
    char *lookup = NULL;
    int lookup_allocated = 0;
    openconf_status status =
        build_lookup_key(query_section, section_len, key, key_len, stack_key,
                         sizeof(stack_key), &lookup, &lookup_allocated);
    if (status != OC_OK) {
        return status;
    }

    int entry_index = 0;
    hm_status lookup_status = hm_get(document->index, lookup, &entry_index);
    free_lookup_key(lookup, lookup_allocated);

    if (lookup_status == HM_NOT_FOUND) {
        return OC_NOT_FOUND;
    }
    if (lookup_status != HM_OK || entry_index < 0 ||
        (size_t)entry_index >= document->count) {
        return OC_OUT_OF_MEMORY;
    }

    *out_value = document->entries[(size_t)entry_index].value;
    return OC_OK;
}

size_t openconf_entry_count(const openconf_document *document)
{
    return document == NULL ? 0 : document->count;
}

openconf_status openconf_foreach(const openconf_document *document,
                                 openconf_visit_fn visit, void *context)
{
    if (document == NULL || visit == NULL) {
        return OC_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < document->count; i++) {
        visit(document->entries[i].section, document->entries[i].key,
              document->entries[i].value, context);
    }
    return OC_OK;
}

const char *openconf_status_string(openconf_status status)
{
    switch (status) {
    case OC_OK:
        return "ok";
    case OC_NOT_FOUND:
        return "not found";
    case OC_INVALID_ARGUMENT:
        return "invalid argument";
    case OC_OUT_OF_MEMORY:
        return "out of memory";
    case OC_SYNTAX_ERROR:
        return "syntax error";
    case OC_DUPLICATE_KEY:
        return "duplicate key";
    default:
        return "unknown status";
    }
}

const char *openconf_error_code_string(openconf_error_code code)
{
    switch (code) {
    case OC_ERROR_NONE:
        return "none";
    case OC_ERROR_INVALID_BYTE:
        return "invalid byte";
    case OC_ERROR_LINE_ENDING:
        return "line ending";
    case OC_ERROR_SECTION_NAME:
        return "section name";
    case OC_ERROR_MISSING_EQUALS:
        return "missing equals";
    case OC_ERROR_INVALID_KEY:
        return "invalid key";
    case OC_ERROR_INVALID_VALUE:
        return "invalid value";
    case OC_ERROR_INVALID_ESCAPE:
        return "invalid escape";
    case OC_ERROR_DUPLICATE_KEY:
        return "duplicate key";
    default:
        return "unknown error code";
    }
}
