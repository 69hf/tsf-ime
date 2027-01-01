Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build'
$dictFile = Join-Path $build 'dict.tsv'
if (-not (Test-Path -LiteralPath $dictFile)) { $dictFile = Join-Path $root 'data\dict.tsv' }
$userFile = Join-Path $build 'user_dict.tsv'
$script:utf8 = New-Object System.Text.UTF8Encoding($false)
$script:wordPy = @{}
$script:charPy = @{}
$script:pyLoaded = $false
$tab = "`t"

function Read-UserLines {
    if (Test-Path -LiteralPath $userFile) { return @([IO.File]::ReadAllLines($userFile, [Text.Encoding]::UTF8)) }
    return @()
}
function Enter-UserDictLock {
    $m = New-Object System.Threading.Mutex($false, 'Local\TsfIME.UserDictWrite')
    $ok = $false
    try { $ok = $m.WaitOne(3000) } catch [System.Threading.AbandonedMutexException] { $ok = $true }
    if (-not $ok) { $m.Dispose(); return $null }
    return $m
}
function Exit-UserDictLock($m) {
    if ($m) { try { $m.ReleaseMutex() } catch { }; $m.Dispose() }
}
function Write-UserLines([string[]]$lines) {
    if (-not (Test-Path -LiteralPath $build)) { New-Item -ItemType Directory -Force -Path $build | Out-Null }
    $text = ''
    if ($lines.Count -gt 0) { $text = ($lines -join "`n") + "`n" }
    [IO.File]::WriteAllText($userFile, $text, $script:utf8)
}
function Get-UserEntries {
    $entries = @()
    foreach ($ln in @(Read-UserLines)) {
        if ($null -eq $ln) { continue }
        $t = $ln.Trim()
        if ($t -eq '' -or $t.StartsWith('#') -or $t.StartsWith(';')) { continue }
        $p = $ln -split $tab
        if ($p.Length -lt 2) { continue }
        $w = 1; [void][int]::TryParse($p[2], [ref]$w)
        if ($w -le 0) { $w = 1 }
        $entries += [pscustomobject]@{ Pinyin = $p[0].Trim().ToLower(); Word = $p[1].Trim(); Weight = $w }
    }
    return $entries
}
function Normalize-Pinyin([string]$py) {
    if ($null -eq $py) { return '' }
    $py = $py.Trim().ToLowerInvariant().Replace([string][char]0x00FC, 'v').Replace([string][char]0x00DC, 'v')
    return ($py -replace "[\s']", '')
}
function Load-PinyinMap {
    if ($script:pyLoaded) { return }
    $script:pyLoaded = $true
    if (-not (Test-Path -LiteralPath $dictFile)) { return }
    foreach ($line in [IO.File]::ReadAllLines($dictFile, [Text.Encoding]::UTF8)) {
        $p = $line -split $tab
        if ($p.Length -lt 3) { continue }
        $py = $p[0]; $w = $p[1]; $wt = 0; [void][int]::TryParse($p[2], [ref]$wt)
        if ($w.Length -eq 1) {
            $cur = $script:charPy[$w]
            if ($null -eq $cur -or $wt -gt $cur[1]) { $script:charPy[$w] = @($py, $wt) }
        } else {
            $cur = $script:wordPy[$w]
            if ($null -eq $cur -or $wt -gt $cur[1]) { $script:wordPy[$w] = @($py, $wt) }
        }
    }
}
function Get-AutoPinyin([string]$word) {
    Load-PinyinMap
    $out = ''
    $i = 0
    while ($i -lt $word.Length) {
        $ch = $word.Substring($i, 1)
        if (-not $script:charPy.ContainsKey($ch)) { return $null }
        $matched = $false
        $maxLen = [Math]::Min(16, $word.Length - $i)
        for ($l = $maxLen; $l -ge 2; $l--) {
            $sub = $word.Substring($i, $l)
            if ($script:wordPy.ContainsKey($sub)) { $out += $script:wordPy[$sub][0]; $i += $l; $matched = $true; break }
        }
        if (-not $matched) { $out += $script:charPy[$ch][0]; $i += 1 }
    }
    return $out
}
function Upsert-Words([object[]]$newEntries) {
    if ($newEntries.Count -eq 0) { return }
    $lock = Enter-UserDictLock
    if (-not $lock) { throw '词库正被输入法占用，请稍后再试' }
    try {
        $keys = New-Object 'System.Collections.Generic.HashSet[string]'
        foreach ($ne in $newEntries) { [void]$keys.Add($ne.Pinyin + $tab + $ne.Word) }
        $kept = @()
        foreach ($ln in @(Read-UserLines)) {
            $p = $ln -split $tab
            if ($p.Length -ge 2 -and $keys.Contains($p[0] + $tab + $p[1])) { continue }
            $kept += $ln
        }
        foreach ($ne in $newEntries) { $kept += ($ne.Pinyin + $tab + $ne.Word + $tab + $ne.Weight) }
        Write-UserLines $kept
    } finally { Exit-UserDictLock $lock }
}

$form = New-Object System.Windows.Forms.Form
$form.Text = 'TsfIME 专业词库'
$form.ClientSize = New-Object System.Drawing.Size(780, 600)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedDialog'
$form.MaximizeBox = $false
$form.MinimizeBox = $true
$form.Font = New-Object System.Drawing.Font('Microsoft YaHei UI', 10)
$icoFile = Join-Path $root 'build\tsfime.ico'
if (Test-Path -LiteralPath $icoFile) { try { $form.Icon = New-Object System.Drawing.Icon($icoFile) } catch { } }

$lblInfo = New-Object System.Windows.Forms.Label
$lblInfo.Text = '这里添加的词会写进 build\user_dict.tsv，引擎按文件修改时间热载，下一次输入立即生效；不会覆盖内置词库。'
$lblInfo.Location = New-Object System.Drawing.Point(14, 12); $lblInfo.Size = New-Object System.Drawing.Size(750, 22)
$lblInfo.ForeColor = [System.Drawing.Color]::FromArgb(80, 80, 80)
$form.Controls.Add($lblInfo)

$lblWord = New-Object System.Windows.Forms.Label
$lblWord.Text = '词语'; $lblWord.Location = New-Object System.Drawing.Point(14, 50); $lblWord.AutoSize = $true
$form.Controls.Add($lblWord)
$txtWord = New-Object System.Windows.Forms.TextBox
$txtWord.Location = New-Object System.Drawing.Point(56, 46); $txtWord.Size = New-Object System.Drawing.Size(250, 28)
$form.Controls.Add($txtWord)
$lblPy = New-Object System.Windows.Forms.Label
$lblPy.Text = '拼音'; $lblPy.Location = New-Object System.Drawing.Point(320, 50); $lblPy.AutoSize = $true
$form.Controls.Add($lblPy)
$txtPinyin = New-Object System.Windows.Forms.TextBox
$txtPinyin.Location = New-Object System.Drawing.Point(362, 46); $txtPinyin.Size = New-Object System.Drawing.Size(250, 28)
$form.Controls.Add($txtPinyin)
$btnAuto = New-Object System.Windows.Forms.Button
$btnAuto.Text = '自动生成拼音'; $btnAuto.Location = New-Object System.Drawing.Point(622, 44); $btnAuto.Size = New-Object System.Drawing.Size(140, 32)
$form.Controls.Add($btnAuto)
$lblExample = New-Object System.Windows.Forms.Label
$lblExample.Text = '例：词语「脱氧核糖核酸」→ 拼音 tuoyanghetanghesuan（留空拼音点“添加”也会自动生成）'
$lblExample.Location = New-Object System.Drawing.Point(14, 84); $lblExample.Size = New-Object System.Drawing.Size(750, 22)
$lblExample.ForeColor = [System.Drawing.Color]::FromArgb(120, 120, 120)
$form.Controls.Add($lblExample)

$btnAdd = New-Object System.Windows.Forms.Button
$btnAdd.Text = '添加到词库'; $btnAdd.Location = New-Object System.Drawing.Point(14, 112); $btnAdd.Size = New-Object System.Drawing.Size(120, 32)
$form.Controls.Add($btnAdd)
$btnImport = New-Object System.Windows.Forms.Button
$btnImport.Text = '从文件导入…'; $btnImport.Location = New-Object System.Drawing.Point(144, 112); $btnImport.Size = New-Object System.Drawing.Size(120, 32)
$form.Controls.Add($btnImport)
$btnDel = New-Object System.Windows.Forms.Button
$btnDel.Text = '删除所选'; $btnDel.Location = New-Object System.Drawing.Point(274, 112); $btnDel.Size = New-Object System.Drawing.Size(100, 32)
$form.Controls.Add($btnDel)
$btnRefresh = New-Object System.Windows.Forms.Button
$btnRefresh.Text = '刷新'; $btnRefresh.Location = New-Object System.Drawing.Point(384, 112); $btnRefresh.Size = New-Object System.Drawing.Size(80, 32)
$form.Controls.Add($btnRefresh)
$lblCount = New-Object System.Windows.Forms.Label
$lblCount.Text = '共 0 条'; $lblCount.Location = New-Object System.Drawing.Point(650, 120); $lblCount.Size = New-Object System.Drawing.Size(112, 22)
$lblCount.TextAlign = 'MiddleRight'
$form.Controls.Add($lblCount)

$lv = New-Object System.Windows.Forms.ListView
$lv.Location = New-Object System.Drawing.Point(14, 156); $lv.Size = New-Object System.Drawing.Size(750, 372)
$lv.View = 'Details'; $lv.FullRowSelect = $true; $lv.HideSelection = $false; $lv.GridLines = $true
$lv.MultiSelect = $true
[void]$lv.Columns.Add('词语', 260); [void]$lv.Columns.Add('拼音', 330); [void]$lv.Columns.Add('权重', 100)
$form.Controls.Add($lv)

$status = New-Object System.Windows.Forms.Label
$status.Text = ''; $status.Location = New-Object System.Drawing.Point(14, 544); $status.Size = New-Object System.Drawing.Size(640, 24)
$status.ForeColor = [System.Drawing.Color]::FromArgb(100, 100, 100)
$form.Controls.Add($status)
$btnClose = New-Object System.Windows.Forms.Button
$btnClose.Text = '关闭'; $btnClose.Location = New-Object System.Drawing.Point(664, 544); $btnClose.Size = New-Object System.Drawing.Size(100, 32)
$form.Controls.Add($btnClose)

function Refresh-List {
    $lv.BeginUpdate()
    try {
        $lv.Items.Clear()
        foreach ($e in @(Get-UserEntries | Sort-Object Word, Pinyin)) {
            $it = New-Object System.Windows.Forms.ListViewItem($e.Word)
            [void]$it.SubItems.Add($e.Pinyin)
            [void]$it.SubItems.Add([string]$e.Weight)
            $it.Tag = $e.Pinyin + $tab + $e.Word
            [void]$lv.Items.Add($it)
        }
    } finally { $lv.EndUpdate() }
    $lblCount.Text = '共 ' + $lv.Items.Count + ' 条'
}

$btnAuto.Add_Click({
    $word = $txtWord.Text.Trim()
    if ($word -eq '') { [System.Windows.Forms.MessageBox]::Show('先填写词语。', 'TsfIME 专业词库') | Out-Null; $txtWord.Focus(); return }
    $status.Text = '正在生成拼音…'; $form.Refresh()
    $py = Get-AutoPinyin $word
    if ($py) { $txtPinyin.Text = $py; $status.Text = '已生成拼音：' + $py + '（可手工修改）' }
    else { $status.Text = '有字没在词库里找到拼音，请手填'; [System.Windows.Forms.MessageBox]::Show('有字没在词库里找到拼音，请手填拼音。', 'TsfIME 专业词库') | Out-Null }
})

$btnAdd.Add_Click({
    try {
        $word = $txtWord.Text.Trim()
        if ($word -eq '' -or $word -notmatch '^[\u3400-\u9fff]+$') { [System.Windows.Forms.MessageBox]::Show('词语只能填汉字。', 'TsfIME 专业词库') | Out-Null; return }
        $py = Normalize-Pinyin $txtPinyin.Text
        if ($py -eq '') {
            $status.Text = '正在生成拼音…'; $form.Refresh()
            $auto = Get-AutoPinyin $word
            if ($auto) { $py = $auto; $txtPinyin.Text = $py }
        }
        if ($py -notmatch '^[a-z]+$') { [System.Windows.Forms.MessageBox]::Show('拼音只能是小写字母（ü 用 v 代替），例如 tuoyanghetanghesuan。', 'TsfIME 专业词库') | Out-Null; return }
        $entry = [pscustomobject]@{ Pinyin = $py; Word = $word; Weight = 100 }
        Upsert-Words @($entry)
        Refresh-List
        $status.Text = '已保存：' + $word + '（' + $py + '）· 下一次输入立即生效'
    } catch { [System.Windows.Forms.MessageBox]::Show('保存失败：' + $_.Exception.Message, 'TsfIME 专业词库') | Out-Null }
})

$btnImport.Add_Click({
    try {
        $dlg = New-Object System.Windows.Forms.OpenFileDialog
        $dlg.Title = '选择专业词表'
        $dlg.Filter = '词表 (*.txt;*.tsv;*.csv)|*.txt;*.tsv;*.csv|所有文件 (*.*)|*.*'
        if ($dlg.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { return }
        $status.Text = '正在导入…'; $form.Refresh()
        $valid = @(); $bad = 0
        foreach ($raw in [IO.File]::ReadAllLines($dlg.FileName, [Text.Encoding]::UTF8)) {
            $t = $raw.Trim()
            if ($t -eq '' -or $t.StartsWith('#') -or $t.StartsWith(';')) { continue }
            $t = ($t -split '\s+#')[0].Trim()
            $tok = @($t -split '[\s,，]+' | Where-Object { $_ -ne '' })
            $word = $null; $py = $null; $weight = 100
            if ($tok.Count -eq 1 -and $tok[0] -match '^[\u3400-\u9fff]+$') { $word = $tok[0] }
            elseif ($tok.Count -ge 2 -and $tok[0] -match '^[a-zA-Z\u00fc\u00dc]+$' -and $tok[1] -match '^[\u3400-\u9fff]+$') { $py = $tok[0]; $word = $tok[1]; if ($tok.Count -ge 3) { [void][int]::TryParse($tok[2], [ref]$weight) } }
            elseif ($tok.Count -ge 2 -and $tok[0] -match '^[\u3400-\u9fff]+$' -and $tok[1] -match '^[a-zA-Z\u00fc\u00dc]+$') { $word = $tok[0]; $py = $tok[1]; if ($tok.Count -ge 3) { [void][int]::TryParse($tok[2], [ref]$weight) } }
            else { $bad++; continue }
            if ($weight -le 0) { $weight = 100 }
            if ($null -eq $py -or $py -eq '') { $py = Get-AutoPinyin $word }
            if ($null -eq $py) { $bad++; continue }
            $py = Normalize-Pinyin $py
            if ($py -notmatch '^[a-z]+$') { $bad++; continue }
            $valid += [pscustomobject]@{ Pinyin = $py; Word = $word; Weight = $weight }
        }
        Upsert-Words $valid
        Refresh-List
        $status.Text = '导入完成：' + $valid.Count + ' 条，跳过 ' + $bad + ' 条（格式无法识别）· 立即生效'
    } catch { [System.Windows.Forms.MessageBox]::Show('导入失败：' + $_.Exception.Message, 'TsfIME 专业词库') | Out-Null }
})

$btnDel.Add_Click({
    try {
        if ($lv.SelectedItems.Count -eq 0) { $status.Text = '先在列表里选中要删除的词'; return }
        $keys = New-Object 'System.Collections.Generic.HashSet[string]'
        $names = @()
        foreach ($it in $lv.SelectedItems) { [void]$keys.Add([string]$it.Tag); $names += $it.Text }
        $lock = Enter-UserDictLock
        if (-not $lock) { $status.Text = '词库正被输入法占用，请稍后再试'; return }
        try {
            $kept = @()
            foreach ($ln in @(Read-UserLines)) {
                $p = $ln -split $tab
                if ($p.Length -ge 2 -and $keys.Contains($p[0] + $tab + $p[1])) { continue }
                $kept += $ln
            }
            Write-UserLines $kept
        } finally { Exit-UserDictLock $lock }
        Refresh-List
        $status.Text = '已删除 ' + $names.Count + ' 条' + (($names | Select-Object -Unique) -join '、')
    } catch { [System.Windows.Forms.MessageBox]::Show('删除失败：' + $_.Exception.Message, 'TsfIME 专业词库') | Out-Null }
})

$btnRefresh.Add_Click({ Refresh-List; $status.Text = '已从 user_dict.tsv 重新读取' })
$btnClose.Add_Click({ $form.Close() })

Refresh-List
[void]$form.ShowDialog()