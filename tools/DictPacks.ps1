Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $scriptDir
$build = Join-Path $root 'build'
$cfgFile = Join-Path $build 'config.ini'
$dictDir = Join-Path $build 'dicts'
if (-not (Test-Path -LiteralPath $dictDir)) { $dictDir = Join-Path $root 'data\dicts' }
$script:utf8 = New-Object System.Text.UTF8Encoding($false)

function Get-EnabledIds {
    $ids = @()
    if (-not (Test-Path -LiteralPath $cfgFile)) { return $ids }
    foreach ($line in [IO.File]::ReadAllLines($cfgFile, [Text.Encoding]::UTF8)) {
        $t = $line.Trim()
        if ($t -eq '' -or $t.StartsWith('#') -or $t.StartsWith(';') -or $t.StartsWith('[')) { continue }
        $i = $t.IndexOf('='); if ($i -le 0) { continue }
        if ($t.Substring(0, $i).Trim().ToLower() -eq 'dict_packs') {
            $ids = @($t.Substring($i + 1) -split '[,;|\s]+' | Where-Object { $_ -ne '' } | ForEach-Object { $_.ToLower() })
        }
    }
    return $ids
}

function Get-Packs {
    $packs = @()
    if (-not (Test-Path -LiteralPath $dictDir)) { return $packs }
    foreach ($file in @(Get-ChildItem -LiteralPath $dictDir -Filter '*.tsv' -File -ErrorAction SilentlyContinue | Sort-Object Name)) {
        $id = [IO.Path]::GetFileNameWithoutExtension($file.Name).ToLower()
        $name = $id; $desc = ''; $source = ''; $license = ''; $entries = ''; $count = 0
        foreach ($line in [IO.File]::ReadLines($file.FullName, [Text.Encoding]::UTF8)) {
            if ($line.StartsWith('#')) {
                if ($line -match '^#\s*name\s*:\s*(.+)$') { $name = $Matches[1].Trim() }
                elseif ($line -match '^#\s*desc\s*:\s*(.+)$') { $desc = $Matches[1].Trim() }
                elseif ($line -match '^#\s*source\s*:\s*(.+)$') { $source = $Matches[1].Trim() }
                elseif ($line -match '^#\s*license\s*:\s*(.+)$') { $license = $Matches[1].Trim() }
                elseif ($line -match '^#\s*entries\s*:\s*(\d+)') { $entries = $Matches[1] }
            } elseif ($line.Trim() -ne '' -and -not $line.StartsWith(';')) { $count++ }
        }
        if ($entries -eq '') { $entries = [string]$count }
        $packs += [pscustomobject]@{ Id = $id; Name = $name; Desc = $desc; Source = $source; License = $license; Entries = $entries }
    }
    return $packs
}

function Invoke-EngineFields([string[]]$fields) {
    $out = @()
    try {
        $pipe = New-Object System.IO.Pipes.NamedPipeClientStream('.', 'TsfIME.Engine.v1', [System.IO.Pipes.PipeDirection]::InOut)
        $pipe.Connect(800)
        try {
            $bw = New-Object System.IO.BinaryWriter($pipe, [Text.Encoding]::UTF8, $true)
            $bw.Write([uint32]$fields.Count)
            foreach ($f in $fields) {
                $b = [Text.Encoding]::UTF8.GetBytes([string]$f)
                $bw.Write([uint32]$b.Length); $bw.Write($b)
            }
            $bw.Flush()
            $br = New-Object System.IO.BinaryReader($pipe, [Text.Encoding]::UTF8, $true)
            $count = $br.ReadUInt32()
            for ($i = 0; $i -lt $count; $i++) {
                $len = $br.ReadUInt32()
                $out += [Text.Encoding]::UTF8.GetString($br.ReadBytes([int]$len))
            }
        } finally { $pipe.Dispose() }
    } catch { return @() }
    return $out
}

function Save-PackSelection {
    $cfgLock = $null; $cfgLocked = $false
    try {
        $cfgLock = New-Object System.Threading.Mutex($false, 'Local\TsfIME.ConfigWrite')
        try { $cfgLocked = $cfgLock.WaitOne(3000) } catch [System.Threading.AbandonedMutexException] { $cfgLocked = $true }
        if (-not $cfgLocked) { $status.Text = '配置正在被其他窗口写入，请稍后再保存'; return }
        $ids = @()
    foreach ($it in $lv.Items) { if ($it.Checked) { $ids += [string]$it.Tag } }
    $value = ($ids -join ',')
    $lines = @()
    if (Test-Path -LiteralPath $cfgFile) { $lines = @([IO.File]::ReadAllLines($cfgFile, [Text.Encoding]::UTF8)) }
    $out = @(); $found = $false
    foreach ($l in $lines) {
        $t = $l.Trim(); $key = ''
        if ($t -ne '' -and -not $t.StartsWith('#') -and -not $t.StartsWith(';') -and -not $t.StartsWith('[')) {
            $i = $t.IndexOf('='); if ($i -gt 0) { $key = $t.Substring(0, $i).Trim().ToLower() }
        }
        if ($key -eq 'dict_packs') {
            if (-not $found) { $out += ('dict_packs=' + $value); $found = $true }
            continue
        }
        $out += $l
    }
    if (-not $found) { $out += ('dict_packs=' + $value) }
    if (-not (Test-Path -LiteralPath $build)) { New-Item -ItemType Directory -Force -Path $build | Out-Null }
    [IO.File]::WriteAllLines($cfgFile, [string[]]$out, $script:utf8)
    # Trigger one query so the engine reloads packs immediately, then read its config back.
    [void](Invoke-EngineFields @('query', 'nihao', '1'))
    $ui = @(Invoke-EngineFields @('ui_config'))
    $readBack = $null
    for ($i = 1; $i + 1 -lt $ui.Count; $i += 2) { if ($ui[$i] -eq 'dict_packs') { $readBack = ($ui[$i + 1] -split '[,;|\s]+' | Where-Object { $_ -ne '' }) -join ',' } }
    if ($readBack -eq $value) { $status.Text = '已保存 · 引擎已读到（' + $ids.Count + ' 个词库）· 下一次输入生效' }
    elseif ($ui.Count -gt 0) { $status.Text = '已保存（' + $ids.Count + ' 个）· 引擎将在下一次输入时加载' }
    else { $status.Text = '已保存（' + $ids.Count + ' 个）· 引擎未运行，下一次输入时自动加载' }
    } finally {
        if ($cfgLock) { if ($cfgLocked) { try { $cfgLock.ReleaseMutex() } catch { } }; $cfgLock.Dispose() }
    }
}

$form = New-Object System.Windows.Forms.Form
$form.Text = 'TsfIME 行业词库'
$form.ClientSize = New-Object System.Drawing.Size(900, 636)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedDialog'
$form.MaximizeBox = $false
$form.MinimizeBox = $true
$form.Font = New-Object System.Drawing.Font('Microsoft YaHei UI', 10)
$icoFile = Join-Path $build 'tsfime.ico'
if (-not (Test-Path -LiteralPath $icoFile)) { $icoFile = Join-Path $root 'assets\tsfime.ico' }
if (Test-Path -LiteralPath $icoFile) { try { $form.Icon = New-Object System.Drawing.Icon($icoFile) } catch { } }

$lblInfo = New-Object System.Windows.Forms.Label
$lblInfo.Text = '勾选要叠加到内置词库的行业词库。保存后下一次输入立即生效（引擎热载，不用重启引擎或应用）；未勾选的词库不会加载。'
$lblInfo.Location = New-Object System.Drawing.Point(14, 12); $lblInfo.Size = New-Object System.Drawing.Size(870, 22)
$lblInfo.ForeColor = [System.Drawing.Color]::FromArgb(80, 80, 80)
$form.Controls.Add($lblInfo)

$lv = New-Object System.Windows.Forms.ListView
$lv.Location = New-Object System.Drawing.Point(14, 44); $lv.Size = New-Object System.Drawing.Size(872, 470)
$lv.View = 'Details'; $lv.CheckBoxes = $true; $lv.FullRowSelect = $true; $lv.GridLines = $true; $lv.HideSelection = $false
[void]$lv.Columns.Add('词库', 170); [void]$lv.Columns.Add('词条数', 86); [void]$lv.Columns.Add('说明', 420); [void]$lv.Columns.Add('来源 / 许可', 190)
$form.Controls.Add($lv)

$lblDir = New-Object System.Windows.Forms.Label
$lblDir.Location = New-Object System.Drawing.Point(14, 530); $lblDir.Size = New-Object System.Drawing.Size(872, 22)
$lblDir.ForeColor = [System.Drawing.Color]::FromArgb(100, 100, 100)
$lblDir.Text = '词库目录：' + $dictDir + '（自行放一个 <id>.tsv 即可出现在这里；格式见 data\dicts\README.md）'
$form.Controls.Add($lblDir)

$status = New-Object System.Windows.Forms.Label
$status.Location = New-Object System.Drawing.Point(14, 558); $status.Size = New-Object System.Drawing.Size(640, 24)
$status.ForeColor = [System.Drawing.Color]::FromArgb(100, 100, 100)
$form.Controls.Add($status)

$btnSave = New-Object System.Windows.Forms.Button
$btnSave.Text = '保存并生效'; $btnSave.Location = New-Object System.Drawing.Point(664, 558); $btnSave.Size = New-Object System.Drawing.Size(110, 32)
$form.Controls.Add($btnSave)
$btnClose = New-Object System.Windows.Forms.Button
$btnClose.Text = '关闭'; $btnClose.Location = New-Object System.Drawing.Point(784, 558); $btnClose.Size = New-Object System.Drawing.Size(102, 32)
$form.Controls.Add($btnClose)

$btnAllOff = New-Object System.Windows.Forms.Button
$btnAllOff.Text = '全部不选'; $btnAllOff.Location = New-Object System.Drawing.Point(14, 592); $btnAllOff.Size = New-Object System.Drawing.Size(100, 32)
$form.Controls.Add($btnAllOff)
$btnRefresh = New-Object System.Windows.Forms.Button
$btnRefresh.Text = '刷新列表'; $btnRefresh.Location = New-Object System.Drawing.Point(124, 592); $btnRefresh.Size = New-Object System.Drawing.Size(100, 32)
$form.Controls.Add($btnRefresh)
$btnOpen = New-Object System.Windows.Forms.Button
$btnOpen.Text = '打开词库文件夹'; $btnOpen.Location = New-Object System.Drawing.Point(234, 592); $btnOpen.Size = New-Object System.Drawing.Size(150, 32)
$form.Controls.Add($btnOpen)
$lblLicense = New-Object System.Windows.Forms.Label
$lblLicense.Text = '内置行业词库来源：THUOCL（清华大学自然语言处理实验室，MIT）'
$lblLicense.Location = New-Object System.Drawing.Point(420, 598); $lblLicense.Size = New-Object System.Drawing.Size(470, 22)
$lblLicense.TextAlign = 'MiddleRight'
$lblLicense.ForeColor = [System.Drawing.Color]::FromArgb(120, 120, 120)
$form.Controls.Add($lblLicense)

function Refresh-List {
    try {
        $enabled = @(Get-EnabledIds)
        $packs = @(Get-Packs)
        $lv.BeginUpdate()
        try {
            $lv.Items.Clear()
            foreach ($p in $packs) {
                $it = New-Object System.Windows.Forms.ListViewItem($p.Name)
                [void]$it.SubItems.Add([string]$p.Entries)
                [void]$it.SubItems.Add([string]$p.Desc)
                [void]$it.SubItems.Add(([string]$p.Source) + ' / ' + ([string]$p.License))
                $it.Tag = $p.Id
                $it.Checked = ($enabled -contains $p.Id)
                [void]$lv.Items.Add($it)
            }
        } finally { $lv.EndUpdate() }
        $on = 0; foreach ($it in $lv.Items) { if ($it.Checked) { $on++ } }
        $status.Text = '找到 ' + $lv.Items.Count + ' 个词库，已勾选 ' + $on + ' 个（尚未保存）'
    } catch { $status.Text = '读取词库失败：' + $_.Exception.Message }
}

$btnSave.Add_Click({
    try { Save-PackSelection } catch { [System.Windows.Forms.MessageBox]::Show('保存失败：' + $_.Exception.Message, 'TsfIME 行业词库') | Out-Null }
})
$btnAllOff.Add_Click({
    foreach ($it in $lv.Items) { $it.Checked = $false }
    $status.Text = '已全部取消勾选；点「保存并生效」后才会关闭这些词库'
})
$btnRefresh.Add_Click({ Refresh-List })
$btnOpen.Add_Click({ try { Start-Process -FilePath 'explorer.exe' -ArgumentList ('"' + $dictDir + '"') } catch { } })
$btnClose.Add_Click({ $form.Close() })
$lv.Add_ItemChecked({
    $on = 0; foreach ($it in $lv.Items) { if ($it.Checked) { $on++ } }
    if ($status.Text -notlike '已保存*') { $status.Text = '已勾选 ' + $on + ' 个（尚未保存）' }
})

Refresh-List
[void]$form.ShowDialog()