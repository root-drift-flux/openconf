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

/*
 * Largest input the CLI accepts from one file or from standard input: 64 MiB.
 * A larger input is reported as "input too large" and exits 2.
 */
#define OPENCONF_CLI_MAX_INPUT_BYTES ((size_t)64u * 1024u * 1024u)

struct openconf_cli_io {
    void *context;
    /* Each reader stops after max_bytes + 1 bytes, as the platform adapter
     * does. */
    enum openconf_platform_status (*read_file)(void *context, const char *path,
                                               size_t max_bytes,
                                               unsigned char **out_data,
                                               size_t *out_size, char *error,
                                               size_t error_size);
    enum openconf_platform_status (*read_stdin)(void *context, size_t max_bytes,
                                                unsigned char **out_data,
                                                size_t *out_size, char *error,
                                                size_t error_size);
    void (*free_buffer)(void *context, void *buffer);
    /* The input size limit passed to the readers. */
    size_t max_input_bytes;
    FILE *out;
    FILE *err;
};

/*
 * Runs the validator over argv[1..argc-1] and returns the process exit code:
 * 0 when every input parsed, 1 when any input had a parse or duplicate error,
 * and 2 for I/O, allocation, or usage errors. See README.md for the exact
 * option and diagnostic behavior.
 */
int openconf_cli_main(int argc, char **argv, const struct openconf_cli_io *io);

/*
 * Prints the usage text to the given stream and flushes it. Returns 0 on
 * success, or -1 when the write or the flush fails. A NULL stream is a no-op.
 */
int openconf_cli_print_usage(FILE *stream);

#ifdef __cplusplus
}
#endif

#endif
