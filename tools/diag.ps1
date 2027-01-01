# TsfIME 快速诊断（只读）：查看当前注册的 DLL、最新构建、各进程加载的 TsfIME 版本、调试日志尾部
$clsid = '{D3B5D1A0-6C1F-4E3A-9B2D-5A7C8E4F1A01}'
$root = Split-Path -Parent $PSScriptRoot
$reg = (Get-ItemProperty "HKLM:\SOFTWARE\Classes\CLSID\$clsid\InProcServer32" -ErrorAction SilentlyContinue).'(default)'
"registered dll : $reg"
$latestFile = Join-Path $root 'build\latest.txt'
if (Test-Path $latestFile) { $latest = (Get-Content $latestFile -TotalCount 1).Trim(); "latest build   : $latest" }
"old dll on disk: $((Get-Item (Join-Path $root 'build\TsfIME.dll') -ErrorAction SilentlyContinue).LastWriteTime) (loaded by processes started before the update)"
"--- processes with TsfIME loaded ---"
Get-Process | ForEach-Object {
    $p = $_
    try {
        foreach ($m in ($p.Modules | Where-Object { $_.ModuleName -like '*TsfIME*' })) {
            "  $($p.ProcessName) ($($p.Id)) -> $($m.FileName)"
        }
    } catch { }
}
$log = Join-Path $root 'build\tsfime_debug.log'
if (Test-Path $log) {
    "--- debug log tail ($log) ---"
    Get-Content $log -Encoding UTF8 -Tail 40
} else {
    'debug log     : not found yet (builds after b8 write it next to the DLL when debug_log=1)'
}