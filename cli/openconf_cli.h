#ifndef OPENCONF_CLI_H
#define OPENCONF_CLI_H

/*
 * Internal openconf-check implementation. The actual executable wires these
 * callbacks to the platform adapter and standard streams; tests wire them to
 * in-memory providers. This header is not installed.
 */

#include <stdio.h>
#include <stddef.h>

#include "../src/platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct openconf_cli_io {
    void *context;
    openconf_platform_status (*read_file)(void *context, const char *path,
                                          unsigned char **out_data,
                                          size_t *out_size, char *error,
                                          size_t error_size);
    openconf_platform_status (*read_stdin)(void *context,
                                           unsigned char **out_data,
                                           size_t *out_size, char *error,
                                           size_t error_size);
    void (*free_buffer)(void *context, void *buffer);
    FILE *out;
    FILE *err;
} openconf_cli_io;

/*
 * Runs the validator over argv[1..argc-1] and returns the process exit code:
 * 0 when every input parsed, 1 when any input had a parse or duplicate error,
 * and 2 for I/O, allocation, or usage errors. See README.md for the exact
 * option and diagnostic behavior.
 */
int openconf_cli_main(int argc, char **argv, const openconf_cli_io *io);

/*
 * Prints the usage text to the given stream and flushes it. Returns 0 on
 * success, or -1 when the write or the flush fails. A NULL stream is a no-op.
 */
int openconf_cli_print_usage(FILE *stream);

#ifdef __cplusplus
}
#endif

#endif
