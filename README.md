# Gamma Installer

Independent, lightweight and extensible Linux installation framework.

**One Core. Multiple Runtime Environments. Zero Distro Lock-in.**

## Project principles

- Distribution-independent core shared across runtime environments.
- Early Boot / initramfs, Live Session, installed Linux, and recovery targets.
- ISO-image and extracted-source directory inspection.
- Optional distribution recognition without distro-specific core dependencies.
- No mandatory systemd, package manager, or desktop-environment dependency.

## v0.3.0 — Read-only Source Engine

Version 0.3.0 adds an initial source-inspection engine:

- Common `SourceProbe` abstraction and provider registry.
- ISO 9660 primary-volume-descriptor signature inspection.
- Directory layout recognition for Debian-style, Fedora-style, and Arch-style sources.
- Evidence-based validation output.
- Injectable filesystem probing for deterministic unit tests.
- CLI command: `gamma-installer --inspect-source PATH`.

This is an initial structural validator, not a complete ISO parser or installer. It does not verify signatures, checksums, package repositories, or every release-specific layout. A valid result means a recognized marker was found, not that the source is safe or installable.

## Build and test

Requirements: CMake 3.16+ and a C++20 compiler.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Run:

```sh
./build/gamma-installer --version
./build/gamma-installer --detect-runtime
./build/gamma-installer --inspect-source /path/to/source
```

## VM integration matrix

The manual VM test plan covers Debian, Arch Linux, and Fedora in both Live and installed-system scenarios. See [tests/vm/README.md](tests/vm/README.md). Tests must be run on disposable virtual machines and recorded per exact release. Planned matrix entries are not compatibility claims.

## Runtime targets

1. Early Boot / initramfs
2. Linux Live Session
3. Installed Linux
4. Recovery environments

Runtime-specific integration and dependency packaging remain separate; a normal dynamically linked executable is not automatically suitable for every initramfs.

## Safety and limitations

Version 0.3.0 is read-only. Source inspection opens regular files for a small ISO signature read and checks known paths in directories. It does not mount images, partition, format, install packages, write bootloaders, or modify disks. Device-node inspection and automatic mounting are intentionally out of scope.

## License

GPL-3.0-or-later. The `LICENSE` file contains the full GNU GPL version 3 text.
