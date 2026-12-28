# Gamma Installer

Independent, lightweight and extensible Linux installation framework.

## Project principles

- Distribution-independent core.
- Shared core across multiple runtime environments.
- Early Boot / initramfs integration target.
- Linux Live Session support.
- Installed Linux and Recovery support.
- ISO-based and repository-based source abstractions.
- Extensible distribution adapters.
- No mandatory systemd or desktop-environment dependency.
- Simulation-only in v0.1.0-alpha.

## v0.1.0-alpha scope

This is the initial project foundation. It provides:

- C++20 and CMake project setup.
- Runtime environment abstraction.
- A small command-line entry point.
- A version test for CI.
- GitHub Actions build and test workflow.

Runtime detection, TUI, ISO inspection, hardware discovery, distribution adapters,
and real installation operations are planned work and are not implemented yet.

## Build

Requirements:
- CMake 3.16+
- C++20 compiler

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Run:

```sh
./build/gamma-installer
./build/gamma-installer --version
```

## Runtime targets

The architecture is intended to support:

1. Early Boot / initramfs
2. Linux Live Session
3. Installed Linux
4. Recovery environments

The same core is shared. Runtime-specific integration and dependency packaging
will be handled separately; a normal dynamically linked build is not automatically
suitable for every initramfs.

## Safety

Version 0.1.0-alpha is informational and simulation-only.

It does not partition, format, mount target filesystems, install packages,
write bootloaders, or modify disks.

## License

GPL-3.0-or-later (project license declaration; include the full license text
before publishing a release).
