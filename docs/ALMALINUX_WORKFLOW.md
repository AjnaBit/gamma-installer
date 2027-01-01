# AlmaLinux 10 installation workflow

Gamma's AlmaLinux backend is a native DNF installroot workflow, not a wrapper around Anaconda. It targets AlmaLinux 10 and defines official BaseOS and AppStream repositories with RPM GPG signature verification enabled.

## 1. Bootstrap

Gamma writes a target repository file for BaseOS and AppStream, then invokes DNF with an explicit `--installroot` and `--releasever=10` to install the Core package group. RPM signature checking remains enabled. The current implementation follows the running host's architecture and does not claim cross-architecture deployment.

## 2. Target finalization

The finalizer writes UUID-based `/etc/fstab`, hostname/hosts, locale, timezone, keyboard and sudoers configuration. It uses DNF installroot to install `kernel` meta-package (kernel image plus required module subpackages), `dracut`, `tzdata`, NetworkManager, sudo, `shadow-utils`, GRUB2 and keyboard support.

The administrator account is added to `wheel`. Gamma asks for the password twice with terminal echo disabled and sends it to the target's `chpasswd` utility through stdin. The secret is not stored in process arguments, environment variables, the command plan, a config file, a temporary file or logs.

BIOS installs the GRUB PC path to the confirmed whole disk. x86_64 UEFI installs the EFI GRUB/shim path to the mounted ESP fallback location; the installer does not write firmware NVRAM entries. Dracut builds the initramfs, GRUB configuration is generated at `/boot/grub2/grub.cfg`, and NetworkManager is enabled using systemd offline configuration.

## 3. Verification boundary

AlmaLinux has a cloud-guest integration job in CI, but the current matrix does not run a blank-disk install followed by a first boot without installation media. A clean end-to-end target-disk test is still required before declaring the backend fully accepted. Secure Boot is not certified.

## Official references

- [AlmaLinux installation guide](https://wiki.almalinux.org/documentation/installation-guide)
- [DNF command reference](https://dnf.readthedocs.io/en/latest/command_ref.html)
- [AlmaLinux OS documentation](https://wiki.almalinux.org/)
