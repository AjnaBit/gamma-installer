# Gamma Installer

Independent, lightweight and extensible Linux installation framework.

**One Core. Multiple Runtime Environments. Zero Distro Lock-in.**

## Project principles

- Distribution-independent core shared across runtime environments.
- Early Boot / initramfs, Live Session, installed Linux, and recovery targets.
- ISO-image and extracted-source directory inspection.
- Optional distribution adapters for Debian, Ubuntu, Arch Linux, and Fedora.
- No mandatory systemd, package manager, or desktop-environment dependency.

## v0.5.0 — Runtime Detection Hardening

Version 0.5.0 improves runtime marker handling:

- Uses filesystem metadata to detect both files and directories, replacing a fixed list of directory markers.
- Keeps recovery and initramfs precedence over live and installed markers.
- Recognizes installed-system release metadata at either /etc/os-release or /usr/lib/os-release.
- Adds a regression test for the /usr/lib/os-release fallback.
- Fixes newline formatting in the distribution-identification CLI.
- Unknown environments remain unknown instead of being guessed.

This does not establish compatibility with every live distribution. Slax and Tiny Core family detection still need evidence from their actual booted environments.

## v0.4.0 — Distribution Adapter Layer

Version 0.4.0 introduces an optional adapter registry that identifies known distributions from extracted source directories and installed system roots:

- Debian: `.disk/info` or stable repository metadata.
- Ubuntu: Casper filesystem/manifest markers.
- Arch Linux: ArchISO root filesystem markers (x86_64 and aarch64).
- Fedora: Anaconda install image or `.treeinfo`.
- Explicit confidence and evidence in the adapter result.
- Specific Ubuntu detection takes precedence over generic Debian-family metadata.

Adapters are isolated from the core and use the existing injectable, read-only `SourceProbe`. Extracted sources are identified by distribution-specific layout markers; installed or live systems can be identified through an exact `ID` value in `/etc/os-release`. They do not mount ISO images, inspect block devices, install packages, or alter disks. ISO files must be extracted or made available by a separate source-access layer before directory adapters can identify their distribution.

Marker-based recognition is heuristic and release-dependent. It does not establish that a source is complete, authentic, safe, or installable. Unknown layouts remain unknown rather than being guessed.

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
./build/gamma-installer --identify-distro /path/to/extracted/source
```

## VM integration matrix

The manual VM test plan covers Debian, Ubuntu, Arch Linux, and Fedora in Live and installed-system scenarios. See [tests/vm/README.md](tests/vm/README.md). Tests must be run on disposable virtual machines and recorded per exact release. Planned matrix entries are not compatibility claims.

## Runtime targets

1. Early Boot / initramfs
2. Linux Live Session
3. Installed Linux
4. Recovery environments

Runtime-specific integration and dependency packaging remain separate; a normal dynamically linked executable is not automatically suitable for every initramfs.

## Safety and limitations

Version 0.5.0 remains read-only. Source inspection reads a small ISO signature and checks known directory paths. Distribution adapters inspect marker paths in extracted directories only. No automatic mounting, partitioning, formatting, package installation, bootloader writes, or disk modification is performed.

## License

GPL-3.0-or-later. The `LICENSE` file contains the full GNU GPL version 3 text.
