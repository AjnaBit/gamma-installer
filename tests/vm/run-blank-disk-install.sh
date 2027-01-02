#!/usr/bin/env bash
set -euo pipefail

: "${GAMMA_INSTALLER_BIN:?Set GAMMA_INSTALLER_BIN to the built executable}"
command -v expect >/dev/null 2>&1 || { echo "expect is required for interactive password acceptance." >&2; exit 2; }

TARGET_DISK="${GAMMA_TARGET_DISK:-/dev/vdc}"
TARGET="${GAMMA_TARGET_ROOT:-/mnt/gamma-installer-target}"
INSTALL_DISTRO="${GAMMA_TARGET_DISTRO:-debian}"
INSTALL_RELEASE="${GAMMA_TARGET_RELEASE:-}"
WORK_DIR="${RUNNER_TEMP:-$HOME}/gamma-blank-disk-test"

case "$INSTALL_DISTRO" in
  debian) INSTALL_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
  ubuntu) INSTALL_RELEASE="${INSTALL_RELEASE:-noble}" ;;
  fedora) INSTALL_RELEASE="${INSTALL_RELEASE:-45}" ;;
  rocky|almalinux) INSTALL_RELEASE="${INSTALL_RELEASE:-10}" ;;
  alpine) INSTALL_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
  arch|void) ;;
  *) echo "Unsupported blank-disk acceptance target: $INSTALL_DISTRO" >&2; exit 2 ;;
esac

mkdir -p "$WORK_DIR"
[[ -x "$GAMMA_INSTALLER_BIN" ]] || { echo "Installer binary not executable" >&2; exit 2; }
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

BOOTSTRAP_ARGS=(--distro "$INSTALL_DISTRO" --target "$TARGET")
FINALIZE_ARGS=(--distro "$INSTALL_DISTRO" --target "$TARGET")
if [[ -n "$INSTALL_RELEASE" ]]; then
  BOOTSTRAP_ARGS+=(--release "$INSTALL_RELEASE")
  FINALIZE_ARGS+=(--release "$INSTALL_RELEASE")
fi

echo "::group::$INSTALL_DISTRO netinstall bootstrap"
sudo -n "$GAMMA_INSTALLER_BIN" --plan-bootstrap "${BOOTSTRAP_ARGS[@]}"
sudo -n "$GAMMA_INSTALLER_BIN" --execute-bootstrap "${BOOTSTRAP_ARGS[@]}" --confirm-target "$TARGET"
echo "::endgroup::"

ROOT_UUID="$(sudo -n blkid -s UUID -o value "$ROOT_PART")"
test -n "$ROOT_UUID"

case "$INSTALL_DISTRO" in
  fedora|rocky|almalinux) GRUB_CONFIG="boot/grub2/grub.cfg" ;;
  *) GRUB_CONFIG="boot/grub/grub.cfg" ;;
esac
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
export WORK_DIR GAMMA_INSTALLER_BIN INSTALL_DISTRO INSTALL_RELEASE TARGET TARGET_DISK ROOT_UUID CONFIRM GRUB_CONFIG
echo "::group::Configure user, kernel, initramfs and BIOS GRUB"
set +e
expect <<'EXPECT'
set timeout 2400
log_file -noappend "$env(WORK_DIR)/finalization.log"
set test_password [binary format H* 5238216d51342376543240704e37]
set finalization_ok 0
set finalize_args [list --execute-finalize --target $env(TARGET) --root-uuid $env(ROOT_UUID) --root-fs ext4 --firmware bios --boot-disk $env(TARGET_DISK) --hostname gamma-vm --full-name "Gamma VM Test" --username gamma-vm --keyboard-layout us --timezone UTC --confirm $env(CONFIRM)]
if {$env(INSTALL_RELEASE) ne ""} { lappend finalize_args --release $env(INSTALL_RELEASE) }
lappend finalize_args --distro $env(INSTALL_DISTRO)
spawn -noecho sudo -n $env(GAMMA_INSTALLER_BIN) {*}$finalize_args
expect {
  -re {New password: } {
    send -- "$test_password\r"
    exp_continue
  }
  -re {Retype new password: } {
    send -- "$test_password\r"
    exp_continue
  }
  -re {Finalization completed\.} {
    set finalization_ok 1
    exp_continue
  }
  -re {Finalization stopped:} {
    puts stderr "Gamma finalization reported an error."
    exp_continue
  }
  timeout {
    puts stderr "Gamma finalization timed out while waiting for a password or completion prompt."
    exit 21
  }
  eof {}
}
set child_status [lindex [wait] 3]
if {!$finalization_ok} {
  puts stderr "Gamma finalization did not report success."
  exit 20
}
exit $child_status
EXPECT
expect_status=$?
set -e
if [[ "$expect_status" -ne 0 ]]; then
  echo "Finalization failed; target account database diagnostics follow."
  sudo -n ls -lZ "$TARGET/etc/passwd" "$TARGET/etc/shadow" "$TARGET/etc/group" 2>&1 || true
  sudo -n stat -c '%A %a %U:%G %n' "$TARGET/etc/passwd" "$TARGET/etc/shadow" "$TARGET/etc/group" 2>&1 || true
  if command -v ausearch >/dev/null 2>&1; then sudo -n ausearch -m AVC -ts recent 2>&1 || true; fi
  exit "$expect_status"
fi

if grep -Fq "$(printf '\x52\x38\x21\x6d\x51\x34\x23\x76\x54\x32\x40\x70\x4e\x37')" "$WORK_DIR/finalization.log"; then
  echo "ERROR: The test password appeared in the finalization terminal log." >&2
  exit 23
fi

grep -q '^gamma-vm:' "$TARGET/etc/passwd"
test -s "$TARGET/$GRUB_CONFIG"

# Ensure non-systemd targets expose a serial login for the QEMU first-boot check.
if [[ "$INSTALL_DISTRO" == "alpine" ]]; then
  if ! sudo -n grep -q '^ttyS0::respawn:' "$TARGET/etc/inittab"; then
    echo 'ttyS0::respawn:/sbin/getty -L 115200 ttyS0 vt100' | sudo -n tee -a "$TARGET/etc/inittab" >/dev/null
  fi
elif [[ "$INSTALL_DISTRO" == "void" ]]; then
  AGETTY_PATH=/sbin/agetty
  if [[ ! -x "$TARGET$AGETTY_PATH" ]]; then AGETTY_PATH=/usr/bin/agetty; fi
  sudo -n test -x "$TARGET$AGETTY_PATH"
  sudo -n install -d "$TARGET/etc/sv/agetty-ttyS0"
  printf '#!/bin/sh\nexec %s -L 115200 ttyS0 vt100\n' "$AGETTY_PATH" | sudo -n tee "$TARGET/etc/sv/agetty-ttyS0/run" >/dev/null
  sudo -n chmod +x "$TARGET/etc/sv/agetty-ttyS0/run"
  sudo -n ln -sfn /etc/sv/agetty-ttyS0 "$TARGET/var/service/agetty-ttyS0"
else
  sudo -n systemctl --root="$TARGET" enable serial-getty@ttyS0.service
fi
find "$TARGET/boot" -maxdepth 1 -type f -name 'vmlinuz*' -print -quit | grep -q .
find "$TARGET/boot" -maxdepth 1 -type f \( -name 'initrd*' -o -name 'initramfs*' \) -print -quit | grep -q .
# The finalizer bind-mounts /dev, /proc, /sys and /run into the target.
# Unmount recursively so nested mounts (for example /dev/pts) cannot leave
# the disposable root filesystem busy.
sudo -n sync
if ! sudo -n umount -R "$TARGET"; then
  echo "Recursive unmount found a busy mount; current target mounts:"
  sudo -n findmnt -R "$TARGET" || true
  sudo -n umount -R -l "$TARGET"
fi
if sudo -n findmnt --mountpoint "$TARGET" >/dev/null 2>&1; then
  echo "Target root remained mounted after cleanup." >&2
  sudo -n findmnt -R "$TARGET" || true
  exit 24
fi
echo "${INSTALL_DISTRO^^}_BLANK_DISK_INSTALL_PASSED=true"
echo "::endgroup::"
