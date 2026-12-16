# tokenbox

Live usage display for **Claude Code**, **Codex** and **OpenCode** on a
[Waveshare ESP32-S3-Touch-AMOLED-2.16](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.16).

A small host program reads the tools' local logs and streams a summary over
USB; the board shows one page per tool: tokens today (animated as they come
in), 5 h / 7 d totals, plan-limit bars with reset countdowns and a 24 h
activity chart.

- **Swipe** left/right to switch tools, **tap** for the detailed breakdown,
  tap the clock to refresh.
- **Shake** the board to open a terminal with a new session of the tool on
  screen.
- Dims after 2 min, screen off after 5 min; **tap or pick it up** to wake it.
- Shows **host offline** when the host stops or goes quiet.

Nothing leaves your machine: the host only reads local files and talks to the
board over USB.

## Install (host)

Needs [uv](https://docs.astral.sh/uv/) and Linux with systemd.

```sh
uv tool install git+https://github.com/otoomey/tokenbox
tokenbox service install      # start at login; waits for the display to be plugged in
```

Your user must be in the `dialout` group to talk to the board
(`sudo usermod -aG dialout $USER`, then reboot; logging out is often not enough).

Other commands:

```sh
tokenbox dump                 # print one snapshot as JSON (no board needed)
tokenbox run -v               # run in the foreground with logging
tokenbox run --demo           # fake token bursts to preview the animation
tokenbox service uninstall
journalctl --user -u tokenbox -f
```

Options for `tokenbox run` (also accepted by `tokenbox service install ...`):

| option | |
|---|---|
| `--serial MAC` | only use the board with this USB serial number (its MAC), if you have other ESP32 boards |
| `--workdir DIR` | directory that shake-launched sessions open in (default `~`) |
| `--terminal TEMPLATE` | terminal command, e.g. `"kitty --directory {cwd} {cmd}"` (default: Ghostty, then gnome-terminal) |
| `--no-launch` | ignore shakes |
| `--poll S` / `--interval S` | log scan period (1 s) / heartbeat (10 s) |

### Data sources

| tool | tokens | plan limits |
|---|---|---|
| Claude Code | `~/.claude/projects/**/*.jsonl` | via the statusLine hook below |
| Codex | `~/.codex/sessions/**/*.jsonl` | same logs (`rate_limits`) |
| OpenCode | `~/.local/share/opencode` (JSON storage or `opencode.db`) | none |

Tools that aren't installed are hidden. "Tokens" on the main page are
input + output + cache writes; cache reads are only on the detail page.

**Claude plan limits:** Claude Code only exposes the 5 h / weekly percentages
to statusLine commands. Add to `~/.claude/settings.json`:

```json
"statusLine": { "type": "command", "command": "tokenbox statusline" }
```

To keep an existing status line, use
`tokenbox statusline --passthrough "<your old command>"`.

## Firmware

```sh
git clone git@github.com:otoomey/tokenbox.git && cd tokenbox
uv sync                       # host + PlatformIO + esptool (Python 3.13 via .python-version)
scripts/flash.sh              # build, flash and boot (pauses the service while flashing)
scripts/monitor.sh            # serial log without resetting the board
uv run tokenbox run -v        # run the host from the checkout
```

The first build downloads the ESP32 toolchain (~1 GB, into `~/.platformio`).

Back up the factory firmware before flashing the first time:

```sh
uv run esptool --port /dev/ttyACM0 read-flash 0 ALL backup/factory.bin
uv run esptool --port /dev/ttyACM0 write-flash 0 backup/factory.bin   # restore
```

### Board notes

- Display: CO5300 480×480 QSPI (GPIO 4–7 data, 38 clock, 12 CS, 39 reset);
  touch CST9220 and IMU QMI8658 on I²C (GPIO 15 SDA, 14 SCL).
- The USB-Serial/JTAG resets the chip whenever RTS is high while DTR is low,
  and its RTS reset lands in download mode. The host opens the port with DTR
  high / RTS low (no reset); `flash.sh` boots with a watchdog reset.
- Built against Arduino-ESP32 3.3.5 (pioarduino `55.03.35`) and
  GFX Library for Arduino 1.7.0.

### Protocol

Newline-delimited JSON over the USB CDC port.

| direction | message |
|---|---|
| host → board | `{"t":"usage","now":…,"tz":…,"tools":[…]}` (on change, at least every 10 s) |
| host → board | `{"t":"toast","msg":"…"}`, `{"t":"bye"}` (host stopping) |
| board → host | `{"t":"hello"}` (boot / host missing), `{"t":"req"}` (refresh tap), `{"t":"shake","tool":"claude"}`, `{"t":"ack",…}` (diagnostics) |
