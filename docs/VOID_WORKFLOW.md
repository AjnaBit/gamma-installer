# Void Linux installation workflow

Void's official chroot guide provides a detailed path for installing from another Linux environment. This makes it a useful model for Gamma's cross-distribution installation design, but it also exposes requirements that the current simplified XBPS backend does not yet implement.

## 1. Source and base bootstrap

Void offers an XBPS bootstrap path and a ROOTFS tarball path. The XBPS method requires XBPS on the host (the handbook notes that a non-Void host needs a compatible statically linked XBPS). A glibc x86_64 repository example is:

```sh
REPO=https://repo-default.voidlinux.org/current
XBPS_ARCH=x86_64 xbps-install -S -r <target-root> -R "$REPO" base-system
```

The correct repository and architecture must be selected. Void distinguishes glibc and musl repositories and supports architecture values such as `x86_64`, `x86_64-musl`, `i686`, `aarch64` and `aarch64-musl`.

The official guide also copies the trusted XBPS RSA keys from the installation medium into `<target-root>/var/db/xbps/keys` before bootstrapping. Gamma must preserve this trust setup; it must not disable signature verification. On aarch64, the guide says a kernel package such as `linux` must be installed in addition to `base-system`.

## 2. Filesystems and fstab

The user prepares and mounts the root filesystem and, for UEFI, mounts the FAT32 ESP at `/boot/efi`. Void's `xgenfstab` utility (provided by `xtools`) can create entries using UUIDs:

```sh
xgenfstab -U <target-root> > <target-root>/etc/fstab
```

Gamma must validate root, ESP and optional swap entries before entering the new system.

## 3. Target configuration

Void documents entering the target with `xchroot <target-root> /bin/bash` (from `xtools`). Configure `/etc/hostname`, `/etc/rc.conf`, glibc locales when applicable, a root password or privileged user, and the required runit services. Void does not use systemd; service enablement follows runit conventions and must be handled through the target's service links/configuration.

## 4. Kernel and initramfs

Void uses dracut by default to create initramfs images for installed kernels. Its documented finalization operation is:

```sh
xbps-reconfigure -fa
```

This reconfigures installed packages, causes dracut to generate initramfs images and refreshes GRUB configuration. Gamma must verify the generated initramfs and boot configuration after the command.

## 5. Bootloader

The official chroot guide documents GRUB for both firmware classes:

- BIOS: install the `grub` package, then `grub-install <whole-disk>`.
- x86_64 UEFI: install `grub-x86_64-efi`, mount the ESP at `/boot/efi`, then run `grub-install --target=x86_64-efi --efi-directory=/boot/efi --bootloader-id=Void`.
- Other architectures need their matching GRUB EFI package/platform.
- UEFI may require mounting efivarfs. Removable/non-compliant firmware may require the fallback path; this must be an explicit, tested option rather than assumed.

After installing the bootloader, run `xbps-reconfigure -fa`, exit the chroot, unmount cleanly and test boot from the target disk.

## 6. Current Gamma backend gaps

The current Gamma Void backend runs `xbps-install -S -R <repo> -r <target> base-system` but does not yet copy the installation-media RSA keys or set `XBPS_ARCH`. It assumes the live host architecture and a compatible host XBPS installation. Those assumptions must be made explicit and corrected before claiming reliable cross-environment or cross-architecture Void support. It also does not generate fstab, enter/configure the target, verify dracut output or install GRUB.

## Official references

- [Void Handbook — Installation via chroot](https://docs.voidlinux.org/installation/guides/chroot.html)
- [Void Handbook — Kernel and initramfs](https://docs.voidlinux.org/config/kernel.html)
- [Void Handbook — Live installation guide](https://docs.voidlinux.org/installation/live-images/guide.html)
- [Void XBPS documentation](https://docs.voidlinux.org/xbps/index.html)
