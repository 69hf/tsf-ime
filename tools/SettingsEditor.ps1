Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent $scriptDir
$cfgFile = Join-Path $root 'build\config.ini'
function Read-Cfg {
    $h = @{}
    if (Test-Path -LiteralPath $cfgFile) {
        foreach ($line in [IO.File]::ReadAllLines($cfgFile, [Text.Encoding]::UTF8)) {
            $t = $line.Trim()
            if ($t -eq '' -or $t.StartsWith('#') -or $t.StartsWith(';')) { continue }
            $i = $t.IndexOf('=')
            if ($i -gt 0) { $h[$t.Substring(0, $i).Trim().ToLower()] = $t.Substring($i + 1).Trim() }
        }
    }
    return $h
}
$script:cfg = Read-Cfg
function Get-Cfg([string]$k, [string]$def) { if ($script:cfg.ContainsKey($k) -and $script:cfg[$k] -ne '') { return $script:cfg[$k] } ; return $def }
$protocols = @(
    @{ label = 'OpenAI 兼容（LM Studio / Ollama / DeepSeek / 任意）'; value = 'openai'; endpoint = 'http://127.0.0.1:1234/v1/chat/completions' },
    @{ label = 'Ollama 原生（/api/chat）'; value = 'ollama'; endpoint = 'http://127.0.0.1:11434/api/chat' },
    @{ label = 'Anthropic（Claude）'; value = 'anthropic'; endpoint = 'https://api.anthropic.com/v1/messages' },
    @{ label = 'Google Gemini'; value = 'gemini'; endpoint = 'https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent' }
)

$form = New-Object System.Windows.Forms.Form
$form.Text = 'TsfIME 设置'
$form.ClientSize = New-Object System.Drawing.Size(900, 680)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedDialog'
$form.MaximizeBox = $false
$form.Font = New-Object System.Drawing.Font('Microsoft YaHei UI', 10)
$icoFile = Join-Path (Split-Path -Parent $PSScriptRoot) 'build\tsfime.ico'
if (Test-Path -LiteralPath $icoFile) { try { $form.Icon = New-Object System.Drawing.Icon($icoFile) } catch { } }

function Add-Label([string]$text, [int]$x, [int]$y) {
    $l = New-Object System.Windows.Forms.Label
    $l.Text = $text; $l.Location = New-Object System.Drawing.Point($x, $y); $l.AutoSize = $true
    $form.Controls.Add($l); return $l
}

$l1 = Add-Label '接口协议' 14 14
$cboProto = New-Object System.Windows.Forms.ComboBox
$cboProto.Location = New-Object System.Drawing.Point(110, 10); $cboProto.Width = 650; $cboProto.DropDownStyle = 'DropDownList'
foreach ($p in $protocols) { [void]$cboProto.Items.Add($p.label) }
$form.Controls.Add($cboProto)

$l2 = Add-Label '接口地址' 14 52
$txtEndpoint = New-Object System.Windows.Forms.TextBox
$txtEndpoint.Location = New-Object System.Drawing.Point(110, 48); $txtEndpoint.Width = 650
$form.Controls.Add($txtEndpoint)

$l3 = Add-Label 'API Key' 14 90
$txtKey = New-Object System.Windows.Forms.TextBox
$txtKey.Location = New-Object System.Drawing.Point(110, 86); $txtKey.Width = 470; $txtKey.UseSystemPasswordChar = $true
$form.Controls.Add($txtKey)
$chkShow = New-Object System.Windows.Forms.CheckBox
$chkShow.Text = '显示'; $chkShow.Location = New-Object System.Drawing.Point(590, 88); $chkShow.AutoSize = $true
$form.Controls.Add($chkShow)

$l4 = Add-Label '模型' 14 128
$cboModel = New-Object System.Windows.Forms.ComboBox
$cboModel.Location = New-Object System.Drawing.Point(110, 124); $cboModel.Width = 470
$cboModel.DropDownStyle = 'DropDown'
$form.Controls.Add($cboModel)
$btnFetch = New-Object System.Windows.Forms.Button
$btnFetch.Text = '拉取模型列表'; $btnFetch.Location = New-Object System.Drawing.Point(590, 122); $btnFetch.Size = New-Object System.Drawing.Size(170, 30)
$form.Controls.Add($btnFetch)

$chkEnabled = New-Object System.Windows.Forms.CheckBox
$chkEnabled.Text = '启用 AI 续写（关掉后输入法只做打字）'; $chkEnabled.Location = New-Object System.Drawing.Point(110, 156); $chkEnabled.AutoSize = $true
$form.Controls.Add($chkEnabled)

$chkEnglish = New-Object System.Windows.Forms.CheckBox
$chkEnglish.Text = '中文时可直接打英文（如 hello）'
$chkEnglish.Location = New-Object System.Drawing.Point(110, 178); $chkEnglish.AutoSize = $true
$form.Controls.Add($chkEnglish)
$chkTypo = New-Object System.Windows.Forms.CheckBox
$chkTypo.Text = '拼音打错时猜一下（如 zhognguo→中国）'
$chkTypo.Location = New-Object System.Drawing.Point(440, 178); $chkTypo.AutoSize = $true
$form.Controls.Add($chkTypo)

$l5 = Add-Label '触发延迟(毫秒)' 14 204
$numIdle = New-Object System.Windows.Forms.NumericUpDown
$numIdle.Location = New-Object System.Drawing.Point(150, 200); $numIdle.Width = 70; $numIdle.Minimum = 150; $numIdle.Maximum = 5000; $numIdle.Increment = 50
$form.Controls.Add($numIdle)
$l6 = Add-Label '上下文长度(字)' 240 204
$numCtx = New-Object System.Windows.Forms.NumericUpDown
$numCtx.Location = New-Object System.Drawing.Point(380, 200); $numCtx.Width = 70; $numCtx.Minimum = 20; $numCtx.Maximum = 800; $numCtx.Increment = 20
$form.Controls.Add($numCtx)
$l7 = Add-Label '最大输出 tokens' 470 204
$numTokens = New-Object System.Windows.Forms.NumericUpDown
$numTokens.Location = New-Object System.Drawing.Point(620, 200); $numTokens.Width = 70; $numTokens.Minimum = 8; $numTokens.Maximum = 256; $numTokens.Increment = 8
$form.Controls.Add($numTokens)

$l8 = Add-Label '建议最长字数' 14 242
$numSugg = New-Object System.Windows.Forms.NumericUpDown
$numSugg.Location = New-Object System.Drawing.Point(150, 238); $numSugg.Width = 70; $numSugg.Minimum = 10; $numSugg.Maximum = 200; $numSugg.Increment = 5
$form.Controls.Add($numSugg)
$l9 = Add-Label '界面字号 (pt)' 240 242
$numFont = New-Object System.Windows.Forms.NumericUpDown
$numFont.Location = New-Object System.Drawing.Point(380, 238); $numFont.Width = 70; $numFont.Minimum = 8; $numFont.Maximum = 48; $numFont.Increment = 1
$form.Controls.Add($numFont)
$l10 = Add-Label '请求超时(毫秒)' 470 242
$numTimeout = New-Object System.Windows.Forms.NumericUpDown
$numTimeout.Location = New-Object System.Drawing.Point(620, 238); $numTimeout.Width = 70; $numTimeout.Minimum = 300; $numTimeout.Maximum = 30000; $numTimeout.Increment = 500
$form.Controls.Add($numTimeout)

$lblHint = New-Object System.Windows.Forms.Label
$lblHint.Location = New-Object System.Drawing.Point(14, 282); $lblHint.Size = New-Object System.Drawing.Size(750, 150)
$lblHint.ForeColor = [System.Drawing.Color]::FromArgb(90, 90, 90)
$lblHint.Text = "提示：`n· 常用的：LM Studio 选『OpenAI 兼容』，地址 http://127.0.0.1:1234/v1/chat/completions；Ollama 选『Ollama 原生』或 OpenAI 兼容（/v1/chat/completions）。`n· 云端 API 填好接口地址、API Key、模型名即可（Anthropic / Gemini 也支持）。`n· 点『拉取模型列表』会从本地 LM Studio / Ollama 读取已安装的模型 id；也可以直接在模型框里手打。`n· 保存后下一次停顿即生效（模型/接口/字号都不用重启应用）；字号默认 16pt。`n· 中文模式下可直接打英文单词（hello → 候选 hello），不想用可取消上面的『中文时可直接打英文』；`n· 『用户背景/备注』请用桌面上的『编辑上下文』窗口（build\context.txt）。`n· AI 校对：按 F8 校对光标前最近一段文字（最多 80 字符），提示条会显示『纠错』，按 Tab 替换；不按 Tab 不会改。"
$form.Controls.Add($lblHint)

$lblPreview = New-Object System.Windows.Forms.Label
$lblPreview.Text = '效果预览（字号 16 pt，候选窗 / 续写提示条）'
$lblPreview.Location = New-Object System.Drawing.Point(14, 436)
$lblPreview.AutoSize = $true
$lblPreview.ForeColor = [System.Drawing.Color]::FromArgb(60, 60, 60)
$form.Controls.Add($lblPreview)

$preview = New-Object System.Windows.Forms.Panel
$preview.Location = New-Object System.Drawing.Point(14, 460)
$preview.Size = New-Object System.Drawing.Size(750, 128)
$preview.BackColor = [System.Drawing.Color]::White
$preview.BorderStyle = 'FixedSingle'
$form.Controls.Add($preview)
$preview.Add_Paint({
    param($s, $e)
    $g = $e.Graphics
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::ClearTypeGridFit
    $g.Clear([System.Drawing.Color]::White)
    $pt = [float]$numFont.Value
    if ($pt -lt 8) { $pt = 8 }
    if ($pt -gt 48) { $pt = 48 }
    $font = New-Object System.Drawing.Font('Microsoft YaHei UI', $pt)
    $small = New-Object System.Drawing.Font('Segoe UI', [float][Math]::Max(8, $pt * 0.75))
    $items = @('你好', '我们', '中国', '喜欢', '可以', '什么', '怎么', '为什么', '看看')
    $rowH = [int]$font.GetHeight($g) + 10
    $y = 6
    $x = 8
    for ($i = 0; $i -lt $items.Count; $i++) {
        $num = [string]($i + 1)
        $wNum = $g.MeasureString($num, $small).Width
        $wWord = $g.MeasureString($items[$i], $font).Width
        $w = [int]($wNum + $wWord + 22)
        if ($x + $w -gt $s.ClientSize.Width - 6) { break }
        if ($i -eq 0) {
            $rect = New-Object System.Drawing.Rectangle($x, $y, $w, ($rowH - 4))
            $fill = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(235, 242, 253))
            $pen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(188, 210, 242))
            $g.FillRectangle($fill, $rect)
            $g.DrawRectangle($pen, $rect)
            $fill.Dispose(); $pen.Dispose()
        }
        $numBrush = if ($i -eq 0) { [System.Drawing.Brushes]::RoyalBlue } else { [System.Drawing.Brushes]::Gray }
        $g.DrawString($num, $small, $numBrush, [float]($x + 6), [float]($y + 3))
        $g.DrawString($items[$i], $font, [System.Drawing.Brushes]::Black, [float]($x + $wNum + 10), [float]($y + 1))
        $x += $w + 6
    }
    $sy = $y + $rowH + 10
    if ($sy + 24 -lt $s.ClientSize.Height) {
        $sfont = New-Object System.Drawing.Font('Microsoft YaHei UI', [float][Math]::Max(8, $pt * 0.9))
        $labelW = $g.MeasureString('Tab', $small).Width
        $g.DrawString('Tab', $small, [System.Drawing.Brushes]::RoyalBlue, 10, [float]($sy + 4))
        $g.DrawString('续写  明天早上我打算去图书馆复习', $sfont, [System.Drawing.Brushes]::RoyalBlue, [float](14 + $labelW + 8), [float]$sy)
        $sfont.Dispose()
    }
    $font.Dispose(); $small.Dispose()
})
$numFont.Add_ValueChanged({
    $lblPreview.Text = '效果预览（字号 ' + $numFont.Value + ' pt，候选窗 / 续写提示条）'
    $preview.Invalidate()
})

$status = New-Object System.Windows.Forms.Label
$status.Location = New-Object System.Drawing.Point(454, 632); $status.Size = New-Object System.Drawing.Size(406, 24)
$status.ForeColor = [System.Drawing.Color]::FromArgb(100, 100, 100)
$form.Controls.Add($status)

$btnSave = New-Object System.Windows.Forms.Button
$btnSave.Text = '保存'; $btnSave.Location = New-Object System.Drawing.Point(14, 628); $btnSave.Size = New-Object System.Drawing.Size(100, 32)
$form.Controls.Add($btnSave)
$btnClose = New-Object System.Windows.Forms.Button
$btnClose.Text = '关闭'; $btnClose.Location = New-Object System.Drawing.Point(124, 628); $btnClose.Size = New-Object System.Drawing.Size(80, 32)
$form.Controls.Add($btnClose)
$btnWords = New-Object System.Windows.Forms.Button
$btnWords.Text = '专业词库…'; $btnWords.Location = New-Object System.Drawing.Point(214, 628); $btnWords.Size = New-Object System.Drawing.Size(110, 32)
$form.Controls.Add($btnWords)
$btnWords.Add_Click({
    try {
        $wscript = Join-Path $env:SystemRoot 'System32\wscript.exe'
        $vbs = Join-Path $root 'tools\run_hidden.vbs'
        if (Test-Path -LiteralPath $vbs) { Start-Process -FilePath $wscript -ArgumentList @('//B','//NoLogo', ('"' + $vbs + '"'), 'WordEditor.ps1') }
    } catch { }
})
$btnPacks = New-Object System.Windows.Forms.Button
$btnPacks.Text = '行业词库…'; $btnPacks.Location = New-Object System.Drawing.Point(334, 628); $btnPacks.Size = New-Object System.Drawing.Size(110, 32)
$form.Controls.Add($btnPacks)
$btnPacks.Add_Click({
    try {
        $wscript = Join-Path $env:SystemRoot 'System32\wscript.exe'
        $vbs = Join-Path $root 'tools\run_hidden.vbs'
        if (Test-Path -LiteralPath $vbs) { Start-Process -FilePath $wscript -ArgumentList @('//B','//NoLogo', ('"' + $vbs + '"'), 'DictPacks.ps1') }
    } catch { }
})

function Get-ProtoIndex([string]$value) {
    for ($i = 0; $i -lt $protocols.Count; $i++) { if ($protocols[$i].value -eq $value) { return $i } }
    return 0
}

function Get-CfgInt([string]$k, [int]$def, [int]$lo, [int]$hi) {
    $n = $def
    $v = Get-Cfg $k ''
    if (-not [int]::TryParse([string]$v, [ref]$n)) { $n = $def }
    if ($n -lt $lo) { $n = $lo }
    if ($n -gt $hi) { $n = $hi }
    return $n
}

function Load-All {
    $proto = Get-Cfg 'ai_protocol' 'openai'
    $cboProto.SelectedIndex = Get-ProtoIndex $proto
    $txtEndpoint.Text = Get-Cfg 'ai_endpoint' 'http://127.0.0.1:1234/v1/chat/completions'
    $cboModel.Text = Get-Cfg 'ai_model' ''
    $txtKey.Text = Get-Cfg 'ai_api_key' ''
    $chkEnabled.Checked = ((Get-Cfg 'ai_enabled' '1') -ne '0')
    $chkEnglish.Checked = ((Get-Cfg 'english_candidates' '1') -ne '0')
    $chkTypo.Checked = ((Get-Cfg 'typo_candidates' '1') -ne '0')
    $numIdle.Value = Get-CfgInt 'ai_idle_ms' 700 150 5000
    $numCtx.Value = Get-CfgInt 'ai_context_chars' 300 20 800
    $numTokens.Value = Get-CfgInt 'ai_max_tokens' 64 8 256
    $numSugg.Value = Get-CfgInt 'ai_max_suggestion_chars' 60 10 200
    $numFont.Value = Get-CfgInt 'ui_font_pt' 16 8 48
    $numTimeout.Value = Get-CfgInt 'ai_timeout_ms' 4000 300 30000
}

$cboProto.Add_SelectedIndexChanged({
    $i = $cboProto.SelectedIndex
    if ($i -ge 0) { $txtEndpoint.Text = $protocols[$i].endpoint }
})
$chkShow.Add_CheckedChanged({ $txtKey.UseSystemPasswordChar = -not $chkShow.Checked })

$btnFetch.Add_Click({
    $i = $cboProto.SelectedIndex; if ($i -lt 0) { return }
    $proto = $protocols[$i].value; $ep = $txtEndpoint.Text.Trim(); $key = $txtKey.Text.Trim()
    $status.Text = '正在拉取…'; $form.Refresh()
    try {
        $ids = @()
        if ($proto -eq 'openai') {
            if ($ep -match '/chat/completions/?$') { $mu = $ep -replace '/chat/completions/?$', '/models' } else { $mu = ($ep.TrimEnd('/')) + '/models' }
            $hd = @{}; if ($key) { $hd['Authorization'] = 'Bearer ' + $key }
            $r = Invoke-RestMethod -Uri $mu -Headers $hd -TimeoutSec 6
            $ids = @($r.data | ForEach-Object { $_.id })
        } elseif ($proto -eq 'ollama') {
            if ($ep -match '^(https?://[^/]+)') { $base = $Matches[1] } else { $base = 'http://127.0.0.1:11434' }
            $r = Invoke-RestMethod -Uri ($base + '/api/tags') -TimeoutSec 6
            $ids = @($r.models | ForEach-Object { $_.name })
        } else {
            [System.Windows.Forms.MessageBox]::Show('该协议不支持自动拉取模型列表，请手动填写模型名。', 'TsfIME 设置'); $status.Text = ''; return
        }
        $ids = @($ids | Where-Object { $_ } | Select-Object -Unique)
        $cboModel.Items.Clear()
        foreach ($id in $ids) { [void]$cboModel.Items.Add([string]$id) }
        if ($ids.Count -gt 0) {
            if ($cboModel.Text -eq '' -or ($ids -notcontains $cboModel.Text)) { $cboModel.Text = [string]$ids[0] }
            $status.Text = '拉取到 ' + $ids.Count + ' 个模型'
        } else { $status.Text = '没有拉到模型' }
    } catch {
        $status.Text = '拉取失败'; [System.Windows.Forms.MessageBox]::Show('拉取失败：' + $_.Exception.Message, 'TsfIME 设置')
    }
})

function Read-EngineUiConfig {
    # Ask the resident engine what it currently reads from config.ini (same named-pipe protocol as
    # the shell). Used after Save so the status proves the change is already live, no app restart.
    try {
        $pipe = New-Object System.IO.Pipes.NamedPipeClientStream('.', 'TsfIME.Engine.v1', [System.IO.Pipes.PipeDirection]::InOut)
        $pipe.Connect(800)
        try {
            $bw = New-Object System.IO.BinaryWriter($pipe, [Text.Encoding]::UTF8, $true)
            $field = [Text.Encoding]::UTF8.GetBytes('ui_config')
            $bw.Write([uint32]1); $bw.Write([uint32]$field.Length); $bw.Write($field); $bw.Flush()
            $br = New-Object System.IO.BinaryReader($pipe, [Text.Encoding]::UTF8, $true)
            $count = $br.ReadUInt32()
            $fields = @()
            for ($i = 0; $i -lt $count; $i++) {
                $len = $br.ReadUInt32()
                $bytes = $br.ReadBytes([int]$len)
                $fields += [Text.Encoding]::UTF8.GetString($bytes)
            }
            if ($fields.Count -lt 2 -or $fields[0] -ne 'ok') { return $null }
            $h = @{}
            for ($i = 1; $i + 1 -lt $fields.Count; $i += 2) { $h[$fields[$i]] = $fields[$i + 1] }
            return $h
        } finally { $pipe.Dispose() }
    } catch { return $null }
}

function Save-All {
    $cfgLock = $null; $cfgLocked = $false
    try {
        $cfgLock = New-Object System.Threading.Mutex($false, 'Local\TsfIME.ConfigWrite')
        try { $cfgLocked = $cfgLock.WaitOne(3000) } catch [System.Threading.AbandonedMutexException] { $cfgLocked = $true }
        if (-not $cfgLocked) { $status.Text = '配置正在被其他窗口写入，请稍后再保存'; return }
        $i = $cboProto.SelectedIndex
        $proto = if ($i -ge 0) { $protocols[$i].value } else { 'openai' }
        $endpoint = $txtEndpoint.Text.Trim()
        $model = $cboModel.Text.Trim()
        $apiKey = $txtKey.Text.Trim()
        if ($chkEnabled.Checked -and ($endpoint -eq '' -or $model -eq '')) {
            $status.Text = '未保存：接口地址 / 模型不能为空'
            [void][System.Windows.Forms.MessageBox]::Show('启用 AI 续写时，接口地址和模型不能为空。', 'TsfIME 设置')
            return
        }
        $dbg = Get-Cfg 'debug_log' '1'
        $bufOnly = Get-Cfg 'ai_context_buffer_only' '0'
        $onOff = if ($chkEnabled.Checked) { '1' } else { '0' }
        $english = if ($chkEnglish.Checked) { '1' } else { '0' }
        $typo = if ($chkTypo.Checked) { '1' } else { '0' }
        # Preserve keys this form does not own (notably dict_packs written by the industry pack
        # window) and unknown hand-added keys/comments; rewriting the whole file used to drop them.
        $managed = @('ai_enabled','english_candidates','typo_candidates','ai_protocol','ai_endpoint','ai_model','ai_api_key','ai_timeout_ms','ai_idle_ms','ai_max_tokens','ai_context_chars','ai_max_suggestion_chars','ui_font_pt','debug_log','ai_context_buffer_only')
        $extra = @()
        if (Test-Path -LiteralPath $cfgFile) {
            foreach ($line in [IO.File]::ReadAllLines($cfgFile, [Text.Encoding]::UTF8)) {
                $t = $line.Trim()
                if ($t -eq '' -or $t.StartsWith('#') -or $t.StartsWith(';') -or $t.StartsWith('[')) { continue }
                $idx = $t.IndexOf('='); if ($idx -le 0) { continue }
                $key = $t.Substring(0, $idx).Trim().ToLower()
                if ($managed -notcontains $key) { $extra += $line }
            }
        }
        # One interpolated string per line. The old "'key=' + value" list inside a multi-line @()
        # array was parsed so each value became its own array element, so joining with CRLF put
        # every value on a separate line in config.ini -> the engine saw empty values and treated
        # AI as disabled. Keep every line as one complete string.
        $lines = @(
            '# TsfIME 配置（由设置界面生成）',
            "ai_enabled=$onOff",
            "english_candidates=$english",
            "typo_candidates=$typo",
            "ai_protocol=$proto",
            "ai_endpoint=$endpoint",
            "ai_model=$model",
            "ai_api_key=$apiKey",
            "ai_timeout_ms=$($numTimeout.Value)",
            "ai_idle_ms=$($numIdle.Value)",
            "ai_max_tokens=$($numTokens.Value)",
            "ai_context_chars=$($numCtx.Value)",
            "ai_max_suggestion_chars=$($numSugg.Value)",
            "ui_font_pt=$($numFont.Value)",
            "debug_log=$dbg",
            "ai_context_buffer_only=$bufOnly"
        ) + $extra
        [IO.File]::WriteAllText($cfgFile, ($lines -join "`r`n") + "`r`n", (New-Object System.Text.UTF8Encoding($false)))
        $script:cfg = Read-Cfg
        $ec = Read-EngineUiConfig
        if ($ec) {
            $aiText = if ($ec['enabled'] -eq '1') { '开' } else { '关' }
            $status.Text = '已保存 ' + (Get-Date -Format 'HH:mm:ss') + ' · 引擎已读到（字号 ' + $ec['ui_font_pt'] + 'pt，AI ' + $aiText + '）'
        } else {
            $status.Text = '已保存 ' + (Get-Date -Format 'HH:mm:ss') + ' · 引擎未运行，下次启动后读取'
        }
    } catch {
        [System.Windows.Forms.MessageBox]::Show($_.Exception.Message, '保存失败') | Out-Null
    } finally {
        if ($cfgLock) { if ($cfgLocked) { try { $cfgLock.ReleaseMutex() } catch { } }; $cfgLock.Dispose() }
    }
}
$btnSave.Add_Click({ Save-All })
$btnClose.Add_Click({ $form.Close() })

Load-All
[void]$form.ShowDialog()