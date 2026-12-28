#!/usr/bin/env python3
"""End-to-end test: linux/winagent.py <-> linux/mock_gateway.py (simulator).

Proves the protocol, TLS-agnostic WS transport, token auth, scope
enforcement, screenshot encoding and exec round-trip — against the
LOOPBACK SIMULATOR only. This does NOT prove a real Windows host (see
../README.md "What still requires a Windows host").

Run:  ../.venv/bin/python run_e2e.py
"""

import json
import os
import socket
import struct
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PY = sys.executable
PORT = 18765
FULL = "test-full-token-0123456789"
OBS = "test-observe-token-0123456789"
AUDIT = os.path.join(ROOT, "tests", "winagent-audit-test.log")

results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print(f"{'PASS' if ok else 'FAIL'}  {name}  {detail}")


def client(args, token):
    env = dict(os.environ)
    env["WIN_AGENT_URL"] = f"ws://127.0.0.1:{PORT}"
    env["WIN_AGENT_TOKEN"] = token
    return subprocess.run([PY, os.path.join(ROOT, "linux", "winagent.py"), *args],
                          capture_output=True, text=True, env=env, timeout=60)


def wait_port(port, timeout=15):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=1):
                return True
        except OSError:
            time.sleep(0.2)
    return False


def main():
    if os.path.exists(AUDIT):
        os.remove(AUDIT)
    env = dict(os.environ)
    env["WIN_AGENT_TOKEN"] = FULL
    env["WIN_AGENT_OBSERVE_TOKEN"] = OBS
    env["WIN_AGENT_AUDIT_LOG"] = AUDIT
    proc = subprocess.Popen(
        [PY, os.path.join(ROOT, "linux", "mock_gateway.py"), "--port", str(PORT)],
        env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        check("gateway starts on loopback", wait_port(PORT))

        r = client(["ping"], FULL)
        ok = r.returncode == 0
        sim = False
        if ok:
            try:
                sim = json.loads(r.stdout).get("simulator") is True
            except Exception:
                sim = False
        check("ping (full token)", ok and sim, r.stdout.strip()[:80])

        shot = os.path.join(ROOT, "tests", "shot.png")
        r = client(["screenshot", shot], FULL)
        png_ok = False
        dims = None
        if r.returncode == 0 and os.path.exists(shot):
            data = open(shot, "rb").read()
            png_ok = data[:8] == b"\x89PNG\r\n\x1a\n"
            if png_ok and len(data) > 24:
                dims = struct.unpack(">II", data[16:24])
        check("screenshot returns valid PNG", png_ok and dims == (640, 400),
              f"dims={dims} {r.stdout.strip()}")

        r = client(["click", "123", "45"], FULL)
        cursor_ok = False
        if r.returncode == 0:
            r2 = client(["ping"], FULL)
            try:
                st = json.loads(r2.stdout)["state"]["cursor"]
                cursor_ok = st["x"] == 123 and st["y"] == 45
            except Exception:
                pass
        check("mouse click recorded", cursor_ok)

        r = client(["key", "ctrl+c"], FULL)
        check("keyboard combo accepted", r.returncode == 0)

        r = client(["type", "hello-winagent"], FULL)
        check("type_text accepted", r.returncode == 0)

        r = client(["exec", "echo marker-42"], FULL)
        check("exec round-trip (simulator shell)",
              r.returncode == 0 and "marker-42" in r.stdout, r.stdout.strip()[:60])

        r = client(["windows"], FULL)
        check("list_windows", r.returncode == 0 and "Simulator Desktop" in r.stdout)

        r = client(["ping"], "wrong-token")
        check("wrong token rejected", r.returncode != 0,
              (r.stderr or r.stdout).strip()[:60])

        r = client(["exec", "echo should-not-run"], OBS)
        check("observe token denied exec (scope)",
              r.returncode != 0 and "scope" in (r.stderr + r.stdout).lower(),
              (r.stderr or r.stdout).strip()[:60])

        r = client(["screenshot", os.path.join(ROOT, "tests", "shot2.png")], OBS)
        check("observe token allowed screenshot", r.returncode == 0)

        time.sleep(0.5)
        audit_ok = False
        if os.path.exists(AUDIT):
            log = open(AUDIT, encoding="utf-8").read()
            audit_ok = ("scope_denied" in log and "auth_rejected" in log
                        and '"op": "exec"' in log)
        check("audit log records connect/op/denials", audit_ok)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except Exception:
            proc.kill()

    passed = sum(1 for _, ok in results if ok)
    print(f"\n{passed}/{len(results)} checks passed")
    return 0 if passed == len(results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
