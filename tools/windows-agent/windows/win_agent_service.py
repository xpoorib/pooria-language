#!/usr/bin/env python3
"""Windows-side agent service for the external Windows VM integration.

REQUIRES A REAL WINDOWS HOST. This file cannot run (and was not tested)
in the Linux sandbox — it is deployed on the Windows machine by
install.ps1 and driven remotely by linux/winagent.py.

Security model (enforced here, not just documented):
  * Binds to 127.0.0.1 by default. Reach it via SSH tunnel / Tailscale /
    WireGuard — never expose this port to the public internet.
  * Bearer-token auth with constant-time comparison; tokens carry
    scopes: observe (ping/screenshot/windows), control (+mouse/key/type),
    exec (+PowerShell). Least-privilege tokens are supported.
  * Optional TLS (wss) with cert/key PEM from install.ps1.
  * Every request is audit-logged as JSONL (default ./winagent-audit.log).
  * Output caps, message size cap, per-connection rate limit.

Config (.env next to this script, or environment variables):
  WIN_AGENT_TOKEN, WIN_AGENT_OBSERVE_TOKEN, WIN_AGENT_HOST,
  WIN_AGENT_PORT, WIN_AGENT_CERT, WIN_AGENT_KEY, WIN_AGENT_AUDIT_LOG
"""

import argparse
import asyncio
import base64
import ctypes
import hmac
import io
import json
import os
import subprocess
import sys
import time
from collections import deque
from ctypes import wintypes

SCOPES_ALL = {"observe", "control", "exec"}
OP_SCOPE = {
    "ping": None,
    "screenshot": "observe",
    "mouse": "control",
    "key": "control",
    "type_text": "control",
    "list_windows": "observe",
    "exec": "exec",
}
MAX_OUTPUT = 65536
RATE_LIMIT_OPS = 30
RATE_LIMIT_WINDOW = 10.0

user32 = ctypes.windll.user32


# ---------------------------------------------------------------- input ---

class MOUSEINPUT(ctypes.Structure):
    _fields_ = [("dx", wintypes.LONG), ("dy", wintypes.LONG),
                ("mouseData", wintypes.DWORD), ("dwFlags", wintypes.DWORD),
                ("time", wintypes.DWORD), ("dwExtraInfo", ctypes.c_void_p)]


class KEYBDINPUT(ctypes.Structure):
    _fields_ = [("wVk", wintypes.WORD), ("wScan", wintypes.WORD),
                ("dwFlags", wintypes.DWORD), ("time", wintypes.DWORD),
                ("dwExtraInfo", ctypes.c_void_p)]


class HARDWAREINPUT(ctypes.Structure):
    _fields_ = [("uMsg", wintypes.DWORD), ("wParamL", wintypes.WORD),
                ("wparamH", wintypes.WORD)]


class INPUT_UNION(ctypes.Union):
    _fields_ = [("mi", MOUSEINPUT), ("ki", KEYBDINPUT), ("hi", HARDWAREINPUT)]


class INPUT(ctypes.Structure):
    _anonymous_ = ("u",)
    _fields_ = [("type", wintypes.DWORD), ("u", INPUT_UNION)]


def _send(*inputs):
    arr = (INPUT * len(inputs))(*inputs)
    sent = user32.SendInput(len(inputs), arr, ctypes.sizeof(INPUT))
    if sent != len(inputs):
        raise OSError(f"SendInput failed ({sent}/{len(inputs)} sent)")


def _mouse_input(flags, dx=0, dy=0, data=0):
    inp = INPUT(type=0)
    inp.mi.dx, inp.mi.dy, inp.mi.mouseData = dx, dy, data
    inp.mi.dwFlags = flags
    inp.mi.dwExtraInfo = 0
    return inp


def _key_input(vk=0, scan=0, flags=0):
    inp = INPUT(type=1)
    inp.ki.wVk, inp.ki.wScan, inp.ki.dwFlags = vk, scan, flags
    inp.ki.dwExtraInfo = 0
    return inp


MOUSE_MOVE, MOUSE_ABS = 0x0001, 0x8000
BTN = {"left": (0x0002, 0x0004), "right": (0x0008, 0x0010),
       "middle": (0x0020, 0x0040)}


def mouse(args):
    width = user32.GetSystemMetrics(0) or 1
    height = user32.GetSystemMetrics(1) or 1
    x, y = int(args.get("x", 0)), int(args.get("y", 0))
    dx = x * 65535 // max(width - 1, 1)
    dy = y * 65535 // max(height - 1, 1)
    action = args.get("action", "click")
    if action == "move":
        _send(_mouse_input(MOUSE_MOVE | MOUSE_ABS, dx, dy))
        return {"x": x, "y": y}
    down, up = BTN[args.get("button", "left")]
    seq = [_mouse_input(MOUSE_MOVE | MOUSE_ABS, dx, dy),
           _mouse_input(down)]
    if action == "drag":
        seq.append(_mouse_input(MOUSE_MOVE | MOUSE_ABS, dx, dy))
    seq.append(_mouse_input(up))
    if args.get("double") and action == "click":
        seq += [_mouse_input(down), _mouse_input(up)]
    _send(*seq)
    return {"x": x, "y": y, "action": action}


VK = {"ctrl": 0x11, "control": 0x11, "shift": 0x10, "alt": 0x12,
      "enter": 0x0D, "return": 0x0D, "esc": 0x1B, "escape": 0x1B,
      "tab": 0x09, "backspace": 0x08, "delete": 0x2E, "space": 0x20,
      "left": 0x25, "up": 0x26, "right": 0x27, "down": 0x28,
      "home": 0x24, "end": 0x23, "pageup": 0x21, "pagedown": 0x22}
VK.update({f"f{i}": 0x6F + i for i in range(1, 13)})


def vk_for(name):
    n = str(name).strip().lower()
    if n in VK:
        return VK[n]
    if len(n) == 1 and n.isalnum():
        return ord(n.upper())
    raise ValueError(f"unknown key: {name}")


def key_press(args):
    names = args.get("keys") or []
    vks = [vk_for(k) for k in names]
    seq = [_key_input(vk=v) for v in vks]
    seq += [_key_input(vk=v, flags=0x0002) for v in reversed(vks)]  # KEYUP
    _send(*seq)
    return {"keys": names}


def type_text(args):
    KEYEVENTF_UNICODE = 0x0004
    seq = []
    for ch in str(args.get("text", "")):
        seq.append(_key_input(scan=ord(ch), flags=KEYEVENTF_UNICODE))
        seq.append(_key_input(scan=ord(ch), flags=KEYEVENTF_UNICODE | 0x0002))
    if seq:
        _send(*seq)
    return {"typed": len(seq) // 2}


# ------------------------------------------------------------- screenshot ---

def screenshot(args):
    from PIL import Image
    img = None
    try:
        import mss
        with mss.mss() as sct:
            shot = sct.shot(mon=1, output=None)
            img = Image.frombytes("RGB", shot.size, shot.bgra, "raw", "BGRA")
    except Exception:
        from PIL import ImageGrab
        img = ImageGrab.grab()
    max_w = int(args.get("max_width", 0))
    if max_w and img.width > max_w:
        img = img.resize((max_w, int(img.height * max_w / img.width)))
    buf = io.BytesIO()
    img.save(buf, format="PNG")
    return {"image_b64": base64.b64encode(buf.getvalue()).decode(),
            "width": img.width, "height": img.height, "format": "png"}


def list_windows():
    results = []
    enum_proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def cb(hwnd, _lparam):
        if not user32.IsWindowVisible(hwnd):
            return True
        length = user32.GetWindowTextLengthW(hwnd)
        if length == 0:
            return True
        buf = ctypes.create_unicode_buffer(length + 1)
        user32.GetWindowTextW(hwnd, buf, length + 1)
        cls = ctypes.create_unicode_buffer(256)
        user32.GetClassNameW(hwnd, cls, 256)
        results.append({"title": buf.value, "class": cls.value})
        return True

    user32.EnumWindows(enum_proc(cb), 0)
    return {"windows": results}


def run_exec(args):
    cmd = str(args.get("command", ""))
    timeout = max(1, min(int(args.get("timeout_s", 60)), 300))
    proc = subprocess.run(
        ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", cmd],
        capture_output=True, timeout=timeout)
    return {"stdout": proc.stdout.decode("utf-8", "replace")[:MAX_OUTPUT],
            "stderr": proc.stderr.decode("utf-8", "replace")[:MAX_OUTPUT],
            "exit_code": proc.returncode}


def handle(op, args):
    if op == "ping":
        return {"os": "Windows", "python": sys.version.split()[0],
                "hostname": os.environ.get("COMPUTERNAME", "")}
    if op == "screenshot":
        return screenshot(args)
    if op == "mouse":
        return mouse(args)
    if op == "key":
        return key_press(args)
    if op == "type_text":
        return type_text(args)
    if op == "list_windows":
        return list_windows()
    if op == "exec":
        return run_exec(args)
    raise ValueError(f"unknown op: {op}")


# ----------------------------------------------------------------- server ---

def load_dotenv(path):
    if path and os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                k, v = line.split("=", 1)
                os.environ.setdefault(k.strip(), v.strip())


def audit(entry):
    path = os.environ.get("WIN_AGENT_AUDIT_LOG", "winagent-audit.log")
    entry = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), **entry}
    try:
        with open(path, "a", encoding="utf-8") as f:
            f.write(json.dumps(entry) + "\n")
    except OSError:
        pass


def authorized(request, tokens):
    auth = request.headers.get("Authorization", "") if request else ""
    if not auth.startswith("Bearer "):
        return None
    presented = auth[7:]
    for tok, scopes in tokens.items():
        if hmac.compare_digest(presented, tok):
            return scopes
    return None


async def amain(host, port, cert, key):
    tokens = {}
    if os.environ.get("WIN_AGENT_TOKEN"):
        tokens[os.environ["WIN_AGENT_TOKEN"]] = SCOPES_ALL
    if os.environ.get("WIN_AGENT_OBSERVE_TOKEN"):
        tokens[os.environ["WIN_AGENT_OBSERVE_TOKEN"]] = {"observe"}
    if not tokens:
        raise SystemExit("WIN_AGENT_TOKEN not set (in .env or environment)")

    ssl_ctx = None
    if cert and key:
        import ssl as ssl_mod
        ssl_ctx = ssl_mod.SSLContext(ssl_mod.PROTOCOL_TLS_SERVER)
        ssl_ctx.load_cert_chain(cert, key)

    from websockets.asyncio.server import serve

    async def handler(ws):
        scopes = authorized(ws.request, tokens)
        if scopes is None:
            audit({"event": "auth_rejected"})
            await ws.close(code=4401, reason="unauthorized")
            return
        audit({"event": "connect", "scopes": sorted(scopes)})
        op_times = deque()
        async for raw in ws:
            now = time.monotonic()
            while op_times and now - op_times[0] > RATE_LIMIT_WINDOW:
                op_times.popleft()
            if len(op_times) >= RATE_LIMIT_OPS:
                await ws.send(json.dumps({"id": "", "ok": False,
                                          "error": "rate limited"}))
                continue
            op_times.append(now)
            try:
                req = json.loads(raw)
                op, args = req.get("op", ""), req.get("args", {}) or {}
                rid = req.get("id", "")
            except Exception:
                await ws.send(json.dumps({"id": "", "ok": False,
                                          "error": "malformed request"}))
                continue
            need = OP_SCOPE.get(op, "exec")
            if need and need not in scopes:
                audit({"event": "scope_denied", "op": op, "id": rid})
                await ws.send(json.dumps(
                    {"id": rid, "ok": False,
                     "error": f"scope '{need}' required for {op}"}))
                continue
            try:
                result = await asyncio.to_thread(handle, op, args)
                audit({"event": "op", "op": op, "id": rid, "ok": True})
                await ws.send(json.dumps({"id": rid, "ok": True,
                                          "result": result}))
            except subprocess.TimeoutExpired:
                audit({"event": "op_timeout", "op": op, "id": rid})
                await ws.send(json.dumps({"id": rid, "ok": False,
                                          "error": "command timed out"}))
            except Exception as exc:
                audit({"event": "op_error", "op": op, "id": rid,
                       "error": str(exc)})
                await ws.send(json.dumps({"id": rid, "ok": False,
                                          "error": str(exc)}))

    scheme = "wss" if ssl_ctx else "ws"
    async with serve(handler, host, port, ssl=ssl_ctx,
                     max_size=1024 * 1024):
        print(f"win-agent service {scheme}://{host}:{port}", flush=True)
        await asyncio.Future()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=os.environ.get("WIN_AGENT_HOST", "127.0.0.1"))
    ap.add_argument("--port", type=int,
                    default=int(os.environ.get("WIN_AGENT_PORT", "8765")))
    ap.add_argument("--cert", default=os.environ.get("WIN_AGENT_CERT", ""))
    ap.add_argument("--key", default=os.environ.get("WIN_AGENT_KEY", ""))
    ap.add_argument("--env-file", default=os.path.join(
        os.path.dirname(os.path.abspath(__file__)), ".env"))
    a = ap.parse_args()
    load_dotenv(a.env_file)
    # re-read after .env load (env may have supplied host/port/cert)
    host = os.environ.get("WIN_AGENT_HOST", a.host)
    port = int(os.environ.get("WIN_AGENT_PORT", a.port))
    cert = os.environ.get("WIN_AGENT_CERT", a.cert)
    key = os.environ.get("WIN_AGENT_KEY", a.key)
    asyncio.run(amain(host, port, cert, key))


if __name__ == "__main__":
    main()
