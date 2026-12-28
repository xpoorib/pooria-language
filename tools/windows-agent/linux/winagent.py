#!/usr/bin/env python3
"""Linux client for the external Windows VM agent gateway.

Connects to a Windows-side gateway service over an authenticated
WebSocket (TLS recommended). The gateway must never be reachable from
the public internet; reach it over SSH tunnel / Tailscale / WireGuard
so it can stay bound to loopback or a private interface on Windows.

Configuration (environment):
  WIN_AGENT_URL     ws:// or wss:// URL of the gateway
                    (default ws://127.0.0.1:8765)
  WIN_AGENT_TOKEN   bearer token (required)
  WIN_AGENT_CA      path to CA bundle for TLS verification (optional)
  WIN_AGENT_INSECURE=1
                    disable TLS verification (local dev only; warns)

Examples:
  winagent.py ping
  winagent.py screenshot desktop.png
  winagent.py click 640 360
  winagent.py key ctrl+l
  winagent.py type "hello windows"
  winagent.py exec "Get-Date"
  winagent.py windows
"""

import argparse
import asyncio
import base64
import os
import ssl
import sys

MAX_RESPONSE = 16 * 1024 * 1024


def build_ssl_context(url: str) -> ssl.SSLContext | None:
    if not url.startswith("wss://"):
        return None
    if os.environ.get("WIN_AGENT_INSECURE") == "1":
        print("WARNING: TLS verification disabled (WIN_AGENT_INSECURE=1)",
              file=sys.stderr)
        ctx = ssl._create_unverified_context()
    else:
        ca = os.environ.get("WIN_AGENT_CA")
        ctx = ssl.create_default_context(cafile=ca) if ca else ssl.create_default_context()
    return ctx


async def call(url: str, token: str, op: str, args: dict) -> dict:
    import json
    import uuid

    from websockets.asyncio.client import connect

    req = {"id": uuid.uuid4().hex, "op": op, "args": args}
    headers = {"Authorization": f"Bearer {token}"}
    ssl_ctx = build_ssl_context(url)
    async with connect(url, additional_headers=headers, ssl=ssl_ctx,
                       max_size=MAX_RESPONSE, open_timeout=10) as ws:
        await ws.send(json.dumps(req))
        raw = await asyncio.wait_for(ws.recv(), timeout=120)
    return json.loads(raw)


def main() -> int:
    p = argparse.ArgumentParser(description="External Windows VM agent client")
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("ping", help="check gateway reachability and capabilities")

    sp = sub.add_parser("screenshot", help="capture the Windows desktop")
    sp.add_argument("output", help="PNG output path")
    sp.add_argument("--max-width", type=int, default=0)

    sc = sub.add_parser("click", help="click at coordinates")
    sc.add_argument("x", type=int)
    sc.add_argument("y", type=int)
    sc.add_argument("--button", choices=["left", "right", "middle"], default="left")
    sc.add_argument("--double", action="store_true")

    sm = sub.add_parser("move", help="move the mouse pointer")
    sm.add_argument("x", type=int)
    sm.add_argument("y", type=int)
    sm.add_argument("--drag", action="store_true", help="hold left button while moving")

    sk = sub.add_parser("key", help="press a key combination, e.g. ctrl+l")
    sk.add_argument("keys")

    st = sub.add_parser("type", help="type text via keyboard input")
    st.add_argument("text")

    se = sub.add_parser("exec", help="run a PowerShell command on Windows")
    se.add_argument("command")
    se.add_argument("--timeout", type=int, default=60)

    sub.add_parser("windows", help="list top-level windows on the desktop")

    a = p.parse_args()
    url = os.environ.get("WIN_AGENT_URL", "ws://127.0.0.1:8765")
    token = os.environ.get("WIN_AGENT_TOKEN", "")
    if not token:
        print("error: WIN_AGENT_TOKEN is not set", file=sys.stderr)
        return 2

    if a.cmd == "ping":
        op, args = "ping", {}
    elif a.cmd == "screenshot":
        op, args = "screenshot", {"max_width": a.max_width}
    elif a.cmd == "click":
        op, args = "mouse", {"action": "click", "x": a.x, "y": a.y,
                             "button": a.button, "double": a.double}
    elif a.cmd == "move":
        op, args = "mouse", {"action": "drag" if a.drag else "move",
                             "x": a.x, "y": a.y}
    elif a.cmd == "key":
        op, args = "key", {"keys": a.keys.split("+")}
    elif a.cmd == "type":
        op, args = "type_text", {"text": a.text}
    elif a.cmd == "exec":
        op, args = "exec", {"command": a.command, "timeout_s": a.timeout}
    elif a.cmd == "windows":
        op, args = "list_windows", {}
    else:  # pragma: no cover
        op, args = a.cmd, {}

    try:
        resp = asyncio.run(call(url, token, op, args))
    except Exception as exc:  # connection refused, TLS failure, timeout...
        print(f"error: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 1

    if not resp.get("ok"):
        print(f"gateway error: {resp.get('error', 'unknown')}", file=sys.stderr)
        return 1

    result = resp.get("result", {})
    if a.cmd == "screenshot":
        data = base64.b64decode(result["image_b64"])
        with open(a.output, "wb") as f:
            f.write(data)
        print(f"saved {a.output} ({result.get('width')}x{result.get('height')}, "
              f"{len(data)} bytes)")
    elif a.cmd == "exec":
        sys.stdout.write(result.get("stdout", ""))
        sys.stderr.write(result.get("stderr", ""))
        print(f"[exit code {result.get('exit_code')}]", file=sys.stderr)
        return 0 if result.get("exit_code") == 0 else 1
    else:
        import json
        print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
