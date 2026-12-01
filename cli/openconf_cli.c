#include <stdlib.h>
#include <string.h>

#include "openconf_cli.h"
#include "openconf_display.h"

#include "openconf.h"

static const char cli_usage_text[] =
    "Usage: openconf-check [--allow-duplicates] FILE [FILE...]\n"
    "\n"
    "Strictly parse and validate INI configuration files.\n"
    "Use - for standard input; it may appear at most once.\n"
    "\n"
    "Options:\n"
    "  --allow-duplicates  later duplicate keys replace earlier values\n"
    "  --help              print this help and exit\n"
    "  --version           print version information and exit\n";

static int cli_write_text(FILE *stream, const char *text)
{
    if (fputs(text, stream) == EOF || fflush(stream) == EOF) {
        return -1;
    }
    return 0;
}

int openconf_cli_print_usage(FILE *stream)
{
    if (stream == NULL) {
        return 0;
    }
    return cli_write_text(stream, cli_usage_text);
}

static int cli_write_failed(const struct openconf_cli_io *io)
{
    if (io->err != NULL) {
        fputs("openconf-check: write error\n", io->err);
    }
    return 2;
}

/* Writes a file name for a diagnostic, escaped as openconf_display.h describes.
 */
static void cli_write_name(FILE *stream, const char *name)
{
    size_t length = openconf_display_name_format(name, NULL, 0u);
    char *text = malloc(length + 1u);
    if (text == NULL) {
        fputs("<name not shown>", stream);
        return;
    }
    openconf_display_name_format(name, text, length + 1u);
    fputs(text, stream);
    free(text);
}

static void cli_usage_error(const struct openconf_cli_io *io,
                            const char *message)
{
    if (io->err != NULL) {
        fprintf(io->err, "openconf-check: %s\n", message);
        /* The exit status is already 2, so a failed write changes nothing. */
        openconf_cli_print_usage(io->err);
    }
}

int openconf_cli_main(int argc, char **argv, const struct openconf_cli_io *io)
{
    if (io == NULL) {
        return 2;
    }
    if (argc < 0 || argv == NULL) {
        cli_usage_error(io, "invalid argument list");
        return 2;
    }

    int help_requested = 0;
    int version_requested = 0;
    int allow_duplicates = 0;
    int stdin_count = 0;
    int file_count = 0;
    const char *error_message = NULL;

    for (int i = 1; i < argc; i++) {
        const char *argument = argv[i];
        if (strcmp(argument, "--help") == 0) {
            help_requested = 1;
        } else if (strcmp(argument, "--version") == 0) {
            version_requested = 1;
        } else if (strcmp(argument, "--allow-duplicates") == 0) {
            allow_duplicates = 1;
        } else if (argument[0] == '-' && argument[1] != '\0') {
            error_message = "unknown option";
            break;
        } else {
            if (argument[0] == '-' && argument[1] == '\0') {
                stdin_count++;
            }
            file_count++;
        }
    }

    if (error_message != NULL) {
        cli_usage_error(io, error_message);
        return 2;
    }
    if (help_requested) {
        if (openconf_cli_print_usage(io->out) != 0) {
            return cli_write_failed(io);
        }
        return 0;
    }
    if (version_requested) {
        if (io->out != NULL &&
            cli_write_text(io->out, "openconf 2.0.0\n") != 0) {
            return cli_write_failed(io);
        }
        return 0;
    }
    if (stdin_count > 1) {
        cli_usage_error(io, "standard input may appear at most once");
        return 2;
    }
    if (file_count == 0) {
        cli_usage_error(io, "no input files");
        return 2;
    }

    struct openconf_options options;
    options.duplicate_policy = allow_duplicates ? OPENCONF_DUPLICATES_LAST_WINS
                                                : OPENCONF_DUPLICATES_ERROR;

    int exit_status = 0;
    char read_error[160];
    unsigned char *data = NULL;
    size_t size = 0;

    for (int i = 1; i < argc; i++) {
        const char *argument = argv[i];
        if (strcmp(argument, "--help") == 0 ||
            strcmp(argument, "--version") == 0 ||
            strcmp(argument, "--allow-duplicates") == 0) {
            continue;
        }
        if (argument[0] == '-' && argument[1] != '\0') {
            continue;
        }

        const char *display_name = argument;
        enum openconf_platform_status read_status;
        /* A reader may fail without setting a message; clear the last one. */
        read_error[0] = '\0';

        if (argument[0] == '-' && argument[1] == '\0') {
            display_name = "<stdin>";
            read_status =
                io->read_stdin(io->context, io->max_input_bytes, &data, &size,
                               read_error, sizeof(read_error));
        } else {
            read_status =
                io->read_file(io->context, argument, io->max_input_bytes, &data,
                              &size, read_error, sizeof(read_error));
        }

        if (read_status != OPENCONF_PLATFORM_OK) {
            if (io->err != NULL) {
                cli_write_name(io->err, display_name);
                fprintf(io->err, ": error: %s\n",
                        read_error[0] != '\0' ? read_error : "read error");
            }
            if (exit_status < 2) {
                exit_status = 2;
            }
            /*
             * Free whatever the reader stored before failing, so a reader that
             * breaks the contract cannot leak or leave a stale pointer for the
             * next input.
             */
            if (data != NULL) {
                io->free_buffer(io->context, data);
                data = NULL;
                size = 0;
            }
            continue;
        }

        struct openconf_document *document = NULL;
        struct openconf_error parse_error;
        memset(&parse_error, 0, sizeof(parse_error));
        enum openconf_status parse_status = openconf_parse(
            (const char *)data, size, &options, &document, &parse_error);

        if (parse_status == OC_OK) {
            openconf_destroy(document);
        } else if (parse_status == OC_SYNTAX_ERROR ||
                   parse_status == OC_DUPLICATE_KEY) {
            if (io->err != NULL) {
                cli_write_name(io->err, display_name);
                fprintf(io->err, ":%zu:%zu: error: %s\n", parse_error.line,
                        parse_error.column, parse_error.message);
            }
            if (exit_status < 1) {
                exit_status = 1;
            }
        } else {
            const char *message;
            if (parse_status == OC_OUT_OF_MEMORY &&
                parse_error.message[0] != '\0') {
                message = parse_error.message;
            } else {
                message = openconf_status_string(parse_status);
            }
            if (io->err != NULL) {
                cli_write_name(io->err, display_name);
                fprintf(io->err, ": error: %s\n", message);
            }
            if (exit_status < 2) {
                exit_status = 2;
            }
        }

        io->free_buffer(io->context, data);
        data = NULL;
        size = 0;
    }

    return exit_status;
}
