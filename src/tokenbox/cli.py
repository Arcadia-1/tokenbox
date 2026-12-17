"""tokenbox: push AI coding-tool usage to the AMOLED display over USB or Bluetooth.

  tokenbox run          poll local usage and stream it to the display (default)
  tokenbox dump         print one snapshot as JSON (no device needed)
  tokenbox statusline   Claude Code statusLine command; saves rate limits for the display
  tokenbox service      start at login (systemd or launchd)
  tokenbox update       install the newest release now
  tokenbox firmware     flash the display with the newest release's firmware now
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import time
from pathlib import Path

from . import ble, collect, ota
from . import update
from .update import Updater

ESPRESSIF_VID = 0x303A


def find_port(serial_number: str | None = None) -> str | None:
    """First Espressif USB serial port, or the one with this USB serial number (the chip's MAC)."""
    from serial.tools import list_ports

    for p in list_ports.comports():
        if p.vid != ESPRESSIF_VID:
            continue
        if serial_number and (p.serial_number or "").lower() != serial_number.lower():
            continue
        return p.device
    return None


def open_port(dev: str):
    import serial

    # The ESP32-S3 USB-Serial/JTAG resets the chip whenever RTS is high while
    # DTR is low. The kernel raises both on open, and pyserial then applies
    # DTR before RTS, so lowering both would pass through exactly that state.
    # Keep DTR high and drop only RTS: (1,1) -> (1,0), never a reset.
    s = serial.Serial()
    s.port = dev
    s.baudrate = 115200
    s.timeout = 0
    s.write_timeout = 2
    s.dtr = True
    s.rts = False
    s.open()
    return s


def connect(args):
    """(link, description) over USB, else over Bluetooth, else (None, None)."""
    dev = args.port or find_port(args.serial)
    if dev:
        try:
            return open_port(dev), dev
        except Exception as e:  # fall back to Bluetooth
            print(f"open {dev} failed: {e}", file=sys.stderr)
    name = None if args.no_ble or args.port or args.serial else ble.known_name()
    if name:
        try:
            return ble.BleLink(name), f"{name} (Bluetooth)"
        except LookupError:
            pass  # out of range or off
        except Exception as e:
            print(f"Bluetooth connect failed: {e!r}", file=sys.stderr)
    return None, None


def power_ok(dev: dict, min_battery: int) -> bool:
    return dev.get("vbus") == 1 or dev.get("bat", -1) >= min_battery


def flash_firmware(ser, image: bytes) -> bool:
    """Push an image; True if the display took it (it reboots). False: it stays as it was."""
    last = [-1]

    def progress(done: int, total: int) -> None:
        if done * 10 // total != last[0]:
            last[0] = done * 10 // total
            print(f"firmware: {done * 100 // total}%", file=sys.stderr)

    print(f"flashing {len(image) // 1024} KiB of display firmware over {'Bluetooth' if isinstance(ser, ble.BleLink) else 'USB'}", file=sys.stderr)
    try:
        ota.push(ser, image, progress)
    except ota.OtaError as e:
        print(f"firmware update failed: {e}", file=sys.stderr)
        return False
    print("firmware updated; the display restarts", file=sys.stderr)
    return True


def run(args) -> None:
    import signal

    from .launch import Launcher

    sources = collect.default_sources()
    launcher = None if args.no_launch else Launcher(args.workdir, args.terminal)
    updater = Updater(not args.no_update)
    ser = None

    def stop(signum, frame):
        # Tell the display we're going away (service stop, logout, shutdown).
        if ser is not None:
            try:
                ser.write(b'{"t":"bye"}\n')
                ser.flush()
            except Exception:
                pass
        sys.exit(0)

    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    buf = b""
    last_send = 0.0
    last_poll = 0.0
    snap = None
    waiting_logged = False
    last_usb_check = 0.0
    dev: dict = {}  # what the display last reported: fw, vbus, bat
    fw_tried = 0.0
    fw_checked = 0.0
    demo_add: dict = {}
    while True:
        updater.poll()
        if updater.updated:
            print(f"updated to {updater.updated}; restarting", file=sys.stderr)
            stop(0, None)  # the service manager starts the new version

        # Connect first; while there is no display, just look for it every
        # couple of seconds and leave the logs alone.
        if ser is None:
            ser, where = connect(args)
            if ser is None:
                if not waiting_logged:
                    print("waiting for display...", file=sys.stderr)
                    waiting_logged = True
                time.sleep(2)
                continue
            print(f"connected to {where}", file=sys.stderr)
            waiting_logged = False
            last_poll = 0
            last_send = 0
            buf = b""
            dev = {}

        # USB takes over from Bluetooth as soon as the cable is back.
        if isinstance(ser, ble.BleLink) and time.time() - last_usb_check >= 2:
            last_usb_check = time.time()
            usb_port = find_port()
            if usb_port:
                try:
                    usb = open_port(usb_port)
                except Exception:
                    pass  # stay on Bluetooth
                else:
                    ser.close()
                    ser, buf, last_send = usb, b"", 0
                    dev = {}
                    print(f"connected to {usb_port}", file=sys.stderr)

        now = time.time()
        if now - last_poll >= args.poll:
            for s in sources:
                try:
                    s.poll()
                except Exception as e:  # keep running whatever one source does
                    print(f"[{s.id}] poll error: {e}", file=sys.stderr)
            new = collect.snapshot(sources)
            if args.demo:
                demo_add = _demo(new, demo_add)
            changed = snap is None or {**new, "now": 0} != {**snap, "now": 0}
            snap = new
            last_poll = now
            if changed:
                last_send = 0  # push changes right away

        try:
            chunk = ser.read(4096)
            if chunk:
                buf += chunk
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    line = line.strip()
                    if line.startswith(b"{"):
                        try:
                            msg = json.loads(line)
                        except ValueError:
                            continue
                        if str(msg.get("ble", "")).startswith("tokenbox-"):
                            ble.remember(msg["ble"])
                        if "fw" in msg and msg["fw"] != dev.get("fw"):
                            print(f"display firmware {msg['fw']}", file=sys.stderr)
                        dev.update({k: msg[k] for k in ("fw", "vbus", "bat") if isinstance(msg.get(k), int)})
                        if args.verbose and msg.get("t") == "ack":
                            print(f"device ack: {msg}", file=sys.stderr)
                        if msg.get("t") == "shake" and launcher:
                            try:
                                note = launcher.launch(str(msg.get("tool", "claude")))
                            except Exception as e:
                                note = "launch failed"
                                print(f"launch failed: {e}", file=sys.stderr)
                            if note:
                                print(f"shake -> {note}", file=sys.stderr)
                                ser.write(json.dumps({"t": "toast", "msg": note}).encode() + b"\n")
                        if msg.get("t") in ("hello", "req"):
                            if args.verbose:
                                print(f"device: {msg}", file=sys.stderr)
                            last_poll = last_send = 0  # re-poll and send now
                    elif args.verbose and line:
                        print("device> " + line.decode(errors="replace"), file=sys.stderr)
            if dev.get("fw") and time.time() - fw_checked >= 3:
                fw_checked = time.time()
                job = None  # (image, or None to fetch the newest release's)
                manual = update.REQUEST_FILE.exists()
                if manual:
                    try:
                        req = json.loads(update.REQUEST_FILE.read_text() or "{}")
                    except ValueError:
                        req = {}
                    update.REQUEST_FILE.unlink(missing_ok=True)
                    print("firmware update requested", file=sys.stderr)
                    if dev["fw"] < 2:
                        print("this display's firmware cannot be updated over the air: flash it over USB", file=sys.stderr)
                    elif not power_ok(dev, 30):
                        print("firmware update refused: the display is on a low battery", file=sys.stderr)
                    else:
                        try:
                            job = Path(req["file"]).read_bytes() if req.get("file") else update.latest_firmware()
                        except Exception as e:
                            print(f"firmware update failed: {e}", file=sys.stderr)
                elif (updater.firmware and dev["fw"] >= 2 and updater.firmware[1]["fw"] > dev["fw"]
                      and power_ok(dev, 50) and time.time() - fw_tried > 3600):
                    fw_tried = time.time()
                    tag, m = updater.firmware
                    print(f"display firmware {dev['fw']} -> {m['fw']} ({tag})", file=sys.stderr)
                    try:
                        job = update.download_firmware(tag, m)
                    except Exception as e:
                        print(f"firmware download failed: {e}", file=sys.stderr)
                if job and flash_firmware(ser, job):
                    ser.close()
                    ser = None
                    time.sleep(3)  # let it reboot before looking for it again
                    continue

            if snap and time.time() - last_send >= args.interval:
                snap["now"] = int(time.time())
                ser.write(json.dumps(snap, separators=(",", ":")).encode() + b"\n")
                last_send = time.time()
                if args.verbose:
                    t = {x["id"]: x["today"]["in"] + x["today"]["out"] + x["today"]["cw"] for x in snap["tools"]}
                    print(f"sent snapshot today={t}", file=sys.stderr)
        except Exception as e:
            print(f"serial error: {e}; reconnecting", file=sys.stderr)
            try:
                ser.close()
            except Exception:
                pass
            ser = None
            time.sleep(1)
            continue
        time.sleep(0.05)


def _demo(snap: dict, added: dict) -> dict:
    """--demo: pretend each tool is busy by adding random bursts of output tokens."""
    import random

    for t in snap["tools"]:
        if not t["ok"]:
            continue
        if random.random() < 0.4:
            added[t["id"]] = added.get(t["id"], 0) + random.choice([random.randint(50, 900), random.randint(1000, 30000)])
        for w in ("h5", "today", "d7"):
            t[w]["out"] += added.get(t["id"], 0)
    return added


def dump(args) -> None:
    sources = collect.default_sources()
    for s in sources:
        s.poll()
    print(json.dumps(collect.snapshot(sources), indent=None if args.compact else 2))


def statusline(args) -> None:
    """Claude Code statusLine command.

    Saves rate_limits from Claude Code's stdin JSON for `tokenbox run`, then
    prints a status line (or, with --passthrough CMD, the output of another
    statusline command fed the same stdin).
    """
    raw = sys.stdin.read()
    try:
        d = json.loads(raw)
    except ValueError:
        d = {}
    rl = d.get("rate_limits")
    if rl:
        collect.CACHE_DIR.mkdir(parents=True, exist_ok=True)
        tmp = collect.CLAUDE_LIMITS_FILE.with_suffix(".tmp")
        tmp.write_text(json.dumps({"rate_limits": rl, "saved_at": int(time.time())}))
        os.replace(tmp, collect.CLAUDE_LIMITS_FILE)
    if args.passthrough:
        import subprocess

        r = subprocess.run(args.passthrough, shell=True, input=raw, text=True, capture_output=True)
        sys.stdout.write(r.stdout)
        return
    model = (d.get("model") or {}).get("display_name", "")
    parts = [model] if model else []
    for key, label in (("five_hour", "5h"), ("seven_day", "7d")):
        w = (rl or {}).get(key)
        if w and w.get("used_percentage") is not None:
            parts.append(f"{label} {w['used_percentage']:.0f}%")
    print(" · ".join(parts))


def main() -> None:
    ap = argparse.ArgumentParser(prog="tokenbox", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd")
    r = sub.add_parser("run", help="stream usage to the display")
    r.add_argument("--port", help="serial port (default: auto-detect)")
    r.add_argument("--serial", help="only use the Espressif device with this USB serial number (e.g. its MAC)")
    r.add_argument("--no-update", action="store_true", help="do not look for new releases")
    r.add_argument("--no-ble", action="store_true", help="only use USB")
    r.add_argument("--poll", type=float, default=1, help="seconds between log scans")
    r.add_argument("--interval", type=float, default=10, help="heartbeat: max seconds between sends when nothing changes")
    r.add_argument("-v", "--verbose", action="store_true")
    r.add_argument("--workdir", default="~", help="directory new sessions open in (shake to launch)")
    r.add_argument("--terminal", help='terminal command template, e.g. "kitty --directory {cwd} {cmd}"')
    r.add_argument("--no-launch", action="store_true", help="ignore shake gestures")
    r.add_argument("--demo", action="store_true", help="add fake token bursts (to preview the animation)")
    d = sub.add_parser("dump", help="print one snapshot")
    d.add_argument("--compact", action="store_true")
    sub.add_parser("update", help="install the newest release now")
    fwp = sub.add_parser("firmware", help="flash the display with the newest release's firmware now")
    fwp.add_argument("--file", help="flash this app image (build/tokenbox.ino.bin) instead")
    st = sub.add_parser("statusline", help="Claude Code statusLine command")
    st.add_argument("--passthrough", help="another statusline command to run and show instead")
    sv = sub.add_parser("service", help="start at login (systemd or launchd)")
    sv_sub = sv.add_subparsers(dest="action", required=True)
    sv_sub.add_parser("install", help="install, enable and start; extra options are passed to `tokenbox run` "
                      "(e.g. --serial AA:BB:CC:DD:EE:FF --workdir ~/code)")
    sv_sub.add_parser("uninstall", help="stop, disable and remove")
    args, extra = ap.parse_known_args()
    if extra and not (args.cmd == "service" and args.action == "install"):
        ap.error(f"unrecognized arguments: {' '.join(extra)}")
    if args.cmd in (None, "run"):
        if args.cmd is None:
            args = r.parse_args([])
        run(args)
    elif args.cmd == "update":
        if not update.managed():
            sys.exit("not installed from GitHub with `uv tool install git+https://github.com/otoomey/tokenbox`")
        tag = update.check_and_install()
        print(f"updated to {tag}; restart the service to use it" if tag else "already up to date")
    elif args.cmd == "firmware":
        collect.CACHE_DIR.mkdir(parents=True, exist_ok=True)
        file = str(Path(args.file).expanduser().resolve()) if args.file else None
        if file and not Path(file).is_file():
            sys.exit(f"{file}: no such file")
        update.REQUEST_FILE.write_text(json.dumps({"file": file}))
        print("requested: the running service flashes the display within a few seconds (watch its log)")
    elif args.cmd == "dump":
        dump(args)
    elif args.cmd == "statusline":
        statusline(args)
    elif args.cmd == "service":
        from . import service

        if args.action == "install":
            r.parse_args(extra)  # validate before writing the unit
            service.install(extra)
        else:
            service.uninstall()


if __name__ == "__main__":
    main()
