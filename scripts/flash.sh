#!/usr/bin/env bash
# Build and flash firmware/, then boot it.
#   scripts/flash.sh            (auto-detects the board)
#   PORT=/dev/ttyACM1 scripts/flash.sh
# After upload the board needs a watchdog reset to boot: on this board the
# USB RTS reset lands in download mode.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
run() { uv run --project "$root" --quiet "$@"; }

port="${PORT:-$(ls /dev/serial/by-id/*Espressif* 2>/dev/null | head -1)}"
[ -n "$port" ] || { echo "no Espressif USB device found (set PORT=...)" >&2; exit 1; }

# release the port if the tokenbox service holds it; restart it afterwards
if systemctl --user is-active --quiet tokenbox 2>/dev/null; then
  systemctl --user stop tokenbox
  trap 'systemctl --user start tokenbox' EXIT
fi

cd "$root/firmware"
# The first upload occasionally fails to sync right after the port is
# released; one retry has always been enough.
log="$(mktemp)"
if ! run pio run -t upload --upload-port "$port" >"$log" 2>&1; then
  echo "upload failed, retrying..."; sleep 2
  run pio run -t upload --upload-port "$port" >"$log" 2>&1 || { cat "$log"; exit 1; }
fi
grep -E "SUCCESS|Wrote" "$log" | tail -2
run esptool --port "$port" --after watchdog-reset read-mac >/dev/null
echo "booted"
