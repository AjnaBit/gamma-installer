# Arch Linux native installation workflow

This note records the Arch-specific sequence used when designing Gamma Installer's Arch adapter. The upstream ArchWiki remains the source of truth; commands and package choices must be rechecked against the selected Arch installation media and current documentation.

## Live environment and prerequisites

Arch's installation guide assumes the machine has booted the official installation medium. The live environment provides the Arch installation scripts, including `pacstrap`, `genfstab` and `arch-chroot`. Gamma can also be launched from another distribution's live environment, but the Arch native tools must then be installed and compatible with the host environment.

## Storage

Gamma's current TUI can launch `cfdisk` on a whole-disk block device after an explicit device-path confirmation. Partition table changes are made by cfdisk itself. The user must still create filesystems and mount the target root and any separate boot/EFI partitions manually. Gamma 1.0 does not yet own filesystem creation or mount orchestration.

## Base system

The current Arch backend follows the ArchWiki's example base deployment:

```sh
pacstrap -K /mnt base linux linux-firmware
```

In Gamma's plan, `/mnt` is replaced by the canonical target path, and additional package names are passed as separate arguments. The `-K` option initializes an empty target pacman keyring. Do not disable package signature checks to work around keyring or mirror problems.

## Configure the installed system

The ArchWiki documents generating persistent filesystem entries using UUIDs:

```sh
genfstab -U /mnt >> /mnt/etc/fstab
```

The result must be inspected before rebooting. The guide then uses `arch-chroot -S /mnt` to configure the new system from inside its own root. Typical configuration tasks include timezone, locale, hostname, user accounts, networking and bootloader setup. Some systemd tools need a running D-Bus and cannot simply be assumed to work inside a chroot.

Kernel packages normally provide mkinitcpio presets and hooks; verify that the target contains the expected initramfs image and preset rather than assuming that package installation alone proves it.

## Bootloader

GRUB must be configured from the installed target's environment. UEFI installation requires an EFI System Partition mounted at the selected ESP path, and the live installation medium should itself have been booted in UEFI mode when creating NVRAM entries. BIOS installation uses a different target (the whole disk) and different GRUB platform. Do not infer firmware mode only from the target partition table.

## Current Gamma implementation and verification status

Gamma Installer 1.0.0 bootstraps Arch with `pacstrap -K <target> base linux linux-firmware`. Its finalizer installs the selected target's `mkinitcpio`, `networkmanager`, `sudo`, `shadow`, GRUB and XKB packages; creates the requested account in `wheel`; sets its password with `chpasswd`; enables NetworkManager through the target's systemd root; generates initramfs using `mkinitcpio -P`; and installs BIOS or x86_64 UEFI GRUB.

Gamma writes fstab from the verified mount UUIDs rather than relying on host `genfstab`. Password input is hidden and passed to the target password utility over stdin, not argv or logs.

**Verification boundary:** unit tests verify the generated Arch plan. The cloud-guest CI job tests the installer binary in an Arch guest, but the current matrix does not run a blank-disk Arch install and first-boot acceptance. Arch is therefore implemented as a backend, not yet certified as a complete end-to-end installation.

## Official references

- [ArchWiki Installation guide](https://wiki.archlinux.org/title/Installation_guide)
- [ArchWiki pacstrap](https://wiki.archlinux.org/title/Pacstrap)
- [pacstrap(8)](https://man.archlinux.org/man/pacstrap.8)
- [ArchWiki pacman](https://wiki.archlinux.org/title/Pacman)
- [ArchWiki mkinitcpio](https://wiki.archlinux.org/title/Mkinitcpio)
- [ArchWiki GRUB](https://wiki.archlinux.org/title/GRUB)
