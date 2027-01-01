# Gamma Installer

**One Core. Multiple Native Bootstrap Backends. No Distro Lock-in.**

Gamma Installer is an independent C++20 Linux installer project. The project remains on the **1.0.0 development line**.

## Interactive TUI

Run `sudo ./build/gamma-installer --wizard` from a Linux TTY or Live Session. With no arguments in an interactive terminal, the wizard starts automatically.

The TUI has no ncurses dependency and uses the Gamma ASCII identity with a lightweight terminal interface.

Current workflow:
1. Inspect the current Live Session and host architecture.
2. Partition manually with `cfdisk`.
3. Format a root partition as ext4 or XFS and, for UEFI, an EFI System Partition as FAT32. Each formatting operation requires typing the exact partition path.
4. Mount the selected target under a user-chosen directory (default `/mnt/gamma-root`).
5. Run a native Netinstall/base-system bootstrap.
6. Run the distribution-specific finalization stage to write fstab and system identity, create an administrator account, install kernel/initramfs/networking/GRUB components, and verify boot artifacts.

The storage wizard does not create the partition table itself: the user uses cfdisk. It currently supports ext4/XFS root and a FAT32 ESP; swap, Btrfs subvolume layouts, LVM, LUKS and RAID are not supported by the automated storage flow.

## Native base bootstrap backends

| Distribution | Native tool | Status |
|---|---|---|
| Debian | `debootstrap` | Base root bootstrap |
| Ubuntu | `debootstrap` | Base root bootstrap |
| Arch Linux | `pacstrap` | Base + kernel + firmware bootstrap |
| Fedora | `dnf --installroot` | Core group bootstrap |
| Alpine Linux | `apk --root` | `alpine-base` bootstrap |
| Void Linux | `xbps-install -r` | `base-system` bootstrap |
| Rocky Linux 10 | `dnf --installroot` | BaseOS + AppStream with RPM GPG checking |
| AlmaLinux 10 | `dnf --installroot` | BaseOS + AppStream with RPM GPG checking |

Installed-system identification also recognizes openSUSE, Gentoo, NixOS, Linux Mint, Pop!_OS, Zorin OS, elementary OS, MX Linux, Manjaro, EndeavourOS, Artix, CentOS Stream, Oracle Linux, Mageia, OpenMandriva, Solus, Clear Linux and PCLinuxOS. These extra IDs are **detection-only** unless separately listed in the native backend table; ID-family similarity is not treated as install support.

## Finalization profiles

The TUI includes a distribution-specific finalizer for the eight current bootstrap backends:

- Debian: APT, Debian kernel, initramfs-tools and GRUB.
- Ubuntu: APT, Ubuntu kernel, initramfs-tools and GRUB.
- Arch: pacman, mkinitcpio and GRUB.
- Fedora: DNF installroot, dracut and GRUB2.
- Alpine: apk, mkinitfs and GRUB.
- Void: XBPS, dracut and GRUB.
- Rocky Linux: DNF, kernel meta-package, dracut and GRUB2.
- AlmaLinux: DNF, kernel meta-package, dracut and GRUB2.

The finalizer verifies the mounted root/ESP UUIDs before running, writes fstab using UUIDs, configures hostname/locale/timezone/keyboard, creates a user, and sets its password through `chpasswd`. Gamma reads the password twice with terminal echo disabled and streams it to the target through stdin; it is not placed in command arguments, environment variables, plan output or logs. It then enables networking and verifies kernel/initramfs/GRUB outputs. Debian i386 BIOS finalization is supported when running the 32-bit build; the other initial profiles remain x86_64, and UEFI remains x86_64-only.

The optional **Gamma Adaptive Tuning** step detects live RAM, CPU threads, battery presence and rotational storage. It selects the ultra-low/low/balanced/standard profile, configures existing ZRAM/TLP/preload/EarlyOOM services according to Gamma's policy, writes `/etc/gamma/adaptive-tuning.conf`, and migrates `/home/gamma/.e` to the new user when present. It does not install optional tuning packages that are absent from the target. See [docs/GAMMA_ADAPTIVE_TUNING.md](docs/GAMMA_ADAPTIVE_TUNING.md). BIOS mode checks that the selected boot disk is the parent disk of the mounted root partition. UEFI currently uses the x86_64 removable/fallback GRUB path and does not configure Secure Boot.

**These are implemented code paths, not yet a claim of complete tested support.** Host-native utilities are required for the selected backend; for example, Fedora finalization needs DNF on the live host, Alpine needs apk, and Void needs compatible XBPS plus its trusted signing keys.

## Safety model

- Bootstrap planning is read-only; execution is a separate operation.
- Storage formatting requires root, an unmounted partition, and a typed confirmation containing the exact canonical device path.
- Root and ESP are formatted separately; no automatic whole-disk partitioning is performed.
- The target root and ESP must be mounted and their UUIDs must still match the reviewed finalization plan.
- BIOS bootloader installation requires a whole-disk device and checks that it contains the mounted root partition.
- Native package tools are called with argument vectors; the installer does not assemble shell command strings.
- Package signature checks and TLS verification are not disabled.

## Important scope and validation boundary

The current 1.0.0 code includes storage preparation, eight native base bootstrap plans, and eight post-bootstrap finalization profiles. CI is now configured to run disposable BIOS blank-disk installation and first-boot acceptance for all eight backends: Debian, Ubuntu, Arch, Fedora, Alpine, Void, Rocky Linux and AlmaLinux. Seven use upstream cloud guest images; Void uses a bootable guest assembled from the official Void rootfs. An i386 executable build and a separate Gamma Legacy ISO QEMU boot smoke remain separate jobs. A configured test is not a passing test: consult the current Actions run and uploaded logs before treating any backend as accepted.

- Every backend has a dedicated blank-disk installation path in the VM test matrix; acceptance requires the corresponding job to complete successfully and boot the newly installed disk.
- The Void test builds a disposable native Void guest from the official rootfs, then uses that guest's XBPS environment to install onto a second virtual disk.
- Gamma's official i386 ISO boot smoke only verifies that the live ISO starts under QEMU; it does not install Gamma onto a blank disk.
- Local ISO installation is not implemented; ISO inspection only recognizes ISO 9660 or known mounted-media layouts.
- A dedicated Gamma Initramfs/Early Userspace installer runtime image has not been built and tested.
- Secure Boot, cross-architecture installation, swap, Btrfs subvolumes, LVM, LUKS and RAID are outside the current automated path.
- UEFI finalization currently targets x86_64 firmware only.
- The VM acceptance workflow currently exercises BIOS installations. It does not certify UEFI first boot or hardware installations.

Do not install on a machine containing important data until the matching distribution/firmware path has passed the disposable-VM first-boot acceptance test.

## Build

Requirements: Linux, CMake 3.16+, a C++20 compiler.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Usage

Launch the TUI from a Live Session:

```sh
sudo ./build/gamma-installer --wizard
```

The guided order is: cfdisk → format/mount → Netinstall → finalization. The target root path selected during storage preparation must be reused in the bootstrap step.

Command-line diagnostics:

```sh
./build/gamma-installer --version
./build/gamma-installer --list-backends
./build/gamma-installer --detect-runtime
./build/gamma-installer --inspect-source /path/to/source
./build/gamma-installer --identify-distro /path/to/extracted/root
```

For the native workflow requirements for each distribution, see [docs/DISTRIBUTION_WORKFLOWS.md](docs/DISTRIBUTION_WORKFLOWS.md). The staged release gates are in [docs/INSTALLATION_PLAN.md](docs/INSTALLATION_PLAN.md).

## Upstream installation references

- Debian/Ubuntu: [debootstrap(8)](https://manpages.debian.org/trixie/debootstrap/debootstrap.8.en.html), [update-initramfs(8)](https://manpages.debian.org/trixie/initramfs-tools/update-initramfs.8.en.html)
- Arch: [ArchWiki Installation guide](https://wiki.archlinux.org/title/Installation_guide), [pacstrap(8)](https://man.archlinux.org/man/pacstrap.8), [GRUB](https://wiki.archlinux.org/title/GRUB)
- Fedora: [DNF Command Reference](https://dnf.readthedocs.io/en/latest/command_ref.html), [Fedora GRUB2 guide](https://docs.fedoraproject.org/en-US/quick-docs/grub2-bootloader/)
- Alpine: [Alpine User Handbook](https://docs.alpinelinux.org/user-handbook/0.1a/Installing/setup_alpine.html), [System Disk Mode](https://wiki.alpinelinux.org/wiki/System_Disk_Mode)
- Void: [Void chroot installation guide](https://docs.voidlinux.org/installation/guides/chroot.html), [Kernel and initramfs](https://docs.voidlinux.org/config/kernel.html)
- Rocky Linux 10: [Installation guide](https://docs.rockylinux.org/10/guides/installation/), [release lifecycle](https://docs.rockylinux.org/releases/)
- AlmaLinux 10: [Installation guide](https://wiki.almalinux.org/documentation/installation-guide)

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) and [docs/ADDING_A_DISTRIBUTION.md](docs/ADDING_A_DISTRIBUTION.md). A distribution is only labelled fully supported after a disposable VM has installed it to a blank virtual disk, rebooted from that disk, and passed first-boot checks.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).


See [Finalization Engine](docs/FINALIZATION_ENGINE.md) for the supported user-account and keyboard configuration workflow and its limitations.
