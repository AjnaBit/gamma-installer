# Gamma Installer

**One Core. Multiple Native Bootstrap Backends. No Distro Lock-in.**

Gamma Installer is an independent C++20 Linux installation and base-system bootstrap project. The project remains on the **1.0.0 development line**.

## Interactive TUI

Run `sudo ./build/gamma-installer --wizard` from a Linux TTY or Live Session. When launched without arguments from an interactive terminal, the wizard opens automatically.

The lightweight interface has no ncurses dependency and is designed to remain usable in minimal TTY and early-userspace environments when its required host tools are present.

Current TUI functions:

- Show runtime, live-host distribution and architecture.
- Open `cfdisk` on a verified whole-disk block device after an explicit device-path confirmation.
- Inspect an ISO 9660 file or a mounted installation-media directory.
- Plan and execute a native Netinstall/base-system bootstrap for supported backends.
- Display diagnostics for common storage tools.

The `cfdisk` action edits the partition table only. Filesystem creation and mounting remain manual. ISO inspection currently identifies ISO 9660 or known directory markers; it does **not** yet install a target system from arbitrary local ISO media.

## Native bootstrap backends

| Distribution | Native tool | Status |
|---|---|---|
| Debian | `debootstrap` | Base root bootstrap |
| Ubuntu | `debootstrap` | Base root bootstrap |
| Arch Linux | `pacstrap` | Base + kernel + firmware bootstrap |
| Fedora | `dnf --installroot` | Core group bootstrap |
| Alpine Linux | `apk --root` | `alpine-base` bootstrap |
| Void Linux | `xbps-install -r` | `base-system` bootstrap |

Installed-system identification also recognizes openSUSE, Gentoo and NixOS. These three are **not** bootstrap backends yet; recognition is not a claim of installability.

## Safety model

- `--plan-bootstrap` is read-only and prints the native command plan.
- Execution is a separate `--execute-bootstrap` operation.
- Execution requires root, an existing empty target directory, an exact mounted filesystem, and `--confirm-target` matching the canonical path.
- Native tools are invoked with argument vectors via `execvp`; no shell command string is evaluated.
- Gamma Installer does not automatically select, format or mount a disk.
- The TUI validates that the cfdisk target is a whole-disk block device and requires the user to type its exact path before launching cfdisk.
- Package signature verification and upstream TLS defaults are preserved.

## Important scope boundary

The current 1.0.0 code can prepare and execute a base-system bootstrap into an existing, empty, already-mounted target filesystem. It is **not yet a complete bootable installer**. It does not yet automate filesystem creation/mounting, complete user/locale/network configuration, fstab generation for every distribution, initramfs setup for every distribution, or bootloader installation. A successful bootstrap is not yet a bootable installation.

Native installation workflows for all six current bootstrap backends are documented in [docs/DISTRIBUTION_WORKFLOWS.md](docs/DISTRIBUTION_WORKFLOWS.md), with individual guides for [Debian](docs/DEBIAN_WORKFLOW.md), [Ubuntu](docs/UBUNTU_WORKFLOW.md), [Arch](docs/ARCH_LINUX_WORKFLOW.md), [Fedora](docs/FEDORA_WORKFLOW.md), [Alpine](docs/ALPINE_WORKFLOW.md), and [Void](docs/VOID_WORKFLOW.md). These are workflow specifications; they do not imply that post-bootstrap configuration is already automated. The full staged roadmap is in [docs/INSTALLATION_PLAN.md](docs/INSTALLATION_PLAN.md).

## Build

Requirements: Linux, CMake 3.16+, a C++20 compiler.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Usage

Launch the TUI:

```sh
sudo ./build/gamma-installer --wizard
```

List native bootstrap backends:

```sh
./build/gamma-installer --list-backends
```

Generate a read-only plan (the target must already exist and be empty):

```sh
mkdir -p /mnt/gamma-root
./build/gamma-installer --plan-bootstrap \
  --distro debian --release trixie --target /mnt/gamma-root
```

Execute only after the target filesystem has been partitioned, formatted and mounted manually:

```sh
sudo ./build/gamma-installer --execute-bootstrap \
  --distro debian --release trixie \
  --target /mnt/gamma-root \
  --confirm-target /mnt/gamma-root
```

The confirmation must match the canonical target path printed by the plan. If the path resolves differently, execution is refused.

Optional package names can be repeated with `--package NAME`. A custom repository can be supplied with `--repository URL` for Debian, Ubuntu, Alpine and Void. Arch and Fedora intentionally use the host's native mirror/repository configuration.

## Diagnostics

```sh
./build/gamma-installer --detect-runtime
./build/gamma-installer --inspect-source /path/to/source
./build/gamma-installer --identify-distro /path/to/extracted/root
```

Detection supports Debian, Ubuntu, Arch, Fedora, Alpine, Void, openSUSE, Gentoo and NixOS.

## Upstream installation references

- Debian/Ubuntu: [debootstrap manual](https://manpages.debian.org/debootstrap)
- Arch: [ArchWiki Installation guide](https://wiki.archlinux.org/title/Installation_guide), [pacstrap(8)](https://man.archlinux.org/man/pacstrap.8), [GRUB](https://wiki.archlinux.org/title/GRUB)
- Fedora: [DNF command reference](https://dnf.readthedocs.io/en/latest/command_ref.html)
- Alpine: [apk documentation](https://docs.alpinelinux.org/apk.html)
- Void: [Void chroot installation guide](https://docs.voidlinux.org/installation/guides/chroot.html)

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [docs/ADDING_A_DISTRIBUTION.md](docs/ADDING_A_DISTRIBUTION.md). New support is not advertised as stable until it has unit tests and a disposable-VM bootstrap test.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
