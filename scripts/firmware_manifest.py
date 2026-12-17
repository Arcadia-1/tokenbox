#!/usr/bin/env python3
"""Write the display firmware release assets: firmware.bin and firmware.json.

    scripts/firmware_manifest.py firmware/.pio/arduino/build/tokenbox.ino.bin dist/

firmware.json is what running hosts read: the firmware generation (FW_VERSION in
firmware/src/main.cpp), the size and the SHA-256 of firmware.bin.
"""

import hashlib
import json
import re
import shutil
import sys
from pathlib import Path

src, out = Path(sys.argv[1]), Path(sys.argv[2])
fw = int(re.search(r"^#define FW_VERSION (\d+)", (Path(__file__).parent.parent / "firmware/src/main.cpp").read_text(), re.M)[1])
data = src.read_bytes()
if data[0] != 0xE9:
    sys.exit(f"{src} is not an ESP32 app image")
out.mkdir(parents=True, exist_ok=True)
shutil.copy(src, out / "firmware.bin")
(out / "firmware.json").write_text(json.dumps({"fw": fw, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}, indent=2) + "\n")
print(f"firmware {fw}: {len(data)} bytes")
