# build-footprint-diff

[![CI](https://github.com/jahau/build-footprint-diff/actions/workflows/ci.yml/badge.svg)](https://github.com/jahau/build-footprint-diff/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/jahau/build-footprint-diff)](https://github.com/jahau/build-footprint-diff/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

`build-footprint-diff` compares two build-output directories and shows how the build's footprint
on disk changed: which files were added, removed or changed size, grouped by extension and by
directory, with absolute and percentage differences. Optional thresholds turn it into a CI gate
against size regressions, from command-line options or a budget file with per-pattern limits.

It is a small, dependency-free C++20 program for Windows, Linux and macOS. It only reads directory
metadata: files are never opened, executed or loaded, and symbolic links are never followed.

```console
$ build-footprint-diff --old-label v1.4.0 --new-label v1.5.0 --max-file-increase 1MiB release-1.4.0 release-1.5.0
build-footprint-diff 0.2.0
v1.4.0: 13 files, 23.6 MiB (24787588 bytes)
v1.5.0: 15 files, 43.8 MiB (45970283 bytes)
Total change: +20.2 MiB (+85.46%, 21182695 bytes)
Entries: 3 added, 1 removed, 5 size-changed, 7 unchanged

By extension:
             old       new      change           +added -removed ~changed
  .dll  14.8 MiB  16.6 MiB    +1.7 MiB  +11.65%  +1 -1 ~2
  .exe   4.6 MiB   4.8 MiB  +216.0 KiB   +4.60%  +0 -0 ~1
  .pak   4.2 MiB   4.4 MiB  +268.0 KiB   +6.27%  +1 -0 ~1
  .pdb       0 B  18.0 MiB   +18.0 MiB      new  +1 -0 ~0
  ...

Largest changes:
   +18.0 MiB    added  bin/app.pdb
    +1.0 MiB  +16.67%  bin/render.dll
  +768.0 KiB    added  plugins/export-webp.dll
  ...

Thresholds:
  file increase <= 1MiB: EXCEEDED (1)
    bin/app.pdb: +18.0 MiB (no previous size)
```

The release build accidentally ships debug symbols, and the threshold catches it. `render.dll`
grew by exactly 1 MiB, which is within the limit. The complete output of this synthetic example
is in [examples/desktop-app](examples/desktop-app).

## Installation

Each release has prebuilt binaries for Windows (x64), Linux (x64) and macOS (arm64) with SHA-256
checksums. To build from source you need CMake 3.20 or later and a C++20 compiler (GCC 11+,
Clang 14+, Apple Clang 15+ or Visual Studio 2019 16.11+); there are no other dependencies.

```console
git clone https://github.com/jahau/build-footprint-diff.git
cd build-footprint-diff
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release        # optional
cmake --install build --config Release   # optional; installs bin/build-footprint-diff
```

## Usage

```console
build-footprint-diff [options] <old-dir> <new-dir>
```

| Option | Meaning |
|---|---|
| `--format text\|json` | Report format (default `text`). |
| `--depth <n>` | How many directory levels to group by (default 1; 0 puts everything in `.`). |
| `--top <n>` | Number of largest changes in the text report (default 20). The JSON report lists every change. |
| `--old-label`, `--new-label` | Names for the two directories in reports (default `old`, `new`). Absolute paths are never printed. |
| `--max-total-increase <amount>` | Fail when the total size grows by more than `<amount>`. |
| `--max-file-increase <amount>` | Fail when any single file grows by more than `<amount>` (new files count from zero). |
| `--max-extension-increase <amount>` | Fail when any extension group grows by more than `<amount>`. |
| `--max-directory-increase <amount>` | Fail when any directory group (at `--depth`) grows by more than `<amount>`. |
| `--budget <file>` | Read more limits, including limits for path patterns, from a [budget file](docs/budgets.md). |
| `--max-entries <n>` | Refuse directories with more entries than this (default 10,000,000). |

`<amount>` is a percentage such as `5%` or `2.5%` (at most two decimals), or a size: plain bytes
(`1048576`), binary units (`KiB`, `MiB`, `GiB`, `TiB`) or decimal units (`KB`, `MB`, `GB`, `TB`),
with up to three decimals (`1.5MiB`). Each threshold option can be repeated, so a limit can be
both relative and absolute.

Threshold rules, chosen to be predictable at the boundary:

- A change **equal** to the limit passes; only a larger increase fails.
- Decreases never fail.
- Percentage limits apply only where there was a previous size. A new file, or a group that did
  not exist before, has no finite percentage; use a size limit to catch those.
- Comparisons use exact integer arithmetic (no floating point), even for multi-terabyte trees.

Exit codes:

| Code | Meaning |
|---|---|
| 0 | Report written; no threshold exceeded. |
| 1 | At least one threshold or budget limit was exceeded. |
| 2 | Usage error, an invalid or unreadable budget file, or a directory is missing, not a directory, too large, or contains the other one. |
| 3 | Some entries could not be read (listed in the report) and no threshold was exceeded. An incomplete inventory is never reported as a clean pass. |

### Budget files

`--budget <file>` reads limits from a small versioned text file that lives in the repository. It
takes the same limits as the options above and adds limits for path patterns, for all matching
files together or for each one:

```ini
version = 1
max-total-increase = 5%

[pattern "bin/**/*.dll"]
max-total-increase = 10%
max-file-increase = 1MiB

[pattern "**/*.pdb"]
max-file-increase = 0
```

The report shows each budget limit with its line in the file, the measured change and how far a
limit was exceeded. An invalid budget file stops the run with exit code 2 and a message naming the
line. See [docs/budgets.md](docs/budgets.md) for the format, pattern syntax and CI examples, and
[examples/budgets](examples/budgets) for example files. Without `--budget`, output and exit codes
are unchanged.

### In CI

```yaml
- run: build-footprint-diff --max-total-increase 5% --max-file-increase 1MiB baseline/ dist/
# or, with the limits kept in the repository:
- run: build-footprint-diff --budget ci/size-budget.ini baseline/ dist/
```

Keep the baseline from the last release (for example as a downloaded artifact) and compare the
fresh build against it. `--format json` produces a machine-readable report for dashboards.

## What it measures

- Every regular file's **logical size** from directory metadata (what `ls -l` or Explorer shows,
  not the space allocated on disk).
- Entries are matched by relative path, case-sensitively and byte for byte. A path that is a file
  in one tree and a symbolic link or special file in the other is `type-changed`.
- **Added**, **removed**, **changed** (different size) and unchanged entries, per file, per
  extension (lower-cased last extension, `(none)` for none) and per directory.
- Symbolic links, junctions and special files (FIFOs, sockets, devices) are listed with size 0 and
  never followed or opened. Empty directories are not counted.

See [docs/output-format.md](docs/output-format.md) for both report formats, including the
versioned JSON format, and [docs/limitations.md](docs/limitations.md) for what it does not do.
Most importantly: **a smaller build on disk says nothing about runtime memory use**, and a file
whose content changed but whose size did not is reported as unchanged.

## Safety

- Read-only: only directory listings and metadata are read. Files are never opened, so inspected
  binaries are never executed, loaded or parsed.
- The walk never follows symbolic links, junctions or other reparse points, so it cannot leave the
  selected directories or loop. The two directories must not contain each other.
- The walk is iterative, so very deep trees cannot overflow the stack. Entry counts and total
  sizes are checked for overflow.
- Unreadable directories and files are reported (with the relative path and a short reason) and the
  run ends with exit code 3 instead of silently skipping them.
- File names are escaped before printing: control characters and bidirectional overrides cannot
  manipulate the terminal, and bytes that are not valid UTF-8 are shown as `\xNN`.
- Reports contain relative paths and labels only, never the absolute locations of the inputs.

See [SECURITY.md](SECURITY.md) to report a vulnerability.

## Related tools

Bundle-size tools such as [size-limit](https://github.com/ai/size-limit),
[harold](https://github.com/funbox/harold) and [sizewatcher](https://github.com/adobe/sizewatcher)
focus on JavaScript bundles, compressed sizes or pull-request comments. build-footprint-diff is
language-agnostic, works offline on any two directories, and is a single native binary.

## License

[MIT](LICENSE). See [docs/license-review.md](docs/license-review.md).
