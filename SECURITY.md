# Security

build-footprint-diff is meant to be safe to run on build output you did not produce yourself:

- **Metadata only.** Directories are listed and file sizes read from directory metadata. Files
  are never opened, so inspected binaries are never executed, loaded, mapped or parsed.
- **No link following.** Symbolic links, Windows junctions and other reparse points are recorded
  as entries and never followed, so the walk stays inside the two selected directories and cannot
  loop. The selected directories must not contain each other.
- **Bounded work.** The walk is iterative (no recursion), the number of entries is capped
  (`--max-entries`), and size sums are checked for 64-bit overflow. Threshold and percentage
  arithmetic is exact 128-bit integer arithmetic.
- **Failures are visible.** Unreadable entries are reported with a relative path and a short,
  path-free reason, and the run exits with code 3 rather than reporting an incomplete total as a
  pass.
- **Safe output.** Reports contain only relative paths and the labels you choose, never the
  absolute input paths. Names are escaped so that control characters, bidirectional overrides and
  invalid UTF-8 cannot manipulate a terminal or break JSON.
- **Budget files.** The only file that is opened is the budget file named with `--budget`, and
  only to read it (at most 1 MiB). It is parsed strictly; reports show its name, not its path.
- **No network, no writes.** The tool writes only its report to standard output.

CI builds with warnings as errors on GCC, Clang, Apple Clang and MSVC and runs the tests under
AddressSanitizer and UndefinedBehaviorSanitizer.

## Reporting a vulnerability

Please report security issues privately through
[GitHub Security Advisories](https://github.com/jahau/build-footprint-diff/security/advisories/new)
rather than in a public issue.
