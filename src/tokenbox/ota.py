"""Push a firmware image to the display over the link `tokenbox run` already has (USB or Bluetooth).

Stop-and-wait: begin {size, sha256} -> data {off, base64} ... -> end. The
display checks the offset of every chunk and the SHA-256 of the whole image,
then boots it; if the new image does not run well, the bootloader goes back to
the previous one.
"""

from __future__ import annotations

import base64
import hashlib
import json
import time

CHUNK = 3072  # raw bytes per message (4 KiB of base64; the display's line buffer is 8 KiB)


class OtaError(RuntimeError):
    pass


def push(link, image: bytes, progress=None) -> None:
    """Send `image` (an app image, not a merged flash dump) and wait for the display to accept it."""
    buf = bytearray()

    def send(msg: dict) -> None:
        link.write(json.dumps(msg, separators=(",", ":")).encode() + b"\n")

    def reply(timeout: float) -> dict:
        end = time.time() + timeout
        while time.time() < end:
            chunk = link.read(4096)
            if chunk:
                buf.extend(chunk)
            while b"\n" in buf:
                line, _, rest = bytes(buf).partition(b"\n")
                buf[:] = rest
                if line.startswith(b"{"):
                    try:
                        msg = json.loads(line)
                    except ValueError:
                        continue
                    if msg.get("t") == "ota":  # anything else is ordinary chatter
                        if msg.get("err"):
                            raise OtaError(msg["err"])
                        return msg
            if not chunk:
                time.sleep(0.01)
        raise OtaError("no answer from the display")

    send({"t": "ota", "op": "begin", "size": len(image), "sha": hashlib.sha256(image).hexdigest()})
    reply(30)
    try:
        for off in range(0, len(image), CHUNK):
            send({"t": "ota", "op": "data", "off": off, "b": base64.b64encode(image[off : off + CHUNK]).decode()})
            r = reply(15)
            if r.get("off") != min(off + CHUNK, len(image)):
                raise OtaError("display lost its place")
            if progress:
                progress(r["off"], len(image))
        send({"t": "ota", "op": "end"})
        if not reply(30).get("done"):
            raise OtaError("display did not finish")
    except BaseException:
        try:
            send({"t": "ota", "op": "abort"})
        except Exception:
            pass
        raise
