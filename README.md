# B+ Tree University Department Index

A C implementation of a B+ tree for indexing university departments and retrieving universities by admission-score rank. Developed as a group assignment for Data Organization and Management (CME2202) at Dokuz Eylül University, then revised for this repository.

The project compares two ways to construct an in-memory index from CSV records: sequential insertion and bulk loading with an external merge sort.

## Features

- Department names as B+ tree keys, with score-ordered linked lists of university records.
- Sequential insertion with leaf and internal node splitting.
- Bulk loading using replacement selection, sorted runs, multiway merging, and bottom-up construction.
- Doubly linked leaf nodes and indexed department lookup.
- Configurable maximum keys per node, from 2 to 1024.
- Construction metrics and interactive department/rank queries.

## How it works

1. Read university records from the CSV file.
2. Normalize department keys by trimming whitespace and lowercasing ASCII letters.
3. Either insert records one at a time, or externally sort the records by department and descending score before building the tree.
4. Traverse internal separator keys to locate the requested department; walk its linked list to retrieve the requested one-based rank.

External sorting uses a 512-record heap for replacement selection and merges runs in batches of 10, followed by a final merge. The finished index resides in memory.

## Getting started

Requires a C99-capable compiler such as GCC. From the repository root:

```bash
gcc -std=c99 -Wall -Wextra -Wpedantic -O2 src/bplus_tree.c -o bplus_tree
./bplus_tree data/sample.csv
```

On Windows PowerShell with GCC installed:

```powershell
gcc -std=c99 -Wall -Wextra -Wpedantic -O2 src/bplus_tree.c -o bplus_tree.exe
.\bplus_tree.exe data/sample.csv
```

Example interactive input:

```text
1                      (sequential insertion; 2 for bulk loading)
2                      (maximum keys per node)
Computer Engineering   (department)
2                      (rank)
```

Expected query result with the included sample:

```text
North University is the university at rank 2 with score 465.50
```

## Dataset

The original assignment used a YÖK Atlas dataset named `yok_atlas.csv`. That dataset was not present in the supplied archive. The included `data/sample.csv` contains 12 fictional records; it is not official university admissions data.

To use the original dataset, provide it as the command-line argument after ensuring it matches this schema:

```csv
uuid,university,department,score
1,North University,Computer Engineering,465.50
```

Use a header followed by four unquoted comma-separated fields. The parser does not support embedded commas or quoted CSV fields; keep each line under 256 bytes and search keys under 100 bytes. Unicode case folding is not implemented. Ranks for tied scores have no guaranteed tie-break order.

## Example comparison

Results on the included 12-record sample, with a maximum of two keys per node:

| Metric               | Sequential insertion |     Bulk loading |
| -------------------- | -------------------: | ---------------: |
| Nodes                |                    7 |                4 |
| Splits               |                    4 |                0 |
| Tree height (levels) |                    3 |                2 |
| Rank 2 result        |     North University | North University |

The compact bulk-loaded tree in this example requires fewer nodes and avoids insertion-time splitting. This small demonstration does not establish general performance differences.

The program also reports construction CPU time, successful query CPU time and an approximate logical tree memory footprint (MiB, labeled MB in the CLI). The estimate excludes allocator overhead and auxiliary sorting buffers; it is not peak process memory. CPU timing is not disk seek time or wall-clock latency.

## Tests

```bash
python tests/test_index.py
```

The regression suite compiles the source with GCC and checks both loading methods at node capacities 2, 4 and 8. It includes a deterministic 1,440-record generated dataset spanning 80 departments to exercise multi-run sorting and multi-level trees, as well as missing department and out-of-range rank queries.

## Repository structure

```text
bplus-tree-index/
├── src/
│   └── bplus_tree.c
├── data/
│   └── sample.csv
├── tests/
│   └── test_index.py
├── .gitignore
└── README.md
```

## Limitations

- Educational, single-process implementation; no database persistence, deletion, or concurrency.
- Bulk loading may leave the final leaf underfilled.
- Run bulk loading in a dedicated working directory without existing `run*.csv`, `temp_merge*.csv` or `merged.csv` files: these names are used for temporary files and may be overwritten or removed.
- The original full-size dataset was unavailable, so results have not been reproduced on it.

## Authors

- Taha Buğra Küçükenez
- Ayla Shamsi
