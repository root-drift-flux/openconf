#include <fcntl.h>
#include <io.h>
#include <stdio.h>

#include "platform.h"
#include "platform_stdio.h"

/*
 * Win32 adapter. Standard input is switched to binary mode before reading so
 * that CRLF bytes are preserved exactly. File reading and freeing are shared
 * in platform_stdio.c.
 */

openconf_platform_status openconf_platform_read_stdin(unsigned char **out_data,
                                                      size_t *out_size,
                                                      char *error,
                                                      size_t error_size)
{
    if (out_data == NULL || out_size == NULL) {
        return OPENCONF_PLATFORM_INVALID_ARGUMENT;
    }
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) {
        openconf_platform_stdio_set_error(error, error_size,
                                          "cannot set binary stdin");
        return OPENCONF_PLATFORM_IO_ERROR;
    }
    return openconf_platform_stdio_read_stream(stdin, out_data, out_size, error,
                                               error_size);
}
