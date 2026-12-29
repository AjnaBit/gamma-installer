# Finalization engine

The finalization wizard is run after the root partition and optional EFI System Partition have been formatted, mounted, and populated by a successful native base bootstrap.

## Inputs verified before execution

- The target root is an exact mountpoint.
- The mounted root filesystem UUID and filesystem type match the reviewed plan.
- In UEFI mode, the ESP is mounted at the selected target path and its UUID matches.
- In BIOS mode, the selected boot device is a whole-disk block device and its parent relationship matches the mounted root partition.
- The requested account, hostname, timezone and distribution profile pass validation.
- The operation requires root and a TTY, because the account password is entered interactively through the target's `passwd` program.

## Distribution-specific finalization

| Distribution | Kernel/initramfs | Networking | Bootloader |
|---|---|---|---|
| Debian | linux-image-amd64 + initramfs-tools | NetworkManager | GRUB |
| Ubuntu | linux-generic + initramfs-tools | NetworkManager | GRUB |
| Arch | linux + mkinitcpio | NetworkManager | GRUB |
| Fedora | DNF installroot kernel/dracut | NetworkManager | GRUB2 |
| Alpine | linux-lts + mkinitfs | OpenRC NetworkManager | GRUB |
| Void | linux + dracut, XBPS reconfigure | runit NetworkManager service | GRUB |

The generated fstab uses filesystem UUIDs. System identity includes hostname, hosts file, C.UTF-8 locale, timezone, sudoers entry and an administrator account.

## Scope restrictions

- The current finalization profiles target x86_64 installs only. UEFI mode is also x86_64 only.
- UEFI uses GRUB's removable/fallback path and does not create NVRAM boot entries.
- Secure Boot is not configured or certified.
- The current storage path does not support swap, Btrfs subvolumes, LVM, LUKS or RAID.
- Alpine and Void require their native host package tools and trusted repositories/keys.
- Cross-architecture and foreign bootstrap/chroot workflows are not supported.
- A successful finalizer command sequence is not a first-boot test.

## Release acceptance

Do not label a distribution fully supported until CI installs it to a disposable blank QEMU disk, reaches the target system after rebooting without the installer media, and checks root mount, fstab, user, network, kernel, initramfs and bootloader artifacts.


Alpine's bootloader packages are architecture-specific subpackages of GRUB: the x86_64 live-finalizer selects `grub-efi` for UEFI and `grub-bios` for BIOS. Initramfs generation uses the target's `/etc/mkinitfs/mkinitfs.conf` with `mkinitfs -c ... -b /`. See the [Alpine package index for grub-bios](https://pkgs.alpinelinux.org/package/edge/main/x86_64/grub-bios) and [grub-efi](https://pkgs.alpinelinux.org/package/edge/main/x86_64/grub-efi). Void UEFI uses the `grub-x86_64-efi` package documented in the [Void chroot installation guide](https://docs.voidlinux.org/installation/guides/chroot.html).


## User account and keyboard

The finalization wizard asks for an optional full name, a login name, keyboard layout, layout-switch shortcut, and timezone. The account is created in the target system and added to the distribution's administrative group (`sudo` on Debian/Ubuntu, `wheel` on Arch/Fedora/Alpine/Void). The password is entered twice by the distribution's `passwd` tool in the interactive terminal; it is never stored in the plan, a config file, or command-line arguments.

Supported quick keyboard choices in the TUI are US (`us`), French (`fr`), Arabic (`ara`), German (`de`) and Spanish (`es`). The selected XKB layout and optional variant are written to `/etc/X11/xorg.conf.d/00-keyboard.conf`. Debian and Ubuntu also receive `/etc/default/keyboard`. The default language-switch shortcut is Alt+Shift; Ctrl+Shift, Super+Space and no shortcut are also available. This configures XKB/X11; a separate virtual-console keymap selector is not yet exposed.
