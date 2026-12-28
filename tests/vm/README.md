# VM Integration Testing

This document defines the manual virtual-machine integration matrix for Gamma Installer.
VM tests complement unit tests; they do not replace CI builds or prove support for every
Linux distribution.

## Distribution matrix

| Distribution | Live media scenario | Installed-system scenario | Primary checks |
|---|---:|---:|---|
| Debian | Yes | Yes | Live markers, os-release, source layout |
| Arch Linux | Yes | Yes | Arch live environment markers, os-release, source layout |
| Fedora | Yes | Yes | Fedora live environment markers, os-release, source layout |

## Runtime scenarios

| Scenario | Expected runtime |
|---|---|
| Boot from a distribution live ISO | LiveSession |
| Boot an installed guest OS from its virtual disk | InstalledSystem |
| Boot a dedicated initramfs test image | EarlyBoot |
| Boot a deliberately marked recovery image | Recovery |

The distribution matrix above is a test target, not a claim that every scenario is
already implemented or validated. Record the exact ISO filename, release, architecture,
VM firmware mode, and test result for each run.

## VM setup

Use QEMU/KVM, virt-manager, or another hypervisor capable of booting Linux guests.
Create disposable virtual machines and use virtual disks only. Keep snapshots so each
scenario can be reset.

Suggested baseline:
- 2 vCPUs
- 2 GiB RAM (increase if the selected live image requires it)
- 20 GiB disposable virtual disk for installed-system tests
- One attached official live ISO for live-media tests
- Network access only when the guest setup requires it

## Test procedure

1. Build Gamma Installer using the repository's documented CMake commands.
2. Boot the selected official distribution ISO in a disposable VM.
3. Run `gamma-installer --detect-runtime` and save the complete output.
4. Record whether the result matches the expected runtime and inspect the evidence.
5. Install the distribution to the VM's disposable virtual disk using its own installer.
6. Detach the ISO, boot from the virtual disk, and repeat the detection test.
7. Repeat for Debian, Arch Linux, and Fedora.
8. Attach logs and the completed matrix to the corresponding test report.

## Safety rules

- Never attach a host's physical disk to a test VM.
- Use disposable virtual disks and snapshots.
- Runtime/source detection tests must remain read-only.
- Do not run partitioning, formatting, bootloader-writing, or installation actions as part
  of this test plan.
- Do not treat a successful boot or a single VM result as proof of universal compatibility.

## Result template

| Distribution / release | Scenario | Expected | Actual | Pass? | Notes |
|---|---|---|---|---|---|
| Debian / [release] | Live | LiveSession | [result] | [yes/no] | [evidence] |
| Debian / [release] | Installed | InstalledSystem | [result] | [yes/no] | [evidence] |
| Arch Linux / [release] | Live | LiveSession | [result] | [yes/no] | [evidence] |
| Arch Linux / [release] | Installed | InstalledSystem | [result] | [yes/no] | [evidence] |
| Fedora / [release] | Live | LiveSession | [result] | [yes/no] | [evidence] |
| Fedora / [release] | Installed | InstalledSystem | [result] | [yes/no] | [evidence] |
