#ifdef NDEBUG
#undef NDEBUG
#endif /* NDEBUG */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openconf_cli.h"
#include "openconf_internal.h"

/*
 * CLI tests drive openconf_cli_main through in-memory input providers, so no
 * real input files are read. Standard output and standard error are captured
 * in two scratch files inside the directory passed on the command line
 * (default: the current directory). The files are removed after each run.
 */

static int failures;

#define CHECK(condition)                                               \
    do {                                                               \
        if (!(condition)) {                                            \
            fprintf(stderr, "check failed: %s at %s:%d\n", #condition, \
                    __FILE__, __LINE__);                               \
            failures++;                                                \
        }                                                              \
    } while (0)

struct fake_file {
    const char *name;
    const char *data;
    size_t size;
};

struct fake_fs {
    const struct fake_file *files;
    size_t file_count;
    int stdin_fails;
    const char *stdin_data;
    size_t stdin_size;
    size_t buffers_freed;
};

#define FILE_ENTRY(name, literal) { name, literal, sizeof(literal) - 1u }

static unsigned char *copy_bytes(const char *data, size_t size)
{
    unsigned char *copy = malloc(size + 1u);
    if (copy == NULL) {
        abort();
    }
    if (size > 0) {
        memcpy(copy, data, size);
    }
    return copy;
}

static void set_message(char *error, size_t error_size, const char *text)
{
    if (error != NULL && error_size > 0) {
        snprintf(error, error_size, "%s", text);
    }
}

static enum openconf_platform_status
fake_read_file(void *context, const char *path, size_t max_bytes,
               unsigned char **out_data, size_t *out_size, char *error,
               size_t error_size)
{
    struct fake_fs *fs = context;
    (void)max_bytes;
    for (size_t i = 0; i < fs->file_count; i++) {
        if (strcmp(fs->files[i].name, path) == 0) {
            *out_data = copy_bytes(fs->files[i].data, fs->files[i].size);
            *out_size = fs->files[i].size;
            return OPENCONF_PLATFORM_OK;
        }
    }
    set_message(error, error_size, "no such file");
    return OPENCONF_PLATFORM_IO_ERROR;
}

static enum openconf_platform_status
fake_read_stdin(void *context, size_t max_bytes, unsigned char **out_data,
                size_t *out_size, char *error, size_t error_size)
{
    struct fake_fs *fs = context;
    (void)max_bytes;
    if (fs->stdin_fails) {
        set_message(error, error_size, "stdin unavailable");
        return OPENCONF_PLATFORM_IO_ERROR;
    }
    *out_data = copy_bytes(fs->stdin_data, fs->stdin_size);
    *out_size = fs->stdin_size;
    return OPENCONF_PLATFORM_OK;
}

static void fake_free_buffer(void *context, void *buffer)
{
    struct fake_fs *fs = context;
    fs->buffers_freed++;
    free(buffer);
}

static int starts_with(const char *text, const char *prefix)
{
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static FILE *open_scratch(const char *dir, const char *name, const char *mode)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    return fopen(path, mode);
}

static void remove_scratch(const char *dir, const char *name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    remove(path);
}

/*
 * Copies everything written to a scratch stream into buffer. The buffer is
 * always terminated, even when the stream cannot be read back.
 */
static void read_scratch(FILE *stream, char *buffer, size_t size)
{
    size_t length = 0;
    buffer[0] = '\0';
    if (stream == NULL || fflush(stream) != 0 ||
        fseek(stream, 0L, SEEK_SET) != 0) {
        CHECK(0);
        return;
    }
    length = fread(buffer, 1u, size - 1u, stream);
    CHECK(!ferror(stream));
    buffer[length] = '\0';
}

/* Runs the CLI and captures its streams. Returns the exit status. */
static int run_cli(struct fake_fs *fs, const char *dir, int argc, char **argv,
                   char *out, size_t out_size, char *err, size_t err_size)
{
    FILE *out_stream = open_scratch(dir, "openconf_cli_out.tmp", "w+b");
    FILE *err_stream = open_scratch(dir, "openconf_cli_err.tmp", "w+b");
    CHECK(out_stream != NULL);
    CHECK(err_stream != NULL);

    struct openconf_cli_io io;
    io.context = fs;
    io.read_file = fake_read_file;
    io.read_stdin = fake_read_stdin;
    io.free_buffer = fake_free_buffer;
    io.max_input_bytes = OPENCONF_CLI_MAX_INPUT_BYTES;
    io.out = out_stream;
    io.err = err_stream;

    int status = -1;
    if (out_stream != NULL && err_stream != NULL) {
        status = openconf_cli_main(argc, argv, &io);
    }

    read_scratch(out_stream, out, out_size);
    read_scratch(err_stream, err, err_size);
    if (out_stream != NULL) {
        fclose(out_stream);
    }
    if (err_stream != NULL) {
        fclose(err_stream);
    }
    remove_scratch(dir, "openconf_cli_out.tmp");
    remove_scratch(dir, "openconf_cli_err.tmp");
    return status;
}

static const struct fake_file files[] = {
    FILE_ENTRY("good.ini", "[s]\nk = \"v\"\n"),
    FILE_ENTRY("good2.ini", "a=1\nb=2\n"),
    FILE_ENTRY("bad_key.ini", "=x\n"),
    FILE_ENTRY("bad_section.ini", "[]\n"),
    FILE_ENTRY("missing_equals.ini", "a=1\nkey\n"),
    FILE_ENTRY("control.ini", "a=\x01\n"),
    FILE_ENTRY("dup.ini", "k=1\nk=2\n"),
    FILE_ENTRY("empty.ini", ""),
};

static void test_argument_errors(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    char out[1024];
    char err[1024];

    char *no_args[] = { "openconf-check", NULL };
    int status =
        run_cli(&fs, dir, 1, no_args, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    /* The message and the full usage text, exactly as written to stderr. */
    CHECK(
        strcmp(err,
               "openconf-check: no input files\n"
               "Usage: openconf-check [--allow-duplicates] FILE [FILE...]\n"
               "\n"
               "Strictly parse and validate INI configuration files.\n"
               "Use - for standard input; it may appear at most once.\n"
               "\n"
               "Options:\n"
               "  --allow-duplicates  later duplicate keys replace earlier "
               "values\n"
               "  --help              print this help and exit\n"
               "  --version           print version information and exit\n") ==
        0);
    CHECK(out[0] == '\0');

    char *unknown[] = { "openconf-check", "--bogus", "good.ini", NULL };
    status = run_cli(&fs, dir, 3, unknown, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(starts_with(err, "openconf-check: unknown option\n"));

    char *two_stdin[] = { "openconf-check", "-", "-", NULL };
    status =
        run_cli(&fs, dir, 3, two_stdin, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(strstr(err, "standard input may appear at most once") != NULL);
}

static void test_help_and_version(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    char out[2048];
    char err[1024];

    char *version[] = { "openconf-check", "--version", NULL };
    int status =
        run_cli(&fs, dir, 2, version, out, sizeof(out), err, sizeof(err));
    CHECK(status == 0);
    CHECK(strcmp(out, "openconf 2.0.0\n") == 0);
    CHECK(err[0] == '\0');

    char *help[] = { "openconf-check", "--help", NULL };
    status = run_cli(&fs, dir, 2, help, out, sizeof(out), err, sizeof(err));
    CHECK(status == 0);
    CHECK(starts_with(out, "Usage: openconf-check [--allow-duplicates] "
                           "FILE [FILE...]\n"));
    CHECK(err[0] == '\0');

    /* Help and version are handled before any input is read. */
    char *help_with_missing[] = { "openconf-check", "missing.ini", "--help",
                                  NULL };
    status = run_cli(&fs, dir, 3, help_with_missing, out, sizeof(out), err,
                     sizeof(err));
    CHECK(status == 0);
    CHECK(err[0] == '\0');
}

static void test_files_and_exit_codes(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    char out[1024];
    char err[1024];

    char *valid[] = { "openconf-check", "good.ini", "good2.ini", NULL };
    int status =
        run_cli(&fs, dir, 3, valid, out, sizeof(out), err, sizeof(err));
    CHECK(status == 0);
    CHECK(out[0] == '\0' && err[0] == '\0');
    CHECK(fs.buffers_freed == 2);

    char *missing_equals[] = { "openconf-check", "missing_equals.ini", NULL };
    status = run_cli(&fs, dir, 2, missing_equals, out, sizeof(out), err,
                     sizeof(err));
    CHECK(status == 1);
    CHECK(strcmp(err, "missing_equals.ini:2:4: error: missing '='\n") == 0);
    CHECK(out[0] == '\0');

    /* Continue after an error and report in argument order. */
    char *mixed[] = { "openconf-check",  "bad_key.ini", "good.ini",
                      "bad_section.ini", "good2.ini",   NULL };
    status = run_cli(&fs, dir, 5, mixed, out, sizeof(out), err, sizeof(err));
    CHECK(status == 1);
    CHECK(strcmp(err, "bad_key.ini:1:1: error: invalid key\n"
                      "bad_section.ini:1:2: error: empty section name\n") == 0);

    char *control[] = { "openconf-check", "control.ini", NULL };
    status = run_cli(&fs, dir, 2, control, out, sizeof(out), err, sizeof(err));
    CHECK(status == 1);
    CHECK(strcmp(err, "control.ini:1:3: error: invalid byte 0x01\n") == 0);

    char *empty[] = { "openconf-check", "empty.ini", NULL };
    status = run_cli(&fs, dir, 2, empty, out, sizeof(out), err, sizeof(err));
    CHECK(status == 0);
    CHECK(err[0] == '\0');
}

static void test_missing_file_and_io_precedence(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    char out[1024];
    char err[1024];

    char *missing[] = { "openconf-check", "missing.ini", NULL };
    int status =
        run_cli(&fs, dir, 2, missing, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(strcmp(err, "missing.ini: error: no such file\n") == 0);

    /* I/O errors take precedence over parse errors in the exit status. */
    char *io_and_parse[] = { "openconf-check", "missing_equals.ini",
                             "missing.ini", "good.ini", NULL };
    status =
        run_cli(&fs, dir, 4, io_and_parse, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(strcmp(err, "missing_equals.ini:2:4: error: missing '='\n"
                      "missing.ini: error: no such file\n") == 0);
}

/*
 * A syntax error must never lower an I/O error's exit status of 2, whichever
 * input comes first.
 */
static void test_error_order_both_ways(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    char out[1024];
    char err[1024];

    char *io_then_parse[] = { "openconf-check", "missing.ini",
                              "missing_equals.ini", NULL };
    int status =
        run_cli(&fs, dir, 3, io_then_parse, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(strcmp(err, "missing.ini: error: no such file\n"
                      "missing_equals.ini:2:4: error: missing '='\n") == 0);

    char *parse_then_io[] = { "openconf-check", "missing_equals.ini",
                              "missing.ini", NULL };
    status =
        run_cli(&fs, dir, 3, parse_then_io, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(strcmp(err, "missing_equals.ini:2:4: error: missing '='\n"
                      "missing.ini: error: no such file\n") == 0);
}

/*
 * --help and --version write to standard output. A failed write must be
 * reported on standard error and must exit 2. The stream is opened read-only
 * so that every write fails on every platform.
 */
static void test_write_failures_exit_2(const char *dir)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/openconf_cli_ro.tmp", dir);
    FILE *creator = fopen(path, "wb");
    CHECK(creator != NULL);
    if (creator != NULL) {
        fclose(creator);
    }
    FILE *read_only = fopen(path, "rb");
    CHECK(read_only != NULL);
    FILE *err_stream = open_scratch(dir, "openconf_cli_err.tmp", "w+b");
    CHECK(err_stream != NULL);
    if (read_only == NULL || err_stream == NULL) {
        if (read_only != NULL) {
            fclose(read_only);
        }
        if (err_stream != NULL) {
            fclose(err_stream);
        }
        remove(path);
        return;
    }

    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    struct openconf_cli_io io;
    io.context = &fs;
    io.read_file = fake_read_file;
    io.read_stdin = fake_read_stdin;
    io.free_buffer = fake_free_buffer;
    io.max_input_bytes = OPENCONF_CLI_MAX_INPUT_BYTES;
    io.out = read_only;
    io.err = err_stream;

    char *version[] = { "openconf-check", "--version", NULL };
    CHECK(openconf_cli_main(2, version, &io) == 2);
    char err[256];
    read_scratch(err_stream, err, sizeof(err));
    CHECK(strcmp(err, "openconf-check: write error\n") == 0);

    CHECK(fseek(err_stream, 0L, SEEK_SET) == 0);
    char *help[] = { "openconf-check", "--help", NULL };
    CHECK(openconf_cli_main(2, help, &io) == 2);
    read_scratch(err_stream, err, sizeof(err));
    CHECK(strcmp(err, "openconf-check: write error\n") == 0);

    fclose(read_only);
    fclose(err_stream);
    remove(path);
    remove_scratch(dir, "openconf_cli_err.tmp");
}

/*
 * Fails for "bad.ini" with a message and for every other path with no message
 * at all. A reader that sets nothing must not inherit the previous message.
 */
static enum openconf_platform_status
fake_read_bad_or_silent(void *context, const char *path, size_t max_bytes,
                        unsigned char **out_data, size_t *out_size, char *error,
                        size_t error_size)
{
    (void)max_bytes;
    (void)context;
    (void)out_data;
    (void)out_size;
    if (strcmp(path, "bad.ini") == 0) {
        set_message(error, error_size, "bad disk");
    }
    return OPENCONF_PLATFORM_INVALID_ARGUMENT;
}

/* Each failed input reports its own message, or "read error" when it has none.
 */
static void test_read_error_is_per_input(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    FILE *out_stream = open_scratch(dir, "openconf_cli_out.tmp", "w+b");
    FILE *err_stream = open_scratch(dir, "openconf_cli_err.tmp", "w+b");
    CHECK(out_stream != NULL);
    CHECK(err_stream != NULL);
    if (out_stream == NULL || err_stream == NULL) {
        if (out_stream != NULL) {
            fclose(out_stream);
        }
        if (err_stream != NULL) {
            fclose(err_stream);
        }
        return;
    }

    struct openconf_cli_io io;
    io.context = &fs;
    io.read_file = fake_read_bad_or_silent;
    io.read_stdin = fake_read_stdin;
    io.free_buffer = fake_free_buffer;
    io.max_input_bytes = OPENCONF_CLI_MAX_INPUT_BYTES;
    io.out = out_stream;
    io.err = err_stream;

    char *argv_list[] = { "openconf-check", "silent.ini", "bad.ini",
                          "silent2.ini", NULL };
    int status = openconf_cli_main(4, argv_list, &io);
    char err[512];
    read_scratch(err_stream, err, sizeof(err));
    CHECK(status == 2);
    CHECK(strcmp(err, "silent.ini: error: read error\n"
                      "bad.ini: error: bad disk\n"
                      "silent2.ini: error: read error\n") == 0);

    fclose(out_stream);
    fclose(err_stream);
    remove_scratch(dir, "openconf_cli_out.tmp");
    remove_scratch(dir, "openconf_cli_err.tmp");
}

/*
 * File names come from the command line and can hold anything. Each name here
 * is missing, so the CLI prints a read error with it. The expected text is the
 * escaped form from the display rules: a newline cannot start a new line, and
 * an escape byte cannot reach the terminal.
 */
static void test_display_names_are_escaped(const char *dir)
{
    struct fake_fs fs = { files, 0, 0, "", 0, 0 };
    char out[512];
    char err[1024];
    char *argv_list[] = { "openconf-check",
                          "ok.ini\n[x]",
                          "\"quoted.ini",
                          "C:\\dir\\f.ini",
                          "bad\x1b[2Kname",
                          "tab\tname",
                          NULL };
    int status =
        run_cli(&fs, dir, 6, argv_list, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(strcmp(err, "\"ok.ini\\n[x]\": error: no such file\n"
                      "\"\\\"quoted.ini\": error: no such file\n"
                      "C:\\dir\\f.ini: error: no such file\n"
                      "\"bad\\x1B[2Kname\": error: no such file\n"
                      "\"tab\\tname\": error: no such file\n") == 0);
}

/* The syntax-error diagnostic prints the escaped name too. */
static void test_syntax_error_name_is_escaped(const char *dir)
{
    static const struct fake_file odd_files[] = { FILE_ENTRY("x\ny.ini",
                                                             "bad\n") };
    struct fake_fs fs = { odd_files, 1, 0, "", 0, 0 };
    char out[256];
    char err[256];
    char *argv_list[] = { "openconf-check", "x\ny.ini", NULL };
    int status =
        run_cli(&fs, dir, 2, argv_list, out, sizeof(out), err, sizeof(err));
    CHECK(status == 1);
    CHECK(strcmp(err, "\"x\\ny.ini\":1:4: error: missing '='\n") == 0);
}

/* The real platform readers, used only by the input limit test. */
static enum openconf_platform_status
real_read_file(void *context, const char *path, size_t max_bytes,
               unsigned char **out_data, size_t *out_size, char *error,
               size_t error_size)
{
    (void)context;
    return openconf_platform_read_file(path, max_bytes, out_data, out_size,
                                       error, error_size);
}

static enum openconf_platform_status
real_read_stdin(void *context, size_t max_bytes, unsigned char **out_data,
                size_t *out_size, char *error, size_t error_size)
{
    (void)context;
    return openconf_platform_read_stdin(max_bytes, out_data, out_size, error,
                                        error_size);
}

static void real_free_buffer(void *context, void *buffer)
{
    (void)context;
    openconf_platform_free(buffer);
}

/* Runs the CLI over real files with the given input limit; returns the status.
 */
static int run_real_cli(const char *dir, int argc, char **argv,
                        size_t max_bytes, char *err, size_t err_size)
{
    FILE *out_stream = open_scratch(dir, "openconf_limit_out.tmp", "w+b");
    FILE *err_stream = open_scratch(dir, "openconf_limit_err.tmp", "w+b");
    CHECK(out_stream != NULL);
    CHECK(err_stream != NULL);
    if (out_stream == NULL || err_stream == NULL) {
        if (out_stream != NULL) {
            fclose(out_stream);
        }
        if (err_stream != NULL) {
            fclose(err_stream);
        }
        err[0] = '\0';
        return -1;
    }

    struct openconf_cli_io io;
    io.context = NULL;
    io.read_file = real_read_file;
    io.read_stdin = real_read_stdin;
    io.free_buffer = real_free_buffer;
    io.max_input_bytes = max_bytes;
    io.out = out_stream;
    io.err = err_stream;
    int status = openconf_cli_main(argc, argv, &io);

    read_scratch(err_stream, err, err_size);
    fclose(out_stream);
    fclose(err_stream);
    remove_scratch(dir, "openconf_limit_out.tmp");
    remove_scratch(dir, "openconf_limit_err.tmp");
    return status;
}

static int write_limit_file(const char *path, const unsigned char *data,
                            size_t size)
{
    FILE *stream = fopen(path, "wb");
    if (stream == NULL) {
        return 0;
    }
    size_t written = fwrite(data, 1u, size, stream);
    int closed = fclose(stream);
    return written == size && closed == 0;
}

/* Copies n bytes of text into dst. The terminator is not copied. */
static void copy_text(unsigned char *dst, const char *text, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        dst[i] = (unsigned char)text[i];
    }
}

/*
 * The limit is enforced by the real platform reader, so this test uses real
 * files and a 64-byte limit to keep the sizes small. The exact-size file ends
 * in an invalid line, so it fails to parse only if every byte was read. The
 * one-byte-over file must fail with "input too large" and no parse output.
 */
static void test_input_limit_with_real_files(const char *dir)
{
    char exact_path[512];
    char over_path[512];
    snprintf(exact_path, sizeof(exact_path), "%s/limit_exact.ini", dir);
    snprintf(over_path, sizeof(over_path), "%s/limit_over.ini", dir);

    /* "k = v" line, 54 blank lines, then "bad": 6 + 54 + 4 = 64 bytes. */
    unsigned char exact[64];
    memset(exact, '\n', sizeof(exact));
    copy_text(exact, "k = v\n", 6u);
    copy_text(exact + 60, "bad\n", 4u);

    unsigned char over[65];
    memset(over, '\n', sizeof(over));
    copy_text(over, "k = v\n", 6u);
    copy_text(over + 60, "bad\n", 4u);

    CHECK(write_limit_file(exact_path, exact, sizeof(exact)));
    CHECK(write_limit_file(over_path, over, sizeof(over)));

    char err[512];
    char expected[600];
    char *exact_argv[] = { "openconf-check", exact_path, NULL };
    int status = run_real_cli(dir, 2, exact_argv, 64u, err, sizeof(err));
    CHECK(status == 1);
    snprintf(expected, sizeof(expected), "%s:56:4: error: missing '='\n",
             exact_path);
    CHECK(strcmp(err, expected) == 0);

    char *over_argv[] = { "openconf-check", over_path, NULL };
    status = run_real_cli(dir, 2, over_argv, 64u, err, sizeof(err));
    CHECK(status == 2);
    snprintf(expected, sizeof(expected), "%s: error: input too large\n",
             over_path);
    CHECK(strcmp(err, expected) == 0);

    remove(exact_path);
    remove(over_path);
}

/*
 * A parse that runs out of memory is a resource failure, not a syntax error.
 * It must exit 2 with the status text, and the files after it must still be
 * checked. The first allocation made by openconf_parse fails once, through the
 * test hook, which only the test build of the parser provides.
 */
static void test_parse_out_of_memory_exits_2(const char *dir)
{
    char oom_path[512];
    char good_path[512];
    char bad_path[512];
    char expected[1200];
    snprintf(oom_path, sizeof(oom_path), "%s/oom_first.ini", dir);
    snprintf(good_path, sizeof(good_path), "%s/oom_valid.ini", dir);
    snprintf(bad_path, sizeof(bad_path), "%s/oom_bad.ini", dir);

    const unsigned char valid[] = "k = v\n";
    const unsigned char bad[] = "bad\n";
    CHECK(write_limit_file(oom_path, valid, sizeof(valid) - 1u));
    CHECK(write_limit_file(good_path, valid, sizeof(valid) - 1u));
    CHECK(write_limit_file(bad_path, bad, sizeof(bad) - 1u));

    openconf_test_fail_allocation_after(0u);
    char *argv_list[] = { "openconf-check", oom_path, good_path, bad_path,
                          NULL };
    char err[1200];
    int status = run_real_cli(dir, 4, argv_list, OPENCONF_CLI_MAX_INPUT_BYTES,
                              err, sizeof(err));
    openconf_test_allow_all_allocations();

    CHECK(status == 2);
    snprintf(expected, sizeof(expected),
             "%s: error: out of memory\n%s:1:4: error: missing '='\n", oom_path,
             bad_path);
    CHECK(strcmp(err, expected) == 0);

    remove(oom_path);
    remove(good_path);
    remove(bad_path);
}

/*
 * Fails for "leaky.ini" only after storing data, which no reader should do.
 * The CLI must free that data anyway, so the freed count includes it.
 */
static enum openconf_platform_status
fake_read_sets_then_fails(void *context, const char *path, size_t max_bytes,
                          unsigned char **out_data, size_t *out_size,
                          char *error, size_t error_size)
{
    if (strcmp(path, "leaky.ini") == 0) {
        *out_data = copy_bytes("x", 1u);
        *out_size = 1u;
        set_message(error, error_size, "failed after storing data");
        return OPENCONF_PLATFORM_IO_ERROR;
    }
    return fake_read_file(context, path, max_bytes, out_data, out_size, error,
                          error_size);
}

static void test_reader_failure_frees_stored_data(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    char out[1024];
    char err[512];
    FILE *out_stream = open_scratch(dir, "openconf_cli_out.tmp", "w+b");
    FILE *err_stream = open_scratch(dir, "openconf_cli_err.tmp", "w+b");
    CHECK(out_stream != NULL);
    CHECK(err_stream != NULL);
    if (out_stream == NULL || err_stream == NULL) {
        if (out_stream != NULL) {
            fclose(out_stream);
        }
        if (err_stream != NULL) {
            fclose(err_stream);
        }
        return;
    }

    struct openconf_cli_io io;
    io.context = &fs;
    io.read_file = fake_read_sets_then_fails;
    io.read_stdin = fake_read_stdin;
    io.free_buffer = fake_free_buffer;
    io.max_input_bytes = OPENCONF_CLI_MAX_INPUT_BYTES;
    io.out = out_stream;
    io.err = err_stream;

    char *argv_list[] = { "openconf-check", "leaky.ini", "good.ini", NULL };
    int status = openconf_cli_main(3, argv_list, &io);
    read_scratch(out_stream, out, sizeof(out));
    read_scratch(err_stream, err, sizeof(err));
    fclose(out_stream);
    fclose(err_stream);
    remove_scratch(dir, "openconf_cli_out.tmp");
    remove_scratch(dir, "openconf_cli_err.tmp");

    CHECK(status == 2);
    CHECK(out[0] == '\0');
    CHECK(strcmp(err, "leaky.ini: error: failed after storing data\n") == 0);
    /* The failed reader's buffer and the one stored for good.ini. */
    CHECK(fs.buffers_freed == 2);
}

static void test_stdin(const char *dir)
{
    struct fake_fs fs = { files, sizeof(files) / sizeof(files[0]),
                          0,     "k = v\n",
                          6,     0 };
    char out[1024];
    char err[1024];

    char *stdin_valid[] = { "openconf-check", "-", NULL };
    int status =
        run_cli(&fs, dir, 2, stdin_valid, out, sizeof(out), err, sizeof(err));
    CHECK(status == 0);
    CHECK(err[0] == '\0');

    fs.stdin_data = "k v\n";
    fs.stdin_size = 4;
    status =
        run_cli(&fs, dir, 2, stdin_valid, out, sizeof(out), err, sizeof(err));
    CHECK(status == 1);
    CHECK(strcmp(err, "<stdin>:1:3: error: missing '='\n") == 0);

    fs.stdin_fails = 1;
    status =
        run_cli(&fs, dir, 2, stdin_valid, out, sizeof(out), err, sizeof(err));
    CHECK(status == 2);
    CHECK(strcmp(err, "<stdin>: error: stdin unavailable\n") == 0);
    fs.stdin_fails = 0;

    char *mixed_stdin[] = { "openconf-check", "good.ini", "-", "dup.ini",
                            NULL };
    fs.stdin_data = "x=1\n";
    fs.stdin_size = 4;
    status =
        run_cli(&fs, dir, 4, mixed_stdin, out, sizeof(out), err, sizeof(err));
    CHECK(status == 1);
    CHECK(strcmp(err, "dup.ini:2:1: error: duplicate key\n") == 0);
}

static void test_allow_duplicates(const char *dir)
{
    struct fake_fs fs = {
        files, sizeof(files) / sizeof(files[0]), 0, "", 0, 0
    };
    char out[1024];
    char err[1024];

    char *dup_default[] = { "openconf-check", "dup.ini", NULL };
    int status =
        run_cli(&fs, dir, 2, dup_default, out, sizeof(out), err, sizeof(err));
    CHECK(status == 1);
    CHECK(strcmp(err, "dup.ini:2:1: error: duplicate key\n") == 0);

    char *dup_allowed[] = { "openconf-check", "--allow-duplicates", "dup.ini",
                            NULL };
    status =
        run_cli(&fs, dir, 3, dup_allowed, out, sizeof(out), err, sizeof(err));
    CHECK(status == 0);
    CHECK(err[0] == '\0');
}

int main(int argc, char **argv)
{
    const char *dir = ".";
    if (argc > 2) {
        fprintf(stderr, "usage: %s [scratch-dir]\n", argv[0]);
        return 1;
    }
    if (argc == 2) {
        dir = argv[1];
    }

    test_argument_errors(dir);
    test_help_and_version(dir);
    test_files_and_exit_codes(dir);
    test_missing_file_and_io_precedence(dir);
    test_error_order_both_ways(dir);
    test_write_failures_exit_2(dir);
    test_read_error_is_per_input(dir);
    test_reader_failure_frees_stored_data(dir);
    test_display_names_are_escaped(dir);
    test_syntax_error_name_is_escaped(dir);
    test_input_limit_with_real_files(dir);
    test_parse_out_of_memory_exits_2(dir);
    test_stdin(dir);
    test_allow_duplicates(dir);

    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    puts("all CLI tests passed");
    return 0;
}
