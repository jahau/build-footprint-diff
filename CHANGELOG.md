# Changelog

All notable changes are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/). The JSON report has its own schema version; see
[docs/output-format.md](docs/output-format.md).

## [Unreleased]

## [0.1.0] - 2026-12-02

### Added

- Read-only inventory of two build-output directories from directory metadata: regular files
  with logical sizes, symbolic links and junctions (never followed), and special files.
- Comparison by relative path: added, removed, size-changed, type-changed and unchanged entries,
  with absolute and percentage differences.
- Grouping by lower-cased extension and by directory at a configurable depth (`--depth`).
- Text report and versioned JSON report (schema 1.0), deterministic across platforms.
- Size-regression thresholds for the total, single files, extension groups and directory groups
  (`--max-*-increase`), as percentages or sizes with binary or decimal units; exact integer
  arithmetic, equal-to-limit passes.
- Exit codes 0 (pass), 1 (threshold exceeded), 2 (usage or input error), 3 (incomplete
  inventory).
- Handling of inaccessible entries, Unicode and non-UTF-8 file names, very deep and wide trees,
  sizes above 4 GiB and 64-bit overflow.
- Unit, integration and CLI tests with synthetic build directories, a byte-for-byte demo test,
  and CI on Linux (GCC, Clang), macOS (Apple Clang) and Windows (MSVC) plus an ASan/UBSan job.

[Unreleased]: https://github.com/jahau/build-footprint-diff/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/jahau/build-footprint-diff/releases/tag/v0.1.0
