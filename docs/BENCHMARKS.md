# Benchmarks

These numbers were measured on the development machine only. They are not a
portable performance claim and were not produced by CI.

## Environment

- CPU: Intel Core Ultra 7 256V, 8 logical CPUs
- Memory: about 15.9 GiB
- OS: Linux (Gentoo, musl)
- Compiler: GCC 15.3.0, `-std=c11 -O2 -g -Wall -Wextra -Wpedantic`
- Command: `make bench` with `BENCH_RUNS=5`, which is the default. Each row is
  the median of 5 runs.

## Results

| Benchmark | Median time (ms) | Operations | ns/op | MB/s |
| --- | ---: | ---: | ---: | ---: |
| parse_small_10 | 89.175 | 20,000 | 4,458.75 | 42.16 |
| parse_medium_1000 | 127.084 | 200 | 635,421.28 | 34.42 |
| parse_large_100000 | 217.539 | 3 | 72,512,865.07 | 35.69 |
| parse_medium_last_wins | 182.969 | 200 | 914,844.27 | 47.83 |
| lookup_hit_large | 13.360 | 100,000 | 133.60 | n/a |
| lookup_miss_large | 13.392 | 100,000 | 133.92 | n/a |

What each row measures:

- `parse_small_10`, `parse_medium_1000`, `parse_large_100000`: parsing a
  generated buffer of 10, 1,000 and 100,000 entries under the default duplicate
  policy. Entries are split into sections of 97 keys.
- `parse_medium_last_wins`: the 1,000-entry document parsed with
  `OPENCONF_DUPLICATES_LAST_WINS`. Each key appears twice in the input, first
  with a placeholder value and then with its final value.
- `lookup_hit_large`, `lookup_miss_large`: `openconf_get` against the
  100,000-entry document, for a key that exists and one that does not.

The operations column is the number of timed parses (or lookups). The ns/op
column is the median elapsed time divided by that count. For parse rows, MB/s
is input bytes multiplied by the parse count, divided by the elapsed time. MB/s
is not reported for lookups, which do not read the input buffer.

## Reproducing

```sh
make bench OPENHASH_DIR=../openhash
```

Numbers depend on the machine, the compiler and the load on the system. Compare
runs only on the same machine with the same settings.
