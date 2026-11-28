#include "openconf_cli.h"

static enum openconf_platform_status cli_read_file(void *context, const char *path,
                                              size_t max_bytes,
                                              unsigned char **out_data,
                                              size_t *out_size, char *error,
                                              size_t error_size)
{
    (void)context;
    return openconf_platform_read_file(path, max_bytes, out_data, out_size,
                                       error, error_size);
}

static enum openconf_platform_status cli_read_stdin(void *context, size_t max_bytes,
                                               unsigned char **out_data,
                                               size_t *out_size, char *error,
                                               size_t error_size)
{
    (void)context;
    return openconf_platform_read_stdin(max_bytes, out_data, out_size, error,
                                        error_size);
}

static void cli_free_buffer(void *context, void *buffer)
{
    (void)context;
    openconf_platform_free(buffer);
}

int main(int argc, char **argv)
{
    struct openconf_cli_io io;
    io.context = NULL;
    io.read_file = cli_read_file;
    io.read_stdin = cli_read_stdin;
    io.free_buffer = cli_free_buffer;
    io.max_input_bytes = OPENCONF_CLI_MAX_INPUT_BYTES;
    io.out = stdout;
    io.err = stderr;

    return openconf_cli_main(argc, argv, &io);
}
