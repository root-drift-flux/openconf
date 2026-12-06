#ifndef OPENCONF_PLATFORM_H
#define OPENCONF_PLATFORM_H

/*
 * Internal platform adapter used only by the openconf-check executable and its
 * tests. The adapter keeps all operating-system specific details out of the
 * core parser and the public header.
 */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

enum openconf_platform_status {
    OPENCONF_PLATFORM_OK = 0,
    OPENCONF_PLATFORM_IO_ERROR,
    OPENCONF_PLATFORM_OUT_OF_MEMORY,
    OPENCONF_PLATFORM_INVALID_ARGUMENT,
    OPENCONF_PLATFORM_TOO_LARGE
};

/*
 * Reads the entire file at path as raw bytes in binary mode.
 * Returns OPENCONF_PLATFORM_OK and stores a malloc allocated byte array in
 * *out_data and its length in *out_size on success. The caller frees the
 * buffer with openconf_platform_free. Returns OPENCONF_PLATFORM_IO_ERROR for
 * an open or read failure, filling the optional error buffer with a short
 * message. Returns OPENCONF_PLATFORM_OUT_OF_MEMORY for allocation failure.
 *
 * The input may be at most max_bytes bytes. Reading stops after max_bytes + 1
 * bytes, so the size is checked by reading and works for files whose size is
 * unknown, such as FIFOs and devices. A larger input returns
 * OPENCONF_PLATFORM_TOO_LARGE with the message "input too large" and no data.
 * out_data, out_size, and path must not be NULL.
 */
enum openconf_platform_status
openconf_platform_read_file(const char *path, size_t max_bytes,
                            unsigned char **out_data, size_t *out_size,
                            char *error, size_t error_size);

/*
 * Reads all remaining bytes from standard input in binary mode, with the same
 * max_bytes rule as openconf_platform_read_file. On success stores a malloc
 * allocated byte array and its length. The caller frees the buffer with
 * openconf_platform_free. Standard input must be readable.
 */
enum openconf_platform_status
openconf_platform_read_stdin(size_t max_bytes, unsigned char **out_data,
                             size_t *out_size, char *error, size_t error_size);

/* Frees a buffer returned by the read functions. Passing NULL is allowed. */
void openconf_platform_free(void *buffer);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* OPENCONF_PLATFORM_H */
