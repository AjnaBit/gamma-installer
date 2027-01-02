#!/usr/bin/env bash
set -euo pipefail

WORK_DIR="${RUNNER_TEMP:-$PWD}/gamma-vm-Void"
ROOTFS="$WORK_DIR/void-rootfs.tar.xz"
RAW_IMAGE="$WORK_DIR/void-base.raw"
QCOW_IMAGE="$WORK_DIR/void-base.qcow2"
ROOT="$WORK_DIR/root"
LOOP_DEVICE=""
MOUNTED=()

mkdir -p "$WORK_DIR" "$ROOT"
cleanup() {
  set +e
  for ((i=${#MOUNTED[@]}-1; i>=0; i--)); do sudo umount -lf "${MOUNTED[$i]}" 2>/dev/null; done
  if [[ -n "$LOOP_DEVICE" ]]; then sudo losetup -d "$LOOP_DEVICE" 2>/dev/null; fi
}
trap cleanup EXIT
trap 'status=$?; printf "VOID_BUILD_FAILED at line %s: %s (exit %s)\\n" "${BASH_LINENO[0]}" "$BASH_COMMAND" "$status" >&2; exit "$status"' ERR

curl --fail --location --retry 3 --retry-delay 5 \
  https://repo-default.voidlinux.org/live/current/void-x86_64-ROOTFS-20250202.tar.xz \
  --output "$ROOTFS"

truncate -s 12G "$RAW_IMAGE"
LOOP_DEVICE="$(sudo losetup --find --show --partscan "$RAW_IMAGE")"
sudo parted -s "$LOOP_DEVICE" mklabel msdos mkpart primary ext4 1MiB 100%
sudo partprobe "$LOOP_DEVICE"
sudo udevadm settle
ROOT_PART="${LOOP_DEVICE}p1"
for attempt in $(seq 1 30); do [[ -b "$ROOT_PART" ]] && break; sleep 1; done
sudo mkfs.ext4 -F "$ROOT_PART"
sudo mount "$ROOT_PART" "$ROOT"
MOUNTED+=("$ROOT")

sudo tar --numeric-owner -xJf "$ROOTFS" -C "$ROOT"
for path in dev proc sys run; do
  sudo mkdir -p "$ROOT/$path"
  sudo mount --rbind "/$path" "$ROOT/$path"
  sudo mount --make-rslave "$ROOT/$path"
  MOUNTED+=("$ROOT/$path")
done
sudo rm -f "$ROOT/etc/resolv.conf"
sudo cp -L /etc/resolv.conf "$ROOT/etc/resolv.conf"

# Void's ROOTFS method requires separate update transactions: update XBPS,
# then update the complete snapshot before installing base-system.
# This avoids mixing an old libkmod from the dated rootfs with newer dracut.
sudo chroot "$ROOT" xbps-install -S
sudo chroot "$ROOT" xbps-install -Suy xbps
sudo chroot "$ROOT" xbps-install -uy
sudo chroot "$ROOT" xbps-install -y base-system
sudo chroot "$ROOT" xbps-install -Suy \
  linux kmod dracut grub openssh sudo dhcpcd bash shadow \
  util-linux parted e2fsprogs cmake gcc git expect
sudo chroot "$ROOT" xbps-reconfigure -fa

ROOT_UUID="$(sudo blkid -s UUID -o value "$ROOT_PART")"
test -n "$ROOT_UUID"
sudo tee "$ROOT/etc/fstab" >/dev/null <<EOF
UUID=$ROOT_UUID / ext4 defaults 0 1
EOF
echo "gamma-vm" | sudo tee "$ROOT/etc/hostname" >/dev/null

sudo tee "$ROOT/etc/default/grub" >/dev/null <<'GRUB'
GRUB_DEFAULT=0
GRUB_TIMEOUT=1
GRUB_DISTRIBUTOR="Void Linux"
GRUB_CMDLINE_LINUX_DEFAULT="console=ttyS0,115200n8"
GRUB_TERMINAL="serial"
GRUB_SERIAL_COMMAND="serial --speed=115200 --unit=0 --word=8 --parity=no --stop=1"
GRUB_DISABLE_OS_PROBER=true
GRUB

sudo chroot "$ROOT" useradd -m -G wheel -s /bin/bash gamma
VM_PASSWORD="$(openssl rand -hex 24)"
printf 'gamma:%s\n' "$VM_PASSWORD" | sudo chroot "$ROOT" chpasswd
unset VM_PASSWORD
GAMMA_UID="$(sudo chroot "$ROOT" id -u gamma)"
GAMMA_GID="$(sudo chroot "$ROOT" id -g gamma)"
sudo install -d "$ROOT/etc/sudoers.d"
sudo tee "$ROOT/etc/sudoers.d/10-gamma-vm" >/dev/null <<'SUDO'
%wheel ALL=(ALL:ALL) NOPASSWD:ALL
SUDO
sudo chmod 0440 "$ROOT/etc/sudoers.d/10-gamma-vm"

ssh-keygen -q -t ed25519 -N "" -f "$WORK_DIR/id_ed25519"
sudo install -d -m 0700 -o "$GAMMA_UID" -g "$GAMMA_GID" "$ROOT/home/gamma/.ssh"
sudo install -m 0600 -o "$GAMMA_UID" -g "$GAMMA_GID" "$WORK_DIR/id_ed25519.pub" "$ROOT/home/gamma/.ssh/authorized_keys"
# Generate only the Ed25519 host key needed by this disposable SSH guest.
# Avoid ssh-keygen -A, which also attempts newly added host-key algorithms.
sudo chroot "$ROOT" ssh-keygen -q -t ed25519 -N "" -f /etc/ssh/ssh_host_ed25519_key
sudo tee -a "$ROOT/etc/ssh/sshd_config" >/dev/null <<'SSH'
HostKey /etc/ssh/ssh_host_ed25519_key
SSH
sudo sed -i \
  -e 's/^#\?PubkeyAuthentication.*/PubkeyAuthentication yes/' \
  -e 's/^#\?PasswordAuthentication.*/PasswordAuthentication no/' \
  -e 's/^#\?PermitRootLogin.*/PermitRootLogin no/' \
  "$ROOT/etc/ssh/sshd_config"

# Void rootfs exposes /var/service as a symlink into /run/runit/service.
# Ensure its real target exists instead of trying mkdir on the symlink itself.
sudo install -d "$ROOT/run/runit/service"
sudo test -d "$ROOT/var/service"
for service in sshd dhcpcd; do
  if [[ -d "$ROOT/etc/sv/$service" ]]; then
    sudo ln -sfn "/etc/sv/$service" "$ROOT/var/service/$service"
  else
    echo "Required Void runit service is missing: $service" >&2
    exit 1
  fi
done

AGETTY="$(sudo chroot "$ROOT" sh -c 'command -v agetty')"
sudo install -d "$ROOT/etc/sv/agetty-ttyS0"
sudo tee "$ROOT/etc/sv/agetty-ttyS0/run" >/dev/null <<EOF
#!/bin/sh
exec $AGETTY -L 115200 ttyS0 vt100
EOF
sudo chmod +x "$ROOT/etc/sv/agetty-ttyS0/run"
sudo ln -sfn /etc/sv/agetty-ttyS0 "$ROOT/var/service/agetty-ttyS0"

sudo chroot "$ROOT" grub-mkconfig -o /boot/grub/grub.cfg
sudo grub-install --target=i386-pc --boot-directory="$ROOT/boot" "$LOOP_DEVICE"

for ((i=${#MOUNTED[@]}-1; i>=1; i--)); do sudo umount -lf "${MOUNTED[$i]}"; done
MOUNTED=("$ROOT")
sudo sync
sudo umount "$ROOT"
MOUNTED=()
sudo losetup -d "$LOOP_DEVICE"
LOOP_DEVICE=""
qemu-img convert -f raw -O qcow2 "$RAW_IMAGE" "$QCOW_IMAGE"
echo "VOID_BASE_IMAGE=$QCOW_IMAGE"
