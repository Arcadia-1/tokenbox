#!/usr/bin/env bash
# Build and flash firmware/ with arduino-cli and Espressif's official core,
# as an alternative to flash.sh (PlatformIO). Keep in step with platformio.ini.
#   brew install arduino-cli
#   scripts/flash-arduino.sh            (auto-detects the board)
#   scripts/flash-arduino.sh --build    (compile only)
#   EXTRA_FLAGS="-DFW_VERSION=3" scripts/flash-arduino.sh --build   (test builds)
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
index=https://espressif.github.io/arduino-esp32/package_esp32_index.json
core=esp32:esp32@3.3.5
fqbn=esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc

arduino-cli core list | grep -q "^esp32:esp32 *3\.3\.5" ||
  arduino-cli core install "$core" --additional-urls "$index"
arduino-cli lib update-index >/dev/null
for lib in "GFX Library for Arduino@1.7.0" SensorLib@0.3.3 ArduinoJson@7.4.2 U8g2 XPowersLib@0.2.6; do
  arduino-cli lib install --no-deps "$lib" >/dev/null
done

# arduino-cli wants a sketch folder named after its .ino; it compiles src/ too
sketch="$root/firmware/.pio/arduino/tokenbox"
mkdir -p "$sketch"
: >"$sketch/tokenbox.ino"
rm -rf "$sketch/src"
cp -R "$root/firmware/src" "$sketch/src"

# the core's esp32s3 board has no menu entry for this partition table
arduino-cli compile --fqbn "$fqbn" \
  --build-property build.partitions=default_16MB \
  --build-property upload.maximum_size=6553600 \
  --build-property "compiler.cpp.extra_flags=-DESP32QSPI_MAX_PIXELS_AT_ONCE=8192 -DESP32QSPI_FREQUENCY=80000000 ${EXTRA_FLAGS:-}" \
  --build-path "$sketch/../build" "$sketch"
[ "${1:-}" != --build ] || exit 0

port="${PORT:-$(uv run --project "$root" --quiet python -c 'from tokenbox.cli import find_port; print(find_port() or "")')}"
[ -n "$port" ] || { echo "no Espressif USB device found (set PORT=...)" >&2; exit 1; }
# release the port if the tokenbox service holds it; restart it afterwards
agent="gui/$(id -u)/com.github.otoomey.tokenbox"
if [ "$(uname)" = Darwin ] && launchctl print "$agent" >/dev/null 2>&1; then
  launchctl bootout "$agent"
  trap 'launchctl bootstrap "gui/$(id -u)" "$HOME/Library/LaunchAgents/com.github.otoomey.tokenbox.plist"' EXIT
elif systemctl --user is-active --quiet tokenbox 2>/dev/null; then
  systemctl --user stop tokenbox
  trap 'systemctl --user start tokenbox' EXIT
fi
arduino-cli upload --fqbn "$fqbn" -p "$port" --input-dir "$sketch/../build" "$sketch"
# the USB RTS reset lands in download mode on this board
uv run --project "$root" --quiet esptool --port "$port" --after watchdog-reset read-mac >/dev/null
echo "booted"
