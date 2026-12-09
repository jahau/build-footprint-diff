# Dependency and licence review

Reviewed for v0.2.0 on 2026-12-09; first reviewed for v0.1.0 on 2026-12-02.
build-footprint-diff is MIT-licensed. v0.2.0 adds no dependencies: the budget file parser and the
pattern matcher are written for this project.

## Runtime

None. The program uses only the C++20 standard library (`<filesystem>` and friends) of the
compiler it is built with, and no third-party code is bundled. The test harness and the
`make_tree` helper are written for this project.

Prebuilt binaries contain or use the platform's C++ runtime:

| Platform | Runtime | Licence | Effect on redistribution |
|---|---|---|---|
| Linux (GCC) | libstdc++ and libgcc, linked statically; glibc dynamically | GPL-3.0 with the GCC Runtime Library Exception; glibc LGPL-2.1 | The exception explicitly allows distributing programs that contain the runtime under any licence. glibc is not bundled. |
| macOS (Apple Clang) | libc++ from the operating system, linked dynamically | Apache-2.0 with LLVM exception | Nothing is redistributed. |
| Windows (MSVC) | Microsoft C/C++ runtime, linked statically (`/MT`) | Microsoft Visual Studio licence terms | Microsoft permits distributing programs built with the static runtime. |

None of these imposes conditions on the MIT licence of this project's source code.

## Build and CI tools (not distributed)

| Tool | Licence |
|---|---|
| CMake | BSD-3-Clause |
| GCC, Clang/LLVM, MSVC | Used as compilers only; compiler licences do not extend to the programs they compile (GCC via the Runtime Library Exception). |
| GitHub Actions `actions/checkout`, `actions/upload-artifact` | MIT; pinned to full commit SHAs in `.github/workflows/ci.yml`. |

## Demo and fixtures

The layouts in `examples/` and the test trees are synthetic and created at test time; files
contain only zero bytes. They are covered by this repository's MIT licence.
