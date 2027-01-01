#!/usr/bin/env bash
set -euo pipefail

WORK_DIR="$RUNNER_TEMP/gamma-vm-Void"
BASE_IMAGE="$WORK_DIR/void-base.qcow2"
TARGET_IMAGE="$WORK_DIR/installer-target.qcow2"
SSH_KEY="$WORK_DIR/id_ed25519"
SERIAL_LOG="$WORK_DIR/serial.log"
GUEST_LOG="$WORK_DIR/guest-test.log"
FIRST_BOOT_LOG="$WORK_DIR/installed-first-boot.log"
FIRST_BOOT_QEMU_LOG="$WORK_DIR/installed-first-boot-qemu.log"
QEMU_PID="$WORK_DIR/qemu.pid"
BOOT_PID="$WORK_DIR/installed-boot.pid"
SSH_PORT=2223
mkdir -p "$WORK_DIR"
[[ -s "$BASE_IMAGE" && -s "$SSH_KEY" ]] || { echo "Void guest image or SSH key is missing." >&2; exit 2; }
qemu-img create -f qcow2 "$TARGET_IMAGE" 16G

cleanup() {
  if [[ -f "$QEMU_PID" ]]; then
    local pid
    pid="$(cat "$QEMU_PID")"
    sudo kill -TERM "$pid" 2>/dev/null || true
    for attempt in $(seq 1 20); do
      sudo kill -0 "$pid" 2>/dev/null || break
      sleep 0.25
    done
    sudo kill -KILL "$pid" 2>/dev/null || true
    rm -f "$QEMU_PID"
  fi
}
trap cleanup EXIT

qemu-system-x86_64 -machine q35 -m 3072 -smp 2 -accel tcg,thread=multi -cpu max \
  -drive "file=$BASE_IMAGE,if=virtio,format=qcow2" \
  -drive "file=$TARGET_IMAGE,if=virtio,format=qcow2" \
  -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$SSH_PORT-:22" \
  -device virtio-net-pci,netdev=net0 \
  -display none -serial "file:$SERIAL_LOG" -monitor none \
  -daemonize -pidfile "$QEMU_PID"

ready=false
for attempt in $(seq 1 240); do
  if ssh -i "$SSH_KEY" -p "$SSH_PORT" -o BatchMode=yes -o ConnectTimeout=5 \
    -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null gamma@127.0.0.1 true >/dev/null 2>&1; then
    ready=true
    break
  fi
  if [[ -f "$QEMU_PID" ]] && ! sudo kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
  sleep 5
done
if [[ "$ready" != true ]]; then
  echo "Void guest did not become reachable over SSH."
  tail -n 120 "$SERIAL_LOG" || true
  exit 1
fi

set +e
ssh -i "$SSH_KEY" -p "$SSH_PORT" -o BatchMode=yes -o StrictHostKeyChecking=no \
  -o UserKnownHostsFile=/dev/null gamma@127.0.0.1 "bash -s -- '$GITHUB_SHA'" <<'REMOTE' 2>&1 | tee "$GUEST_LOG"
set -euo pipefail
COMMIT="$1"
git clone https://github.com/AjnaBit/gamma-installer.git "$HOME/gamma-installer"
cd "$HOME/gamma-installer"
git checkout "$COMMIT"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
EXPECTED_RUNTIME=InstalledSystem EXPECTED_DISTRO="Void Linux" bash tests/vm/run-guest-test.sh
GAMMA_INSTALLER_BIN="$PWD/build/gamma-installer" GAMMA_TARGET_DISK=/dev/vdb \
  GAMMA_TARGET_DISTRO=void GAMMA_TARGET_RELEASE="" bash tests/vm/run-blank-disk-install.sh
REMOTE
guest_status=$?
set -e
if [[ "$guest_status" -ne 0 ]]; then
  echo "Void guest install test failed. Serial log:"
  tail -n 160 "$SERIAL_LOG" || true
  exit "$guest_status"
fi

ssh -i "$SSH_KEY" -p "$SSH_PORT" -o BatchMode=yes -o StrictHostKeyChecking=no \
  -o UserKnownHostsFile=/dev/null gamma@127.0.0.1 sudo poweroff >/dev/null 2>&1 || true
for attempt in $(seq 1 30); do
  if [[ -f "$QEMU_PID" ]] && ! sudo kill -0 "$(cat "$QEMU_PID")" 2>/dev/null; then break; fi
  sleep 1
done
cleanup
sleep 1
: > "$FIRST_BOOT_LOG"
: > "$FIRST_BOOT_QEMU_LOG"
BOOT_PID="$WORK_DIR/installed-boot.pid"
qemu-system-x86_64 -machine pc -m 2048 -smp 2 -accel tcg,thread=multi -cpu max \
  -drive "file=$TARGET_IMAGE,if=virtio,format=qcow2" -boot order=c \
  -display none -serial "file:$FIRST_BOOT_LOG" -monitor none -no-reboot \
  >"$FIRST_BOOT_QEMU_LOG" 2>&1 &
BOOT_PID=$!
booted=false
for attempt in $(seq 1 120); do
  if grep -Eiq "login:" "$FIRST_BOOT_LOG" 2>/dev/null; then booted=true; break; fi
  if ! kill -0 "$BOOT_PID" 2>/dev/null; then wait "$BOOT_PID" || true; break; fi
  sleep 2
done
if [[ "$booted" != true ]]; then
  echo "Installed Void Linux did not reach its serial login prompt."
  tail -n 180 "$FIRST_BOOT_LOG" || true
  echo "--- QEMU launch/runtime diagnostics ---"
  cat "$FIRST_BOOT_QEMU_LOG" || true
  exit 1
fi
echo "INSTALLED_FIRST_BOOT_PASSED=Void"
kill -TERM "$BOOT_PID" 2>/dev/null || true
wait "$BOOT_PID" 2>/dev/null || true
