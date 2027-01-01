# Fedora installation workflow

This document describes the Fedora-native `dnf --installroot` path. Fedora releases use DNF5 by default from Fedora 41 onward, so Gamma must validate the installed DNF implementation and its command behavior instead of assuming every host provides the older DNF4 interface.

## 1. Source and base bootstrap

The current Fedora backend creates a plan equivalent to:

```sh
dnf -y --installroot=<absolute-target> --releasever=<release> \
  --setopt=install_weak_deps=False install @core
```

DNF documents `--installroot` as an absolute alternative root. Use an explicit `--releasever` during initial creation because the new root does not yet contain an RPM database from which DNF could infer the release. Repository configuration and GPG key paths need deliberate handling: DNF looks inside the installroot first for configuration/repository files and may fall back to the host when they are absent.

Gamma must ensure the intended Fedora repositories and trusted signing keys are used. Do not copy arbitrary host repository configuration into a different target release without validation.

## 2. Target configuration environment

The target root and any separate `/boot` and ESP must already be mounted. Prepare the device, proc, sys and runtime views for the target configuration stage. Fedora documentation describes chroot-based recovery/configuration; `systemd-nspawn -D <target>` is another native systemd tool, but its suitability and options must be tested for the specific CI/live runtime.

Do not run a target's `dnf`, `dracut` or GRUB operations against the live host by accident. Commands must execute within, or explicitly target, the installroot.

## 3. fstab and system configuration

Generate `/etc/fstab` from confirmed filesystem UUIDs and mountpoints. Fedora's default storage layout can be more complex (Btrfs subvolumes and separate boot/EFI mounts); Gamma must model the actual mount plan rather than assume a single ext4 root.

Configure hostname, locale, timezone, users, networking and any required system services inside the target.

## 4. Kernel and initramfs

Confirm the target has a kernel package suitable for its architecture (for example the appropriate Fedora kernel package set), plus `dracut`. Dracut is Fedora's native initramfs generator. Regenerate or validate the target initramfs from inside the target environment after the root filesystem and storage modules are configured.

A package transaction completing is not proof that the target has a usable kernel/initramfs pair.

## 5. Bootloader

Detect BIOS versus UEFI from the live firmware interface (for example, the presence of `/sys/firmware/efi`) and select Fedora's package layout accordingly.

- BIOS uses the GRUB BIOS package/platform and writes to the confirmed whole target disk.
- UEFI requires a correctly mounted ESP and Fedora's EFI GRUB/shim package path. Preserve signed shim/GRUB packages when Secure Boot is expected.
- Generate the Fedora GRUB configuration using the Fedora target's expected path (commonly `/boot/grub2/grub.cfg`). Do not blindly apply Debian/Ubuntu EFI paths or overwrite Fedora's vendor-managed EFI stub.

The Fedora GRUB quick document contains legacy material; Gamma must validate all package names and paths against the selected Fedora release in disposable VMs before marking the adapter complete.

## 6. Gamma implementation and verification status

Gamma Installer 1.0.0 bootstraps Fedora using DNF `--installroot` and the selected `@core` package group. The finalizer uses DNF again to install the Fedora kernel, dracut, tzdata, NetworkManager, sudo, `shadow-utils`, GRUB2 and XKB packages. It generates initramfs with dracut, installs BIOS or x86_64 UEFI GRUB, and writes the Fedora GRUB configuration at `/boot/grub2/grub.cfg`.

The requested account is created in `wheel`; password setup uses `chpasswd` from `shadow-utils`. Gamma reads the password twice with terminal echo disabled and pipes the account/password pair to the target's stdin. The secret is not put in argv, environment variables or logs. The finalizer uses systemd's offline `systemctl --root` operation to enable NetworkManager.

**Verification boundary:** Fedora has a cloud-guest build/integration matrix entry, but it does not yet run the blank-disk installer/first-boot scenario. DNF5 command/repository behavior, Fedora-specific bootloader files and an actual reboot from a fresh target still require end-to-end acceptance. Host DNF configuration must match the selected target release; host repositories must not be assumed safe for another Fedora release.

## Official references

- [DNF Command Reference — --installroot and --releasever](https://dnf.readthedocs.io/en/latest/command_ref.html)
- [Fedora GRUB2 Bootloader documentation](https://docs.fedoraproject.org/en-US/quick-docs/grub2-bootloader/)
- [Fedora Server Installation Guide](https://docs.fedoraproject.org/en-US/fedora-server/installation/)
