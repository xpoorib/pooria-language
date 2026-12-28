#!/usr/bin/env python3
"""LOOPBACK SIMULATOR of the Windows agent gateway — NOT Windows.

Implements the exact JSON protocol of windows/win_agent_service.py so
the Linux client can be tested end-to-end inside the sandbox:

  * screenshot  -> generated PNG (pure-stdlib encoder, checkerboard)
  * mouse/key/type -> recorded in simulator state (no real input device)
  * exec        -> runs a local shell command (SIMULATOR ONLY)
  * list_windows-> static fake list

Binds to 127.0.0.1 only. Auth: bearer tokens with scopes, enforced
exactly like the real service:
  WIN_AGENT_TOKEN          full scope (observe+control+exec)
  WIN_AGENT_OBSERVE_TOKEN  observe only (ping + screenshot)

Audit: every request appended as JSONL to $WIN_AGENT_AUDIT_LOG
(default ./winagent-audit.log).
"""

import argparse
import asyncio
import base64
import hmac
import json
import os
import platform
import struct
import subprocess
import time
import zlib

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

state = {"cursor": {"x": 0, "y": 0}, "keys_pressed": [], "typed": "",
         "windows": [{"title": "Simulator Desktop", "class": "MockShell"}]}


def audit(entry: dict) -> None:
    path = os.environ.get("WIN_AGENT_AUDIT_LOG", "winagent-audit.log")
    entry = {"ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), **entry}
    try:
        with open(path, "a", encoding="utf-8") as f:
            f.write(json.dumps(entry) + "\n")
    except OSError:
        pass


def make_png(width: int = 640, height: int = 400) -> bytes:
    """Minimal valid RGB PNG: checkerboard pattern."""
    def chunk(tag: bytes, data: bytes) -> bytes:
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))

    rows = []
    for y in range(height):
        row = bytearray(b"\x00")
        for x in range(width):
            if ((x // 32) + (y // 32)) % 2 == 0:
                row += bytes((16, 120, 200))     # brand blue
            else:
                row += bytes((10, 20, 40))       # navy
        rows.append(bytes(row))
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(b"".join(rows)))
            + chunk(b"IEND", b""))


def handle(op: str, args: dict) -> dict:
    if op == "ping":
        return {"simulator": True, "os": platform.system(),
                "python": platform.python_version(), "state": state}
    if op == "screenshot":
        png = make_png()
        return {"image_b64": base64.b64encode(png).decode(),
                "width": 640, "height": 400, "format": "png"}
    if op == "mouse":
        state["cursor"] = {"x": int(args.get("x", 0)), "y": int(args.get("y", 0)),
                           "action": args.get("action"),
                           "button": args.get("button", "left"),
                           "double": bool(args.get("double", False))}
        return {"cursor": state["cursor"]}
    if op == "key":
        state["keys_pressed"].append(args.get("keys"))
        return {"keys": args.get("keys")}
    if op == "type_text":
        state["typed"] += str(args.get("text", ""))
        return {"typed_length": len(state["typed"])}
    if op == "list_windows":
        return {"windows": state["windows"]}
    if op == "exec":
        try:
            proc = subprocess.run(args.get("command", ""), shell=True,
                                  capture_output=True, text=True,
                                  timeout=min(int(args.get("timeout_s", 30)), 300))
            return {"stdout": proc.stdout[:65536], "stderr": proc.stderr[:65536],
                    "exit_code": proc.returncode, "simulator": True}
        except subprocess.TimeoutExpired:
            return {"stdout": "", "stderr": "timeout", "exit_code": -1}
    raise ValueError(f"unknown op: {op}")


def authorized(request, tokens: dict[str, set]) -> set | None:
    auth = request.headers.get("Authorization", "") if request else ""
    if not auth.startswith("Bearer "):
        return None
    presented = auth[7:]
    for tok, scopes in tokens.items():
        if hmac.compare_digest(presented, tok):
            return scopes
    return None


async def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--cert", default="", help="optional TLS cert PEM (wss://)")
    ap.add_argument("--key", default="", help="optional TLS key PEM (wss://)")
    a = ap.parse_args()

    tokens: dict[str, set] = {}
    if os.environ.get("WIN_AGENT_TOKEN"):
        tokens[os.environ["WIN_AGENT_TOKEN"]] = SCOPES_ALL
    if os.environ.get("WIN_AGENT_OBSERVE_TOKEN"):
        tokens[os.environ["WIN_AGENT_OBSERVE_TOKEN"]] = {"observe"}
    if not tokens:
        raise SystemExit("set WIN_AGENT_TOKEN (and optionally WIN_AGENT_OBSERVE_TOKEN)")

    from websockets.asyncio.server import serve

    async def handler(ws):
        scopes = authorized(ws.request, tokens)
        if scopes is None:
            audit({"event": "auth_rejected"})
            await ws.close(code=4401, reason="unauthorized")
            return
        audit({"event": "connect", "scopes": sorted(scopes)})
        async for raw in ws:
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
                await ws.send(json.dumps({"id": rid, "ok": False,
                                          "error": f"scope '{need}' required for {op}"}))
                continue
            try:
                result = handle(op, args)
                audit({"event": "op", "op": op, "id": rid, "ok": True})
                await ws.send(json.dumps({"id": rid, "ok": True, "result": result}))
            except Exception as exc:
                audit({"event": "op_error", "op": op, "id": rid, "error": str(exc)})
                await ws.send(json.dumps({"id": rid, "ok": False, "error": str(exc)}))

    ssl_ctx = None
    if a.cert and a.key:
        import ssl as ssl_mod
        ssl_ctx = ssl_mod.SSLContext(ssl_mod.PROTOCOL_TLS_SERVER)
        ssl_ctx.load_cert_chain(a.cert, a.key)
    scheme = "wss" if ssl_ctx else "ws"
    async with serve(handler, a.host, a.port, ssl=ssl_ctx, max_size=1024 * 1024):
        print(f"mock gateway (simulator) {scheme}://{a.host}:{a.port}", flush=True)
        await asyncio.Future()


if __name__ == "__main__":
    asyncio.run(main())
