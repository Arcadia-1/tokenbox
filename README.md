# tokenbox

<p align="center"><img src="docs/demo.gif" width="360" alt="tokenbox counting up Claude Code tokens"></p>

A toy live token usage display for *Claude Code*, *Codex* and *OpenCode* on a
[Waveshare ESP32-S3-Touch-AMOLED-2.16](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.16).

Requires running a small service on your machine to communicate token usage to the device. (See instructions below)

Shake to open a session in a terminal.

## Install the service

For a display that already has the tokenbox firmware. For a blank board, flash
it first: see [Build and flash the firmware](#build-and-flash-the-firmware).

Needs [uv](https://docs.astral.sh/uv/) and either macOS or Linux with `systemd`.

1. **Serial access** (Linux only): `sudo usermod -aG dialout $USER`, then reboot
   (logging out is often not enough).
2. **Install the host** and start it at login (display plugged in over USB-C):
   ```sh
   uv tool install git+https://github.com/otoomey/tokenbox
   tokenbox service install
   ```
3. *(optional)* **Claude plan limits:** add
   `"statusLine": { "type": "command", "command": "tokenbox statusline" }`
   to `~/.claude/settings.json`

That's it: from now on the display shows data within a few seconds of being
plugged in.

| | macOS | Linux |
|---|---|---|
| service | launchd agent | systemd user service |
| log | `tail -f ~/Library/Logs/tokenbox.log` | `journalctl --user -u tokenbox -f` |
| port | `/dev/cu.usbmodem*` | `/dev/ttyACM*` |
| shake opens | Ghostty, else Terminal | Ghostty, gnome-terminal, `x-terminal-emulator` |
| remove | `tokenbox service uninstall` | `tokenbox service uninstall` |

On macOS the first shake asks for permission to control Ghostty (or Terminal),
and the first Bluetooth connection asks for permission to use Bluetooth.

### Updates

The service looks for a new release on GitHub at start and every 6 hours. A
release is a `vX.Y.Z` tag; when one is newer than the installed version it is
installed with `uv tool install` and the service restarts itself. Only a host
installed from GitHub as above does this (not a checkout or a local install).

```sh
tokenbox update                     # check and install now
tokenbox service install --no-update   # never check
```

Updates cover the host only. The display firmware is not updated over the air:
when a release changes it, the release notes say so, and you reflash it (see
below). A host and firmware that are a version apart keep working unless the
notes say otherwise.

### Data sources

| tool | tokens | plan limits |
|---|---|---|
| Claude Code | `~/.claude/projects/**/*.jsonl` | via the statusLine hook above |
| Codex | `~/.codex/sessions/**/*.jsonl` | same logs (`rate_limits`) |
| OpenCode | `~/.local/share/opencode` (JSON storage or `opencode.db`) | none |

## Bluetooth

Plug the display in over USB once so the host learns its name, then unplug it
(it has a battery, or power it from a charger). The host connects over
Bluetooth, and the first time the display shows a passkey to type into the
computer's pairing prompt. Only a paired host is listened to.

Priority: a host on the USB cable first; otherwise Bluetooth; with neither the
display shows a QR code for installing the host and keeps advertising.
`--no-ble` turns Bluetooth off. Bluetooth is tested on macOS only.

## Build and flash the firmware

Needs a checkout and a USB-C cable; the board shows up as `/dev/cu.usbmodem*`
(macOS) or `/dev/ttyACM0` (Linux).

```sh
git clone https://github.com/otoomey/tokenbox && cd tokenbox
uv sync
mkdir -p backup && uv run esptool --port /dev/ttyACM0 read-flash 0 ALL backup/factory.bin   # optional: keep the factory firmware
```

Then build and flash with one of:

- **`scripts/flash-arduino.sh`** (recommended): `brew install arduino-cli` (or
  see its [install page](https://arduino.github.io/arduino-cli/latest/installation/)),
  and it fetches Espressif's official ESP32 core and the libraries itself.
  `--build` only compiles.
- **`scripts/flash.sh`**: PlatformIO, which downloads its toolchain (~1 GB,
  into `~/.platformio`) from the community `pioarduino` fork. On macOS 26,
  XProtect blocked that setup, so use the Arduino script there.

Both pause the service while flashing and start it again afterwards.

```sh
scripts/monitor.sh            # serial log without resetting the board
uv run tokenbox run -v        # run the host from the checkout
uv run esptool --port /dev/ttyACM0 write-flash 0 backup/factory.bin   # restore the factory firmware
```

Keep the two scripts' settings in step with `firmware/platformio.ini`.

### Releasing

Bump `version` in `pyproject.toml`, commit, then tag and push it; running
services pick it up within 6 hours.

```sh
git tag v0.2.0 && git push origin v0.2.0
```

### Board notes

- Display: CO5300 480×480 QSPI (GPIO 4–7 data, 38 clock, 12 CS, 39 reset);
  touch CST9220 and IMU QMI8658 on I²C (GPIO 15 SDA, 14 SCL).
- The USB-Serial/JTAG resets the chip whenever RTS is high while DTR is low,
  and its RTS reset lands in download mode. The host opens the port with DTR
  high / RTS low (no reset); the flash scripts boot with a watchdog reset.
- Built against Arduino-ESP32 3.3.5 (pioarduino `55.03.35` for PlatformIO) and
  GFX Library for Arduino 1.7.0.
- The 16 MB partition table has two app slots (`ota_0`, `ota_1`), so over-the-air
  firmware updates would fit without repartitioning.
