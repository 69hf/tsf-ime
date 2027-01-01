#Requires -Version 5.1
<#
  Install / uninstall the TsfIME text service.

  Usage:
     powershell -ExecutionPolicy Bypass -File install.ps1            # install
     powershell -ExecutionPolicy Bypass -File install.ps1 -Uninstall # uninstall

  The script elevates itself once (UAC). The elevated part:
     1. regsvr32 /s build\TsfIME.dll     (COM + TSF profile + categories in HKLM)
     2. adds/removes the input method tip in the current user's zh-Hans-CN language list
#>
[CmdletBinding()]
param(
    [string]$Dll = '',
    [switch]$Uninstall,
    [switch]$NoElevate
)

$ErrorActionPreference = 'Stop'
if (-not $Dll) {
    $latestFile = Join-Path $PSScriptRoot 'build\latest.txt'
    if (Test-Path -LiteralPath $latestFile) {
        $latestName = (Get-Content -LiteralPath $latestFile -TotalCount 1).Trim()
        if ($latestName) { $Dll = Join-Path $PSScriptRoot ('build\' + $latestName) }
    }
    if (-not $Dll -or -not (Test-Path -LiteralPath $Dll)) { $Dll = Join-Path $PSScriptRoot 'build\TsfIME.dll' }
}
$clsid       = '{D3B5D1A0-6C1F-4E3A-9B2D-5A7C8E4F1A01}'
$profileGuid = '{D3B5D1A0-6C1F-4E3A-9B2D-5A7C8E4F1A02}'
$tip         = "0804:$clsid$profileGuid"
$langTag     = 'zh-Hans-CN'
$logFile     = Join-Path $PSScriptRoot 'build\install.log'

function Write-Log([string]$msg) {
    $line = '[' + (Get-Date -Format 'HH:mm:ss') + '] ' + $msg
    Write-Host $line
    try { Add-Content -LiteralPath $logFile -Value $line -Encoding UTF8 } catch { }
}

function Test-Admin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    return (New-Object Security.Principal.WindowsPrincipal($id)).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
}

if (-not (Test-Admin) -and -not $NoElevate) {
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + $PSCommandPath + '"'),
                 '-Dll', ('"' + $Dll + '"'), '-NoElevate')
    if ($Uninstall) { $argList += '-Uninstall' }
    try {
        $p = Start-Process -FilePath 'powershell.exe' -ArgumentList $argList -Verb RunAs -Wait -PassThru
        exit $p.ExitCode
    } catch {
        Write-Host 'Elevation failed (UAC was refused or is not available): ' -NoNewline
        Write-Host $_.Exception.Message
        exit 1
    }
}

# Guard against UAC credential switching: an elevated process runs with the administrator's
# profile (HKCU/language list), while the script/DLL still live in the requesting user's folder.
# Installing from a standard account with a separate admin account is therefore refused rather
# than silently registering a user-writable DLL and Run entry in the admin's profile.
try {
    $mySid = (Get-Process -Id $PID).SessionId
    $meName = [Security.Principal.WindowsIdentity]::GetCurrent().Name
    $meShort = $meName.Substring($meName.LastIndexOf('\') + 1)
    $explorers = @(Get-CimInstance Win32_Process -Filter "Name='explorer.exe'" -ErrorAction Stop | Where-Object { $_.SessionId -eq $mySid })
    foreach ($ex in $explorers) {
        $owner = Invoke-CimMethod -InputObject $ex -MethodName GetOwner -ErrorAction Stop
        if ($owner -and $owner.User) {
            if ($meShort -ine [string]$owner.User) {
                Write-Log ("Refusing to continue: this process is elevated as '" + $meShort + "' but the desktop user is '" + $owner.User + "'. Sign in as an administrator, or run install from the desktop user's own admin account.")
                exit 4
            }
            break
        }
    }
} catch { }
if (-not (Test-Path -LiteralPath $logFile)) {
    $null = New-Item -ItemType File -Force -Path $logFile
}

$dllExists = Test-Path -LiteralPath $Dll
if ($dllExists) { $Dll = (Resolve-Path -LiteralPath $Dll).Path }

Write-Log (('{0} TsfIME  ({1})' -f ($(if ($Uninstall) { 'Uninstalling' } else { 'Installing' })), $Dll))

# --- 1. COM / TSF registration ------------------------------------------------
# Uninstall must still remove the per-user input-method entry and autostart when the DLL was
# already deleted/moved or regsvr32 fails; otherwise the taskbar entry and logon tray remain
# dangling forever. Install still requires a loadable DLL.
if (-not $dllExists) {
    if ($Uninstall) {
        Write-Log "DLL not found; skipping COM unregister and continuing with per-user cleanup: $Dll"
    } else {
        Write-Log "DLL not found: $Dll"
        exit 1
    }
} else {
    $regsvr = Join-Path $env:SystemRoot 'System32\regsvr32.exe'
    if ($Uninstall) {
        $p = Start-Process -FilePath $regsvr -ArgumentList @('/u', '/s', ('"' + $Dll + '"')) -Wait -PassThru
    } else {
        $p = Start-Process -FilePath $regsvr -ArgumentList @('/s', ('"' + $Dll + '"')) -Wait -PassThru
    }
    $regCode = $p.ExitCode
    Write-Log ("regsvr32 exit code = {0}" -f $regCode)
    if ($regCode -ne 0) {
        if ($Uninstall) {
            Write-Log 'regsvr32 unregister failed; continuing with per-user cleanup'
        } else {
            Write-Log 'Registration failed. Is the DLL a 64-bit build and is this shell elevated?'
            exit 2
        }
    }
}

# --- 2. Current user's language list ------------------------------------------
try {
    $list = Get-WinUserLanguageList
    $target = $null
    foreach ($l in $list) {
        if ($l.LanguageTag -ieq $langTag -or $l.LCID -eq 0x0804) { $target = $l; break }
    }
    $changed = $false
    if ($Uninstall) {
        if ($target) {
            while ($target.InputMethodTips.Contains($tip)) {
                $target.InputMethodTips.Remove($tip) | Out-Null
                $changed = $true
            }
        }
    } else {
        if (-not $target) {
            $newList = New-WinUserLanguageList $langTag
            $target = $newList[0]
            $list.Add($target)
            $changed = $true
        }
        if (-not $target.InputMethodTips.Contains($tip)) {
            $target.InputMethodTips.Add($tip)
            $changed = $true
        }
    }
    if ($changed) {
        Set-WinUserLanguageList $list -Force
        Write-Log 'User language list updated.'
    } else {
        Write-Log 'User language list unchanged.'
    }
    foreach ($l in (Get-WinUserLanguageList)) {
        Write-Log ('  {0}: {1}' -f $l.LanguageTag, ($l.InputMethodTips -join ', '))
    }
} catch {
    Write-Log ('Failed to update the language list: ' + $_.Exception.Message)
    exit 3
}

# --- 3. Per-user autostart: tray (the tray starts the engine) -----------------
# The tray is a PowerShell script (the old exe tray is obsolete: files created by the build
# environment inherited a Low integrity label which made the taskbar reject its icon).
try {
    $runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
    if (-not (Test-Path $runKey)) { New-Item -Path $runKey -Force | Out-Null }
    if ($Uninstall) {
        foreach ($n in @('TsfIMEEngine','TsfIMETrayPS','TsfIMETray','TsfIMETrayOnce')) {
            Remove-ItemProperty -Path $runKey -Name $n -ErrorAction SilentlyContinue
        }
        Write-Log 'Autostart entries removed.'
    } else {
        $buildDir = Split-Path -Parent $Dll
        $engine = Join-Path $buildDir 'tsfime-engine.exe'
        $trayPs = Join-Path $PSScriptRoot 'tools\Tray.ps1'
        $ps = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
        if (-not (Test-Path -LiteralPath $engine)) {
            Write-Log "WARNING: tsfime-engine.exe not found next to the DLL: $engine"
        }
        # Do NOT register the engine itself in HKCU Run. Explorer's ShellExecute on this locally
        # built, unsigned/Low-integrity exe pops the "Open File - Security Warning" at logon.
        # Only the tray is registered (launched through signed powershell.exe); it starts the
        # engine via CreateProcess (UseShellExecute = false), and the shell's lazy start also uses
        # CreateProcess, so neither path shows a warning. Clean up the old direct entry too.
        if (Test-Path -LiteralPath $trayPs) {
            $vbs = Join-Path $PSScriptRoot 'tools\run_hidden.vbs'
            $wscript = Join-Path $env:SystemRoot 'System32\wscript.exe'
            if (Test-Path -LiteralPath $vbs) {
                # wscript (GUI subsystem) -> PowerShell launched hidden: no console window even when
                # Windows Terminal is the default terminal (-WindowStyle Hidden alone still shows one).
                $trayCmd = '"' + $wscript + '" //B //NoLogo "' + $vbs + '" Tray.ps1'
            } else {
                $trayCmd = '"' + $ps + '" -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "' + $trayPs + '"'
            }
            Set-ItemProperty -Path $runKey -Name 'TsfIMETrayPS' -Value $trayCmd -Type String
            Write-Log "Autostart: tray -> $trayCmd"
        }
        Remove-ItemProperty -Path $runKey -Name 'TsfIMETray' -ErrorAction SilentlyContinue
        Remove-ItemProperty -Path $runKey -Name 'TsfIMETrayOnce' -ErrorAction SilentlyContinue
        Remove-ItemProperty -Path $runKey -Name 'TsfIMEEngine' -ErrorAction SilentlyContinue
    }
} catch {
    Write-Log ('Failed to update autostart entries: ' + $_.Exception.Message)
}

if ($Uninstall) {
    Write-Log 'Done. TsfIME removed from the input method list.'
} else {
    Write-Log 'Done. Use Win+Space (or click the taskbar language indicator) to switch to TsfIME.'
    Write-Log 'The engine (tsfime-engine.exe) is started by the tray (logon) or lazily by the shell; no direct Run entry is used.'
}
exit 0