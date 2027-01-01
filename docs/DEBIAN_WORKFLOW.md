# Debian installation workflow

This document describes the Debian-native path Gamma must implement after preparing a target filesystem. It is a workflow specification, not a claim that the current v1.0.0 binary performs every step.

## 1. Source and base bootstrap

Debian's `debootstrap` installs a basic Debian system from a named suite into a target directory. Gamma's current Debian backend creates this native plan:

```sh
debootstrap --arch=<target-architecture> --variant=minbase <suite> <target-root> https://deb.debian.org/debian
```

The current backend derives the target architecture from the live host. It does not yet provide a cross-architecture two-stage workflow. Do not add `--foreign` or `--second-stage` unless both stages are implemented and tested.

`minbase` contains required packages and APT. Debian Release-file signature checks must remain enabled; Gamma must not use `--no-check-sig` as a general workaround.

## 2. Target filesystem and chroot

The root filesystem and any separate `/boot` or EFI System Partition must already be mounted under the target root. The ESP is commonly mounted at `/boot/efi` when using the Debian GRUB EFI packages.

Before entering the target, the installer must arrange access to the target's device nodes, process information and kernel interfaces (at least `/dev`, `/proc`, `/sys`, and, when required, `/run`). Mount operations must be tracked so Gamma can clean them up after success or failure.

## 3. Filesystem table

Debian does not provide Arch's `genfstab` as a universal Debian tool. Gamma should generate `/etc/fstab` from the detected filesystem UUIDs (for example, obtained with `blkid`) and the validated mount plan. It must not guess device names or copy the live system's fstab.

The generated file must be checked for a root entry and the selected ESP/`/boot` entries before proceeding.

## 4. Kernel, initramfs and base configuration

Inside the target, use APT and the target's own repository configuration. A typical amd64 baseline includes:

- `systemd-sysv` for the expected systemd init integration.
- `linux-image-amd64` for the Debian kernel metapackage.
- `initramfs-tools` for initramfs generation.
- `locales`, `tzdata`, and the selected networking packages.
- `sudo` only when the chosen user policy requires it.

Kernel package installation normally invokes initramfs hooks. Gamma must still verify that a kernel and a matching initramfs exist under the target's `/boot`; `update-initramfs -c -k all` is the native explicit creation operation when required. Locale, timezone, hostname, network and user setup must be applied to the target, not the live host.

## 5. Bootloader

Select the path from the live firmware mode, target architecture, mounted partitions and Secure Boot policy.

- BIOS: install the Debian `grub-pc` path to the confirmed whole target disk.
- x86_64 UEFI: install the appropriate `grub-efi-amd64` packages and use the mounted ESP. Secure Boot requires the signed package path and compatible shim configuration.
- Other architectures require their matching GRUB platform and package names; do not hardcode x86_64.

Generate the target GRUB configuration after the bootloader packages and kernel are present. Verify the resulting EFI or BIOS files and that the configuration references the target kernel/initramfs.

## 6. Gamma implementation and verification status

Gamma Installer 1.0.0 implements a two-stage Debian path:

1. The bootstrap adapter runs `debootstrap --variant=minbase` for the selected suite into the mounted target.
2. The shared finalizer writes UUID-based `/etc/fstab`, hostname/hosts, locale, timezone, XKB settings and sudoers; installs the Debian kernel, `initramfs-tools`, NetworkManager, `sudo`, `passwd` and firmware-appropriate GRUB packages; generates initramfs and GRUB configuration; then verifies the kernel/initramfs/GRUB files.
3. The requested user is created with `useradd` in the `sudo` group. Password setup uses `chpasswd` from Debian's `passwd` package. Gamma reads it twice with terminal echo disabled and sends `username:password` through a pipe to the target chroot's stdin. It is not placed in process arguments, environment variables, plan output or temporary files.

APT execution is noninteractive and uses dpkg's `--force-confdef` and `--force-confold` options to avoid configuration prompts that previously stalled automated runs.

**Verification boundary:** plan-generation tests cover Debian. The CI workflow has a Debian blank-disk installation path, but a green build or successful bootstrap alone is not first-boot acceptance. The workflow must complete the finalizer and boot the installed disk without the live ISO before Debian can be marked fully accepted. Debian i386 is BIOS-only in the current compatibility scope; UEFI finalization requires x86_64.

## Official references

- [Debian debootstrap(8)](https://manpages.debian.org/trixie/debootstrap/debootstrap.8.en.html)
- [Debian initramfs-tools update-initramfs(8)](https://manpages.debian.org/trixie/initramfs-tools/update-initramfs.8.en.html)
- [Debian Installation Guide](https://www.debian.org/releases/stable/amd64/)
