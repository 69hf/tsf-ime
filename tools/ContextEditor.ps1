Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $scriptDir
$ctxFile = Join-Path $root 'build\context.txt'

$form = New-Object System.Windows.Forms.Form
$form.Text = 'TsfIME 上下文 / 背景备注'
$form.ClientSize = New-Object System.Drawing.Size(760, 500)
$form.StartPosition = 'CenterScreen'
$form.MinimumSize = New-Object System.Drawing.Size(560, 380)
$form.Font = New-Object System.Drawing.Font('Microsoft YaHei UI', 10)
$icoFile = Join-Path $root 'build\tsfime.ico'
if (Test-Path -LiteralPath $icoFile) { try { $form.Icon = New-Object System.Drawing.Icon($icoFile) } catch { } }

$hint = New-Object System.Windows.Forms.Label
$hint.Text = '这里写的内容会作为“用户背景”发给 AI 续写（例如：你的身份、称呼、常聊话题、当前场景）。不会显示在聊天里。每次 AI 请求都会重新读取本文件，保存后立即生效。'
$hint.Location = New-Object System.Drawing.Point(10, 8)
$hint.Size = New-Object System.Drawing.Size(740, 40)
$hint.Anchor = 'Top,Left,Right'
$hint.ForeColor = [System.Drawing.Color]::FromArgb(90, 90, 90)
$form.Controls.Add($hint)

$text = New-Object System.Windows.Forms.TextBox
$text.Multiline = $true
$text.AcceptsReturn = $true
$text.AcceptsTab = $true
$text.ScrollBars = 'Vertical'
$text.WordWrap = $true
$text.Location = New-Object System.Drawing.Point(10, 52)
$text.Size = New-Object System.Drawing.Size(740, 388)
$text.Anchor = 'Top,Bottom,Left,Right'
$text.Font = New-Object System.Drawing.Font('Microsoft YaHei UI', 11)
$text.BackColor = [System.Drawing.Color]::White
$form.Controls.Add($text)

$btnSave = New-Object System.Windows.Forms.Button
$btnSave.Text = '保存 (Ctrl+S)'
$btnSave.Location = New-Object System.Drawing.Point(10, 456)
$btnSave.Size = New-Object System.Drawing.Size(120, 30)
$btnSave.Anchor = 'Bottom,Left'
$form.Controls.Add($btnSave)

$btnClear = New-Object System.Windows.Forms.Button
$btnClear.Text = '清空'
$btnClear.Location = New-Object System.Drawing.Point(138, 456)
$btnClear.Size = New-Object System.Drawing.Size(70, 30)
$btnClear.Anchor = 'Bottom,Left'
$form.Controls.Add($btnClear)

$btnReload = New-Object System.Windows.Forms.Button
$btnReload.Text = '重新载入'
$btnReload.Location = New-Object System.Drawing.Point(216, 456)
$btnReload.Size = New-Object System.Drawing.Size(90, 30)
$btnReload.Anchor = 'Bottom,Left'
$form.Controls.Add($btnReload)

$status = New-Object System.Windows.Forms.Label
$status.Location = New-Object System.Drawing.Point(320, 462)
$status.Size = New-Object System.Drawing.Size(330, 22)
$status.Anchor = 'Bottom,Left,Right'
$status.ForeColor = [System.Drawing.Color]::FromArgb(100, 100, 100)
$status.Text = ''
$form.Controls.Add($status)

$btnClose = New-Object System.Windows.Forms.Button
$btnClose.Text = '关闭'
$btnClose.Location = New-Object System.Drawing.Point(670, 456)
$btnClose.Size = New-Object System.Drawing.Size(80, 30)
$btnClose.Anchor = 'Bottom,Right'
$form.Controls.Add($btnClose)

function Load-Context {
    if (Test-Path -LiteralPath $ctxFile) {
        $script:text.Text = [System.IO.File]::ReadAllText($ctxFile, [System.Text.Encoding]::UTF8)
        $script:status.Text = '已载入 · ' + $script:text.Text.Length + ' 字'
    } else {
        $script:text.Text = ''
        $script:status.Text = '文件尚未创建，保存时会创建'
    }
}

function Save-Context {
    try {
        $dir = Split-Path -Parent $ctxFile
        if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
        [System.IO.File]::WriteAllText($ctxFile, $text.Text, (New-Object System.Text.UTF8Encoding($false)))
        $script:status.Text = '已保存 ' + (Get-Date -Format 'HH:mm:ss') + ' · ' + $script:text.Text.Length + ' 字'
    } catch {
        [System.Windows.Forms.MessageBox]::Show($_.Exception.Message, '保存失败')
    }
}

$btnSave.Add_Click({ Save-Context })
$btnClear.Add_Click({ $script:text.Text = ''; $script:status.Text = '已清空（记得点保存）' })
$btnReload.Add_Click({ Load-Context })
$btnClose.Add_Click({ $script:form.Close() })
$text.Add_KeyDown({
    param($s, $e)
    if ($e.Control -and $e.KeyCode -eq 'S') { Save-Context; $e.SuppressKeyPress = $true }
})

Load-Context
[void]$form.ShowDialog()