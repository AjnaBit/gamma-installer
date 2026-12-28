# Gamma Installer

Independent, lightweight and extensible Linux installation framework.

**One Core. Multiple Runtime Environments. Zero Distro Lock-in.**

## Project principles

- Distribution-independent core.
- Shared core across multiple runtime environments.
- Early Boot / initramfs integration target.
- Linux Live Session support.
- Installed Linux and Recovery support.
- ISO-based and repository-based source abstractions.
- Extensible distribution adapters.
- No mandatory systemd or desktop-environment dependency.

## v0.2.0 scope

Version 0.2.0 introduces read-only runtime detection:

- Detect Early Boot / initramfs using initramfs markers.
- Detect Linux Live Sessions using kernel command-line and live-medium markers.
- Detect Recovery environments using explicit recovery markers and kernel options.
- Detect an installed Linux system using os-release markers.
- Report confidence and the evidence used for the classification.
- Use an injectable runtime probe so detection can be tested without changing the host.

Runtime detection is heuristic. Its confidence value describes the strength of the available markers; it is not a guarantee.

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
./build/gamma-installer --detect-runtime
```

## Runtime targets

The architecture targets:

1. Early Boot / initramfs
2. Linux Live Session
3. Installed Linux
4. Recovery environments

The same core is shared. Runtime-specific integration and dependency packaging will be handled separately; a normal dynamically linked build is not automatically suitable for every initramfs.

## Safety and current limitations

Version 0.2.0 performs runtime detection only.

It does not partition, format, mount target filesystems, install packages, write bootloaders, or modify disks. Detection relies on common Linux marker paths and kernel command-line options; unusual distributions and custom recovery environments may require additional markers.

## License

GPL-3.0-or-later. The `LICENSE` file contains the full GNU GPL version 3 text.
