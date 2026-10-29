# Testing

This file lists every check in the project, the command that runs it, and what
it proves. Expected values come from docs/DESIGN.md, not from the
current output of the code.

## Test suites

| Target (Make) | CTest name | Source | What it covers |
| --- | --- | --- | --- |
| `test_openconf` | `openconf_unit` | `tests/test_openconf.c` | Diagnostic table (code, line and column for each error), accepted grammar edge cases, API argument handling, duplicate policies for lookup and iteration, lookup lifetime and ownership. |
| `test_openconf_model` | `openconf_model` | `tests/test_openconf_model.c` | Seeded generated valid documents checked against a model. A mutation pass inserts a known fault and checks the reported line and column, which are computed separately from the parser. |
| `test_openconf_alloc` | `openconf_alloc` | `tests/test_openconf_alloc.c` | Allocation-failure sweep. Each allocation in openconf and in the openhash index is made to fail in turn. The test checks the error status and that nothing leaks. Also covers a long-key lookup and the entry-count limit. |
| `test_openconf_cli` | `openconf_cli` | `tests/test_openconf_cli.c` | `openconf-check` behavior through an in-memory I/O adapter: file and stdin inputs, duplicates, `--allow-duplicates`, `--help`, `--version`, usage errors, read failures, and exit codes. |
| `test_openconf_stress` | `openconf_stress` | `tests/stress_openconf.c` | Generated document of 100,000 entries under both policies. Only built with `OPENCONF_BUILD_STRESS` or `make stress`. |
| `fuzz_openconf` | not in CTest | `fuzz/fuzz_openconf.c` | libFuzzer harness. Checks that visited entries match lookups, that the two duplicate policies agree, and that malformed input leaves no leaks. Uses the corpus in `fuzz/corpus/`. |
| `bench_openconf` | `openconf_bench_smoke` | `bench/bench_openconf.c` | Benchmark runner. CTest runs it with one repetition to check that it runs. |
| package consumers | not in CTest | `tests/package/` | C11 and C++11 programs built against the installed package. They check parse, get, entry count, error fields and destroy. |
| CLI install smoke | not in CTest | `tests/fixtures/` | The installed `openconf-check --version`, a valid fixture (exit 0) and an invalid fixture (exit 1, `invalid.ini:3:5: error: missing '='`). |

The unit test includes a diagnostic table of exact code, line and column
expectations taken from the column rules in DESIGN.md. The table also contains
the line-ordering case, where a line 1 grammar error is reported before a NUL
byte later in the input.

## Make targets

Run from the project root. The Makefile expects openhash at `../openhash`
unless `OPENHASH_DIR` is set.

| Target | Purpose |
| --- | --- |
| `make all` | Build the library and the CLI. |
| `make test` | Build and run the four test binaries. |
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

## CMake options

| Option | Default | Meaning |
| --- | --- | --- |
| `OPENCONF_BUILD_TESTS` | see `CMakeLists.txt` | Unit, model, allocation and CLI tests. |
| `OPENCONF_BUILD_STRESS` | OFF | Stress test. |
| `OPENCONF_BUILD_BENCHMARKS` | OFF | Benchmark runner. |
| `OPENCONF_BUILD_FUZZER` | OFF | libFuzzer harness. Requires Clang. |
| `OPENCONF_WARNINGS_AS_ERRORS` | OFF | Adds `-Werror` (or `/WX` on MSVC). |
| `OPENCONF_FETCH_OPENHASH` | ON | Download openhash v1.0.0 when no installed package is found. |
| `OPENCONF_OPENHASH_SOURCE_DIR` | empty | Use a local openhash checkout for the source-based test hooks. |

The openhash source is needed by the allocation test and the fuzzer. Those
targets are built only when the source is present.

## Verification steps used for this release

The commands below were run on the development machine (Gentoo, GCC 15.3,
Clang 22.1, CMake 4.3, valgrind, clang-format and clang-tidy 22.1). The
results are reported in the final summary of this work.

1. GCC and Clang Release builds through CMake with tests, stress, benchmarks,
   warnings as errors and (Clang) the fuzzer. Then `ctest`.
2. Installed openhash into a temporary prefix. Built and installed openconf
   against it. Built the C and C++ consumers and ran the CLI smoke test.
3. `make format-check`, `make tidy`, `make werror`, `make sanitize`,
   `make memcheck`, `make stress`, `make fuzz FUZZ_CC=clang FUZZ_TIME=10`, and
   `make bench`.
4. Deliberate breakage. Each new check was made to fail once on purpose, to
   confirm it catches the defect. Then the source was restored and compared
   byte-for-byte with a backup. The breakages covered duplicate column, duplicate
   policy, allocation leak, diagnostic format, CLI exit codes, entry count,
   invalid-byte column, benchmark input, format, tidy findings, warnings-as-errors,
   the line-ordering rule, and the installed CMake package config.

## CI

`.github/workflows/ci.yml` runs these jobs:

- `build-and-test`: Ubuntu (GCC and Clang), macOS (Clang, `macos-15-intel`) and
  Windows (MSVC), Release, warnings as errors, CTest.
- `sanitizers`: Clang with AddressSanitizer and UndefinedBehaviorSanitizer.
- `coverage`: GCC with `gcov` reports for the library and for the allocation
  test build, uploaded as an artifact.
- `quality`: `make format-check`, `make tidy`, `make werror`.
- `fuzzing`: `make fuzz FUZZ_CC=clang FUZZ_TIME=5`.
- `package-consumer`: installs openhash and openconf to a prefix, builds the C
  and C++ consumers, and runs the CLI smoke test.
- `linux-32-bit`: `-m32` build and CTest.

None of these CI jobs has run on GitHub for this change. The results on this
machine are local only.

## Not verified here

- MSVC, macOS and the Windows I/O adapter were not built or run on this
  machine.
- The 32-bit build from the CI job was not run here.
- Coverage numbers were not collected locally.
- The GitHub Actions workflow has not been executed.
