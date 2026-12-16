"""Install tokenbox as a systemd user service (starts at login, waits for the display)."""

from __future__ import annotations

import grp
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

UNIT = "tokenbox.service"
UNIT_PATH = Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config")) / "systemd" / "user" / UNIT

TEMPLATE = """[Unit]
Description=tokenbox: stream AI coding-tool usage to the AMOLED display

[Service]
ExecStart={exec_start}
Restart=always
RestartSec=5

[Install]
WantedBy=default.target
"""


def _executable() -> str:
    # Keep symlinks as-is: `uv tool install` puts a stable link in ~/.local/bin.
    exe = Path(sys.argv[0])
    if exe.name == "tokenbox" and exe.exists():
        return str(exe.absolute())
    found = shutil.which("tokenbox")
    if not found:
        sys.exit("cannot find the tokenbox executable; install with `uv tool install` or run via `uv run tokenbox`")
    return found


def _systemctl(*args: str) -> None:
    subprocess.run(["systemctl", "--user", *args], check=True)


def _check_dialout() -> None:
    try:
        members = grp.getgrnam("dialout").gr_mem
    except KeyError:
        return
    user = os.environ.get("USER", "")
    if user and user not in members and os.getgid() != grp.getgrnam("dialout").gr_gid:
        print(f"warning: {user} is not in the dialout group; the service cannot open the display's serial port.\n"
              f"  sudo usermod -aG dialout {user}   (then reboot)", file=sys.stderr)


def install(run_args: list[str]) -> None:
    exec_start = shlex.join([_executable(), "run", *run_args])
    UNIT_PATH.parent.mkdir(parents=True, exist_ok=True)
    UNIT_PATH.write_text(TEMPLATE.format(exec_start=exec_start))
    _systemctl("daemon-reload")
    _systemctl("enable", UNIT)
    _systemctl("restart", UNIT)
    _check_dialout()
    print(f"installed {UNIT_PATH}\n  ExecStart={exec_start}\n  logs: journalctl --user -u tokenbox -f")


def uninstall() -> None:
    subprocess.run(["systemctl", "--user", "disable", "--now", UNIT])
    if UNIT_PATH.exists():
        UNIT_PATH.unlink()
    _systemctl("daemon-reload")
    print(f"removed {UNIT_PATH}")
