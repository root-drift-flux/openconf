#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platform_stdio.h"

/*
 * Shared stdio code for every platform adapter. File names are opened with
 * fopen, so on Windows they are interpreted in the active code page. Streams
 * are read in binary mode. Standard input mode is set by each adapter.
 */

void openconf_platform_stdio_set_error(char *error, size_t error_size,
                                       const char *text)
{
    if (error == NULL || error_size == 0) {
        return;
    }
    if (text == NULL) {
        text = "read error";
    }
    snprintf(error, error_size, "%s", text);
}

openconf_platform_status
openconf_platform_stdio_read_stream(FILE *stream, unsigned char **out_data,
                                    size_t *out_size, char *error,
                                    size_t error_size)
{
    size_t capacity = 8192u;
    size_t size = 0;
    unsigned char *buffer = malloc(capacity);
    if (buffer == NULL) {
        openconf_platform_stdio_set_error(error, error_size, "out of memory");
        return OPENCONF_PLATFORM_OUT_OF_MEMORY;
    }

    for (;;) {
        if (size == capacity) {
            if (capacity > SIZE_MAX / 2u) {
                free(buffer);
                openconf_platform_stdio_set_error(error, error_size,
                                                  "out of memory");
                return OPENCONF_PLATFORM_OUT_OF_MEMORY;
            }
            size_t new_capacity = capacity * 2u;
            unsigned char *grown = realloc(buffer, new_capacity);
            if (grown == NULL) {
                free(buffer);
                openconf_platform_stdio_set_error(error, error_size,
                                                  "out of memory");
                return OPENCONF_PLATFORM_OUT_OF_MEMORY;
            }
            buffer = grown;
            capacity = new_capacity;
        }

        size_t wanted = capacity - size;
        errno = 0;
        size_t read_count = fread(buffer + size, 1u, wanted, stream);
        size += read_count;
        if (read_count < wanted) {
            if (ferror(stream)) {
                int saved = errno;
                free(buffer);
                openconf_platform_stdio_set_error(error, error_size,
                                                  saved != 0 ? strerror(saved)
                                                             : "read error");
                return OPENCONF_PLATFORM_IO_ERROR;
            }
            break;
        }
    }

    *out_data = buffer;
    *out_size = size;
    return OPENCONF_PLATFORM_OK;
}

openconf_platform_status
openconf_platform_read_file(const char *path, unsigned char **out_data,
                            size_t *out_size, char *error, size_t error_size)
{
    if (path == NULL || out_data == NULL || out_size == NULL) {
        return OPENCONF_PLATFORM_INVALID_ARGUMENT;
    }

    errno = 0;
    FILE *stream = fopen(path, "rb");
    if (stream == NULL) {
        int saved = errno;
        openconf_platform_stdio_set_error(error, error_size,
                                          saved != 0 ? strerror(saved)
                                                     : "cannot open file");
        return OPENCONF_PLATFORM_IO_ERROR;
    }

    openconf_platform_status status = openconf_platform_stdio_read_stream(
        stream, out_data, out_size, error, error_size);
    fclose(stream);
    return status;
}

void openconf_platform_free(void *buffer)
{
    free(buffer);
}
