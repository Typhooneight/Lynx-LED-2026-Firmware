#!/usr/bin/env bash
# Build firmware + emit GitHub Release assets:
#   lynx-led-esp8266-vX.Y.Z.bin
#   manifest.json  { version, sha256, url, min_hw }
#
# Usage:
#   ./scripts/package-release.sh 0.3.0
#   ./scripts/package-release.sh 0.3.0 --skip-build   # reuse existing .pio firmware.bin
#
# Env (optional):
#   RELEASE_REPO   default Typhooneight/Lynx-LED-2026-Firmware
#   HW_REVISION    default esp8266-pwm-v1
#   OUT_DIR        default dist/
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

VERSION="${1:-}"
if [[ -z "$VERSION" ]]; then
  echo "usage: $0 <version> [--skip-build]" >&2
  exit 2
fi
VERSION="${VERSION#v}"
SKIP_BUILD=0
if [[ "${2:-}" == "--skip-build" ]]; then
  SKIP_BUILD=1
fi

RELEASE_REPO="${RELEASE_REPO:-Typhooneight/Lynx-LED-2026-Firmware}"
HW_REVISION="${HW_REVISION:-esp8266-pwm-v1}"
OUT_DIR="${OUT_DIR:-$ROOT/dist}"
ASSET_NAME="lynx-led-esp8266-v${VERSION}.bin"
TAG="v${VERSION}"
BIN_URL="https://github.com/${RELEASE_REPO}/releases/download/${TAG}/${ASSET_NAME}"
FIRMWARE_BIN="$ROOT/.pio/build/nodemcuv2/firmware.bin"

mkdir -p "$OUT_DIR"

if [[ "$SKIP_BUILD" -eq 0 ]]; then
  if ! command -v pio >/dev/null 2>&1; then
    echo "PlatformIO (pio) not found on PATH" >&2
    exit 1
  fi
  # Keep platformio.ini version in sync when packaging a release tag.
  export PLATFORMIO_BUILD_FLAGS="${PLATFORMIO_BUILD_FLAGS:-} -D LYNX_FIRMWARE_VERSION=\\\"${VERSION}\\\""
  pio run -e nodemcuv2
fi

if [[ ! -f "$FIRMWARE_BIN" ]]; then
  echo "missing build product: $FIRMWARE_BIN" >&2
  exit 1
fi

cp -f "$FIRMWARE_BIN" "$OUT_DIR/$ASSET_NAME"

if command -v sha256sum >/dev/null 2>&1; then
  SHA256="$(sha256sum "$OUT_DIR/$ASSET_NAME" | awk '{print $1}')"
elif command -v shasum >/dev/null 2>&1; then
  SHA256="$(shasum -a 256 "$OUT_DIR/$ASSET_NAME" | awk '{print $1}')"
else
  echo "need sha256sum or shasum" >&2
  exit 1
fi

cat >"$OUT_DIR/manifest.json" <<EOF
{
  "version": "${VERSION}",
  "sha256": "${SHA256}",
  "url": "${BIN_URL}",
  "min_hw": "${HW_REVISION}"
}
EOF

echo "Wrote:"
echo "  $OUT_DIR/$ASSET_NAME"
echo "  $OUT_DIR/manifest.json"
echo "sha256=${SHA256}"
echo "Attach both files to GitHub Release ${TAG}, then set Ace Host Admin → OTA target."
