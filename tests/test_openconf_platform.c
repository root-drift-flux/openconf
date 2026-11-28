#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

/*
 * Platform file reading against real files. The files are written into the
 * scratch directory passed on the command line (default: the current
 * directory) and removed afterwards. The test uses only portable C, so it runs
 * with the POSIX and Win32 adapters alike.
 */

static int failures;

/* Limit for the checks that are not about the limit. Larger than any test file.
 */
#define TEST_LIMIT ((size_t)1u << 20)

#define CHECK(condition)                                               \
    do {                                                               \
        if (!(condition)) {                                            \
            fprintf(stderr, "check failed: %s at %s:%d\n", #condition, \
                    __FILE__, __LINE__);                               \
            failures++;                                                \
        }                                                              \
    } while (0)

/* Covers every byte value, including CR, LF, NUL and 0x1A. */
static unsigned char pattern_byte(size_t index)
{
    return (unsigned char)((index * 37u + 11u) & 0xFFu);
}

static void make_path(char *out, size_t out_size, const char *dir,
                      const char *name)
{
    snprintf(out, out_size, "%s/%s", dir, name);
}

static int write_bytes(const char *path, const unsigned char *data, size_t size)
{
    FILE *stream = fopen(path, "wb");
    if (stream == NULL) {
        return 0;
    }
    size_t written = size > 0 ? fwrite(data, 1u, size, stream) : 0u;
    int closed = fclose(stream);
    return written == size && closed == 0;
}

/* Writes a file of the given size, reads it back, and compares every byte. */
static void check_sized_file(const char *dir, size_t size)
{
    char path[512];
    char name[64];
    snprintf(name, sizeof(name), "sized_%zu.bin", size);
    make_path(path, sizeof(path), dir, name);

    unsigned char *expected = malloc(size > 0 ? size : 1u);
    CHECK(expected != NULL);
    if (expected == NULL) {
        return;
    }
    for (size_t i = 0; i < size; i++) {
        expected[i] = pattern_byte(i);
    }
    CHECK(write_bytes(path, expected, size));

    unsigned char *data = NULL;
    size_t read_size = 0;
    char error[160] = "";
    enum openconf_platform_status status = openconf_platform_read_file(
        path, TEST_LIMIT, &data, &read_size, error, sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_OK);
    CHECK(read_size == size);
    if (status == OPENCONF_PLATFORM_OK && read_size == size && size > 0) {
        CHECK(memcmp(data, expected, size) == 0);
    }
    openconf_platform_free(data);
    free(expected);
    remove(path);
}

static void check_empty_file(const char *dir)
{
    check_sized_file(dir, 0u);
}

/* CRLF and 0x1A must come back exactly, with no text-mode translation. */
static void check_crlf_and_eof_marker(const char *dir)
{
    static const char text[] = "a=1\r\nb=2\r\n\x1a";
    size_t size = sizeof(text) - 1u;
    char path[512];
    make_path(path, sizeof(path), dir, "crlf_eof.bin");
    CHECK(write_bytes(path, (const unsigned char *)text, size));

    unsigned char *data = NULL;
    size_t read_size = 0;
    char error[160] = "";
    enum openconf_platform_status status = openconf_platform_read_file(
        path, TEST_LIMIT, &data, &read_size, error, sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_OK);
    CHECK(read_size == size);
    if (status == OPENCONF_PLATFORM_OK && read_size == size) {
        CHECK(memcmp(data, text, size) == 0);
    }
    openconf_platform_free(data);
    remove(path);
}

static void check_missing_file(const char *dir)
{
    char path[512];
    make_path(path, sizeof(path), dir, "does_not_exist.bin");
    unsigned char *data = NULL;
    size_t size = 0;
    char error[160] = "";
    enum openconf_platform_status status = openconf_platform_read_file(
        path, TEST_LIMIT, &data, &size, error, sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_IO_ERROR);
    CHECK(error[0] != '\0');
    CHECK(data == NULL);
}

/*
 * A directory opens on POSIX and then fails on read. On Win32 it fails at
 * open. Both are I/O errors, and the message must say so.
 */
static void check_directory_input(const char *dir)
{
    unsigned char *data = NULL;
    size_t size = 0;
    char error[160] = "";
    enum openconf_platform_status status = openconf_platform_read_file(
        dir, TEST_LIMIT, &data, &size, error, sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_IO_ERROR);
    CHECK(error[0] != '\0');
    CHECK(data == NULL);
}

/*
 * A stream that is not closed keeps its descriptor (or, on Win32, its file
 * handle) open. Reading one file 2048 times exceeds the default POSIX soft
 * descriptor limit of 1024 if each read leaks. On Win32, remove() then fails
 * while the leaked handle is open.
 */
static void check_repeated_reads(const char *dir)
{
    char path[512];
    make_path(path, sizeof(path), dir, "repeat.bin");
    static const unsigned char text[] = "a=1\n";
    CHECK(write_bytes(path, text, sizeof(text) - 1u));

    int every_read_ok = 1;
    for (int i = 0; i < 2048 && every_read_ok; i++) {
        unsigned char *data = NULL;
        size_t size = 0;
        char error[160] = "";
        if (openconf_platform_read_file(path, TEST_LIMIT, &data, &size, error,
                                        sizeof(error)) !=
            OPENCONF_PLATFORM_OK) {
            every_read_ok = 0;
            break;
        }
        CHECK(size == sizeof(text) - 1u);
        openconf_platform_free(data);
    }
    CHECK(every_read_ok);
    CHECK(remove(path) == 0);
}

static void check_invalid_arguments(void)
{
    unsigned char *data = NULL;
    size_t size = 0;
    char error[160] = "";
    CHECK(openconf_platform_read_file(NULL, TEST_LIMIT, &data, &size, error,
                                      sizeof(error)) ==
          OPENCONF_PLATFORM_INVALID_ARGUMENT);
    CHECK(openconf_platform_read_file("x", TEST_LIMIT, NULL, &size, error,
                                      sizeof(error)) ==
          OPENCONF_PLATFORM_INVALID_ARGUMENT);
    CHECK(openconf_platform_read_file("x", TEST_LIMIT, &data, NULL, error,
                                      sizeof(error)) ==
          OPENCONF_PLATFORM_INVALID_ARGUMENT);
}

/*
 * The limit is exact: a file of exactly max bytes is read in full, and a file
 * of max + 1 bytes fails with TOO_LARGE, with no data and the message "input
 * too large". Zero and SIZE_MAX limits behave the same way.
 */
static void check_input_limit(const char *dir)
{
    char path[512];
    unsigned char bytes[101];
    unsigned char *data = NULL;
    size_t size = 0;
    char error[160] = "";
    enum openconf_platform_status status;

    for (size_t i = 0; i < sizeof(bytes); i++) {
        bytes[i] = pattern_byte(i);
    }

    make_path(path, sizeof(path), dir, "limit_100.bin");
    CHECK(write_bytes(path, bytes, 100u));
    status = openconf_platform_read_file(path, 100u, &data, &size, error,
                                         sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_OK);
    CHECK(size == 100u);
    if (status == OPENCONF_PLATFORM_OK && size == 100u) {
        CHECK(memcmp(data, bytes, 100u) == 0);
    }
    openconf_platform_free(data);
    data = NULL;
    remove(path);

    make_path(path, sizeof(path), dir, "limit_101.bin");
    CHECK(write_bytes(path, bytes, 101u));
    status = openconf_platform_read_file(path, 100u, &data, &size, error,
                                         sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_TOO_LARGE);
    CHECK(data == NULL);
    CHECK(strcmp(error, "input too large") == 0);
    remove(path);

    make_path(path, sizeof(path), dir, "limit_one.bin");
    CHECK(write_bytes(path, bytes, 1u));
    status = openconf_platform_read_file(path, 0u, &data, &size, error,
                                         sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_TOO_LARGE);
    CHECK(data == NULL);
    status = openconf_platform_read_file(path, SIZE_MAX, &data, &size, error,
                                         sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_OK);
    CHECK(size == 1u);
    openconf_platform_free(data);
    data = NULL;
    remove(path);

    make_path(path, sizeof(path), dir, "limit_empty.bin");
    CHECK(write_bytes(path, bytes, 0u));
    status = openconf_platform_read_file(path, 0u, &data, &size, error,
                                         sizeof(error));
    CHECK(status == OPENCONF_PLATFORM_OK);
    CHECK(size == 0u);
    openconf_platform_free(data);
    remove(path);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";

    check_empty_file(dir);
    check_sized_file(dir, 8191u);
    check_sized_file(dir, 8192u);
    check_sized_file(dir, 8193u);
    check_sized_file(dir, 20000u);
    check_crlf_and_eof_marker(dir);
    check_missing_file(dir);
    check_directory_input(dir);
    check_repeated_reads(dir);
    check_invalid_arguments();
    check_input_limit(dir);

    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    puts("all platform file tests passed");
    return 0;
}
