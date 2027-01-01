#!/usr/bin/env bash
set -euo pipefail
: "${GAMMA_INSTALLER_BIN:?Set GAMMA_INSTALLER_BIN to the built executable}"
TARGET_DISK="${GAMMA_TARGET_DISK:-/dev/vdc}"
TARGET="${GAMMA_TARGET_ROOT:-/mnt/gamma-installer-target}"
INSTALL_DISTRO="${GAMMA_TARGET_DISTRO:-debian}"
INSTALL_RELEASE="${GAMMA_TARGET_RELEASE:-trixie}"
case "$INSTALL_DISTRO" in
  debian|ubuntu) ;;
  *) echo "Unsupported blank-disk acceptance target: $INSTALL_DISTRO" >&2; exit 2 ;;
esac
if [[ -z "$INSTALL_RELEASE" ]]; then
  echo "GAMMA_TARGET_RELEASE is required for $INSTALL_DISTRO." >&2
  exit 2
fi
WORK_DIR="${RUNNER_TEMP:-$HOME}/gamma-blank-disk-test"
mkdir -p "$WORK_DIR"
if [[ ! -x "$GAMMA_INSTALLER_BIN" ]]; then echo "Installer binary not executable" >&2; exit 2; fi
sudo -n test -b "$TARGET_DISK"
echo "::group::Partition and format disposable target disk"
sudo -n parted -s "$TARGET_DISK" mklabel msdos mkpart primary ext4 1MiB 100%
sudo -n partprobe "$TARGET_DISK"
sudo -n udevadm settle
ROOT_PART="${TARGET_DISK}1"
for attempt in $(seq 1 30); do [[ -b "$ROOT_PART" ]] && break; sleep 1; done
sudo -n test -b "$ROOT_PART"
sudo -n mkfs.ext4 -F "$ROOT_PART"
sudo -n mkdir -p "$TARGET"
sudo -n mount "$ROOT_PART" "$TARGET"
echo "Target root mounted at $TARGET from $ROOT_PART"
echo "::endgroup::"
echo "::group::$INSTALL_DISTRO netinstall bootstrap"
sudo -n "$GAMMA_INSTALLER_BIN" --plan-bootstrap --distro "$INSTALL_DISTRO" --release "$INSTALL_RELEASE" --target "$TARGET"
sudo -n "$GAMMA_INSTALLER_BIN" --execute-bootstrap --distro "$INSTALL_DISTRO" --release "$INSTALL_RELEASE" --target "$TARGET" --confirm-target "$TARGET"
echo "::endgroup::"
ROOT_UUID="$(sudo -n blkid -s UUID -o value "$ROOT_PART")"
test -n "$ROOT_UUID"
sudo -n tee "$TARGET/etc/default/grub" >/dev/null <<'GRUB'
GRUB_DEFAULT=0
GRUB_TIMEOUT=1
GRUB_TIMEOUT_STYLE=hidden
GRUB_DISTRIBUTOR="Gamma Installer CI"
GRUB_CMDLINE_LINUX="console=ttyS0,115200n8"
GRUB_TERMINAL="serial"
GRUB_SERIAL_COMMAND="serial --speed=115200 --unit=0 --word=8 --parity=no --stop=1"
GRUB
CONFIRM="FINALIZE $TARGET $TARGET_DISK"
printf -v FINALIZE_COMMAND '%q ' "$GAMMA_INSTALLER_BIN" --execute-finalize --distro "$INSTALL_DISTRO" --release "$INSTALL_RELEASE" --target "$TARGET" --root-uuid "$ROOT_UUID" --root-fs ext4 --firmware bios --boot-disk "$TARGET_DISK" --hostname gamma-vm --full-name "Gamma VM Test" --username gamma-vm --keyboard-layout us --timezone UTC --confirm "$CONFIRM"
echo "::group::Configure user, kernel, initramfs and BIOS GRUB"
printf '%s\n%s\n' 'GammaVmTest-1!' 'GammaVmTest-1!' | sudo -n script -q -e -c "$FINALIZE_COMMAND" "$WORK_DIR/finalization.typescript"
grep -q '^gamma-vm:' "$TARGET/etc/passwd"
grep -q 'console=ttyS0' "$TARGET/etc/default/grub"
test -s "$TARGET/boot/grub/grub.cfg"
find "$TARGET/boot" -maxdepth 1 -type f -name 'vmlinuz*' -print -quit | grep -q .
find "$TARGET/boot" -maxdepth 1 -type f \( -name 'initrd*' -o -name 'initramfs*' \) -print -quit | grep -q .
sudo -n umount "$TARGET"
echo "${INSTALL_DISTRO^^}_BLANK_DISK_INSTALL_PASSED=true"
echo "::endgroup::"
