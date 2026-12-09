# Budget files

A budget file keeps a build's size limits in the repository instead of on the command line, and
adds limits for **path patterns**: "all DLLs together may grow by at most 10 %", "no `.pdb` may
ship", "plugins may grow by at most 1 MiB per release".

```console
build-footprint-diff --budget size-budget.ini baseline/ dist/
```

Budget limits work exactly like the `--max-*-increase` options and can be combined with them. The
command-line limits are evaluated first, then the budget file's limits in file order. Without
`--budget` nothing changes: same output, same exit codes.

## Example

```ini
# size-budget.ini
version = 1

# The whole build, as with --max-total-increase and friends.
max-total-increase = 5%
max-total-increase = 20MiB
max-file-increase = 2MiB

[pattern "bin/**/*.dll"]
max-total-increase = 10%       # all matching entries together
max-file-increase = 1MiB       # each matching entry on its own

[pattern "**/*.pdb"]
max-file-increase = 0          # debug symbols must not ship
```

More examples: [examples/budgets/minimal.ini](../examples/budgets/minimal.ini),
[examples/budgets/release.ini](../examples/budgets/release.ini) (every setting, with comments) and
[examples/desktop-app/budget.ini](../examples/desktop-app/budget.ini) with its
[report](../examples/desktop-app/budget-report.txt).

## Format (version 1)

- UTF-8 text, with or without a byte order mark; LF or CRLF line endings. At most 1 MiB and
  10,000 limits.
- Blank lines are ignored. A line starting with `#` or `;` is a comment, and `#` or `;` after a
  value starts a comment too.
- The first setting must be `version = 1`. Later versions of the format will use a different
  number, so an older build-footprint-diff refuses a newer file instead of misreading it.
- Settings are `name = amount`. A setting can be repeated (for example a percentage and a size);
  each one is a separate limit.
- Settings before the first section apply to the whole build:

  | Setting | Limits | Same as |
  |---|---|---|
  | `max-total-increase` | the total size | `--max-total-increase` |
  | `max-file-increase` | each file | `--max-file-increase` |
  | `max-extension-increase` | each extension group | `--max-extension-increase` |
  | `max-directory-increase` | each directory group (at `--depth`) | `--max-directory-increase` |

- A section `[pattern "<pattern>"]` starts limits for the entries whose relative path matches the
  pattern. It takes two settings:

  | Setting | Limits |
  |---|---|
  | `max-total-increase` | the combined size of all matching entries (`pattern` in reports) |
  | `max-file-increase` | each matching entry on its own (`pattern-file` in reports) |

  Each pattern may have only one section, and a section must contain at least one limit.
- Amounts are the same as on the command line: a percentage with up to two decimals (`5%`,
  `2.5%`), or a size in bytes (`1048576`), binary units (`KiB`, `MiB`, `GiB`, `TiB`) or decimal
  units (`KB`, `MB`, `GB`, `TB`) with up to three decimals (`1.5MiB`).

Anything else is an error: unknown settings or sections, a missing or unsupported version, a
setting without an amount, an amount that does not parse, a duplicate pattern section, an empty
section, invalid UTF-8 or control characters. The run stops with exit code 2 before any directory
is read, and the message names the file, the line and the problem:

```text
build-footprint-diff: budget file size-budget.ini: line 12: unknown setting "max-increase"; expected max-total-increase or max-file-increase
See docs/budgets.md for the format.
```

## Patterns

Patterns are matched against the same relative paths that the reports show:

| Pattern | Matches |
|---|---|
| `*` | any characters within one path segment (never `/`) |
| `?` | exactly one character (one Unicode code point) within one path segment |
| `**` | as a whole segment, any number of directories: `**/*.pdb` matches `app.pdb` and `bin/x64/app.pdb`; `bin/**/*.dll` matches `bin/core.dll` and `bin/x64/core.dll` |
| `dir/**` | at the end of a pattern, everything below `dir` (not `dir` itself) |
| anything else | itself, byte for byte |

- The whole path must match, starting at the top of the compared directories: `*.dll` matches
  only DLLs in the top directory; write `**/*.dll` for all of them.
- Matching is **case-sensitive on every platform**, like the rest of the comparison: `*.dll`
  does not match `CORE.DLL`. Add a second section for other spellings.
- Patterns use `/` on every platform. A backslash, a leading `/`, a drive letter (`C:`), a trailing
  `/`, empty segments (`//`), `.` or `..` segments and `**` inside a segment (`a**`) are rejected
  with an explanation, because they would otherwise silently match nothing.
- Character classes and braces (`[ch]`, `{dll,so}`) are not supported and rejected; use `?` or one
  section per alternative. A pattern cannot contain `"`; use `?` for that character.
- File names that are not valid UTF-8 are shown as `\xNN` in reports and can only be matched with
  wildcards.
- Patterns match entries of every kind (regular files, symbolic links and special files, which
  count as 0 bytes), on either side: added, removed, changed and unchanged entries.

## How limits are evaluated

The rules are the same as for the command-line thresholds:

- A change **equal** to the limit passes; only a larger increase fails. Decreases never fail.
- A **percentage** applies only where there was a previous size. A new file, a pattern that matched
  nothing (or only empty files) in the old build, or an old build of 0 bytes has no finite
  percentage, so a percentage limit cannot fail there. The report says when this happened; add a
  size limit (for example `max-file-increase = 0`) to catch new entries.
- `max-file-increase` ignores removed and unchanged entries. `max-total-increase` in a pattern
  section sums the old and new sizes of every matching entry, so removed entries reduce the change.
- All comparisons use exact integer arithmetic. Pattern sums are checked for 64-bit overflow (which
  real directory trees cannot reach, because each tree's total is already checked when it is read).
- A pattern that matches nothing on either side passes and is reported as "no matching entries on
  either side; check the pattern", so a typo is visible in the log.

## Reading the result

Budget limits appear in the "Thresholds" section of the text report, with the line of the budget
file they come from, what was measured, and by how much a limit was exceeded:

```text
Thresholds (budget file budget.ini):
  total increase <= 25% (budget line 6): EXCEEDED (1)
    total: +20.2 MiB (+85.46%), 24787588 -> 45970283 bytes, over the limit by 14.3 MiB (14985798 bytes)
  pattern "bin/**/*.dll" increase <= 10% (budget line 10): ok (4 matching entries; +936.5 KiB (+6.86%), 13.3 MiB -> 14.2 MiB)
  pattern-file "**/*.pdb" increase <= 0 (budget line 15): EXCEEDED (1)
    bin/app.pdb: +18.0 MiB (no previous size), 0 -> 18874368 bytes, over the limit by 18.0 MiB (18874368 bytes)
  pattern-file "plugins/**" increase <= 10% (budget line 20): ok (3 matching entries; 1 increase without a previous size not checked)
  Budget: FAILED (2 of 7 limits exceeded)
```

"over the limit by" is exact: for a percentage it is the increase minus the largest increase the
percentage allows (rounded down to whole bytes). As before, `--top` caps the number of violations
listed per limit.

In the JSON report (`--format json`), a run with a budget file uses schema version `1.1`: the
top-level `budgetFile` and, on each budget limit, `budgetLine`, `notChecked`, `measured` and, for
pattern limits, `pattern` and `matchedEntries`. See [output-format.md](output-format.md).

Only the budget file's name is printed in reports, never its directory.

## Exit codes

Unchanged; a budget limit counts as a threshold.

| Code | Meaning |
|---|---|
| 0 | Report written; no threshold or budget limit exceeded. |
| 1 | At least one threshold or budget limit was exceeded. |
| 2 | Usage error, an invalid or unreadable budget file, or a directory problem. |
| 3 | Some entries could not be read and no limit was exceeded. |

## In CI

Commit the budget file next to the build scripts and compare each build against a baseline, for
example the output of the last release. The exit code fails the job; the text report in the log
explains why.

GitHub Actions:

```yaml
- name: Check build size budget
  run: build-footprint-diff --old-label baseline --new-label "${{ github.sha }}" --budget ci/size-budget.ini baseline/ dist/
```

GitLab CI, keeping the JSON report for dashboards and still failing the job on a regression:

```yaml
size-budget:
  script:
    - build-footprint-diff --format json --budget ci/size-budget.ini baseline/ dist/ > size-report.json
  artifacts:
    when: always
    paths: [size-report.json]
```

A shell step that wants to treat the exit codes differently:

```sh
build-footprint-diff --budget ci/size-budget.ini baseline/ dist/
case $? in
  0) echo "within budget" ;;
  1) echo "size budget exceeded"; exit 1 ;;
  3) echo "some files could not be read"; exit 1 ;;
  *) echo "invalid budget file or directories"; exit 2 ;;
esac
```

## Safety

The budget file is the only file build-footprint-diff opens, and only for reading. The compared
directories are still only listed: their files are never opened, executed or modified, whatever
the budget file says.
