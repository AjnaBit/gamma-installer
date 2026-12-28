# VM Integration Testing

This manual integration matrix complements automated CI tests. It does not claim
compatibility until each exact release and scenario has been run and recorded.

## Distribution matrix

| Distribution | Live media | Installed system |
|---|---:|---:|
| Debian | Planned | Planned |
| Arch Linux | Planned | Planned |
| Fedora | Planned | Planned |

## Guest-side test

Build Gamma Installer in the guest, then run the helper from the repository root:

```sh
EXPECTED_RUNTIME=LiveSession bash tests/vm/run-guest-test.sh
```

For an installed guest:

```sh
EXPECTED_RUNTIME=InstalledSystem bash tests/vm/run-guest-test.sh
```

To validate a source path too:

```sh
EXPECTED_RUNTIME=LiveSession SOURCE_PATH=/path/to/extracted/source bash tests/vm/run-guest-test.sh
```

Set `GAMMA_INSTALLER_BIN` if the executable is elsewhere. The script only calls
read-only detection and source inspection; it does not mount, partition, format, or
write to disks.

## VM setup

Use QEMU/KVM, virt-manager, or another hypervisor. Use official distribution images,
disposable virtual disks, and snapshots. Suggested baseline is 2 vCPUs, 2 GiB RAM,
and a 20 GiB disposable disk for installed-system scenarios. Increase resources if
the selected live image requires it.

Record exact ISO filename, release, architecture, firmware mode, hypervisor, command
output, and pass/fail result. Never attach a host physical disk to a test VM.

## Result template

| Distribution / release | Scenario | Expected | Actual | Pass? | Notes |
|---|---|---|---|---|---|
| Debian / [release] | Live | LiveSession | [result] | [yes/no] | [evidence] |
| Debian / [release] | Installed | InstalledSystem | [result] | [yes/no] | [evidence] |
| Arch / [release] | Live | LiveSession | [result] | [yes/no] | [evidence] |
| Arch / [release] | Installed | InstalledSystem | [result] | [yes/no] | [evidence] |
| Fedora / [release] | Live | LiveSession | [result] | [yes/no] | [evidence] |
| Fedora / [release] | Installed | InstalledSystem | [result] | [yes/no] | [evidence] |

Initramfs and recovery scenarios are tracked separately because they are not
distribution-specific and need dedicated test images/markers.
