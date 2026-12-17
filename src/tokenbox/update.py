"""Self-update: install the newest `vX.Y.Z` tag of the GitHub repo, and find its display firmware.

Only for a host installed with `uv tool install git+https://github.com/...`;
a checkout or a local `uv tool install .` is left alone. After an update the
service exits and launchd / systemd starts the new version.
"""

from __future__ import annotations

import hashlib
import json
import re
import shutil
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from importlib import metadata
from pathlib import Path

from . import collect

REPO = "otoomey/tokenbox"
CHECK_EVERY_S = 6 * 3600  # unauthenticated GitHub API: 60 requests/hour
TAG_RE = re.compile(r"^v(\d+)\.(\d+)\.(\d+)$")
REQUEST_FILE = collect.CACHE_DIR / "firmware_request"  # written by `tokenbox firmware`


def version() -> tuple[int, ...]:
    return tuple(int(x) for x in re.findall(r"\d+", metadata.version("tokenbox"))[:3])


def latest_tag() -> tuple[str, tuple[int, ...]] | None:
    """The highest release tag on GitHub, e.g. ("v0.2.0", (0, 2, 0))."""
    req = urllib.request.Request(
        f"https://api.github.com/repos/{REPO}/tags?per_page=100",
        headers={"Accept": "application/vnd.github+json", "User-Agent": "tokenbox"},
    )
    with urllib.request.urlopen(req, timeout=10) as r:
        tags = [t["name"] for t in json.load(r)]
    found = [(name, tuple(int(g) for g in m.groups())) for name in tags if (m := TAG_RE.match(name))]
    return max(found, key=lambda t: t[1], default=None)


def _get(url: str, limit: int) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": "tokenbox"})
    with urllib.request.urlopen(req, timeout=30) as r:
        data = r.read(limit + 1)
    if len(data) > limit:
        raise ValueError(f"{url} is too large")
    return data


def firmware_manifest(tag: str) -> dict | None:
    """The display firmware published with a release: {"fw": 3, "size": ..., "sha256": ...}, or None."""
    try:
        m = json.loads(_get(f"https://github.com/{REPO}/releases/download/{tag}/firmware.json", 4096))
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise
    if not (isinstance(m.get("fw"), int) and isinstance(m.get("size"), int) and re.fullmatch(r"[0-9a-f]{64}", str(m.get("sha256")))):
        raise ValueError("bad firmware.json")
    return m


def download_firmware(tag: str, manifest: dict) -> bytes:
    image = _get(f"https://github.com/{REPO}/releases/download/{tag}/firmware.bin", 6 * 1024 * 1024)
    if len(image) != manifest["size"] or hashlib.sha256(image).hexdigest() != manifest["sha256"]:
        raise ValueError("downloaded firmware does not match its checksum")
    return image


def latest_firmware() -> bytes:
    """The display firmware of the newest release."""
    found = latest_tag()
    m = firmware_manifest(found[0]) if found else None
    if not found or not m:
        raise LookupError("the newest release has no display firmware")
    return download_firmware(found[0], m)


def managed() -> bool:
    """Installed by uv straight from this repo on GitHub?"""
    try:
        return f"github.com/{REPO}" in (Path(sys.prefix) / "uv-receipt.toml").read_text()
    except OSError:
        return False


def install(tag: str) -> None:
    uv = shutil.which("uv") or str(Path.home() / ".local" / "bin" / "uv")
    subprocess.run([uv, "tool", "install", "--force", f"git+https://github.com/{REPO}@{tag}"],
                   check=True, capture_output=True, text=True, timeout=300)


def check_and_install() -> str | None:
    """Install a newer release if there is one; returns its tag."""
    found = latest_tag()
    if found and found[1] > version():
        install(found[0])
        return found[0]
    return None


class Updater:
    """Checks in the background (at start, then every few hours); `updated` flips when a new version is installed."""

    def __init__(self, enabled: bool) -> None:
        self.enabled = enabled and managed()
        self.updated: str | None = None
        self.firmware: tuple[str, dict] | None = None  # (tag, manifest) of the newest release
        self._next = 0.0
        self._busy = False

    def poll(self) -> None:
        if not self.enabled or self._busy or self.updated or time.time() < self._next:
            return
        self._busy = True
        self._next = time.time() + CHECK_EVERY_S
        threading.Thread(target=self._run, daemon=True).start()

    def _run(self) -> None:
        try:
            found = latest_tag()
            if found and found[1] > version():
                install(found[0])
                self.updated = found[0]
            elif found:
                m = firmware_manifest(found[0])
                self.firmware = (found[0], m) if m else None
        except subprocess.CalledProcessError as e:
            print(f"update failed: {(e.stderr or '').strip()[-300:]}", file=sys.stderr)
        except Exception as e:  # offline, rate limited...
            print(f"update check failed: {e}", file=sys.stderr)
        finally:
            self._busy = False
