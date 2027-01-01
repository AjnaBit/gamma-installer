# Native distribution workflow reference

Gamma Installer keeps one shared user experience but delegates installation details to native distribution workflows. These documents describe the native tools and post-bootstrap operations that each adapter must respect.

## Implemented base-bootstrap backends

| Distribution | Native base tool | Workflow reference | Finalizer profile |
|---|---|---|---|
| Debian | `debootstrap` | [Debian workflow](DEBIAN_WORKFLOW.md) | APT, kernel/initramfs-tools, passwd/chpasswd, GRUB |
| Ubuntu | `debootstrap` | [Ubuntu workflow](UBUNTU_WORKFLOW.md) | APT, linux-generic, passwd/chpasswd, GRUB/shim |
| Arch Linux | `pacstrap` | [Arch workflow](ARCH_LINUX_WORKFLOW.md) | pacman, mkinitcpio, shadow/chpasswd, GRUB |
| Fedora | `dnf --installroot` | [Fedora workflow](FEDORA_WORKFLOW.md) | DNF, dracut, shadow-utils/chpasswd, GRUB2 |
| Rocky Linux 10 | `dnf --installroot` | [Rocky workflow](ROCKY_LINUX_WORKFLOW.md) | DNF, kernel meta-package/dracut, shadow-utils, GRUB2 |
| AlmaLinux 10 | `dnf --installroot` | [AlmaLinux workflow](ALMALINUX_WORKFLOW.md) | DNF, kernel meta-package/dracut, shadow-utils, GRUB2 |
| Alpine Linux | `apk --root` | [Alpine workflow](ALPINE_WORKFLOW.md) | APK, mkinitfs, shadow/chpasswd, OpenRC, GRUB |
| Void Linux | `xbps-install -r` | [Void workflow](VOID_WORKFLOW.md) | XBPS, dracut, shadow/chpasswd, runit, GRUB |

## Detection-only distributions

openSUSE, Gentoo and NixOS can currently be identified from their installed-system metadata, but Gamma does not yet have native bootstrap adapters for them. They are not counted as installable targets.

## Shared installation stages

All eight current bootstrap targets need the same high-level stages, but the native implementation differs:

1. Detect firmware mode, architecture, target disks and installation source.
2. Partition with the shared Storage Manager (manual mode uses `cfdisk`); format and mount only after separate confirmation.
3. Build and review a read-only distribution-specific bootstrap plan.
4. Deploy the base root using the native tool listed above.
5. Generate target fstab from the verified mount map.
6. Configure hostname, locale, timezone, user, networking and target-specific services.
7. Install/verify kernel and generate initramfs using the distribution's native tooling.
8. Install/configure the bootloader for the detected firmware and architecture.
9. Unmount, reboot a disposable VM from the target disk, and verify first boot.

The code has native bootstrap and finalization plans for the eight rows above, including distro-specific kernel/initramfs, account/password, networking and GRUB steps. CI is configured to install each backend to a disposable blank VM disk and verify first boot: seven distro jobs use upstream cloud guest images, while Void uses a bootable guest assembled from the official Void rootfs. These jobs are acceptance tests, not a declaration that every backend has already passed. Treat a backend as accepted only after its corresponding current Actions job succeeds and the installed disk reaches its first-boot login prompt.

## Design rules

- Do not replace native package managers with a single generic package manager.
- Keep package signatures and TLS verification enabled.
- Keep storage operations separate from distro adapters.
- A command plan must use argument vectors, not shell command strings.
- Treat release, architecture, repository family (for example Void glibc/musl), firmware mode, and boot partition mountpoints as explicit validated inputs.
- Do not mark a distribution as a complete installer until its disposable-VM first-boot acceptance test passes.
