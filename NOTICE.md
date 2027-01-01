# Third-party notices

TsfIME 项目代码使用 MIT License，见 `LICENSE`。以下第三方数据/工具的许可随仓库保留；其中 `data/dict.tsv`、`data/dicts/*.tsv` 和 `data/english_guard.txt` 是对应上游数据的衍生文件。

## THUOCL

- 项目：https://github.com/thunlp/THUOCL
- 用途：`data/dicts/*.tsv` 中的 11 类行业词库（医学、计算机、法律、财经、汽车、食物、动物、地名、历史名人、诗词、成语）。
- 许可：MIT，Copyright (c) 2018 THUNLP。全文见 `data/dicts/LICENSE-THUOCL.txt`。

## jieba

- 项目：https://github.com/fxsjy/jieba
- 用途：基础词库 `data/dict.tsv` 的词和词频。
- 许可：MIT，Copyright (c) 2013 Sun Junyi。全文见 `licenses/jieba-LICENSE.txt`。

## pinyin-data / phrase-pinyin-data

- 项目：https://github.com/mozillazg/pinyin-data 、https://github.com/mozillazg/phrase-pinyin-data
- 用途：汉字与短语的拼音数据，用于生成基础词库和行业词库的拼音列。
- 许可：MIT，Copyright (c) 2016 mozillazg、Copyright (c) 2017 mozillazg。全文见 `licenses/pinyin-data-LICENSE.txt` 和 `licenses/phrase-pinyin-data-LICENSE.txt`。

## english-words

- 项目：https://github.com/dwyl/english-words
- 用途：`data/english_guard.txt` 的英文词表，用于避免把 `hello` 等英文单词强行纠成中文。
- 许可：Unlicense / public domain。全文见 `data/english-words-LICENSE.txt`。

## Microsoft SampleIME

- 用途：TSF 接口和注册方式的参考资料；本仓库不包含其源代码。
- 许可：MIT；项目：https://github.com/microsoft/Windows-classic-samples/tree/main/Samples/Win7Samples/winui/ime/samples

## Tatoeba（普通话例句，用于自动短语统计）

- 项目：https://tatoeba.org/ ，导出文件：`cmn_sentences.tsv.bz2`（https://downloads.tatoeba.org/exports/per_language/cmn/cmn_sentences.tsv.bz2）
- 用途：`data/common_phrases_auto.tsv` 中的高频短语由 Tatoeba 普通话句子经繁体转简体、分词、n-gram 频次统计生成；不保存、不重分发完整句子。
- 许可：Creative Commons Attribution 2.0 France（CC BY 2.0 FR），https://creativecommons.org/licenses/by/2.0/fr/ 。详见 `data/TATOEBA-NOTICE.txt`。
- 生成脚本：`tools/build_common_phrases.py`。
