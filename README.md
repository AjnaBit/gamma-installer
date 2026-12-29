# Gamma Installer

**One Core. Multiple Native Bootstrap Backends. No Distro Lock-in.**

Gamma Installer is an independent C++20 Linux base-system bootstrap framework. Version **1.0.0** adds a safe planning/execution layer around distribution-native tools and expands installed-system detection.

## v1.0.0 capabilities

### Native bootstrap backends

| Distribution | Native tool | Status |
|---|---|---|
| Debian | \`debootstrap\` | Base root bootstrap |
| Ubuntu | \`debootstrap\` | Base root bootstrap |
| Arch Linux | \`pacstrap\` | Base + kernel + firmware bootstrap |
| Fedora | \`dnf --installroot\` | Core group bootstrap |
| Alpine Linux | \`apk --root\` | \`alpine-base\` bootstrap |
| Void Linux | \`xbps-install -r\` | \`base-system\` bootstrap |

Installed-system identification also recognizes openSUSE, Gentoo and NixOS. These three are **not** bootstrap backends yet; recognition is not a claim of installability.

### Safety model

- \`--plan-bootstrap\` is read-only and prints the native command plan.
- Execution is a separate \`--execute-bootstrap\` operation.
- Execution requires root, an existing empty target directory, an exact mounted filesystem, and \`--confirm-target\` matching the canonical path.
- Native tools are invoked with argument vectors via \`execvp\`; no shell command string is evaluated.
- Gamma Installer does not partition, format, mount, or select disks.
- It never runs a bootstrap into the host root directory.
- Package and release values are validated before they are passed to native tools.

**Important scope boundary:** v1.0.0 bootstraps a base root filesystem on a filesystem that the operator has already prepared and mounted. It does **not** yet create partitions/filesystems, configure a complete user account/network/fstab, create initramfs, or install/configure a bootloader. A successful bootstrap is not yet a bootable installation.

## Build

Requirements: Linux, CMake 3.16+, a C++20 compiler.

\`\`\`sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
\`\`\`

## Usage

List the native bootstrap backends:

\`\`\`sh
./build/gamma-installer --list-backends
\`\`\`

Generate a read-only plan. The target must already exist and be empty, but does not need to be mounted for planning:

\`\`\`sh
mkdir -p /mnt/gamma-root
./build/gamma-installer --plan-bootstrap \\
  --distro debian --release trixie --target /mnt/gamma-root
\`\`\`

Examples of release identifiers: Debian \`trixie\`, Ubuntu \`noble\`, Fedora release number such as \`42\`, Alpine branch such as \`v3.23\`. Use a release supported by the selected native tool and its repositories.

Execute only after the target filesystem has been partitioned, formatted and mounted manually:

\`\`\`sh
sudo ./build/gamma-installer --execute-bootstrap \\
  --distro debian --release trixie \\
  --target /mnt/gamma-root \\
  --confirm-target /mnt/gamma-root
\`\`\`

The confirmation must match the canonical target path printed by the plan. If the path resolves differently, execution is refused.

Optional package names can be repeated with \`--package NAME\`. A custom repository can be supplied with \`--repository URL\` for Debian, Ubuntu, Alpine and Void. Arch and Fedora intentionally use the host's native mirror/repository configuration in this initial backend set.

## Existing diagnostics

\`\`\`sh
./build/gamma-installer --detect-runtime
./build/gamma-installer --inspect-source /path/to/source
./build/gamma-installer --identify-distro /path/to/extracted/root
\`\`\`

Detection supports Debian, Ubuntu, Arch, Fedora, Alpine, Void, openSUSE, Gentoo and NixOS.

## Upstream installation methods

- Debian/Ubuntu: [debootstrap manual](https://manpages.debian.org/trixie/debootstrap/debootstrap.8.en.html)
- Arch: [pacstrap manual](https://man.archlinux.org/man/pacstrap.8)
- Fedora: [DNF command reference](https://dnf.readthedocs.io/en/latest/command_ref.html)
- Alpine: [apk documentation](https://docs.alpinelinux.org/apk.html)
- Void: [Void chroot installation guide](https://docs.voidlinux.org/installation/guides/chroot.html)
- openSUSE: [Agama CLI reference](https://agama-project.github.io/docs/user/reference/cli) — detection only until native integration is added.
- Gentoo: [Gentoo installation handbook](https://wiki.gentoo.org/wiki/Handbook:AMD64/Full/Installation/en) — detection only until verified Stage 3 integration is added.
- NixOS: [NixOS manual](https://nixos.org/manual/nixos/stable/) — detection only until native integration is added.

## Installation roadmap

The staged plan for VM coverage, storage, base deployment, system configuration, bootloader integration and end-to-end first-boot acceptance is documented in [docs/INSTALLATION_PLAN.md](docs/INSTALLATION_PLAN.md). The project remains on the 1.0 development line; the roadmap is not a claim that full-disk installation is already implemented.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [docs/ADDING_A_DISTRIBUTION.md](docs/ADDING_A_DISTRIBUTION.md). New support is not advertised as stable until it has unit tests and a disposable-VM bootstrap test.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
