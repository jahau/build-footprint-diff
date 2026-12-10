# Output formats

Both formats are deterministic: the same two directory trees produce byte-identical output on
Windows, Linux and macOS (UTF-8, LF line endings). Paths are relative to each selected directory,
use `/` as the separator and are sorted by byte order. No absolute paths, host names, user names
or timestamps are included. CI checks this with the committed demo reports.

## Text

Meant for people; the layout may change between releases. Sizes use binary units with one decimal
(`1.5 KiB` = 1536 bytes, rounded half up); exact byte counts are given for totals. Percentages
have two decimals, rounded half away from zero. `new` marks a file or group with no previous size,
`removed` one that no longer exists. The group tables leave out groups without changes, and the
"Largest changes" list is ordered by absolute change, then path.

Names are escaped for the terminal: C0/C1 control characters, DEL, U+2028/U+2029 and
bidirectional formatting characters are shown as `\u{XXXX}`, and bytes that are not valid UTF-8
as `\xNN`.

## JSON (schema 1.0)

```json
{
  "schemaVersion": "1.0",
  "tool": {"name": "build-footprint-diff", "version": "0.2.0"},
  "old": {"label": "v1.4.0", "files": 13, "symlinks": 0, "otherEntries": 0, "bytes": 24787588, "inaccessible": 0},
  "new": {"label": "v1.5.0", "files": 15, "symlinks": 0, "otherEntries": 0, "bytes": 45970283, "inaccessible": 0},
  "total": {"key": "total", "oldBytes": 24787588, "newBytes": 45970283, "deltaBytes": 21182695, "percent": 85.46,
            "oldEntries": 13, "newEntries": 15, "counts": {"added": 3, "removed": 1, "changed": 5, "unchanged": 7}},
  "changes": [
    {"path": "bin/app.pdb", "status": "added", "oldKind": null, "newKind": "file",
     "oldBytes": null, "newBytes": 18874368, "deltaBytes": 18874368, "percent": null}
  ],
  "byExtension": [ {"extension": ".dll", "oldBytes": ..., "newBytes": ..., "deltaBytes": ..., "percent": ..., "oldEntries": ..., "newEntries": ..., "counts": {...}} ],
  "directoryDepth": 1,
  "byDirectory": [ {"directory": "bin", ...} ],
  "thresholds": [
    {"scope": "file", "limit": "1MiB", "limitType": "bytes", "exceeded": true,
     "violations": [{"key": "bin/app.pdb", "oldBytes": 0, "newBytes": 18874368, "deltaBytes": 18874368, "percent": null}]}
  ],
  "inaccessible": [ {"side": "v1.4.0", "path": "locked", "message": "permission denied"} ],
  "result": {"complete": true, "thresholdExceeded": true}
}
```

| Field | Meaning |
|---|---|
| `schemaVersion` | `"1.0"`. Fields may be added in a minor version; a change in meaning or removal increments the major version. |
| `old`, `new` | Per-directory inventory: regular `files`, `symlinks` (including junctions), `otherEntries` (FIFOs, sockets, devices), total `bytes` of regular files, and the number of `inaccessible` entries. |
| `total` | Sums over both trees and counts by status. `changed` includes type changes. |
| `changes` | Every path whose status is `added`, `removed`, `changed` or `type-changed`, sorted by path. Unchanged paths are counted but not listed. `oldKind`/`newKind` are `file`, `symlink`, `other` or `null` when absent. |
| `byExtension`, `byDirectory` | One entry per group, sorted by key, including unchanged groups. `oldEntries`/`newEntries` count entries in the group on each side. |
| `thresholds` | One entry per threshold option, in command-line order, followed by the budget file's limits in file order (schema 1.1). `limit` is the amount as given (without spaces). `violations` are sorted by key; `key` is `total`, a path, an extension, a directory or (schema 1.1) a pattern. |
| `inaccessible` | Entries that could not be read, with the side's label, the relative path (`.` for the top level) and a short reason. |
| `result.complete` | `false` when anything was inaccessible (exit code 3 unless a threshold also failed). |

Numbers:

- Byte counts are unsigned 64-bit integers written as JSON integers; `deltaBytes` may be negative.
  Values above 2^53 are exact in the JSON text but lose precision in parsers that read every number
  as a double (JavaScript `JSON.parse`, for example).
- `percent` is the change relative to the old size with exactly two decimals (`4.60`, `-4.17`), or
  `null` when the old size is zero or the entry did not exist on one side.

Strings are UTF-8. Control, C1 and bidirectional formatting characters are escaped as `\uXXXX`.
Bytes in file names that are not valid UTF-8 (possible on Linux) are written as the four
characters `\xNN` (in JSON: `"\\xNN"`); on Windows, unpaired UTF-16 surrogates are written as
`\uDXXX` in the same way. Two names that differ only in such bytes therefore remain distinct.

## JSON schema 1.1 (with a budget file)

A run with `--budget` writes `"schemaVersion": "1.1"`. Schema 1.1 only adds fields to 1.0, so a
1.0 reader keeps working. Reports without a budget file are unchanged and still say `1.0`.

| Field | Meaning |
|---|---|
| `budgetFile` | Top level, before `thresholds`: the budget file's name, without its directory. |
| `thresholds[].scope` | Can also be `pattern` (the combined size of the matching entries) or `pattern-file` (each matching entry). |
| `thresholds[].pattern` | The pattern, for `pattern` and `pattern-file` limits. |
| `thresholds[].budgetLine` | The line in the budget file. Limits from command-line options do not have it, or any of the fields below. |
| `thresholds[].matchedEntries` | `pattern` and `pattern-file` limits: the number of entries that match, on either side. |
| `thresholds[].notChecked` | Increases that a percentage limit could not check because there was no previous size. |
| `thresholds[].measured` | `total` and `pattern` limits: the measured change, in the same form as a violation, whether or not it was exceeded. For a `pattern` limit, `key` is the pattern. |

```json
{"scope": "pattern-file", "pattern": "**/*.pdb", "limit": "0", "limitType": "bytes", "budgetLine": 15,
 "exceeded": true, "matchedEntries": 1, "notChecked": 0,
 "violations": [{"key": "bin/app.pdb", "oldBytes": 0, "newBytes": 18874368, "deltaBytes": 18874368, "percent": null}]}
```

See [budgets.md](budgets.md) for the budget file format.
