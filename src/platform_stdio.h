#ifndef OPENCONF_PLATFORM_STDIO_H
#define OPENCONF_PLATFORM_STDIO_H

/*
 * Internal helpers shared by the platform adapters. They are implemented once
 * in platform_stdio.c, which uses only standard C stdio. Each platform adapter
 * adds only what differs between systems, such as the binary-mode switch for
 * standard input on Win32.
 */

#include <stdio.h>

#include "platform.h"

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Stores text in the error buffer, truncated to fit. A NULL text means "read
 * error". */
void openconf_platform_stdio_set_error(char *error, size_t error_size,
                                       const char *text);

/* Reads all remaining bytes from an open stream into a malloc buffer. */
enum openconf_platform_status
openconf_platform_stdio_read_stream(FILE *stream, size_t max_bytes,
                                    unsigned char **out_data, size_t *out_size,
                                    char *error, size_t error_size);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* OPENCONF_PLATFORM_STDIO_H */
