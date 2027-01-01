# Ubuntu installation workflow

This document records the Ubuntu-native workflow for Gamma Installer. Ubuntu uses the Debian `debootstrap` mechanism, but it is a separate target profile: release codenames, mirrors, package selection and boot packages must be Ubuntu-specific.

## 1. Source and base bootstrap

Gamma's current Ubuntu backend creates a `debootstrap` plan using the selected Ubuntu release codename. The normal amd64 mirror is:

```text
https://archive.ubuntu.com/ubuntu
```

For architectures served through Ubuntu Ports, use the appropriate Ports mirror instead (for example, `https://ports.ubuntu.com/ubuntu-ports`). Gamma currently selects the mirror using a simple host-architecture check and does not yet implement complete cross-architecture installation.

The bootstrap plan uses `--variant=minbase`. Preserve Release-file signature verification and the target release's archive metadata. Never silently bypass GPG checks to make a mirror work.

## 2. Target mounts and chroot

The target root and any separate `/boot` or EFI System Partition must already be mounted. The EFI System Partition is conventionally mounted at `/boot/efi` for the GRUB EFI flow.

Prepare the target's `/dev`, `/proc`, `/sys` and, where required, `/run` views before entering the target environment. Record every mount for orderly cleanup. Run package and system configuration tools against the target root, never the live host.

## 3. fstab

Generate the target `/etc/fstab` from the confirmed mount plan and filesystem UUIDs. Do not assume that `genfstab` is installed on Ubuntu, and do not copy the current live session's fstab. Validate the root and selected boot/ESP entries.

## 4. Kernel, initramfs and system packages

Inside the target, configure the Ubuntu release's APT sources and install an Ubuntu kernel metapackage appropriate to the selected architecture and flavour (the standard amd64 server path commonly uses `linux-generic`). Add the required base/system packages and the appropriate network configuration package set for the chosen edition.

Ubuntu uses the `initramfs-tools` family in the standard kernel path. Kernel package hooks normally create initramfs images; Gamma must verify a matching image for each installed kernel and use the target's native update-initramfs implementation if regeneration is required.

Set hostname, timezone, locale, keyboard, network configuration and user credentials in the target root. The exact networking package/configuration depends on the selected Ubuntu edition; do not assume every desktop/server flavour uses the same network stack.

## 5. Bootloader

Choose the GRUB package/platform based on firmware mode and architecture.

- BIOS: use the Ubuntu BIOS GRUB package path and install to the confirmed target disk.
- UEFI: use the appropriate architecture-specific EFI GRUB packages; on amd64 Secure Boot installations, preserve Ubuntu's signed GRUB and shim package path. Mount the ESP at the expected target path before configuring GRUB.
- A live environment booted in BIOS mode cannot be assumed to create NVRAM entries for a UEFI installation. Detect firmware mode explicitly.

Generate GRUB configuration inside the target. Verify bootloader files, EFI entries/fallback files where applicable, and kernel/initramfs references.

## 6. Gamma implementation and verification status

Gamma Installer 1.0.0 implements an Ubuntu-specific profile on the shared Debian-family engine:

1. The bootstrap adapter invokes `debootstrap --variant=minbase` with the selected Ubuntu codename and configured Ubuntu archive/Ports mirror.
2. The finalizer writes UUID-based `/etc/fstab`, hostname/hosts, locale, timezone, keyboard and sudoers configuration; installs `linux-generic`, `initramfs-tools`, NetworkManager, `sudo`, `passwd` and BIOS/UEFI GRUB packages; regenerates initramfs and GRUB configuration; and checks the expected boot files.
3. It creates the requested account in the `sudo` group. Password setup uses `chpasswd` from Ubuntu's `passwd` package. Gamma reads the password twice with terminal echo disabled and passes it over stdin to the chroot; the secret is not part of argv, environment variables, plan output or a temporary file.

APT and dpkg are configured for noninteractive operation with explicit conffile handling, preventing package configuration dialogs from blocking automated installs.

**Verification boundary:** Ubuntu has a separate disposable blank-disk CI path. It must complete full finalization and boot the target disk without installer media before it can be considered accepted. Debian passing does not prove Ubuntu's archive, kernel, shim/GRUB and first-boot path.

## Official references

- [Ubuntu debootstrap(8)](https://manpages.ubuntu.com/manpages/noble/man8/debootstrap.8.html)
- [Ubuntu Installation Guide](https://ubuntu.com/server/docs)
- [Ubuntu GRUB installation manual](https://manpages.ubuntu.com/manpages/noble/man8/grub-install.8.html)
