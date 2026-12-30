#!/usr/bin/env bash
set -euo pipefail
WORK_DIR="${RUNNER_TEMP:-$PWD}/gamma-legacy-iso-${GITHUB_RUN_ID:-local}"
mkdir -p "$WORK_DIR"
ISO="$WORK_DIR/Gamma-Legacy-2.7.2.iso"
DISK="$WORK_DIR/gamma-legacy-disk.qcow2"
SCREEN="$WORK_DIR/gamma-live-screen.ppm"
SERIAL_LOG="$WORK_DIR/serial.log"
MONITOR_LOG="$WORK_DIR/monitor.log"
ISO_URL="${GAMMA_ISO_URL:-https://github.com/takismartgamer123-rgb/Gamma-linux/releases/download/v2.7.2-warden/Gamma-Legacy-2.7.2.iso}"
ISO_SHA256="c8e1e410759a25d1a18e21d3c098119e62b4a82a06595a05e4284d04750cede4"
echo "::group::Download and verify the official Gamma Legacy ISO"
curl --fail --location --retry 3 --retry-delay 5 "$ISO_URL" --output "$ISO"
echo "$ISO_SHA256  $ISO" | sha256sum --check --status
xorriso -indev "$ISO" -report_el_torito plain 2>&1 | tee "$WORK_DIR/boot-catalog.log"
grep -Eiq "El Torito" "$WORK_DIR/boot-catalog.log"
qemu-img create -f qcow2 "$DISK" 10G >/dev/null
echo "::endgroup::"
echo "::group::Boot Gamma Legacy i386 in QEMU (BIOS, TCG)"
set +e
{ sleep 180; echo "screendump $SCREEN"; sleep 2; echo "info status"; sleep 2; echo "quit"; } | timeout 240 qemu-system-i386 -machine pc -accel tcg,thread=multi -cpu qemu32 -m 1536 -smp 2 -drive "file=$DISK,if=ide,format=qcow2" -cdrom "$ISO" -boot d -vnc 127.0.0.1:1 -serial "file:$SERIAL_LOG" -monitor stdio >"$MONITOR_LOG" 2>&1
QEMU_STATUS=${PIPESTATUS[1]}
set -e
if [[ "$QEMU_STATUS" -ne 0 ]]; then
  echo "Gamma QEMU process returned status $QEMU_STATUS" >&2
  tail -n 100 "$MONITOR_LOG" || true
  exit "$QEMU_STATUS"
fi
test -s "$SCREEN"
test "$(stat -c %s "$SCREEN")" -gt 16000
grep -qi "VM status: running" "$MONITOR_LOG"
echo "GAMMA_LEGACY_I386_QEMU_BOOT_SMOKE_PASSED=true"
echo "Screenshot: $SCREEN"
echo "::endgroup::"
