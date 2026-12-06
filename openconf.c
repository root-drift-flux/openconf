#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hashmap.h"
#include "openconf_internal.h"

#if CHAR_BIT != 8
#error "openconf requires 8-bit bytes"
#endif

#if !defined(UINT64_MAX)
#error "openconf requires an exact 64-bit unsigned integer type"
#endif

#define OC_LOOKUP_SEPARATOR '\x1f'
#define OC_LOOKUP_STACK_SIZE 256u
#define OC_INITIAL_ENTRY_CAPACITY 8u

#ifdef OPENCONF_TESTING
static int openconf_test_failure_armed;
static size_t openconf_test_successes_left;
static int openconf_test_limit_armed;
static size_t openconf_test_entry_limit;

void openconf_test_fail_allocation_after(size_t successful_allocations)
{
    openconf_test_failure_armed = 1;
    openconf_test_successes_left = successful_allocations;
}

void openconf_test_allow_all_allocations(void)
{
    openconf_test_failure_armed = 0;
    openconf_test_successes_left = 0;
}

void openconf_test_set_max_entries(size_t max_entries)
{
    openconf_test_limit_armed = 1;
    openconf_test_entry_limit = max_entries;
}

void openconf_test_reset_max_entries(void)
{
    openconf_test_limit_armed = 0;
    openconf_test_entry_limit = 0;
}

static int openconf_test_should_fail(void)
{
    if (!openconf_test_failure_armed) {
        return 0;
    }
    if (openconf_test_successes_left == 0) {
        openconf_test_failure_armed = 0;
        return 1;
    }
    openconf_test_successes_left--;
    return 0;
}

static void *openconf_test_malloc(size_t size)
{
    return openconf_test_should_fail() ? NULL : malloc(size);
}

#define OC_MALLOC(size) openconf_test_malloc(size)
#else
#define OC_MALLOC(size) malloc(size)
#endif /* OPENCONF_TESTING */

#define OC_FREE(ptr) free(ptr)

struct openconf_entry {
    char *section;
    char *key;
    char *value;
    size_t line;
};

struct openconf_document {
    struct openconf_entry *entries;
    size_t count;
    size_t capacity;
    struct hashmap *index;
};

struct openconf_parser {
    const char *data;
    size_t size;
    struct openconf_document *document;
    enum openconf_duplicate_policy duplicate_policy;
    struct openconf_error *error;
};

static size_t openconf_entry_limit(void)
{
#ifdef OPENCONF_TESTING
    if (openconf_test_limit_armed) {
        return openconf_test_entry_limit;
    }
#endif
    return (size_t)INT_MAX;
}

static void set_error(struct openconf_error *error, size_t line, size_t column,
                      enum openconf_error_code code, const char *message)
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

static void set_resource_error(struct openconf_error *error,
                               const char *message)
{
    set_error(error, 0, 0, OC_ERROR_NONE, message);
}

static void set_invalid_byte_error(struct openconf_error *error, size_t line,
                                   size_t column, unsigned char byte)
{
    set_error(error, line, column, OC_ERROR_INVALID_BYTE, NULL);
    if (error != NULL) {
        snprintf(error->message, sizeof(error->message), "invalid byte 0x%02X",
                 (unsigned int)byte);
    }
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

static int hex_value(unsigned char byte)
{
    if (byte >= '0' && byte <= '9') {
        return (int)(byte - '0');
    }
    if (byte >= 'a' && byte <= 'f') {
        return (int)(byte - 'a') + 10;
    }
    if (byte >= 'A' && byte <= 'F') {
        return (int)(byte - 'A') + 10;
    }
    return -1;
}

/*
 * Validates one line before it is parsed. The content is [line_start,
 * line_end). line_end is either the end of input or the byte that ends the
 * line (LF, or CR). A CR must be followed by LF to be a valid line ending.
 */
static enum openconf_status validate_line(const char *data, size_t size,
                                          size_t line_start, size_t line_end,
                                          size_t line_number,
                                          struct openconf_error *error)
{
    for (size_t offset = line_start; offset < line_end; offset++) {
        unsigned char byte = (unsigned char)data[offset];

        if (byte == 0x00u || byte == 0x7Fu || (byte < 0x20u && byte != '\t')) {
            set_invalid_byte_error(error, line_number, offset - line_start + 1u,
                                   byte);
            return OC_SYNTAX_ERROR;
        }
    }

    if (line_end < size && data[line_end] == '\r' &&
        (line_end + 1u >= size || data[line_end + 1u] != '\n')) {
        set_error(error, line_number, line_end - line_start + 1u,
                  OC_ERROR_LINE_ENDING, "bare carriage return");
        return OC_SYNTAX_ERROR;
    }

    return OC_OK;
}

static enum openconf_status
build_lookup_key(const char *section, size_t section_len, const char *key,
                 size_t key_len, char *stack_buffer, size_t stack_size,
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

/*
 * Skips spaces and tabs from pos up to end and returns the new position.
 */
static size_t skip_space(const char *data, size_t pos, size_t end)
{
    while (pos < end && is_whitespace(data[pos]))
        pos++;
    return pos;
}

/*
 * Decodes the escape sequence whose backslash sits at *pos in [line_start,
 * line_end). Stores the decoded byte in *decoded and moves *pos past the
 * sequence. A bad sequence fills the error at the backslash column and
 * returns OC_SYNTAX_ERROR.
 */
static enum openconf_status parse_escape(struct openconf_parser *parser,
                                         size_t line_start, size_t line_end,
                                         size_t line_number, size_t *pos,
                                         unsigned char *decoded)
{
    const char *data = parser->data;
    struct openconf_error *error = parser->error;
    size_t column = *pos - line_start + 1u;
    unsigned char escape;

    (*pos)++;
    if (*pos >= line_end) {
        set_error(error, line_number, column, OC_ERROR_INVALID_ESCAPE,
                  "incomplete escape sequence");
        return OC_SYNTAX_ERROR;
    }
    escape = (unsigned char)data[*pos];
    (*pos)++;

    switch (escape) {
    case '\\':
        *decoded = '\\';
        return OC_OK;
    case '"':
        *decoded = '"';
        return OC_OK;
    case 'n':
        *decoded = '\n';
        return OC_OK;
    case 'r':
        *decoded = '\r';
        return OC_OK;
    case 't':
        *decoded = '\t';
        return OC_OK;
    case 'x': {
        int high;
        int low;
        unsigned int value;

        if (*pos + 1u >= line_end) {
            set_error(error, line_number, column, OC_ERROR_INVALID_ESCAPE,
                      "incomplete hexadecimal escape");
            return OC_SYNTAX_ERROR;
        }
        high = hex_value((unsigned char)data[*pos]);
        low = hex_value((unsigned char)data[*pos + 1u]);
        if (high < 0 || low < 0) {
            set_error(error, line_number, column, OC_ERROR_INVALID_ESCAPE,
                      "invalid hexadecimal escape");
            return OC_SYNTAX_ERROR;
        }
        value = ((unsigned int)high << 4u) | (unsigned int)low;
        if (value == 0u) {
            set_error(error, line_number, column, OC_ERROR_INVALID_ESCAPE,
                      "escape decodes to NUL");
            return OC_SYNTAX_ERROR;
        }
        *decoded = (unsigned char)value;
        *pos += 2u;
        return OC_OK;
    }
    default:
        set_error(error, line_number, column, OC_ERROR_INVALID_ESCAPE,
                  "invalid escape sequence");
        return OC_SYNTAX_ERROR;
    }
}

/*
 * Parses the quoted value whose opening quote sits at open in [line_start,
 * line_end). On success stores a malloc allocated NUL-terminated string in
 * *out_value. A bad value fills the error and returns OC_SYNTAX_ERROR; an
 * allocation failure returns OC_OUT_OF_MEMORY.
 */
static enum openconf_status parse_quoted_value(struct openconf_parser *parser,
                                               size_t line_start,
                                               size_t line_end,
                                               size_t line_number, size_t open,
                                               char **out_value)
{
    const char *data = parser->data;
    struct openconf_error *error = parser->error;
    size_t content_capacity = line_end - (open + 1u);
    char *buffer;
    size_t out_len = 0;
    size_t i;

    if (content_capacity > SIZE_MAX - 1u) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    buffer = OC_MALLOC(content_capacity + 1u);
    if (buffer == NULL) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }

    i = open + 1u;
    while (i < line_end) {
        unsigned char byte = (unsigned char)data[i];
        unsigned char decoded;

        if (byte == '"') {
            size_t after = skip_space(data, i + 1u, line_end);

            if (after < line_end) {
                set_error(error, line_number, after - line_start + 1u,
                          OC_ERROR_INVALID_VALUE,
                          "unexpected characters after closing quote");
                goto fail;
            }
            buffer[out_len] = '\0';
            *out_value = buffer;
            return OC_OK;
        }

        if (byte == '\\') {
            if (parse_escape(parser, line_start, line_end, line_number, &i,
                             &decoded) != OC_OK)
                goto fail;
            buffer[out_len++] = (char)decoded;
            continue;
        }

        if (byte == '\t') {
            set_error(error, line_number, i - line_start + 1u,
                      OC_ERROR_INVALID_VALUE, "raw tab in quoted value");
            goto fail;
        }

        buffer[out_len++] = (char)byte;
        i++;
    }

    set_error(error, line_number, open - line_start + 1u,
              OC_ERROR_INVALID_VALUE, "unterminated quoted value");

fail:
    OC_FREE(buffer);
    return OC_SYNTAX_ERROR;
}

/*
 * Parses the unquoted value at pos in [line_start, line_end), trimming
 * trailing whitespace. On success stores a malloc allocated string in
 * *out_value.
 */
static enum openconf_status parse_unquoted_value(struct openconf_parser *parser,
                                                 size_t line_start,
                                                 size_t line_end,
                                                 size_t line_number, size_t pos,
                                                 char **out_value)
{
    const char *data = parser->data;
    struct openconf_error *error = parser->error;
    size_t end = line_end;
    size_t length;
    char *value;

    while (end > pos && is_whitespace(data[end - 1u]))
        end--;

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

    length = end - pos;
    if (length > SIZE_MAX - 1u) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    value = OC_MALLOC(length + 1u);
    if (value == NULL) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    if (length > 0)
        memcpy(value, data + pos, length);
    value[length] = '\0';
    *out_value = value;
    return OC_OK;
}

/*
 * Parses the value part of an entry line, from value_start to line_end.
 * Stores a malloc allocated NUL-terminated string in *out_value.
 */
static enum openconf_status parse_value(struct openconf_parser *parser,
                                        size_t line_start, size_t line_end,
                                        size_t line_number, size_t value_start,
                                        char **out_value)
{
    const char *data = parser->data;
    size_t pos = skip_space(data, value_start, line_end);

    if (pos == line_end) {
        char *value = OC_MALLOC(1u);

        if (value == NULL) {
            set_resource_error(parser->error, "out of memory");
            return OC_OUT_OF_MEMORY;
        }
        value[0] = '\0';
        *out_value = value;
        return OC_OK;
    }

    if (data[pos] == '"')
        return parse_quoted_value(parser, line_start, line_end, line_number,
                                  pos, out_value);
    return parse_unquoted_value(parser, line_start, line_end, line_number, pos,
                                out_value);
}

static enum openconf_status
ensure_entry_capacity(struct openconf_document *document)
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
    if (new_capacity > SIZE_MAX / sizeof(struct openconf_entry)) {
        return OC_OUT_OF_MEMORY;
    }

    struct openconf_entry *new_entries =
        OC_MALLOC(new_capacity * sizeof(struct openconf_entry));
    if (new_entries == NULL) {
        return OC_OUT_OF_MEMORY;
    }
    if (document->count > 0) {
        memcpy(new_entries, document->entries,
               document->count * sizeof(struct openconf_entry));
    }
    OC_FREE(document->entries);
    document->entries = new_entries;
    document->capacity = new_capacity;
    return OC_OK;
}

/*
 * Appends value as a new entry under lookup, copying section and key into
 * the document. The entry takes ownership of value. lookup stays owned by
 * the caller. On failure the error is filled and value is left for the
 * caller to free.
 */
static enum openconf_status
append_entry(struct openconf_parser *parser, const char *lookup,
             const char *section, size_t section_len, const char *key,
             size_t key_len, size_t line_number, char *value)
{
    struct openconf_error *error = parser->error;
    struct openconf_document *document = parser->document;
    char *section_copy;
    char *key_copy;
    struct openconf_entry *entry;
    enum hm_status put_status;
    int new_index;

    if (document->count >= openconf_entry_limit()) {
        set_resource_error(error, "entry count limit exceeded");
        return OC_OUT_OF_MEMORY;
    }
    if (ensure_entry_capacity(document) != OC_OK) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    if (section_len > SIZE_MAX - 1u || key_len > SIZE_MAX - 1u) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }

    section_copy = OC_MALLOC(section_len + 1u);
    if (section_copy == NULL) {
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    if (section_len > 0)
        memcpy(section_copy, section, section_len);
    section_copy[section_len] = '\0';

    key_copy = OC_MALLOC(key_len + 1u);
    if (key_copy == NULL) {
        OC_FREE(section_copy);
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }
    if (key_len > 0)
        memcpy(key_copy, key, key_len);
    key_copy[key_len] = '\0';

    new_index = (int)document->count;
    put_status = hm_put(document->index, lookup, new_index);
    if (put_status != HM_OK) {
        OC_FREE(section_copy);
        OC_FREE(key_copy);
        set_resource_error(error, "out of memory");
        return OC_OUT_OF_MEMORY;
    }

    entry = &document->entries[document->count];
    entry->section = section_copy;
    entry->key = key_copy;
    entry->value = value;
    entry->line = line_number;
    document->count++;
    return OC_OK;
}

/*
 * Parses one entry line and stores it. value is freed on any failure and
 * owned by the document on success.
 */
static enum openconf_status parse_entry(struct openconf_parser *parser,
                                        size_t line_start, size_t line_end,
                                        size_t line_number, const char *section,
                                        size_t section_len, size_t key_offset,
                                        size_t key_len, size_t value_start)
{
    struct openconf_error *error = parser->error;
    struct openconf_document *document = parser->document;
    const char *key = parser->data + key_offset;
    char *value = NULL;
    char stack_key[OC_LOOKUP_STACK_SIZE];
    char *lookup = NULL;
    int lookup_allocated = 0;
    enum openconf_status status;
    int entry_index = 0;
    enum hm_status lookup_status;

    status = parse_value(parser, line_start, line_end, line_number, value_start,
                         &value);
    if (status != OC_OK)
        goto out;

    status = build_lookup_key(section, section_len, key, key_len, stack_key,
                              sizeof(stack_key), &lookup, &lookup_allocated);
    if (status != OC_OK) {
        set_resource_error(error, "out of memory");
        goto out;
    }

    lookup_status = hm_get(document->index, lookup, &entry_index);

    if (lookup_status == HM_OK) {
        size_t index;

        if (entry_index < 0 || (size_t)entry_index >= document->count) {
            set_resource_error(error, "internal index error");
            status = OC_OUT_OF_MEMORY;
            goto out;
        }
        index = (size_t)entry_index;
        if (parser->duplicate_policy == OPENCONF_DUPLICATES_ERROR) {
            set_error(error, line_number, key_offset - line_start + 1u,
                      OC_ERROR_DUPLICATE_KEY, "duplicate key");
            status = OC_DUPLICATE_KEY;
            goto out;
        }

        OC_FREE(document->entries[index].value);
        document->entries[index].value = value;
        document->entries[index].line = line_number;
        value = NULL;
        status = OC_OK;
        goto out;
    }

    if (lookup_status != HM_NOT_FOUND) {
        set_resource_error(error, "out of memory");
        status = OC_OUT_OF_MEMORY;
        goto out;
    }

    status = append_entry(parser, lookup, section, section_len, key, key_len,
                          line_number, value);
    if (status == OC_OK)
        value = NULL;

out:
    free_lookup_key(lookup, lookup_allocated);
    OC_FREE(value);
    return status;
}

/*
 * Parses a section header line. pos names the '['. On success *section and
 * *section_len name the new section.
 */
static enum openconf_status parse_section(struct openconf_parser *parser,
                                          size_t line_start, size_t line_end,
                                          size_t line_number, size_t pos,
                                          const char **section,
                                          size_t *section_len)
{
    const char *data = parser->data;
    struct openconf_error *error = parser->error;
    size_t name_start = pos + 1u;
    size_t scan;
    size_t after;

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

    scan = name_start;
    while (scan < line_end && data[scan] != ']') {
        if (!is_name_char((unsigned char)data[scan])) {
            set_error(error, line_number, scan - line_start + 1u,
                      OC_ERROR_SECTION_NAME, "invalid section name character");
            return OC_SYNTAX_ERROR;
        }
        scan++;
    }
    if (scan >= line_end) {
        set_error(error, line_number, line_end - line_start + 1u,
                  OC_ERROR_SECTION_NAME, "unterminated section header");
        return OC_SYNTAX_ERROR;
    }

    after = skip_space(data, scan + 1u, line_end);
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

/*
 * Parses a key and value line whose key starts at pos. *section and
 * *section_len name the section in effect.
 */
static enum openconf_status parse_key_value(struct openconf_parser *parser,
                                            size_t line_start, size_t line_end,
                                            size_t line_number, size_t pos,
                                            const char **section,
                                            size_t *section_len)
{
    const char *data = parser->data;
    struct openconf_error *error = parser->error;
    size_t key_start = pos;
    size_t scan = pos;
    size_t key_len;
    size_t after;

    if (!is_name_char((unsigned char)data[pos])) {
        set_error(error, line_number, pos - line_start + 1u,
                  OC_ERROR_INVALID_KEY, "invalid key");
        return OC_SYNTAX_ERROR;
    }

    while (scan < line_end && is_name_char((unsigned char)data[scan]))
        scan++;
    key_len = scan - key_start;
    after = scan;

    if (after < line_end && !is_whitespace(data[after]) && data[after] != '=') {
        set_error(error, line_number, after - line_start + 1u,
                  OC_ERROR_INVALID_KEY, "invalid key character");
        return OC_SYNTAX_ERROR;
    }

    after = skip_space(data, after, line_end);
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

/*
 * Parses one line. A blank line or a comment leaves the section in effect
 * unchanged.
 */
static enum openconf_status parse_line(struct openconf_parser *parser,
                                       size_t line_start, size_t line_end,
                                       size_t line_number, const char **section,
                                       size_t *section_len)
{
    const char *data = parser->data;
    size_t pos = skip_space(data, line_start, line_end);
    unsigned char first;

    if (pos == line_end)
        return OC_OK;

    first = (unsigned char)data[pos];
    if (first == ';' || first == '#')
        return OC_OK;
    if (first == '[')
        return parse_section(parser, line_start, line_end, line_number, pos,
                             section, section_len);
    return parse_key_value(parser, line_start, line_end, line_number, pos,
                           section, section_len);
}

/*
 * Validates and parses every line of the input from start_offset, tracking
 * the section in effect. Returns the first error status, or OC_OK.
 */
static enum openconf_status parse_lines(struct openconf_parser *parser,
                                        size_t start_offset)
{
    const char *data = parser->data;
    size_t size = parser->size;
    const char *section = "";
    size_t section_len = 0;
    size_t offset = start_offset;
    size_t line_number = 1;
    enum openconf_status status;

    while (offset < size) {
        size_t line_start = offset;
        size_t line_end = offset;
        size_t next;

        while (line_end < size && data[line_end] != '\n' &&
               data[line_end] != '\r')
            line_end++;

        status = validate_line(data, size, line_start, line_end, line_number,
                               parser->error);
        if (status != OC_OK)
            return status;

        next = line_end;
        if (next < size) {
            if (data[next] == '\r')
                next += 2u;
            else
                next += 1u;
        }

        status = parse_line(parser, line_start, line_end, line_number, &section,
                            &section_len);
        if (status != OC_OK)
            return status;

        offset = next;
        line_number++;
    }
    return OC_OK;
}

enum openconf_status openconf_parse(const char *data, size_t size,
                                    const struct openconf_options *options,
                                    struct openconf_document **out_document,
                                    struct openconf_error *out_error)
{
    if (out_error != NULL) {
        memset(out_error, 0, sizeof(*out_error));
    }
    if (out_document != NULL) {
        *out_document = NULL;
    }

    enum openconf_duplicate_policy policy = OPENCONF_DUPLICATES_ERROR;
    if (options != NULL) {
        policy = options->duplicate_policy;
        if (policy != OPENCONF_DUPLICATES_ERROR &&
            policy != OPENCONF_DUPLICATES_LAST_WINS) {
            set_error(out_error, 0, 0, OC_ERROR_NONE, "invalid argument");
            return OC_INVALID_ARGUMENT;
        }
    }
    if (data == NULL && size != 0) {
        set_error(out_error, 0, 0, OC_ERROR_NONE, "invalid argument");
        return OC_INVALID_ARGUMENT;
    }

    size_t start_offset = 0;
    if (size >= 3u && (unsigned char)data[0] == 0xEFu &&
        (unsigned char)data[1] == 0xBBu && (unsigned char)data[2] == 0xBFu) {
        start_offset = 3u;
    }

    struct openconf_document *document = OC_MALLOC(sizeof(*document));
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

    struct openconf_parser parser;
    parser.data = data;
    parser.size = size;
    parser.document = document;
    parser.duplicate_policy = policy;
    parser.error = out_error;

    enum openconf_status status = parse_lines(&parser, start_offset);
    if (status != OC_OK) {
        openconf_destroy(document);
        return status;
    }

    if (out_document == NULL) {
        openconf_destroy(document);
        return OC_OK;
    }
    *out_document = document;
    return OC_OK;
}

void openconf_destroy(struct openconf_document *document)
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

enum openconf_status openconf_get(const struct openconf_document *document,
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
    enum openconf_status status =
        build_lookup_key(query_section, section_len, key, key_len, stack_key,
                         sizeof(stack_key), &lookup, &lookup_allocated);
    if (status != OC_OK) {
        return status;
    }

    int entry_index = 0;
    enum hm_status lookup_status =
        hm_get(document->index, lookup, &entry_index);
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

size_t openconf_entry_count(const struct openconf_document *document)
{
    return document == NULL ? 0 : document->count;
}

enum openconf_status openconf_foreach(const struct openconf_document *document,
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

const char *openconf_status_string(enum openconf_status status)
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

const char *openconf_error_code_string(enum openconf_error_code code)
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
