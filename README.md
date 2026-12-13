# SIGMOD 2025 Programming Contest: Join Pipeline

A C++ implementation of the SIGMOD 2025 Programming Contest task. The input is a query plan of hash joins over pre-filtered tables of the IMDB dataset (queries from the Join Order Benchmark), and the program has to compute the query result as fast as possible. The plan format, the data format and the test harness are provided by the contest. Our code replaces the provided `execute()` function.

On a laptop with a Ryzen 7 5700U (8 cores, 16 GB RAM), running all queries in `plans.json` went from 220.5 s with the provided implementation to 4.9 s (a 45× speedup), and peak memory dropped from about 8.2 GB to 4.2 GB.

## Optimizations

We used `perf` to find where the time was going and changed one thing at a time. The table shows the total time for `plans.json` after each step (average of 7 runs, excluding the fastest and the slowest).

| Step                                 | Time    |
|--------------------------------------|---------|
| Provided implementation              | 220.5 s |
| Late materialization of strings      | 143.8 s |
| Column-oriented intermediate results | 66.2 s  |
| Unchained hash table                 | 34.4 s  |
| No copy for non-null INT32 columns   | 21.2 s  |
| Multi-threading (8 threads, OpenMP)  | 4.9 s   |

### Late materialization

The provided code copied every value, strings included, into each intermediate result. In this workload all join keys are `INT32`, so strings are only needed in the final output. Intermediate results store a 64-bit `value_t` that holds either the integer or a reference to the string in its input page, and strings are copied only when the final result is built.

### Column-oriented intermediate results

Intermediate results were stored row by row, but scans and joins read them one column at a time. We changed them to a column layout, so that each cache line holds consecutive values of the same column.

### Unchained hash table

Probes are far more frequent than inserts, so we implemented the hash table from [Birler et al., DaMoN 2024](https://dl.acm.org/doi/10.1145/3662010.3663442). Tuples that hash to the same directory slot are stored next to each other in one array, and each directory entry carries a small Bloom filter. On average, the filter rejected about 96% of lookups for keys that were not in the table, so most of them never touch the tuple array.

Before the unchained hash table, we also tried Robin Hood, Hopscotch and Cuckoo hashing in place of `std::unordered_map`. The best of them (Hopscotch) was only about 7% faster. They are still in `include/` with their unit tests.

### No copy for non-null INT32 columns

Scans used to copy every column into the intermediate format. For `INT32` columns without NULLs, the scan now keeps a reference to the input column, and the first join reads the values directly from the input pages.

### Multi-threading

Scans, hash table builds and probes run in parallel with OpenMP. The build follows the partitioned scheme from the same paper and uses a per-thread bump allocator, so that threads do not contend on `malloc`. Probes use dynamic scheduling with one page per chunk, because the number of matches per page varies a lot. Each thread writes its output to its own pages, and the partially filled last pages are compacted at the end.

## Code

- `src/execute.cpp`: plan execution, scans and joins
- `include/unchained_ht.h`: unchained hash table and its parallel build
- `include/myTypes.h`: `value_t`
- `include/columnBuilder.h`: column format of intermediate results
- `include/robin_hood.h`, `include/hopschotch.h`, `include/cuckoo.h`: the hash tables we tried first
- `tests/`: unit tests (Catch2)

## Build and run

The code was compiled with Clang 18 and needs OpenMP.

First, download the IMDB dataset:

```bash
./download_imdb.sh
```

Build the project:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
cmake --build build -- -j $(nproc)
```

Load the dataset into a DuckDB database, which is used to check the results:

```bash
./build/build_database imdb.db
```

Run all queries in `plans.json`. Each result is checked against DuckDB:

```bash
./build/run plans.json
```

### Faster runs with a cache (Unix only)

Loading the tables through DuckDB is slow. `build_cache` stores the input tables and the expected result of each query in `cache/`, and `fast` then reads them from there instead of using DuckDB:

```bash
./build/build_cache plans.json
./build/fast plans.json
```

Once the cache exists, you only need to rebuild `fast`, which compiles much faster than `run` because it does not depend on DuckDB:

```bash
cmake --build build -- -j $(nproc) fast
```

### Scripts

- `scripts/run_avg_time.sh` runs `fast` 7 times and reports the average used in the table above.
- `scripts/run_tests.sh [RH | CK | HS | UC | MC | ALL]` builds and runs the unit tests.

## Authors

Christos Kotsis, Kleanthis Vasileiadis, Ektoras Kapellas
