# Native distribution workflow reference

Gamma Installer keeps one shared user experience but delegates installation details to native distribution workflows. These documents describe the native tools and post-bootstrap operations that each adapter must respect.

## Implemented base-bootstrap backends

| Distribution | Native base tool | Workflow reference | Current code boundary |
|---|---|---|---|
| Debian | `debootstrap` | [Debian workflow](DEBIAN_WORKFLOW.md) | Base root only |
| Ubuntu | `debootstrap` | [Ubuntu workflow](UBUNTU_WORKFLOW.md) | Base root only |
| Arch Linux | `pacstrap` | [Arch workflow](ARCH_LINUX_WORKFLOW.md) | Base + kernel + firmware bootstrap |
| Fedora | `dnf --installroot` | [Fedora workflow](FEDORA_WORKFLOW.md) | Core group only |
| Alpine Linux | `apk --root` | [Alpine workflow](ALPINE_WORKFLOW.md) | `alpine-base` only |
| Void Linux | `xbps-install -r` | [Void workflow](VOID_WORKFLOW.md) | `base-system` only |

## Detection-only distributions

openSUSE, Gentoo and NixOS can currently be identified from their installed-system metadata, but Gamma does not yet have native bootstrap adapters for them. They are not counted as installable targets.

## Shared installation stages

All six current bootstrap targets need the same high-level stages, but the native implementation differs:

1. Detect firmware mode, architecture, target disks and installation source.
2. Partition with the shared Storage Manager (manual mode uses `cfdisk`); format and mount only after separate confirmation.
3. Build and review a read-only distribution-specific bootstrap plan.
4. Deploy the base root using the native tool listed above.
5. Generate target fstab from the verified mount map.
6. Configure hostname, locale, timezone, user, networking and target-specific services.
7. Install/verify kernel and generate initramfs using the distribution's native tooling.
8. Install/configure the bootloader for the detected firmware and architecture.
9. Unmount, reboot a disposable VM from the target disk, and verify first boot.

The current code implements native base bootstrap plans plus a TTY storage-preparation and distro-specific finalization path for all six rows. The finalizer is unit-tested at plan-generation level only; the complete install and first-boot behavior remain unverified in QEMU. Workflow documents are design references, not support claims.

## Design rules

- Do not replace native package managers with a single generic package manager.
- Keep package signatures and TLS verification enabled.
- Keep storage operations separate from distro adapters.
- A command plan must use argument vectors, not shell command strings.
- Treat release, architecture, repository family (for example Void glibc/musl), firmware mode, and boot partition mountpoints as explicit validated inputs.
- Do not mark a distribution as a complete installer until its disposable-VM first-boot acceptance test passes.
