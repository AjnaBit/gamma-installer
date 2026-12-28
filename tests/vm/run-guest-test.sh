#!/usr/bin/env bash
set -euo pipefail

# Run inside a disposable Debian, Ubuntu, Arch, or Fedora guest after building Gamma Installer.
# This script only invokes read-only detection and source inspection.
BIN=${GAMMA_INSTALLER_BIN:-./build/gamma-installer}
EXPECTED_RUNTIME=${EXPECTED_RUNTIME:-}
SOURCE_PATH=${SOURCE_PATH:-}
EXPECTED_DISTRO=${EXPECTED_DISTRO:-}
DISTRO_PATH=${DISTRO_PATH:-/}

if [[ ! -x "$BIN" ]]; then
  echo "Gamma Installer binary not found or not executable: $BIN" >&2
  exit 2
fi
if [[ -z "$EXPECTED_RUNTIME" ]]; then
  echo "Set EXPECTED_RUNTIME (LiveSession or InstalledSystem)." >&2
  exit 2
fi

runtime_output="$("$BIN" --detect-runtime)"
printf '%s\n' "$runtime_output"
case "$EXPECTED_RUNTIME" in
  EarlyBoot) expected_runtime_label="Early Boot" ;;
  LiveSession) expected_runtime_label="Live Session" ;;
  InstalledSystem) expected_runtime_label="Installed Linux" ;;
  Recovery) expected_runtime_label="Recovery Environment" ;;
  Unknown) expected_runtime_label="Unknown" ;;
  *) echo "Unsupported EXPECTED_RUNTIME: $EXPECTED_RUNTIME" >&2; exit 2 ;;
esac
grep -Fq "Runtime: $expected_runtime_label" <<<"$runtime_output" || {
  echo "Runtime mismatch: expected $EXPECTED_RUNTIME" >&2
  exit 1
}


if [[ -n "$EXPECTED_DISTRO" ]]; then
  distro_output="$("$BIN" --identify-distro "$DISTRO_PATH")"
  printf '%s\n' "$distro_output"
  grep -Fq "Distribution: $EXPECTED_DISTRO" <<<"$distro_output" || {
    echo "Distribution mismatch: expected $EXPECTED_DISTRO" >&2
    exit 1
  }
fi

if [[ -n "$SOURCE_PATH" ]]; then
  source_output="$("$BIN" --inspect-source "$SOURCE_PATH")"
  printf '%s\n' "$source_output"
  grep -Fq "Valid: yes" <<<"$source_output" || {
    echo "Source validation failed: $SOURCE_PATH" >&2
    exit 1
  }
fi

echo "VM integration check passed."
