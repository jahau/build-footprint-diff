# Demo: a desktop app release that grew by 85 %

Two synthetic release builds of a desktop application, version 1.4.0 and 1.5.0, described by
[old.layout](old.layout) and [new.layout](new.layout) (one `<size><TAB><path>` per line; the test
helper `make_tree` creates the files with zero bytes of the given size).

What changed between the releases:

- `bin/app.pdb` (18 MiB of debug symbols) was shipped by mistake.
- `bin/render.dll` grew by exactly 1 MiB, and `bin/app.exe` by 4.6 %.
- `bin/zlib1.dll` was removed (now linked statically).
- A WebP export plugin and a Swedish locale were added.
- `resources/icons.pak` shrank.

The command, with thresholds as a CI job might use them:

```console
build-footprint-diff --old-label v1.4.0 --new-label v1.5.0 \
  --max-total-increase 10% --max-file-increase 1MiB --max-extension-increase 25% \
  old new
```

Results: [report.txt](report.txt) and [report.json](report.json). The exit code is 1 because the
total grew by 85.46 % and `bin/app.pdb` is larger than 1 MiB. `bin/render.dll` grew by exactly
the 1 MiB limit and passes. The new `.pdb` group has no previous size, so the percentage limit
for extensions does not apply to it; the file limit catches it instead.

The `demo` test in CTest rebuilds both trees, runs this command and compares the output with the
committed reports byte for byte on Windows, Linux and macOS. To regenerate them after an
intended change, from a configured build directory:

```console
cmake -DUPDATE=ON -DCLI=$PWD/build/build-footprint-diff -DMAKE_TREE=$PWD/build/make_tree \
      -DSOURCE_DIR=$PWD -DWORK_DIR=$PWD/build/demo -P tests/demo_test.cmake
```
