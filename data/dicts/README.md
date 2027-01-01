# TsfIME 行业词库包（外挂）

这里是行业词库的**源文件**；`build.cmd` 会把本目录整体复制到 `build\dicts\`。引擎在启动时读取 `build\config.ini` 的 `dict_packs=`，并且每次输入时检查配置与已选词库文件的修改时间/大小：

- `dict_packs=` 空：只用内置基础词库（`build\dict.tsv`）；
- `dict_packs=medical,it`：把对应词库包叠加到基础词库上；
- 在「行业词库」窗口（托盘 / 设置 / 桌面快捷方式）里勾选保存即可，**下一次输入立即生效，不重启引擎或应用**；取消勾选同理；
- 直接修改一个已启用词库包文件，下一次输入也会热重载。

## 自带的 11 个词库

来源是清华大学的 [THUOCL](https://github.com/thunlp/THUOCL)（MIT 许可，见 `LICENSE-THUOCL.txt`）；词条按「拼音 + 词 + 文档频 DF」转换。

| id | 名称 | 词条数 | 原始文件 |
|---|---|---:|---|
| `medical` | 医学 | 18749 | THUOCL_medical.txt |
| `it` | 计算机 | 12854 | THUOCL_IT.txt |
| `law` | 法律 | 9579 | THUOCL_law.txt |
| `finance` | 财经 | 3830 | THUOCL_caijing.txt |
| `car` | 汽车 | 1752 | THUOCL_car.txt |
| `food` | 食物 | 8974 | THUOCL_food.txt |
| `animal` | 动物 | 17257 | THUOCL_animal.txt |
| `place` | 地名 | 44804 | THUOCL_diming.txt |
| `history` | 历史名人 | 13658 | THUOCL_lishimingren.txt |
| `poem` | 诗词 | 13699 | THUOCL_poem.txt |
| `idiom` | 成语 | 8519 | THUOCL_chengyu.txt |

IT 词表里 3145 条含 C++/英文/符号的词条无法用拼音输入，已跳过；法律词表有 317 条超过 16 个字的长词条被跳过；单字词条不进入行业包（避免影响单字排序）。

## 文件格式

UTF-8 文本，每行三类之一：

```text
# 注释（可选的头信息）
# name: 医学
# desc: 医学词表（窗口里显示）
# source: 来源说明
# license: MIT
# entries: 18749
hesuan	核酸	4927
tuoyanghetanghesuan	脱氧核糖核酸	1558
```

- 数据行：`拼音<TAB>词<TAB>权重`；拼音只用小写 a-z，ü 用 `v`，不加空格/声调；权重越大越靠前。
- 词库包与基础词库按拼音合并排序。启用某个包后，包里的词会参与精确匹配、前缀匹配和整句 DP；所以行业包能纠正同音词：例如启用 `medical` 后，`hesuan` 的首候选从「核算」变成「核酸」（医学包权重 4927）。
- `# name / desc / source / license / entries` 只是给「行业词库」窗口显示用，引擎全部忽略 `#` 开头行。只识别 `build\dicts\*.tsv`。

## 添加自己的行业词库

1. 把你的词表转换成 `拼音<TAB>词<TAB>权重`。只收中文词、2–16 个字；没有拼音的可以从 `tools/build_packs.py` 的 `load_chars/load_phrases` 借用 `pinyin-data` + `phrase-pinyin-data` 生成（多音字尽量用 phrase 表，否则取首读音）。
2. 放到 `build\dicts\myfield.tsv`（也可以放源文件到 `data\dicts\` 再跑 `build.cmd` 复制）。
3. 打开「行业词库」窗口 → 刷新列表 → 勾选 → 保存并生效。
4. 也可以只加个别词：用「专业词库」窗口（写入 `build\user_dict.tsv`，一对一查询最前）。

`tools/build_packs.py` 可以从 `_data_src/thuocl/THUOCL_*.txt` 重新生成这 11 个包（先把 THUOCL 的对应文件和 LICENSE 下载到该目录）。源文件都在 git 之外，快照只带转换后的 `data/dicts`、`build/dicts`。