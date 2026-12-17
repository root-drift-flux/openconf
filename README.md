# openconf

openconf is a strict INI configuration parser written in C11. It parses a byte
buffer into an immutable document, answers lookups by section and key, and
reports the first syntax error with an exact line and column. The project also
ships `openconf-check`, a command line validator.

Lookups use an index built with [openhash](https://github.com/root-drift-flux/openhash)
v2.0.0.

## Quick start

```c
#include <stdio.h>
#include <openconf.h>

int main(void)
{
    static const char text[] = "[server]\nhost = example.test\nport = 8080\n";
    struct openconf_document *doc = NULL;
    struct openconf_error err;

    enum openconf_status status =
        openconf_parse(text, sizeof(text) - 1u, NULL, &doc, &err);
    if (status != OC_OK) {
        fprintf(stderr, "%zu:%zu: %s\n", err.line, err.column, err.message);
        return 1;
    }

    const char *host = NULL;
    if (openconf_get(doc, "server", "host", &host) == OC_OK) {
        printf("host = %s\n", host);
    }

    openconf_destroy(doc);
    return 0;
}
```

`openconf_parse` takes an explicit byte pointer and length. The input does not
need to be NUL-terminated and is never modified. Values returned by
`openconf_get` point into the document and stay valid until
`openconf_destroy` is called. They never point into the caller's input.

Passing `NULL` as the output document validates input without keeping a
document. The error is still reported through `out_error`.

## Public API

| Function | Purpose |
| --- | --- |
| `openconf_parse` | Parse a byte buffer. Optional `struct openconf_options` select the duplicate policy. |
| `openconf_get` | Look up a value by section and key. A `NULL` section means the global section. |
| `openconf_entry_count` | Number of effective entries in the document. |
| `openconf_foreach` | Visit every effective entry in document order. The global section is `""`. |
| `openconf_destroy` | Free a document. Accepts `NULL`. |
| `openconf_status_string`, `openconf_error_code_string` | Human-readable names for status and error codes. |

The complete grammar, the column rules and the ownership model are described
in [docs/DESIGN.md](docs/DESIGN.md).

## Duplicate keys

- Default policy (`OPENCONF_DUPLICATES_ERROR`): a key that appears twice in
  the same section is a `OC_DUPLICATE_KEY` error at the position of the second
  key.
- `OPENCONF_DUPLICATES_LAST_WINS`: the later value replaces the earlier one for
  both lookup and iteration. The entry stays a single effective key.
- Keys in different sections never conflict.

## openconf-check

```text
Usage: openconf-check [--allow-duplicates] FILE [FILE...]
```

- `-` reads standard input. It may appear at most once.
- A file name in a diagnostic is printed unchanged when it is plain: not
  empty, not starting with `"`, and containing no ASCII control byte, no
  UTF-8 encoded C1 control (`C2 80` to `C2 9F`), and no byte outside valid
  UTF-8. Any other name is printed in double quotes with escapes: `\"`, `\\`,
  `\n`, `\r`, `\t`, and `\xHH` (two uppercase hex digits) for every other
  control byte, C1 control, Unicode bidi control (U+061C, U+200E, U+200F,
  U+202A to U+202E, U+2066 to U+2069) or invalid UTF-8 byte. A backslash is
  doubled only inside quotes, so a plain Windows path is printed as it was given.
- A file whose name starts with `-` must be passed as `./-name`. The `--`
  end-of-options marker is not supported: any argument that starts with `-`,
  other than a lone `-`, is treated as an option and is a usage error.
- Files are checked in argument order. Checking continues after a file has
  errors.
- A valid input prints nothing and exits 0.
- A syntax or duplicate error prints `FILE:LINE:COLUMN: error: message` to
  stderr. Standard input is named `<stdin>`.
- An I/O or allocation failure prints `FILE: error: message` to stderr.
- `--allow-duplicates` selects the `LAST_WINS` policy.
- `--help` prints usage and exits 0. `--version` prints `openconf 2.0.1` and
  exits 0.

Exit codes:

| Code | Meaning |
| --- | --- |
| 0 | Every input parsed successfully. |
| 1 | At least one input has a syntax or duplicate error, and no input had an I/O error. |
| 2 | An I/O, allocation, input size or usage error occurred. This takes precedence over exit 1. |

Each input, whether a file or standard input, may be at most 64 MiB
(67,108,864 bytes). A larger input prints `FILE: error: input too large` (or
`<stdin>: error: input too large`) and exits 2. The limit counts the bytes
read, so it also applies to FIFOs and devices. The library API has no limit:
callers must bound the size of the input they pass to `openconf_parse`. An
allocation failure exits 2.

Example:

```text
$ openconf-check tests/fixtures/invalid.ini
tests/fixtures/invalid.ini:3:5: error: missing '='
$ echo $?
1
```

## Building

Requirements: CMake 3.16 or later and a C11 compiler. The installed-package
consumer under `tests/package` also needs a C++11 compiler, and it is built
separately against the install prefix.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DOPENCONF_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

openhash is resolved in this order:

1. An installed openhash 2.0 CMake package. An installed openhash older than 2.0
   stops the configure step with an error, and is not used.
2. A FetchContent download of openhash `v2.0.0` (commit
   `c32b406df1c8fab1274245721da24e14bbd5826c`) when
   `OPENCONF_FETCH_OPENHASH=ON` (the default). Set
   `OPENCONF_OPENHASH_SOURCE_DIR` or `FETCHCONTENT_SOURCE_DIR_OPENHASH` to use a
   local checkout instead.

The allocation-failure test compiles the openhash source with its test hooks,
so it needs the openhash source tree. Without it, that test target fails the
configure step.

Install:

```sh
cmake --install build --prefix <install-dir>
```

This installs the `openconf` library, the `openconf::openconf` target
configuration, the public header and the `openconf-check` binary.

The Makefile is the Unix development path for the sanitizer, Valgrind, fuzzing
and lint targets. Its targets are listed in [docs/TESTING.md](docs/TESTING.md).

## Platform support

The CI workflow (`.github/workflows/ci.yml`) builds and runs CTest in Release
with warnings as errors on these systems:

| Runner | Compiler |
| --- | --- |
| `ubuntu-latest` | GCC and Clang |
| `macos-15-intel` | Clang |
| `windows-latest` | MSVC |

A 32-bit Linux job (`-m32`, GCC) and a sanitizer job (Clang, AddressSanitizer
and UndefinedBehaviorSanitizer) also run CTest. Format, tidy, fuzzing and
package-consumer jobs are listed in [docs/TESTING.md](docs/TESTING.md).

Platform adapters:

- `src/platform_posix.c` is used on Unix-like systems.
- `src/platform_win32.c` is used on Windows. It switches standard input to
  binary mode.
- `src/platform_stdio.c` is shared by both and reads files in binary mode.

CMake selects the adapter by platform. The Makefile builds the POSIX adapter
only.

On Windows, file names are passed to the C library unchanged and are
interpreted in the active code page. A name that cannot be represented in the
active code page cannot be given on the command line.

## Needs improvement

- Diagnostics ignore failed writes to stderr; exit codes are already nonzero when diagnostics are produced.
- A file opened through a FIFO blocks until a writer connects, like `cat`. The input limit applies after reading starts.
- If allocating the display buffer fails, the CLI prints `<name not shown>` instead of the escaped file name.
- Benchmark and stress growth loops rely on bounded constants and have no `SIZE_MAX / 2` guards; those unreachable paths are not tested.
- Bidi controls are escaped, but other Unicode format characters that could affect display, such as zero-width characters, still print unchanged.

## Documentation

- [docs/DESIGN.md](docs/DESIGN.md): grammar, diagnostics, duplicate policy,
  ownership and exit codes.
- [docs/TESTING.md](docs/TESTING.md): test suites, sanitizers, fuzzing and lint.
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md): measured parse and lookup numbers.

## License

openconf is released into the public domain under the Unlicense. See
[LICENSE](LICENSE).
