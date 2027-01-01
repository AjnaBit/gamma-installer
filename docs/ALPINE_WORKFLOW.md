# Alpine Linux installation workflow

Alpine's preferred installation model differs from a generic package-manager bootstrap. The standard interactive installation uses `setup-alpine`; the system-disk path uses `setup-disk`. Gamma currently has an `apk --root` base bootstrap, which must not be described as equivalent to the complete native setup scripts.

## 1. Source and base bootstrap

The current Gamma backend initializes the target package database and installs `alpine-base` from the selected branch repository:

```sh
apk --root <target-root> --initdb --repository <branch-main-repository> add alpine-base
```

The repository branch must match the intended Alpine release. Preserve APK repository trust and package verification.

The target still needs the right kernel, firmware, networking and boot-related packages for its architecture and the chosen boot mode. Do not assume `alpine-base` alone creates a general-purpose bootable disk installation.

## 2. Native System Disk route

Alpine's documented traditional installation route is:

1. Complete Alpine base configuration in an Alpine installation environment.
2. Prepare and mount the root filesystem at `/mnt`; mount the ESP under the target's `/boot` when using UEFI.
3. Run `setup-disk -m sys /mnt`.

The upstream System Disk guide states that `setup-disk` detects the filesystem layout, generates `/etc/fstab`, installs a bootloader selected by its configuration/environment, and transfers the running Alpine system's configuration to disk.

This workflow depends on Alpine's own live/configured userspace. Gamma cannot safely invoke it from an arbitrary Debian/Fedora Live Session without first providing a compatible Alpine userspace and validating its setup scripts. The generic `apk --root` backend and the Alpine `setup-disk` route are separate integration paths.

## 3. Filesystems and boot mode

For a manual Alpine layout, root is required. UEFI needs an EFI System Partition mounted where the selected bootloader expects it. Alpine documents Syslinux/extlinux for the traditional BIOS path and GRUB for UEFI or layouts that need GRUB features. The actual bootloader must be selected explicitly; automatic selection needs validation against the live boot mode and target partition layout.

Alpine's manual-disk guide notes that filesystem modules and root filesystem parameters must be available to the initramfs/boot configuration. More complex RAID, LVM or encrypted-root layouts require additional setup and are outside the initial Gamma profile.

## 4. Initramfs

Alpine uses `mkinitfs` for initramfs creation. When using the native `setup-disk` path, the setup scripts handle the usual configuration. For a custom `apk --root` install, Gamma must ensure the Alpine kernel package and matching initramfs are present and invoke the target's `mkinitfs` with the target configuration. Verify root filesystem modules and root device parameters before declaring success.

## 5. Gamma implementation and verification status

Gamma Installer 1.0.0 uses `apk --root --initdb` to bootstrap `alpine-base`. Before that transaction it writes the selected release's matching `main` and `community` URLs to the target's `/etc/apk/repositories`. The community repository is needed for the `shadow` package used by the finalizer.

The finalizer installs `linux-lts`, `mkinitfs`, `tzdata`, `networkmanager`, `sudo`, `shadow`, XKB and the BIOS/UEFI GRUB subpackage. It uses Alpine's `adduser` and `wheel` group, sets the password through `chpasswd`, generates initramfs using the target's `mkinitfs` configuration, and enables NetworkManager with OpenRC's `rc-update`.

This is Gamma's custom `apk --root` flow; it does **not** run Alpine's complete `setup-alpine` / `setup-disk` scripts. The target root and optional ESP must already be mounted, and Gamma generates fstab using the selected filesystem UUIDs.

**Verification boundary:** plan-generation tests cover the Alpine backend, but Alpine is not yet present in the disposable-VM first-boot matrix. The custom bootloader, initramfs, OpenRC service and account flow need Alpine guest acceptance before this backend is declared fully supported.

## Official references

- [Alpine User Handbook — setup-alpine](https://docs.alpinelinux.org/user-handbook/0.1a/Installing/setup_alpine.html)
- [Alpine System Disk Mode](https://wiki.alpinelinux.org/wiki/System_Disk_Mode)
- [Alpine Installation](https://wiki.alpinelinux.org/wiki/Installation)
- [Alpine manual disk setup](https://wiki.alpinelinux.org/wiki/Setting_up_disks_manually)
