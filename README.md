# TsfIME

**用 AI 从零开发软件系列 · 输入法篇**

一个用 C++ / Win32 / Text Services Framework 写的 Windows 中文拼音输入法。没有使用搜狗、Rime 等现成输入法框架；结构是**薄 TSF DLL + 常驻引擎进程**。

> A from-scratch Windows TSF Pinyin IME with one-edit typo tolerance, optional AI continuation, user dictionaries and 11 industry dictionaries.

[下载最新发布版](https://github.com/69hf/tsf-ime/releases/latest) · [问题反馈](https://github.com/69hf/tsf-ime/issues)

## 功能

- **拼音输入**：小写字母组字、蓝色点线下划线、光标跟随候选窗（9 项候选，支持数字键、翻页、方向键）。
- **整句输入**：按词频 DP 切词，长拼音可直接出整句；例如 `womenyiqiquchifan` → 我们一起去吃饭（词频模型，不保证长难句全对）。
- **中英切换**：轻按 Shift 切换中/英，光标旁短暂显示“中文/英文”徽标；Caps Lock 打开时直接输入大写英文。
- **中文模式直接打英文**：`hello`、`no`、`mte` 等非整拼音输入会保留为原样英文候选，不用先切英文模式；可在设置里关闭。
- **拼音手滑容错**：漏打、多打、相邻键误按或相邻字母颠倒一个编辑时，在基础/用户词库中找纠正候选并前置；例如 `nihap` → 你好。`hello` 等英文词和 3 字母以内输入不参与猜测，可在设置里关闭。
- **AI 续写（可选）**：停手后读取光标前上下文，给出一小段续写提示；只有按 Tab 才接受。支持 OpenAI 兼容接口、Ollama、Anthropic、Gemini 协议。
- **AI 校对 F8（实验功能）**：中文模式、AI 开启且不在组字时按 F8，读取光标前最多 80 字符，提示条显示「纠错」，Tab 才替换；不按 Tab 不会改文档。
- **用户词库 / 专业词库**：自动学习选过的词，也可以在「专业词库」窗口添加、导入、删除自定义词。
- **11 类行业词库**：医学、计算机、法律、财经、汽车、食物、动物、地名、历史名人、诗词、成语，共 153,675 条，来自清华 THUOCL（MIT）；可在「行业词库」窗口按需勾选，下一次输入即热载。
- **设置与托盘**：接口协议、地址、Key、模型、字号、AI 开关等都有图形界面；托盘常驻，改模型/词库/字号不用重开应用。

基础词库共 134,901 条（单字多音 + 短语 + jieba 词频补全，含 5–16 字长词，例如 `tuoyanghetanghesuan` → 脱氧核糖核酸）。

| AI 续写提示条 | 行业词库管理 |
|---|---|
| ![AI 续写](docs/ai-continuation.png) | ![行业词库](docs/dict-packs.png) |

## 直接安装（Windows 10/11 x64）

1. 在 [Releases](https://github.com/69hf/tsf-ime/releases/latest) 下载 `TsfIME-0.3.0-win64.zip`。
2. 解压到**固定目录**（例如 `C:\TsfIME`）。不要只拷 DLL，`tsfime-engine.exe`、`dict.tsv`、`dicts\`、`tools\` 和 `install.*` 都需要。
3. 双击 `install.cmd` 并同意 UAC。脚本会注册 TSF DLL、把输入法加入当前用户的中文语言列表，并配置托盘登录自启。
4. `Win+Space`（或点任务栏输入法指示）切到 TsfIME。

卸载：

```powershell
powershell -ExecutionPolicy Bypass -File install.ps1 -Uninstall
```

注意：

- 当前只构建 x64，实测环境是 Windows 11；Windows 10 和 32 位未测试。
- 二进制未签名，首次运行可能遇到 SmartScreen 提示。
- 更新壳 DLL 后，已经打开的应用需要**完全退出重开**才会加载新壳；更新引擎、配置、词库不需要重启应用。
- 所有个人配置和数据都在本机 `build\` 下；见「数据与隐私」。

## 配置 AI 续写

发布包里的默认配置是 `ai_enabled=0`，也就是**不配置也能正常当拼音输入法用**。想用 AI 续写时，双击 `设置.cmd`（或托盘菜单「设置…」）：

1. 选协议、填接口地址和模型名，需要鉴权时填 API Key。
2. 勾选「启用 AI 续写」并保存。
3. 保存后配置会在下一次请求/停顿时自动重读，通常不需要重启应用；如果状态没有刷新，可以再点托盘里的「重启引擎」。

例子：

- **LM Studio**：启动 Local Server（默认 1234 端口），接口地址填 `http://127.0.0.1:1234/v1/chat/completions`，模型名填 LM Studio 显示的模型 ID。
- **Ollama**：默认接口 `http://127.0.0.1:11434/v1/chat/completions`，模型例如 `qwen2.5:1.5b-instruct`；协议也可以选 Ollama 原生。
- **云端 API**：选择对应协议，填服务商提供的接口/模型/Key。注意：填云端接口后，光标前上下文会发送给该服务商。

常用配置（保存在 `build\config.ini`，修改后下一次请求自动重读）：`ai_enabled`、`ai_protocol`、`ai_endpoint`、`ai_model`、`ai_api_key`、`ai_idle_ms`（默认 700）、`ai_timeout_ms`、`ai_max_tokens`（默认 64）、`ai_context_chars`（默认 300）、`ai_max_suggestion_chars`（默认 60）。完整字段见 [config.example.ini](config.example.ini)。

说明与边界：

- 没有运行模型服务时请求会静默失败，不影响打字。
- 续写是一次有限长度的提示，不是无限生成；长对话里效果可能变差。
- 本项目默认的本地集成路径（OpenAI 兼容接口 + mock/LM Studio）有实测；Anthropic、Gemini 等云端协议已实现，但**本次发布没有做云端端到端验收**。
- F8 校对属于实验功能：引擎和协议层已有 mock 测试，自动化的 TSF 端到端路径没有稳定通过记录；如果没反应，请先确认 AI 已开启、处于中文模式且没有正在组字。
- 上下文默认只取光标前 300 字符，可读 `build\context.txt` 作为可选的用户背景备注；两者都可留空。

## 按键

| 场景 | 按键 | 行为 |
|---|---|---|
| 未组字 | 轻按 Shift | 切换中/英文模式 |
| 未组字 | Caps Lock 开启时按字母 | 直接输入大写英文 |
| 中文模式 | a–z | 开始拼音组字 |
| 组字中 | 空格 / 回车 / Tab | 上屏当前候选 |
| 组字中 | 1–9 / 小键盘 1–9 | 选择对应候选上屏 |
| 组字中 | ← ↑ / → ↓ | 上一个 / 下一个候选 |
| 组字中 | PageUp / `-`、PageDown / `=` | 上一页 / 下一页 |
| 组字中 | 退格 | 删除一个字母；删空取消组字 |
| 组字中 | Esc | 取消组字 |
| 组字中 | `, . ; / [ ] \` 等标点 | 上屏当前候选 + 对应中文标点 |
| 有 AI 建议、未组字 | Tab | 接受建议并插入 |
| 未组字、AI 开、中文模式 | F8 | 对光标前最多 80 字符请求校对，显示「纠错」，Tab 替换 |

## 架构

```
宿主应用进程
  TsfIME-0.3.0-*.dll   薄壳：TSF 回调、按键、组字、候选窗、提示条、上下文采集
        │  \\.\pipe\TsfIME.Engine.v1（UTF-8 字段帧）
        ▼
  tsfime-engine.exe    常驻引擎：拼音/整句、用户词库、配置、AI 协议与 HTTP
```

- 壳只负责 TSF 胶水与界面；拼音查询、整句、用户词库、AI、配置读取都在引擎里。
- 引擎支持热重载：`config.ini`、`context.txt` 在下一次请求重读，`user_dict.tsv` 按修改时间加载，行业词库包启用状态或文件变化时自动重建合并索引。
- 只有壳 DLL 本体变化才需要重开宿主应用——Windows 正加载进进程的 DLL 无法被静默替换。
- 命名管道带超时和访问控制；壳有熔断器，引擎短暂卡顿不会无限拖住按键。

## 从源码构建

要求：Windows 10/11 x64；Visual Studio（MSVC x64 工具链）和 Windows 10/11 SDK。`build.cmd` 通过 `vswhere` 自动找 MSVC 环境。

```bat
build.cmd
```

脚本会生成新的 `build\TsfIME-<ver>-b<n>.dll`、`build\tsfime-engine.exe`、引擎/界面测试程序和 `build\latest.txt`，并把词库、图标和默认配置复制到 `build\`。

常用自测：

```bat
build\test_engine.exe --selftest
build\test_completion.exe
build\test_ipc.exe --selftest
build\test_shell_client.exe
```

带 mock AI 的测试：

```bat
python tools\mock_llm_server.py 18080
build\test_completion.exe http://127.0.0.1:18080/v1/chat/completions
build\test_ipc.exe --ai-endpoint http://127.0.0.1:18080/v1/chat/completions --ai-model test-model
```

Python 只用于重建词库/行业词库和 mock 服务；直接编译 C++ 不需要 Python。重新生成词库需要另外下载上游数据到 `_data_src\`，见 `tools\build_dict.py` 和 `data\dicts\README.md`。发布包已经带有生成好的词库。

## 仓库结构

```
src/
  common/       IPC、UTF-8、候选结构
  shell/        TSF 薄壳 DLL、候选窗、提示条、引擎客户端
  engine/       常驻引擎、拼音/整句、用户词库
  engine/ai/    配置、提示词、四种协议、WinHTTP、续写与校对
tools/          Python 数据工具、C++ 测试、PowerShell 设置/托盘/词库窗口
data/           基础词库、行业词库包、英文保护表及许可
assets/         图标
docs/           README 使用的截图
licenses/       第三方词库/数据许可全文
build.cmd       构建脚本（输出到 build/）
install.ps1     安装/卸载脚本
config.example.ini  配置示例
```

`build/` 是本地构建输出和个人运行数据目录，不纳入版本控制。

## 数据与隐私

- `build\config.ini` 可能包含 API Key；`build\context.txt` 是你主动填写的背景备注；`build\user_dict.tsv` 是学习到的个人词库。这些都不在本仓库和发布包中。
- 开启 AI 后，输入法只把光标前上下文（默认最多 300 字符）、提示词和可选的 `context.txt` 发给**你在配置里指定的接口**。使用云端服务时，请自行确认对方的隐私政策。
- 本发布包不包含任何私人词库、聊天记录或 API Key；默认配置里没有有效密钥。

## 已知限制

- 只在 Windows 11 x64 上做了主要验证；Windows 10、32 位、各版本 Office/微信/浏览器等宿主软件尚未全面测试。
- 整句输入是词频 DP，不是大模型；长难句准确率有限。
- AI 续写依赖外部模型服务（本地或云端），本项目不内置模型；云端协议尚未完整端到端验收；长对话的续写效果有限。
- F8 校对是实验功能，自动化的 TSF 端到端验证还不完整，见上文说明。
- 安装需要一次管理员权限；二进制未签名；不支持 32 位。
- 托盘由隐藏的 PowerShell 进程维持，不需要常驻控制台窗口，但它仍是一个后台进程。

## License

项目源码使用 [MIT License](LICENSE)。第三方词库和数据的许可摘要见 [NOTICE.md](NOTICE.md)，完整文本在 `licenses/`、`data/dicts/LICENSE-THUOCL.txt` 和 `data/english-words-LICENSE.txt`。

## 致谢

- [THUOCL](https://github.com/thunlp/THUOCL)（THUNLP，MIT）— 11 类行业词库
- [jieba](https://github.com/fxsjy/jieba)（MIT）— 词频
- [pinyin-data](https://github.com/mozillazg/pinyin-data)、[phrase-pinyin-data](https://github.com/mozillazg/phrase-pinyin-data)（MIT）— 拼音数据
- [dwyl/english-words](https://github.com/dwyl/english-words)（Unlicense）— 英文保护表
- Microsoft SampleIME（MIT）— TSF 接口参考