# External Windows VM integration for the Arena.ai Linux agent

Native Windows virtualization inside the Arena sandbox is impossible
(no `/dev/kvm`, no VT-x, insufficient RAM/disk — see
`../../WINDOWS_VM_DEPLOYMENT_REPORT.md`). This kit instead connects
the Linux agent to an **independently hosted** Windows 11 machine
through an authenticated, encrypted gateway the user installs on
that Windows host. Nothing here exposes RDP or admin ports publicly.

```
 Linux agent sandbox (this repo's environment)      Windows 11 host (yours)
 ┌──────────────────────────────────────────────┐   ┌─────────────────────────────┐
 │ linux/winagent.py                            │   │ windows/win_agent_service.py│
 │   ping / screenshot / click / key / type /   │   │   screenshot (mss/PIL)      │
 │   exec (PowerShell) / windows                │   │   input  (SendInput)        │
 └───────────────┬──────────────────────────────┘   │   exec   (powershell.exe)   │
                 │  wss:// + Bearer token + scopes │   audit-log JSONL           │
                 └═══════════════╦════════════════│  binds 127.0.0.1 by default │
        SSH tunnel / Tailscale / WireGuard only   └─────────────────────────────┘
```

## Security model (enforced in code, not just documented)

- **Loopback by default.** The Windows service binds `127.0.0.1`.
  Reach it only through an SSH tunnel (`ssh -L 8765:127.0.0.1:8765`)
  or a private overlay network (Tailscale/WireGuard). The installer
  creates a firewall rule only if you give it an explicit
  `-RemoteAddress` (e.g. your Tailscale subnet) — never `Any`.
- **Token auth, constant-time compare**, on every connection.
  Two token classes are issued:
  - full-scope: `observe + control + exec`
  - observe-only: `ping`, `screenshot`, `list_windows` (no input, no exec)
- **TLS (`wss://`)** with a self-signed cert generated at install
  time; pin it on the Linux side with `WIN_AGENT_CA`. Plain `ws://`
  is acceptable only inside the SSH tunnel.
- **Audit log** (JSONL) of every op, denial, and bad-auth attempt.
- **Caps**: 1 MB message size, 64 KB exec output per stream,
  30 ops / 10 s per connection, exec timeout ≤ 300 s.
- Tokens live in a `.env` ACL-restricted to Administrators/SYSTEM
  on Windows and in `~/.config/winagent.env` (mode 600) on Linux.
  Never commit real tokens.

## Protocol (JSON over WebSocket)

Request: `{"id": "<uuid>", "op": "...", "args": {...}}` with header
`Authorization: Bearer <token>`.
Response: `{"id": "...", "ok": true|false, "result": {...} | "error": "..."}`

| op | scope | args | result |
|---|---|---|---|
| `ping` | any | — | server info |
| `screenshot` | observe | `max_width` (0 = native) | `image_b64` PNG, `width`, `height` |
| `mouse` | control | `action`: move/click/drag, `x`, `y`, `button`, `double` | coords echoed |
| `key` | control | `keys`: ["ctrl","l"] | keys echoed |
| `type_text` | control | `text` | char count |
| `list_windows` | observe | — | `[{title, class}]` |
| `exec` | exec | `command`, `timeout_s` | `stdout`, `stderr`, `exit_code` (PowerShell) |

Scope denial → `ok:false, error:"scope 'exec' required for exec"`.
Bad token → connection closed with code 4401 before any op runs.

## Windows setup (on the Windows 11 host — requires that host)

1. Install Python 3.11+ from https://www.python.org/downloads/
   (tick “Add to PATH”).
2. Copy this `tools/windows-agent/windows/` directory to the host.
3. Elevated PowerShell:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\install.ps1
   # or, if reaching it over Tailscale instead of an SSH tunnel:
   powershell -ExecutionPolicy Bypass -File .\install.ps1 -RemoteAddress 100.64.0.0/10
   ```
   This installs into `C:\ProgramData\winagent`, generates tokens +
   TLS cert, and registers an at-startup scheduled task.
4. Keep/rotate the printed tokens secret. Audit log:
   `C:\ProgramData\winagent\winagent-audit.log`.

## Linux agent setup (this sandbox / any Linux machine)

```sh
cd tools/windows-agent
python3 -m venv .venv && .venv/bin/pip install websockets
.venv/bin/python linux/winagent.py ping            # after setting env below
```

```sh
export WIN_AGENT_URL=ws://127.0.0.1:8765           # via ssh -L tunnel, or
# export WIN_AGENT_URL=wss://<windows-tailscale-ip>:8765
# export WIN_AGENT_CA=~/.config/winagent-ca.pem    # pin the install cert
export WIN_AGENT_TOKEN='<token from Windows installer>'

winagent() { .venv/bin/python linux/winagent.py "$@"; }
winagent ping
winagent screenshot desktop.png
winagent click 640 360
winagent key ctrl+l
winagent type "hello windows"
winagent exec "Get-Process | Select-Object -First 5"
winagent windows
```

See `linux/config.example.env` for the persistent-config form.

## Testing in this sandbox (done — real output, simulator only)

`linux/mock_gateway.py` is a **loopback simulator** implementing the
identical protocol/auth/scopes (generated PNG screenshot, recorded
input, local shell for `exec`). It exists so the Linux side can be
tested honestly without a Windows host. Run:

```sh
.venv/bin/python tests/run_e2e.py
```

Executed here (2026-12-28): **12/12 checks passed** — ping, valid PNG
screenshot (640×400, signature + IHDR verified, visually inspected),
mouse/key/type acceptance, exec round-trip, window list, wrong-token
rejection (close 4401), observe-token exec denial, observe-token
screenshot allowed, audit log contents. The `wss://` path was also
verified separately with an OpenSSL self-signed cert: ping succeeds
with `WIN_AGENT_INSECURE=1`, and certificate verification correctly
**rejects** the self-signed cert when the flag is absent. All Python
files (including the Windows service) pass `py_compile`.

## What still requires a real Windows host (not yet proven)

Everything on the Windows side is implemented but **untested against
real Windows** until `install.ps1` is run on an actual Windows 11
machine and the Linux client connects to it:

- `win_agent_service.py` screenshot via `mss`/PIL `ImageGrab`
- `SendInput` mouse/keyboard synthesis (absolute coords, unicode typing)
- PowerShell `exec` output encoding/exit codes on real Windows
- `install.ps1`: venv creation, cert generation + PFX→PEM conversion,
  firewall rule, scheduled task registration
- End-to-end: Linux agent → tunnel/Tailscale → Windows desktop control

Until those are exercised on the real host, treat the Windows side as
“implemented, syntax-checked, protocol-identical to the tested
simulator” — **not** as a verified working connection.

## Files

| Path | Side | Purpose |
|---|---|---|
| `linux/winagent.py` | Linux | agent CLI client |
| `linux/mock_gateway.py` | Linux | loopback simulator (tests only) |
| `linux/config.example.env` | Linux | client config template |
| `windows/win_agent_service.py` | Windows | gateway service (127.0.0.1, token+scope auth, TLS, audit) |
| `windows/install.ps1` | Windows | elevated installer (tokens, cert, firewall-if-requested, startup task) |
| `windows/requirements.txt` | Windows | websockets, Pillow, mss, cryptography |
| `tests/run_e2e.py` | Linux | 12-check protocol/auth/scope/audit test vs simulator |
