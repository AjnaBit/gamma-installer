# Rocky Linux 10 installation workflow

Gamma's Rocky backend is a native DNF installroot workflow, not a wrapper around Anaconda. It targets Rocky Linux 10 and defines official BaseOS and AppStream repositories with RPM signature verification enabled.

## 1. Bootstrap

Gamma writes a target repository file for BaseOS and AppStream, then runs DNF with an explicit `--installroot` and `--releasever=10` to install the Core package group. Repository metadata and RPM GPG checking must remain enabled. The target architecture follows the running host in this implementation; cross-architecture deployment is not claimed.

## 2. Target finalization

The finalizer writes `/etc/fstab` from verified filesystem UUIDs and configures hostname, hosts, locale, timezone, XKB keyboard and sudoers. It installs `kernel` meta-package (kernel image plus required module subpackages), `dracut`, `tzdata`, NetworkManager, sudo, `shadow-utils`, GRUB2 and keyboard packages using DNF installroot.

The account is created in `wheel`. Password setup uses `chpasswd` from `shadow-utils`: Gamma reads it twice with terminal echo disabled and streams the account/password pair to the target's stdin. It is not exposed in arguments, environment variables, plan output, temporary files or logs.

For BIOS, the finalizer selects the GRUB PC package and installs to the confirmed whole disk. For x86_64 UEFI, it selects EFI GRUB and shim packages, installs to the mounted ESP fallback path and does not create a firmware NVRAM entry. Dracut generates the initramfs; GRUB configuration is written to `/boot/grub2/grub.cfg`. NetworkManager is enabled through offline systemd configuration.

## 3. Verification boundary

The current CI has a Rocky cloud-guest integration job but does not install Rocky to a blank target disk and prove first boot. Package availability, DNF installroot behavior, GRUB paths and a full reboot test are still required before Rocky can be called end-to-end accepted. Secure Boot is not certified.

## Official references

- [Rocky Linux 10 installation guide](https://docs.rockylinux.org/10/guides/installation/)
- [Rocky Linux release lifecycle and supported architectures](https://docs.rockylinux.org/releases/)
- [DNF command reference](https://dnf.readthedocs.io/en/latest/command_ref.html)
