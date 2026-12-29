# Testing

This file lists every check in the project, the command that runs it, and what
it proves. Expected values come from docs/DESIGN.md, not from the current
output of the code.

## Test suites

| Target (Make) | CTest name | Source | What it covers |
| --- | --- | --- | --- |
| `test_openconf` | `openconf_unit` | `tests/test_openconf.c` | Diagnostic table (code, line and column for each error), accepted grammar edge cases, API argument handling, duplicate policies for lookup and iteration, lookup lifetime and ownership, hex escapes, and lookup keys at the stack buffer boundary. |
| `test_openconf_model` | `openconf_model` | `tests/test_openconf_model.c` | Seeded generated valid documents checked against a model. A mutation pass inserts a known fault and checks the reported line and column, which are computed separately from the parser. |
| `test_openconf_alloc` | `openconf_alloc` | `tests/test_openconf_alloc.c` | Allocation-failure sweep. Each allocation in openconf and in the openhash index is made to fail in turn. The test checks the error status and that nothing leaks. Also covers a long-key lookup and the entry-count limit. |
| `test_openconf_cli` | `openconf_cli` | `tests/test_openconf_cli.c` | `openconf-check` behavior through an in-memory I/O adapter: file and stdin inputs, duplicates, `--allow-duplicates`, `--help`, `--version`, usage errors, write and read failures, error order, escaped file names in diagnostics, and exit codes. Also runs the real platform readers on real files at a 64-byte limit: the exact limit and one byte over. |
| `test_openconf_display` | `openconf_display` | `tests/test_openconf_display.c` | File name display rules: plain names unchanged, quoting and escapes for controls, C1 controls, invalid UTF-8, leading quotes, truncation with the full length returned, and the streaming write path, which must produce the same bytes as the buffer formatter. |
| `test_openconf_platform` | `openconf_platform` | `tests/test_openconf_platform.c` | The platform adapter on real files in the scratch directory: empty, 8191, 8192, 8193 and 20000 byte files, CRLF and 0x1A kept exactly, a missing file, a directory, invalid arguments, 2048 repeated reads to catch leaked streams, and the input limit at its exact size, one byte over, zero and SIZE_MAX. |
| `openconf-check` (built executable) | `openconf_check_valid_fixture`, `openconf_check_invalid_fixture`, `openconf_check_missing_file`, `openconf_check_stdin_crlf` (all platforms); `openconf_check_devzero_file`, `openconf_check_devzero_stdin`, `openconf_check_fifo`, `openconf_check_full_stderr` (POSIX only) | `tests/cli_exit_check.cmake`, `tests/fifo_check.sh` | The built executable run through CTest: a valid fixture (exit 0), an invalid fixture (exit 1 and its diagnostic), a missing file (exit 2), and standard input with CRLF bytes (exit 0). On POSIX, `/dev/zero` as a file and as standard input must stop with `input too large` (exit 2), a FIFO holding an invalid line must be read and exit 1, and a failing standard error must raise a syntax error exit 1 to 2. CMake only. |
| `test_openconf_stress` | `openconf_stress` | `tests/stress_openconf.c` | Generated document of 100,000 entries under both policies. Only built with `OPENCONF_BUILD_STRESS` or `make stress`. |
| `fuzz_openconf` | not in CTest | `fuzz/fuzz_openconf.c` | libFuzzer harness. Checks that visited entries match lookups, that the two duplicate policies agree, and that malformed input leaves no leaks. Uses the corpus in `fuzz/corpus/`. |
| `bench_openconf` | `openconf_bench_smoke` | `bench/bench_openconf.c` | Benchmark runner. CTest runs it with one repetition to check that it runs. Only built with `OPENCONF_BUILD_BENCHMARKS`. |
| package consumers | not in CTest | `tests/package/` | C11 and C++11 programs built against the installed package. They check parse, get, entry count, error fields and destroy. |
| installed CLI smoke | not in CTest | `tests/fixtures/` | The installed `openconf-check --version`, a valid fixture (exit 0) and an invalid fixture (exit 1). |

The unit test includes a diagnostic table of exact code, line and column
expectations taken from the column rules in DESIGN.md. The table also contains
the line-ordering case, where a line 1 grammar error is reported before a NUL
byte later in the input. Each diagnostic input is copied into a heap block of
its exact length, so AddressSanitizer reports any read past the end.

## Platform coverage

`test_openconf_platform` and the four `openconf-check` cases without a device
or FIFO build on every operating system where CMake runs the test suite. They use only portable
C and the platform adapter that the executable uses. The directory case expects
an I/O error on every system: POSIX fails on read, and Win32 fails on open. The
repeated-read check fails on Windows if a stream is left open, because
`remove()` then fails.

## Make targets

Run from the project root. The Makefile expects openhash at `../openhash`
unless `OPENHASH_DIR` is set.

| Target | Purpose |
| --- | --- |
| `make all` | Build the library and the CLI. |
| `make test` | Build and run the six test binaries. |
| `make werror` | Clean build of everything with `-Werror`, then the tests. |
| `make sanitize` | Tests and a bounded stress run under AddressSanitizer and UndefinedBehaviorSanitizer. |
| `make memcheck` | Tests under Valgrind memcheck with leak checking. Needs `valgrind`. |
| `make stress` | Full 100,000-entry stress run. |
| `make fuzz` | libFuzzer run for `FUZZ_TIME` seconds (default 10). Needs Clang with libFuzzer. |
| `make bench` | Benchmarks with `BENCH_RUNS` repetitions (default 5). |
| `make format` | Apply `.clang-format` to the project sources. |
| `make format-check` | Fail if any project source differs from `clang-format` output. |
| `make tidy` | Run `clang-tidy` with the project configuration. |
| `make clean` | Remove build outputs. |

Variables: `CC`, `WERROR=1` (adds `-Werror`), `OPENHASH_DIR`, `FUZZ_CC`
(default `clang`), `FUZZ_TIME`, `BENCH_RUNS`, `STRESS_ARGS`.

The platform, CLI and display tests take a scratch directory as their first
argument. The Makefile passes `.`, and CTest passes the build directory, so
scratch files are never written to a system temporary directory.

## CMake options

| Option | Default | Meaning |
| --- | --- | --- |
| `OPENCONF_BUILD_TESTS` | see `CMakeLists.txt` | Unit, model, allocation, CLI and platform tests, and the CLI CTest cases. |
| `OPENCONF_BUILD_STRESS` | OFF | Stress test. |
| `OPENCONF_BUILD_BENCHMARKS` | OFF | Benchmark runner. |
| `OPENCONF_BUILD_FUZZER` | OFF | libFuzzer harness. Requires Clang. |
| `OPENCONF_WARNINGS_AS_ERRORS` | OFF | Adds `-Werror` (or `/WX` on MSVC). |
| `OPENCONF_FETCH_OPENHASH` | ON | Download openhash v2.0.0 when no installed openhash 2.0 package is found. |
| `OPENCONF_OPENHASH_SOURCE_DIR` | empty | Use a local openhash checkout for the source-based test hooks. |

The openhash source is needed by the allocation test and the fuzzer. Those
targets are built only when the source is present.

## Running the checks

Configure and run every CMake test:

```sh
cmake -S . -B build -DOPENCONF_BUILD_TESTS=ON -DOPENCONF_WARNINGS_AS_ERRORS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Run the Make checks with openhash at `../openhash`:

```sh
make werror OPENHASH_DIR=../openhash
make sanitize OPENHASH_DIR=../openhash
make memcheck OPENHASH_DIR=../openhash
make format-check tidy OPENHASH_DIR=../openhash
make fuzz OPENHASH_DIR=../openhash FUZZ_CC=clang FUZZ_TIME=10
```

`make memcheck` needs `valgrind`. `make fuzz` needs Clang with libFuzzer.
`make tidy` and `make format-check` need `clang-tidy` and `clang-format`.

## CI

`.github/workflows/ci.yml` runs these jobs:

- `build-and-test`: Ubuntu (GCC and Clang), macOS (Clang, `macos-15-intel`) and
  Windows (MSVC), Release, warnings as errors, with the stress and benchmark
  targets enabled, then CTest.
- `sanitizers`: Clang with AddressSanitizer and UndefinedBehaviorSanitizer, CTest.
- `coverage`: GCC with `gcov` reports for the library and for the allocation
  test build, uploaded as an artifact.
- `quality`: `make format-check`, `make tidy`, `make werror`.
- `fuzzing`: `make fuzz FUZZ_CC=clang FUZZ_TIME=60`.
- `package-consumer`: installs openhash and openconf to a prefix, builds the C
  and C++ consumers, and runs the CLI smoke test.
- `linux-32-bit`: `-m32` build and CTest.
