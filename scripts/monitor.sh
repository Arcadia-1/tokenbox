#!/usr/bin/env bash
# Serial monitor that doesn't reset the board (DTR/RTS stay low).
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
port="${PORT:-$(ls /dev/serial/by-id/*Espressif* 2>/dev/null | head -1)}"
cd "$root/firmware"
exec uv run --project "$root" --quiet pio device monitor -p "$port" --rts 0 --dtr 0
