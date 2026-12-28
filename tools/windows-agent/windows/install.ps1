<#
.SYNOPSIS
  Installs the POORIA Windows agent service on a real Windows 11 host.

.DESCRIPTION
  * Creates C:\ProgramData\winagent with a Python venv and installs
    requirements (websockets, Pillow, mss, cryptography).
  * Generates two bearer tokens (full-scope and observe-only) into
    .env with an ACL limited to Administrators + SYSTEM.
  * Generates a self-signed TLS certificate in the machine store and
    converts it to PEM (cert.pem / key.pem) for wss://.
  * Registers an at-startup scheduled task running the service.
  * Firewall: loopback-only by default (no rule). If -RemoteAddress is
    given, a single inbound rule for TCP 8765 is created restricted to
    exactly that address/subnet (e.g. your Tailscale IP or VPN subnet).
    The port is NEVER opened to the whole internet by this script.

  Run from an elevated PowerShell prompt on the Windows machine:
    powershell -ExecutionPolicy Bypass -File .\install.ps1
    powershell -ExecutionPolicy Bypass -File .\install.ps1 -RemoteAddress 100.64.0.0/10

  Linux agent side then connects, e.g. over an SSH tunnel:
    ssh -L 8765:127.0.0.1:8765 you@windows-host
    WIN_AGENT_URL=ws://127.0.0.1:8765  (loopback tunnel, TLS optional)
  or directly over Tailscale:
    WIN_AGENT_URL=wss://<windows-tailscale-ip>:8765
#>
[CmdletBinding()]
param(
    [string]$RemoteAddress = "",
    [int]$Port = 8765,
    [string]$InstallDir = "$env:ProgramData\winagent"
)
$ErrorActionPreference = "Stop"

if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "Run this script from an elevated (Administrator) PowerShell prompt."
}

# --- locate files next to this script -------------------------------------
$src = Split-Path -Parent $MyInvocation.MyCommand.Path
$servicePy = Join-Path $src "win_agent_service.py"
$reqTxt    = Join-Path $src "requirements.txt"
foreach ($f in @($servicePy, $reqTxt)) {
    if (-not (Test-Path $f)) { throw "Missing $f — run install.ps1 from the unzipped kit directory." }
}

# --- Python ----------------------------------------------------------------
$py = (Get-Command py -ErrorAction SilentlyContinue)?.Source
if (-not $py) { $py = (Get-Command python -ErrorAction SilentlyContinue)?.Source }
if (-not $py) {
    throw "Python 3.11+ not found. Install from https://www.python.org/downloads/ (tick 'Add to PATH'), then re-run."
}
Write-Host "Using Python: $py"

New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
Copy-Item $servicePy, $reqTxt -Destination $InstallDir -Force
$venvPy = Join-Path $InstallDir "venv\Scripts\python.exe"
if (-not (Test-Path $venvPy)) {
    & $py -m venv (Join-Path $InstallDir "venv")
}
& $venvPy -m pip install --upgrade pip | Out-Null
& $venvPy -m pip install -r (Join-Path $InstallDir "requirements.txt")

# --- tokens (.env, ACL-restricted) -----------------------------------------
function New-Token { [Convert]::ToBase64String([Security.Cryptography.RandomNumberGenerator]::GetBytes(32)) }
$envPath = Join-Path $InstallDir ".env"
$tokenFull = New-Token
$tokenObs  = New-Token
@"
WIN_AGENT_TOKEN=$tokenFull
WIN_AGENT_OBSERVE_TOKEN=$tokenObs
WIN_AGENT_HOST=127.0.0.1
WIN_AGENT_PORT=$Port
WIN_AGENT_AUDIT_LOG=$InstallDir\winagent-audit.log
"@ | Set-Content -Path $envPath -Encoding ascii

$acl = Get-Acl $envPath
$acl.SetAccessRuleProtection($true, $false)
$acl.Access | ForEach-Object { $acl.RemoveAccessRule($_) } | Out-Null
foreach ($who in @("BUILTIN\Administrators", "NT AUTHORITY\SYSTEM")) {
    $rule = New-Object System.Security.AccessControl.FileSystemAccessRule($who, "FullControl", "Allow")
    $acl.AddAccessRule($rule)
}
Set-Acl -Path $envPath -AclObject $acl
Write-Host "Tokens written to $envPath (Administrators/SYSTEM only)."

# --- TLS certificate (machine store -> PEM via cryptography) ---------------
$cert = New-SelfSignedCertificate -DnsName $env:COMPUTERNAME -Type Custom `
    -KeyUsage DigitalSignature -KeyAlgorithm RSA -KeyLength 2048 `
    -HashAlgorithm SHA256 -KeyExportPolicy Exportable `
    -CertStoreLocation "Cert:\LocalMachine\My" `
    -FriendlyName "POORIA WinAgent"
$pfxPath = Join-Path $InstallDir "agent.pfx"
$pwdPlain = New-Token
Export-PfxCertificate -Cert $cert -FilePath $pfxPath `
    -Password (ConvertTo-SecureString $pwdPlain -AsPlainText -Force) | Out-Null

$convertPy = @"
import os
from cryptography.hazmat.primitives.serialization import (
    Encoding, PrivateFormat, NoEncryption, pkcs12)
with open(r"$pfxPath", "rb") as f:
    data = f.read()
key, cert_obj, _ = pkcs12.load_key_and_certificates(data, os.environ["AGENT_PFX_PASSWORD"].encode())
with open(r"$InstallDir\cert.pem", "wb") as f:
    f.write(cert_obj.public_bytes(Encoding.PEM))
with open(r"$InstallDir\key.pem", "wb") as f:
    f.write(key.private_bytes(Encoding.PEM, PrivateFormat.TraditionalOpenSSL, NoEncryption()))
print("PEM written")
"@
$convertPath = Join-Path $InstallDir "convert_cert.py"
Set-Content -Path $convertPath -Value $convertPy -Encoding ascii
$env:AGENT_PFX_PASSWORD = $pwdPlain
& $venvPy $convertPath
Remove-Item $pfxPath, $convertPath -Force
Remove-Item Env:AGENT_PFX_PASSWORD

# Append TLS settings to .env (service binds loopback; reach via tunnel/VPN)
Add-Content -Path $envPath -Value "WIN_AGENT_CERT=$InstallDir\cert.pem`r`nWIN_AGENT_KEY=$InstallDir\key.pem"

# --- firewall (loopback default; restricted rule only if requested) ----------
if ($RemoteAddress) {
    $ruleName = "POORIA WinAgent (restricted)"
    if (-not (Get-NetFirewallRule -DisplayName $ruleName -ErrorAction SilentlyContinue)) {
        New-NetFirewallRule -DisplayName $ruleName -Direction Inbound -Action Allow `
            -Protocol TCP -LocalPort $Port -RemoteAddress $RemoteAddress `
            -Profile Domain,Private | Out-Null
        Write-Host "Firewall rule created: TCP $Port from $RemoteAddress only."
    }
} else {
    Write-Host "No firewall rule: service is loopback-only. Use an SSH tunnel for access."
}

# --- scheduled task at startup ----------------------------------------------
$taskName = "POORIA WinAgent"
$svcPy = Join-Path $InstallDir "win_agent_service.py"
$action  = New-ScheduledTaskAction -Execute $venvPy -Argument "`"$svcPy`"" -WorkingDirectory $InstallDir
$trigger = New-ScheduledTaskTrigger -AtStartup
$principal = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest
Register-ScheduledTask -TaskName $taskName -Action $action -Trigger $trigger `
    -Principal $principal -Description "POORIA external Windows agent gateway (loopback/TLS, token auth)" -Force | Out-Null
Start-ScheduledTask -TaskName $taskName
Write-Host ""
Write-Host "Installed and started. Tokens (keep secret):"
Write-Host "  full-scope token : $tokenFull"
Write-Host "  observe token    : $tokenObs"
Write-Host ""
Write-Host "Linux agent side:"
Write-Host "  ssh -L ${Port}:127.0.0.1:${Port} you@$env:COMPUTERNAME   # tunnel"
Write-Host "  WIN_AGENT_URL=ws://127.0.0.1:${Port} WIN_AGENT_TOKEN=<token above> python3 winagent.py ping"
Write-Host "Audit log: $InstallDir\winagent-audit.log"
