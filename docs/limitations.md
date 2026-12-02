# Limitations

build-footprint-diff answers one question: how did the size and set of files in a build-output
directory change? It deliberately does less than it might.

## It does not measure runtime memory

The sizes are the build's footprint **on disk**. They say nothing about how much memory the
program uses when it runs, how much of a file is loaded, or how large a process, container image
or installer is. A smaller executable can use more memory, and the other way round.

## Size, not content

- Files are never opened, so no content is compared or hashed. A file whose content changed but
  whose size stayed the same is reported as **unchanged**. Use a hash-based tool when you need to
  know that bytes changed.
- Sizes are logical sizes from directory metadata. Disk usage after compression, deduplication,
  sparse allocation or cluster rounding can be different, and so can the size of an archive or
  installer built from the directory.
- Hard links are counted once per path, as they appear in the directory listing.

## Links and special files

- Symbolic links, Windows junctions and other reparse points count as 0 bytes and are never
  followed, even when they point inside the selected directory. Their targets are not compared:
  a link whose target changed is reported as unchanged.
- FIFOs, sockets and devices are listed with size 0 and never opened.
- Empty directories are not entries and do not appear in reports.

## Paths

- Paths are compared byte for byte and case-sensitively, on every platform. A file renamed only
  in letter case, or stored in a different Unicode normalization form, is reported as removed
  and added.
- A rename or move is reported as a removal and an addition.
- On Windows, paths longer than the system limit (260 characters unless long paths are enabled)
  may be reported as inaccessible.

## Inputs and scale

- Both directories are read at the moment the tool runs. If a build is still writing to them, the
  result reflects whatever was on disk at that time; entries that disappear during the scan are
  reported as inaccessible.
- The number of entries is limited by `--max-entries` (default 10,000,000) to bound memory use;
  every entry's path is kept in memory.
- Directory and file permissions are respected. Entries that cannot be read are listed, the totals
  exclude them, and the exit code is 3.
