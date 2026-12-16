#!/usr/bin/env bash
# Serial monitor that doesn't reset the board (DTR/RTS stay low).
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
port="${PORT:-$(uv run --project "$root" --quiet python -c 'from tokenbox.cli import find_port; print(find_port() or "")')}"
cd "$root/firmware"
exec uv run --project "$root" --quiet pio device monitor -p "$port" --rts 0 --dtr 0
