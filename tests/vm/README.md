# VM Integration Testing

The automated CI matrix and the manual integration plan cover different runtime targets.

## Automated v0.6.0 cloud-guest matrix

On every push to `main` and on manual workflow dispatch, GitHub Actions runs one QEMU guest job for each distribution:

| Distribution | Cloud guest image | Expected runtime |
|---|---|---|
| Debian 13 (Trixie) | Official Debian generic-cloud image | InstalledSystem |
| Ubuntu 24.04 LTS | Official Ubuntu Noble server cloud image | InstalledSystem |
| Arch Linux | Arch Linux cloud image | InstalledSystem |
| Fedora 45 | Official Fedora Cloud Base image | InstalledSystem |

Each job downloads its image, creates a disposable qcow2 overlay, boots the guest under QEMU, provisions a temporary SSH key using cloud-init, and waits for the guest to become reachable. It then installs the native build tools, checks out the exact commit under test, builds Gamma Installer, runs CTest, and invokes `run-guest-test.sh` to verify runtime and distribution detection.

QEMU uses KVM when the runner exposes `/dev/kvm`; otherwise it uses TCG software emulation. The VM job timeout is 60 minutes. Guest serial output and test logs are uploaded as artifacts even when a job fails.

The automated matrix currently tests **installed cloud guests only**. A successful run does not prove Live ISO, EarlyBoot/initramfs, Recovery, BIOS/UEFI, other architectures, or all releases. Cloud images are rolling or versioned upstream images, so consult the job logs to identify the exact image used in a run.

## Manual Live and Recovery testing

Live media and Recovery require separate boot scenarios and are not marked passed by the cloud-guest matrix.

Use a disposable VM and an official ISO. Do not attach a host physical disk. For each scenario, build Gamma Installer in the guest:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
```

For a live session:

```sh
EXPECTED_RUNTIME=LiveSession EXPECTED_DISTRO=Debian bash tests/vm/run-guest-test.sh
```

Replace `Debian` with `Ubuntu`, `Arch Linux`, or `Fedora` as appropriate. For an installed guest:

```sh
EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO=Debian bash tests/vm/run-guest-test.sh
```

The distro expectation must match the exact string printed by `--identify-distro`. Set `GAMMA_INSTALLER_BIN` if the executable is not at `./build/gamma-installer`. To inspect an extracted source directory too:

```sh
EXPECTED_RUNTIME=LiveSession EXPECTED_DISTRO=Debian \
SOURCE_PATH=/path/to/extracted/source bash tests/vm/run-guest-test.sh
```

The helper only runs read-only runtime detection, distro identification, and optional source inspection. It does not mount, partition, format, or write to installation disks.

## Evidence to record

For each manual run, record:

- Distribution release and architecture.
- ISO filename and checksum.
- Hypervisor and firmware mode (BIOS/UEFI).
- Whether the guest is Live, Installed, EarlyBoot, or Recovery.
- Full command output and pass/fail result.

A successful run on one release does not prove support for every release or architecture. Initramfs and Recovery scenarios need dedicated test images and must not be marked passed based only on unit tests.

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
