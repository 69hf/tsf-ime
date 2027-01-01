Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
$mutex = New-Object System.Threading.Mutex($false, 'TsfIMETray_PS_Single')
if (-not $mutex.WaitOne(0)) { exit }
$root = Split-Path -Parent $PSScriptRoot
$cfg = Join-Path $root 'build\config.ini'
$ps = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$wscript = Join-Path $env:SystemRoot 'System32\wscript.exe'
$vbsLauncher = Join-Path $PSScriptRoot 'run_hidden.vbs'
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$engineExe = Join-Path $root 'build\tsfime-engine.exe'

function Read-CfgMap {
    $h = @{}
    if (Test-Path -LiteralPath $cfg) {
        foreach ($line in [IO.File]::ReadAllLines($cfg, [Text.Encoding]::UTF8)) {
            $t = $line.Trim()
            if ($t -eq '' -or $t.StartsWith('#') -or $t.StartsWith(';')) { continue }
            $i = $t.IndexOf('='); if ($i -gt 0) { $h[$t.Substring(0, $i).Trim().ToLower()] = $t.Substring($i + 1).Trim() }
        }
    }
    return $h
}
function Set-CfgKey([string]$key, [string]$value) {
    $cfgLock = $null; $cfgLocked = $false
    try {
        $cfgLock = New-Object System.Threading.Mutex($false, 'Local\TsfIME.ConfigWrite')
        try { $cfgLocked = $cfgLock.WaitOne(3000) } catch [System.Threading.AbandonedMutexException] { $cfgLocked = $true }
        if (-not $cfgLocked) { return }
        $lines = @(); $found = $false
    if (Test-Path -LiteralPath $cfg) { $lines = [IO.File]::ReadAllLines($cfg, [Text.Encoding]::UTF8) }
    $out = @()
    foreach ($l in $lines) {
        $t = $l.Trim(); $isKey = $false
        if ($t -ne '' -and -not $t.StartsWith('#') -and -not $t.StartsWith(';')) {
            $i = $t.IndexOf('=')
            if ($i -gt 0 -and $t.Substring(0, $i).Trim().ToLower() -eq $key.ToLower()) { $isKey = $true }
        }
        if ($isKey) { $out += ($key + '=' + $value); $found = $true } else { $out += $l }
    }
        if (-not $found) { $out += ($key + '=' + $value) }
        [IO.File]::WriteAllLines($cfg, [string[]]$out, (New-Object System.Text.UTF8Encoding($false)))
    } finally {
        if ($cfgLock) { if ($cfgLocked) { try { $cfgLock.ReleaseMutex() } catch { } }; $cfgLock.Dispose() }
    }
}
function Get-AiEnabled { $m = Read-CfgMap; $v = ([string]$m['ai_enabled']).Trim().ToLower(); return (@('1','true','yes','on') -contains $v) }
function Get-AutoOn { $v = (Get-ItemProperty -Path $runKey -Name 'TsfIMETrayPS' -ErrorAction SilentlyContinue); return ($null -ne $v) }
function Set-Auto([bool]$on) {
    if ($on) {
        if (Test-Path -LiteralPath $vbsLauncher) {
            # wscript (GUI subsystem) starts PowerShell with SW_HIDE; this avoids the visible
            # "Windows PowerShell 5.1" console that -WindowStyle Hidden alone still opens when
            # Windows Terminal is the default terminal.
            $val = '"' + $wscript + '" //B //NoLogo "' + $vbsLauncher + '" Tray.ps1'
        } else {
            $val = '"' + $ps + '" -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "' + (Join-Path $PSScriptRoot 'Tray.ps1') + '"'
        }
        Set-ItemProperty -Path $runKey -Name 'TsfIMETrayPS' -Value $val -Type String
    } else {
        Remove-ItemProperty -Path $runKey -Name 'TsfIMETrayPS' -ErrorAction SilentlyContinue
    }
}
function Start-Script([string]$name) {
    # Launch editors through wscript + run_hidden.vbs so no PowerShell console window appears.
    if (Test-Path -LiteralPath $vbsLauncher) {
        Start-Process -FilePath $wscript -ArgumentList @('//B','//NoLogo', ('"' + $vbsLauncher + '"'), $name)
    } else {
        Start-Process -FilePath $ps -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-WindowStyle','Hidden','-File',(Join-Path $PSScriptRoot $name))
    }
}
function Test-EngineRunning { return [bool](Get-Process 'tsfime-engine' -ErrorAction SilentlyContinue) }
function Start-Engine {
    if (-not (Test-Path -LiteralPath $engineExe)) { return }
    if (Test-EngineRunning) { return }
    # CreateProcess (UseShellExecute = false) instead of Start-Process/ShellExecute: the engine
    # is a locally built, unsigned exe that inherits a Low integrity label from the build folder,
    # and ShellExecute raises the "Open File - Security Warning" dialog for it at logon, which
    # also blocked unattended startup. Creating the process directly is silent. The engine is our
    # own binary (not a downloaded file), and the shell's lazy start uses CreateProcess as well.
    try {
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = $engineExe
        $psi.WorkingDirectory = Split-Path -Parent $engineExe
        $psi.UseShellExecute = $false
        $psi.CreateNoWindow = $true
        $psi.WindowStyle = [System.Diagnostics.ProcessWindowStyle]::Hidden
        [void][System.Diagnostics.Process]::Start($psi)
    } catch { }
}
function Restart-Engine {
    Get-Process 'tsfime-engine' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 300
    Start-Engine
}
Start-Engine

$icoFile = Join-Path $root 'build\tsfime.ico'
if (-not (Test-Path -LiteralPath $icoFile)) { $icoFile = Join-Path $root 'assets\tsfime.ico' }
$ni = New-Object System.Windows.Forms.NotifyIcon
try { $ni.Icon = New-Object System.Drawing.Icon($icoFile) } catch { $ni.Icon = [System.Drawing.SystemIcons]::Application }
$ni.Text = 'TsfIME 输入法'
$menu = New-Object System.Windows.Forms.ContextMenuStrip
function Add-Menu([string]$text, [scriptblock]$action) {
    $mi = New-Object System.Windows.Forms.ToolStripMenuItem($text)
    $mi.Add_Click($action)
    [void]$menu.Items.Add($mi)
    return $mi
}
$miSettings = Add-Menu '设置…' { Start-Script 'SettingsEditor.ps1' }
$miContext = Add-Menu '编辑上下文…' { Start-Script 'ContextEditor.ps1' }
$miWords = Add-Menu '专业词库…' { Start-Script 'WordEditor.ps1' }
$miPacks = Add-Menu '行业词库…' { Start-Script 'DictPacks.ps1' }
$miFolder = Add-Menu '打开配置文件夹' { Start-Process -FilePath 'explorer.exe' -ArgumentList ('"' + (Join-Path $root 'build') + '"') }
$miLog = Add-Menu '查看调试日志' { Start-Process -FilePath 'notepad.exe' -ArgumentList (Join-Path (Join-Path $root 'build') 'tsfime_debug.log') }
$miEngineLog = Add-Menu '查看引擎日志' { Start-Process -FilePath 'notepad.exe' -ArgumentList (Join-Path (Join-Path $root 'build') 'engine_debug.log') }
$miRestartEngine = Add-Menu '重启引擎（应用不用重启）' { Restart-Engine }
[void]$menu.Items.Add('-')
$miAi = Add-Menu 'AI 续写' { }
$miAi.CheckOnClick = $false
$miAi.Add_Click({ $new = -not (Get-AiEnabled); Set-CfgKey 'ai_enabled' $(if ($new) { '1' } else { '0' }) })
$miAuto = Add-Menu '开机自动启动托盘' { }
$miAuto.Add_Click({ Set-Auto (-not (Get-AutoOn)) })
[void]$menu.Items.Add('-')
$miExit = Add-Menu '退出托盘' { $ni.Visible = $false; [System.Windows.Forms.Application]::Exit() }
$menu.Add_Opening({ $miAi.Checked = Get-AiEnabled; $miAuto.Checked = Get-AutoOn })
$ni.ContextMenuStrip = $menu
$ni.Add_MouseClick({ param($s, $e) if ($e.Button -eq [System.Windows.Forms.MouseButtons]::Left -or $e.Button -eq [System.Windows.Forms.MouseButtons]::Right) { $menu.Show([System.Windows.Forms.Cursor]::Position) } })
$ni.Visible = $true
[System.Windows.Forms.Application]::Run()
$ni.Visible = $false
$ni.Dispose()
