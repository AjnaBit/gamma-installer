# Gamma Installer 1.0 — Universal Installation Plan

This document defines the implementation path for turning the current native base-system bootstrap framework into a complete, bootable Linux installer. The project remains on the 1.0 development line; this is a staged completion plan, not a claim that these capabilities already exist.

## Current verified scope

The 1.0 code now contains a lightweight TUI storage preparation flow (manual cfdisk, ext4/XFS root formatting, optional FAT32 ESP formatting and mount), eight native base bootstrap backends, and eight distribution-specific finalization profiles. Rocky Linux 10 and AlmaLinux 10 use dedicated DNF installroot repo files with RPM signature checks enabled. The finalizer also exposes a CLI plan/execute path for automation and tests. The finalizer writes fstab/identity files, creates an administrator account, installs networking/kernel/initramfs/GRUB packages, and performs artifact checks. These code paths are not yet end-to-end VM-certified.

openSUSE, Gentoo, NixOS, Linux Mint, Pop!_OS, Zorin OS, elementary OS, MX Linux, Manjaro, EndeavourOS, Artix, CentOS Stream, Oracle Linux, Mageia, OpenMandriva, Solus, Clear Linux and PCLinuxOS are currently detection-only. A distribution must not be described as installable until it has a native backend and a successful disposable-VM install/first-boot acceptance run.

## Release-line milestones

### 1.0-A — VM coverage and backend verification
- Keep the six existing cloud-guest integration checks (Arch, Fedora, Rocky Linux 10, AlmaLinux 10, Debian and Ubuntu); expand blank-disk installation and first-boot acceptance from Debian/Ubuntu to each existing backend as its host tools and boot path are validated.
- Run Debian and Ubuntu blank-disk BIOS installs to secondary qcow2 disks, finalize user/kernel/initramfs/GRUB, reboot without the cloud image, and assert the serial login prompt.
- Run the official Gamma Legacy 2.7.2 i386 ISO under QEMU and preserve the screenshot/serial evidence. This is a live-ISO boot smoke, not a Gamma install test.
- Build the Gamma Installer executable as i386 in a separate CI job.
- Do not add new distribution adapters in this 1.0 cycle. Keep the scope fixed at the eight existing backends and use the available CI capacity to verify them.
- Separate detected, bootstrap-planned, bootstrap-executed and boot-tested status in reports.
- For each native backend, execute a real bootstrap into a disposable secondary virtual disk, then inspect the resulting root filesystem. Never run destructive tests against the CI runner disk.

### 1.0-B — Storage discovery and partition plan
- Enumerate block devices using stable identifiers (model, serial, size, transport, device path).
- Read existing partition tables and filesystem signatures without modifying them.
- Generate a declarative partition plan for BIOS/UEFI, GPT/MBR, EFI System Partition, root, optional swap and optional separate home.
- Add a human-readable review screen and explicit target-disk confirmation.
- Manual partition-table editing is available through cfdisk. Gamma formats ext4/XFS root and FAT32 ESP partitions only after exact-device confirmations; whole-disk automatic partitioning remains out of scope.

### 1.0-C — Storage execution
- Add a separate storage backend with explicit operations and precondition checks.
- Require an explicit whole-disk identity confirmation, not only a mount path.
- Re-read device identity immediately before each destructive operation.
- Create partition tables, partitions and filesystems only after a separate destructive-action confirmation.
- Mount in a controlled target tree and maintain a cleanup journal.
- Test failure, interruption and rollback behavior in disposable VMs.

### 1.0-D — Base deployment
- Execute the selected distro-native bootstrap backend (implemented for the eight current backends).
- Validate repository metadata and package signatures using upstream defaults.
- Record package-manager output and installation state.
- Mount required virtual filesystems for chroot/configuration phases.
- Verify essential files and package database before continuing.

### 1.0-E — System configuration
- Generate /etc/fstab from confirmed root/ESP UUIDs (implemented in the finalizer for the supported simple layouts).
- Configure hostname, locale, timezone, keyboard and networking.
- Create the requested user and configure privilege policy without embedding credentials in logs.
- Install kernel, firmware and distro-specific base packages where required.
- Generate initramfs using the target distribution's native tooling.

### 1.0-F — Bootloader and first boot
- Detect firmware mode (BIOS/UEFI) and architecture.
- Install/configure GRUB through the eight distro-specific finalization profiles (UEFI x86_64 fallback path; Secure Boot remains out of scope).
- Generate boot entries and verify referenced kernel/initramfs paths.
- Unmount cleanly, reboot the disposable VM from the installed disk, and verify first boot.
- A backend is labelled complete installer only after this end-to-end test passes.

## Architecture rules

1. Keep the shared core responsible for workflow orchestration, validation, progress, logs and recovery.
2. Keep distribution-specific package/bootstrap/initramfs/bootloader behavior inside adapters.
3. Keep storage operations in a separate backend; distro adapters must not partition disks.
4. Plans are inspectable and read-only. Execution is a separate explicit action.
5. Never build shell command strings. Execute argument vectors and validate every externally supplied token.
6. Do not disable signature verification or TLS checks to make a test pass.
7. CI uses disposable virtual disks and must never pass host block devices to the guest.
8. Report each support level truthfully: detected, bootstrap backend, VM bootstrap-tested, or complete installer.

## Acceptance criteria for a complete install

A clean QEMU guest must boot the installer, let the tester select a target disk and distribution, complete the installation, reboot from the target disk without the installation media, reach the installed system, and pass automated checks for root filesystem, fstab, user, network configuration, kernel, initramfs and bootloader. Preserve logs and VM metadata for every matrix entry.

## Current interactive 1.0.0 entry point

The current build includes a lightweight TTY wizard (`--wizard`, also launched automatically when no arguments are supplied from an interactive terminal). It can display runtime diagnostics, inspect ISO 9660 or recognized mounted-media layouts, launch cfdisk against a verified whole-disk block device after exact-path confirmation, plan/execute eight native base-system bootstrap backends, and plan/execute finalization from CLI for automated acceptance testing.

This is a usable **base-bootstrap workflow**, not yet the complete installation acceptance target:
- cfdisk remains a manual partition editor; the TUI now formats ext4/XFS root and FAT32 ESP partitions after typed confirmation and mounts the target.
- ISO inspection does not mean that arbitrary ISO media can be consumed as a package source. Local-ISO deployment remains unimplemented.
- Netinstall bootstraps the base root; a new finalization wizard applies distro-specific kernel/initramfs, account, networking and GRUB steps. Those steps still require full VM first-boot validation.
- Initramfs runtime detection exists, but a dedicated initramfs image/runtime with all required tools has not yet been built and tested.
- Gamma Adaptive Tuning is integrated as an optional finalization step and follows Gamma's live-profile migration policy; see [GAMMA_ADAPTIVE_TUNING.md](GAMMA_ADAPTIVE_TUNING.md).


## Distribution-native workflow references

The native workflow requirements are now documented for every existing bootstrap backend:
- Debian: `debootstrap`, target fstab, kernel/initramfs-tools and firmware-specific GRUB.
- Ubuntu: Ubuntu release/mirror and package profile on top of debootstrap, Ubuntu kernel/initramfs and signed EFI boot path where required.
- Arch: `pacstrap`, target `pacman`, mkinitcpio and GRUB; Gamma writes fstab from the verified mount map and executes target commands through chroot.
- Fedora: DNF installroot/releasever/repository configuration, kernel/dracut and Fedora GRUB/shim layout.
- Rocky Linux / AlmaLinux: DNF installroot with explicit upstream BaseOS/AppStream repository files, RPM GPG checks, the `kernel` meta-package (kernel image and required module packages), dracut and GRUB2.
- Alpine: `apk --root` versus the native `setup-alpine`/`setup-disk` System Disk path and `mkinitfs`.
- Void: XBPS repository and signing-key requirements, native `XBPS_ARCH` selection, dracut, runit and GRUB; Gamma writes fstab from the verified mount map and uses chroot.

See [docs/DISTRIBUTION_WORKFLOWS.md](DISTRIBUTION_WORKFLOWS.md) for the matrix and each distro-specific document. The current binary contains both base-bootstrap and finalization paths for all eight backends. Void key provisioning and native architecture selection are implemented for supported host architectures, but the full musl/cross-architecture matrix is not exposed. Alpine uses Gamma's custom `apk --root` flow; it does not invoke the full `setup-alpine`/`setup-disk` installer.


## Current v1.0.0 implementation additions

The TUI storage path now supports a manually partitioned disk, ext4/XFS root and optional FAT32 ESP, separate format confirmations, and target mounting. The bootstrap target validation accepts only the expected empty `/boot` or `/boot/efi` layout in addition to `lost+found`.

The finalization engine has plan-generation tests for all eight profiles: Debian, Ubuntu, Arch, Fedora, Rocky Linux 10, AlmaLinux 10, Alpine and Void. Execution checks root privileges, TTY, mounted root/ESP UUIDs, filesystem type and BIOS disk identity. It creates the requested user, then asks for the password twice with terminal echo disabled immediately before the `chpasswd` step; the credential is passed through stdin rather than argv or logs. These are implemented code paths, not proof that all eight targets boot. Current VM CI has Debian/Ubuntu blank-disk installation checks and cloud-guest integration checks for Arch/Fedora/Rocky/Alma; Alpine and Void still lack dedicated guest boot workflows. The next release gate is end-to-end installation and first-boot acceptance for all eight.

Still not implemented: local ISO deployment, standalone initramfs runtime packaging, Secure Boot management, cross-architecture workflows, swap/LVM/LUKS/RAID/Btrfs subvolume layouts.
