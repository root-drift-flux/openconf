#include <stdio.h>

#include "platform.h"
#include "platform_stdio.h"

/*
 * POSIX adapter. Binary mode is the default on POSIX systems, so standard
 * input needs no mode change. File reading and freeing are shared in
 * platform_stdio.c.
 */

openconf_platform_status openconf_platform_read_stdin(unsigned char **out_data,
                                                      size_t *out_size,
                                                      char *error,
                                                      size_t error_size)
{
    if (out_data == NULL || out_size == NULL) {
        return OPENCONF_PLATFORM_INVALID_ARGUMENT;
    }
    return openconf_platform_stdio_read_stream(stdin, out_data, out_size, error,
                                               error_size);
}
