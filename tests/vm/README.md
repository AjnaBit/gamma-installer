# VM Integration Testing

The automated CI matrix and the manual integration plan cover different runtime targets.

## Automated cloud-guest and install matrix

On every push to `main` and on manual workflow dispatch, GitHub Actions schedules a disposable BIOS installation and first-boot test for each of the eight native bootstrap backends:

| Distribution | VM guest source | Target install release |
|---|---|---|
| Debian | Official Debian generic-cloud image | Debian 13 (Trixie) |
| Ubuntu | Official Ubuntu Noble cloud image | Ubuntu 24.04 LTS |
| Arch Linux | Arch Linux cloud image | Current rolling snapshot |
| Fedora | Official Fedora Cloud Base image | Fedora 45 |
| Rocky Linux | Official Rocky GenericCloud image | Rocky Linux 10 |
| AlmaLinux | Official AlmaLinux GenericCloud image | AlmaLinux 10 |
| Alpine Linux | Official Alpine cloud-init QCOW2 image | Alpine 3.25 |
| Void Linux | Bootable guest assembled from the official Void x86_64 glibc rootfs | Current rolling repository |

Each cloud-image job creates disposable qcow2 disks, boots the guest under QEMU, provisions a temporary SSH key, builds Gamma Installer natively, runs CTest and verifies runtime/distro identification. It then partitions and formats a separate blank virtual disk, executes the selected native bootstrap backend and finalization, checks user/kernel/initramfs/GRUB artifacts, unmounts the target, and boots the installed disk to a serial login prompt.

Void has a dedicated image-builder job because Void does not publish a matching cloud-init QCOW2 guest image. The workflow creates a bootable Void guest from the official rootfs, enables SSH/DHCP/serial console for the test, then performs the same second-disk install and first-boot acceptance sequence using the guest's native XBPS environment.

Rocky and AlmaLinux guest dependency setup uses explicit official BaseOS/AppStream base URLs rather than the cloud image's broken mirrorlist configuration. The installed-system GRUB serial log uses QEMU's `file:/path` character backend syntax. VM jobs have a 120-minute timeout (Void has 180 minutes). Serial output, guest logs and first-boot logs are uploaded even when a job fails.

The separate `gamma-live-iso` job downloads the official Gamma Legacy 2.7.2 i386 ISO, verifies its SHA-256/El Torito catalog, boots it under QEMU and stores a VGA screenshot. The i386 build job compiles Gamma Installer for 32-bit x86.

**Important:** a configured matrix is not proof of success. A backend is accepted only after its current VM job completes successfully, the blank-disk install marker is present, and the newly installed disk reaches its first-boot serial login prompt. Review the exact Actions run and artifacts. These tests exercise BIOS installs; they do not prove UEFI first boot, local ISO deployment, EarlyBoot/initramfs runtime, Recovery, or real-hardware compatibility.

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
