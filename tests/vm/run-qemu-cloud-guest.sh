#!/usr/bin/env bash
set -euo pipefail

: "${DISTRO:?DISTRO is required}"
: "${EXPECTED_DISTRO:?EXPECTED_DISTRO is required}"
: "${IMAGE_URL:?IMAGE_URL is required}"
: "${GITHUB_SHA:?GITHUB_SHA is required}"
INSTALL_RELEASE="${INSTALL_RELEASE:-}"

WORK_DIR="${RUNNER_TEMP:-$PWD}/gamma-vm-${DISTRO// /-}"
mkdir -p "$WORK_DIR"
BASE_IMAGE="$WORK_DIR/base-image"
DISK_IMAGE="$WORK_DIR/guest.qcow2"
INSTALL_TARGET_IMAGE="$WORK_DIR/installer-target.qcow2"
FIRST_BOOT_LOG="$WORK_DIR/installed-first-boot.log"
FIRST_BOOT_QEMU_LOG="$WORK_DIR/installed-first-boot-qemu.log"
SEED_IMAGE="$WORK_DIR/seed.iso"
SSH_KEY="$WORK_DIR/id_ed25519"
PUBLIC_KEY_FILE="$WORK_DIR/id_ed25519.pub"
QEMU_PID="$WORK_DIR/qemu.pid"
SERIAL_LOG="$WORK_DIR/serial.log"
GUEST_LOG="$WORK_DIR/guest-test.log"
SSH_PORT=2222

cleanup() {
  if [[ -f "$QEMU_PID" ]]; then
    local pid
    pid="$(cat "$QEMU_PID")"
    kill -TERM "$pid" 2>/dev/null || true
    for attempt in $(seq 1 20); do
      kill -0 "$pid" 2>/dev/null || break
      sleep 0.25
    done
    kill -KILL "$pid" 2>/dev/null || true
    rm -f "$QEMU_PID"
  fi
}
trap cleanup EXIT

echo "::group::Download official cloud image"
curl --fail --location --retry 3 --retry-delay 5 "$IMAGE_URL" --output "$BASE_IMAGE"
qemu-img info "$BASE_IMAGE"
echo "::endgroup::"

qemu-img create -f qcow2 -F qcow2 -b "$BASE_IMAGE" "$DISK_IMAGE" 12G
qemu-img create -f qcow2 "$INSTALL_TARGET_IMAGE" 16G
ssh-keygen -q -t ed25519 -N "" -f "$SSH_KEY"

case "$DISTRO" in
  Debian|Ubuntu) SUDO_GROUP=sudo; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  Alpine)
    SUDO_GROUP=wheel
    CLOUD_EXTRA_PACKAGES="  - openssh"
    CLOUD_RUNCMD= SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
runcmd:\n  - [ ssh-keygen, -A ]\n  - [ rc-update, add, sshd, default ]\n  - [ rc-service, sshd, start ]'
    ;;
  Fedora|Arch|Rocky|AlmaLinux) SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
runcmd:\n  - [ ssh-keygen, -A ]\n  - [ rc-update, add, sshd, default ]\n  - [ rc-service, sshd, start ]'
    ;;
  Fedora|Arch|Rocky|AlmaLinux) SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
runcmd:\n  - [ ssh-keygen, -A ]\n  - [ rc-update, add, sshd, default ]\n  - [ rc-service, sshd, start ]'
    ;;
  Fedora|Arch|Rocky|AlmaLinux) SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
runcmd:\n  - [ ssh-keygen, -A ]\n  - [ rc-update, add, sshd, default ]\n  - [ rc-service, sshd, start ]'
    ;;
  Fedora|Arch|Rocky|AlmaLinux) SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
runcmd:\n  - [ ssh-keygen, -A ]\n  - [ rc-update, add, sshd, default ]\n  - [ rc-service, sshd, start ]'
    ;;
  Fedora|Arch|Rocky|AlmaLinux) SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
runcmd:\n  - [ ssh-keygen, -A ]\n  - [ rc-update, add, sshd, default ]\n  - [ rc-service, sshd, start ]'
    ;;
  Fedora|Arch|Rocky|AlmaLinux) SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
runcmd:\n  - [ ssh-keygen, -A ]\n  - [ rc-update, add, sshd, default ]\n  - [ rc-service, sshd, start ]'
    ;;
  Fedora|Arch|Rocky|AlmaLinux) SUDO_GROUP=wheel; CLOUD_EXTRA_PACKAGES=""; CLOUD_RUNCMD="" ;;
  *) echo "Unsupported distro: $DISTRO" >&2; exit 2 ;;
esac

PUBKEY="$(cat "$PUBLIC_KEY_FILE")"
cat > "$WORK_DIR/user-data" <<EOF
#cloud-config
users:
  - default
  - name: gamma
    groups: [$SUDO_GROUP]
    sudo: ["ALL=(ALL) NOPASSWD:ALL"]
    shell: /bin/bash
    lock_passwd: true
    ssh_authorized_keys:
      - $PUBKEY
ssh_pwauth: false
disable_root: true
packages:
  - bash
  - sudo
$CLOUD_EXTRA_PACKAGES
$CLOUD_RUNCMD
EOF

cat > "$WORK_DIR/meta-data" <<EOF
instance-id: gamma-installer-${DISTRO// /-}-${GITHUB_RUN_ID:-local}
local-hostname: gamma-vm
EOF

cloud-localds "$SEED_IMAGE" "$WORK_DIR/user-data" "$WORK_DIR/meta-data"

QEMU_COMMON=(
  -machine q35
  -m 3072 -smp 2
  -drive "file=$DISK_IMAGE,if=virtio,format=qcow2"
  -drive "file=$SEED_IMAGE,if=virtio,format=raw,readonly=on"
  -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2"
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22"
  -device virtio-net-pci,netdev=net0
  -display none -serial "file:$SERIAL_LOG" -monitor none
  -daemonize -pidfile "$QEMU_PID"
)

# /dev/kvm can exist on hosted runners while access is denied to the job user.
# Try KVM, then fall back to TCG instead of failing the entire matrix.
if [[ -r /dev/kvm && -w /dev/kvm ]] && \
   qemu-system-x86_64 -machine q35 -enable-kvm -cpu host -m 128M \
     -nodefaults -display none -S -daemonize \
     -pidfile "$WORK_DIR/kvm-probe.pid" >/dev/null 2>&1; then
  kill "$(cat "$WORK_DIR/kvm-probe.pid")" 2>/dev/null || true
  echo "QEMU acceleration: KVM"
  if ! qemu-system-x86_64 "${QEMU_COMMON[@]}" -enable-kvm -cpu host; then
    echo "KVM launch failed; retrying with TCG."
    rm -f "$QEMU_PID"
    qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
  fi
else
  echo "QEMU acceleration: TCG (software emulation; KVM unavailable)"
  qemu-system-x86_64 "${QEMU_COMMON[@]}" -accel tcg,thread=multi -cpu max
fi

SSH=(ssh -i "$SSH_KEY" -p "$SSH_PORT"
  -o BatchMode=yes
  -o ConnectTimeout=5
  -o StrictHostKeyChecking=no
  -o UserKnownHostsFile=/dev/null
  gamma@127.0.0.1)

echo "::group::Wait for guest boot and SSH"
ready=false
for attempt in $(seq 1 180); do
  if "${SSH[@]}" true >/dev/null 2>&1; then
    ready=true
    break
  fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Guest did not become reachable over SSH."
  tail -n 100 "$SERIAL_LOG" || true
  exit 1
fi
echo "Guest booted and SSH is available."
echo "::endgroup::"

echo "::group::Build and test inside $DISTRO guest"
set +e
RUN_INSTALL_E2E="$(printenv RUN_INSTALL_E2E || echo false)"
"${SSH[@]}" "bash -s -- '$GITHUB_SHA' '$DISTRO' '$EXPECTED_DISTRO' '$RUN_INSTALL_E2E' '$INSTALL_RELEASE'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
# The guest command is started as root. Keep sudo-compatible calls working even if a package upgrade replaces sudo.
sudo() { if [[ "${1:-}" == *=* ]]; then env "$@"; else "$@"; fi; }
COMMIT="$1"
DISTRO="$2"
EXPECTED_DISTRO="$3"
RUN_INSTALL_E2E="$4"
INSTALL_RELEASE="$5"

sudo cloud-init status --wait || true

case "$DISTRO" in
  Debian|Ubuntu)
    sudo apt-get update
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y cmake g++ git debootstrap parted e2fsprogs util-linux expect
    ;;
  Arch)
    sudo pacman -Syu --noconfirm --needed cmake gcc git make arch-install-scripts parted e2fsprogs util-linux expect
    ;;
  Fedora)
    sudo dnf install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Rocky|AlmaLinux)
    if [[ "$DISTRO" == "Rocky" ]]; then
      BASE=https://dl.rockylinux.org/pub/rocky/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-Rocky-10
    else
      BASE=https://repo.almalinux.org/almalinux/10
      KEY=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-AlmaLinux-10
    fi
    sudo tee /etc/yum.repos.d/gamma-ci-static.repo >/dev/null <<EOF
[ci-baseos]
name=Gamma CI BaseOS
baseurl=$BASE/BaseOS/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
[ci-appstream]
name=Gamma CI AppStream
baseurl=$BASE/AppStream/x86_64/os/
enabled=1
gpgcheck=1
gpgkey=$KEY
EOF
    sudo dnf clean all
    sudo dnf --disablerepo='*' --enablerepo=ci-baseos --enablerepo=ci-appstream install -y cmake gcc-c++ git expect parted e2fsprogs util-linux
    ;;
  Alpine)
    sudo apk add --no-cache bash cmake g++ git expect parted e2fsprogs util-linux
    ;;
  *)
    echo "Unsupported distro: $DISTRO" >&2
    exit 2
    ;;
esac

git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure

EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="$EXPECTED_DISTRO" \
  bash tests/vm/run-guest-test.sh

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  case "$DISTRO" in
    Debian) TARGET_DISTRO=debian; TARGET_RELEASE="${INSTALL_RELEASE:-trixie}" ;;
    Ubuntu) TARGET_DISTRO=ubuntu; TARGET_RELEASE="${INSTALL_RELEASE:-noble}" ;;
    Arch) TARGET_DISTRO=arch; TARGET_RELEASE="" ;;
    Fedora) TARGET_DISTRO=fedora; TARGET_RELEASE="${INSTALL_RELEASE:-45}" ;;
    Rocky) TARGET_DISTRO=rocky; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    AlmaLinux) TARGET_DISTRO=almalinux; TARGET_RELEASE="${INSTALL_RELEASE:-10}" ;;
    Alpine) TARGET_DISTRO=alpine; TARGET_RELEASE="${INSTALL_RELEASE:-v3.25}" ;;
    Void) TARGET_DISTRO=void; TARGET_RELEASE="" ;;
    *) echo "Blank-disk install acceptance is not configured for $DISTRO." >&2; exit 2 ;;
  esac
  GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdc \
    GAMMA_TARGET_DISTRO="$TARGET_DISTRO" GAMMA_TARGET_RELEASE="$TARGET_RELEASE" \
    bash tests/vm/run-blank-disk-install.sh
fi

echo "GUEST_VM_TEST_PASSED=$DISTRO"
REMOTE
guest_status=${PIPESTATUS[0]}
set -e
echo "::endgroup::"

if [[ "$guest_status" -ne 0 ]]; then
  echo "Guest test failed. Serial log:"
  tail -n 100 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

if [[ "$RUN_INSTALL_E2E" == "true" ]]; then
  echo "::group::First boot from the installed $DISTRO disk"
  "${SSH[@]}" sudo poweroff >/dev/null 2>&1 || true
  for attempt in $(seq 1 30); do
    if [[ -f "$QEMU_PID" ]] && ! kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
    sleep 1
  done
  cleanup
  sleep 1
  BOOT_PID="$WORK_DIR/installed-boot.pid"
  : > "$FIRST_BOOT_LOG"
  : > "$FIRST_BOOT_QEMU_LOG"
  qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
    -drive "file=$INSTALL_TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
    -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
    >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
  BOOT_PID=$!
  booted=false
  for attempt in $(seq 1 90); do
    if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
    if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
    sleep 2
  done
  if [[ "$booted" != "true" ]]; then
    echo "Installed $DISTRO did not reach its serial login prompt."
    tail -n 200 "$FIRST_BOOT_LOG" || true
    echo "--- QEMU launch/runtime diagnostics ---"
    cat "$FIRST_BOOT_QEMU_LOG" || true
    exit 1
  fi
  echo "INSTALLED_FIRST_BOOT_PASSED=$DISTRO"
  echo "::endgroup::"
  kill -TERM "$BOOT_PID" 2>/dev/null || true
  wait "$BOOT_PID" 2>/dev/null || true
fi

echo "VM integration passed: $DISTRO ($EXPECTED_DISTRO), commit $GITHUB_SHA"
