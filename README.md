# tokenbox

<p align="center"><img src="docs/demo.gif" width="360" alt="tokenbox counting up Claude Code tokens"></p>

A toy live token usage display for *Claude Code*, *Codex* and *OpenCode* on a
[Waveshare ESP32-S3-Touch-AMOLED-2.16](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.16).

Requires running a small service on your machine to communicate token usage to the device. (See instructions below)

Shake to open a session in a terminal.

## Setup

Needs the board, [uv](https://docs.astral.sh/uv/) and either macOS or Linux with
`systemd`.

1. **Serial access** (Linux only): `sudo usermod -aG dialout $USER`, then reboot
   (logging out is often not enough).
2. **Flash the board** (plug it in over USB-C; on macOS the port is
   `/dev/cu.usbmodem*` instead of `/dev/ttyACM0`):
   ```sh
   git clone https://github.com/otoomey/tokenbox && cd tokenbox
   uv sync
   mkdir -p backup && uv run esptool --port /dev/ttyACM0 read-flash 0 ALL backup/factory.bin   # optional: keep the factory firmware
   scripts/flash.sh
   ```
3. **Install the host** and start it at login:
   ```sh
   uv tool install git+https://github.com/otoomey/tokenbox
   tokenbox service install
   ```
4. *(optional)* **Claude plan limits:** add
   `"statusLine": { "type": "command", "command": "tokenbox statusline" }`
   to `~/.claude/settings.json`

That's it: from now on the display shows data within a few seconds of being
plugged in.

On macOS the service is a launchd agent logging to `~/Library/Logs/tokenbox.log`.
The first shake asks for permission to control Ghostty (or Terminal).

### Data sources

| tool | tokens | plan limits |
|---|---|---|
| Claude Code | `~/.claude/projects/**/*.jsonl` | via the statusLine hook below |
| Codex | `~/.codex/sessions/**/*.jsonl` | same logs (`rate_limits`) |
| OpenCode | `~/.local/share/opencode` (JSON storage or `opencode.db`) | none |

## Bluetooth

Plug the display in over USB once so the host learns its name, then unplug it
(it has a battery, or power it from a charger). The host connects over
Bluetooth, and the first time the display shows a passkey to type into the
computer's pairing prompt. USB is used whenever the cable is connected;
`--no-ble` turns Bluetooth off.

## Firmware

`scripts/flash-arduino.sh` builds and flashes with `arduino-cli`
(`brew install arduino-cli`) and Espressif's official core instead of
PlatformIO. Use it on macOS in place of `scripts/flash.sh`: XProtect blocked
the PlatformIO toolchain setup on macOS 26.

```sh
uv sync                       # host + PlatformIO + esptool (Python 3.13 via .python-version)
scripts/flash.sh              # build, flash and boot (pauses the service while flashing)
scripts/monitor.sh            # serial log without resetting the board
uv run tokenbox run -v        # run the host from the checkout
uv run esptool --port /dev/ttyACM0 write-flash 0 backup/factory.bin   # restore the factory firmware
```

The first build downloads the ESP32 toolchain (~1 GB, into `~/.platformio`).

### Board notes

- Display: CO5300 480×480 QSPI (GPIO 4–7 data, 38 clock, 12 CS, 39 reset);
  touch CST9220 and IMU QMI8658 on I²C (GPIO 15 SDA, 14 SCL).
- The USB-Serial/JTAG resets the chip whenever RTS is high while DTR is low,
  and its RTS reset lands in download mode. The host opens the port with DTR
  high / RTS low (no reset); `flash.sh` boots with a watchdog reset.
- Built against Arduino-ESP32 3.3.5 (pioarduino `55.03.35`) and
  GFX Library for Arduino 1.7.0.
