# VM Integration Testing

This manual integration matrix complements automated CI tests. A row remains
"Planned" until the exact scenario has been executed in a real disposable VM and
its output recorded.

## Distribution matrix

| Distribution | Live media | Installed system |
|---|---:|---:|
| Debian | Planned | Planned |
| Ubuntu | Planned | Planned |
| Arch Linux | Planned | Planned |
| Fedora | Planned | Planned |

## Guest preparation

Use an official ISO and a disposable VM. Install the build prerequisites using
the distribution's package manager, then build Gamma Installer from the checked-out
repository:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
```

The guest needs CMake and a C++20 compiler. Git is needed only to clone the
repository. Do not attach a host physical disk to the VM.

## Guest-side test

For a live session:

```sh
EXPECTED_RUNTIME=LiveSession EXPECTED_DISTRO=Debian bash tests/vm/run-guest-test.sh
```

Replace `Debian` with `Ubuntu`, `Arch Linux`, or `Fedora` as appropriate.
For an installed guest:

```sh
EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO=Debian bash tests/vm/run-guest-test.sh
```

The distro expectation must match the exact string printed by
`--identify-distro`. Set `GAMMA_INSTALLER_BIN` if the executable is not at
`./build/gamma-installer`. To validate an extracted installation source too:

```sh
EXPECTED_RUNTIME=LiveSession EXPECTED_DISTRO=Debian \
SOURCE_PATH=/path/to/extracted/source bash tests/vm/run-guest-test.sh
```

The helper only runs read-only runtime detection, distro identification, and
optional source inspection. It does not mount, partition, format, or write to
disks.

## VM setup and evidence

Use QEMU/KVM, virt-manager, or another hypervisor. Suggested baseline is 2 vCPUs,
2 GiB RAM, and a 20 GiB disposable virtual disk for installed-system scenarios.
Increase resources if the selected live image requires it. Use snapshots so each
scenario starts from a known state.

For every run, record:
- Distribution release and architecture.
- Official ISO filename and checksum.
- Hypervisor and firmware mode (BIOS/UEFI).
- Whether the guest is Live or Installed.
- Full command output and pass/fail result.

A successful run on one release does not prove support for every release or
architecture.

## Result template

| Distribution / release | Scenario | Expected runtime | Actual runtime | Distro result | Pass? | Notes |
|---|---|---|---|---|---|---|
| Debian / [release] | Live | LiveSession | [result] | [result] | [yes/no] | [evidence] |
| Debian / [release] | Installed | InstalledSystem | [result] | [result] | [yes/no] | [evidence] |
| Ubuntu / [release] | Live | LiveSession | [result] | [result] | [yes/no] | [evidence] |
| Ubuntu / [release] | Installed | InstalledSystem | [result] | [result] | [yes/no] | [evidence] |
| Arch / [snapshot/date] | Live | LiveSession | [result] | [result] | [yes/no] | [evidence] |
| Arch / [snapshot/date] | Installed | InstalledSystem | [result] | [result] | [yes/no] | [evidence] |
| Fedora / [release] | Live | LiveSession | [result] | [result] | [yes/no] | [evidence] |
| Fedora / [release] | Installed | InstalledSystem | [result] | [result] | [yes/no] | [evidence] |

Initramfs and recovery scenarios are tracked separately. They need dedicated
test images and should not be marked passed based only on the simulated unit tests.
