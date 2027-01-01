# -*- coding: utf-8 -*-
"""Build data/dict.tsv for the pinyin engine.

Sources (downloaded into _data_src/):
  jieba_dict.txt   word freq pos           (fxsjy/jieba, MIT)
  phrase_pinyin.txt word: han yu pin yin   (mozillazg/phrase-pinyin-data, MIT)
  char_pinyin.txt  U+XXXX: pin,yin         (mozillazg/pinyin-data, MIT)

Output: pinyin<TAB>word<TAB>weight   (pinyin: lowercase a-z, 'v' for u-umlaut)
"""
import io, os, re, sys, unicodedata, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "_data_src")
OUT = os.path.join(ROOT, "data", "dict.tsv")

HAN = re.compile(r'^[\u3400-\u4dbf\u4e00-\u9fff]+$')

def toneless(py):
    py = py.strip().replace("\u00fc", "v").replace("\u00dc", "V")
    py = unicodedata.normalize("NFD", py)
    py = "".join(ch for ch in py if unicodedata.category(ch) != "Mn")
    py = py.lower().replace(" ", "").replace("'", "")
    return py

def load_chars():
    table = {}
    for ln in io.open(os.path.join(SRC, "char_pinyin.txt"), encoding="utf-8"):
        if not ln.startswith("U+"):
            continue
        head, _, _ = ln.partition(":")
        py, _, _ = _.partition("#")
        try:
            code = int(head[2:], 16)
        except ValueError:
            continue
        ch = chr(code)
        if not ("\u4e00" <= ch <= "\u9fff" or "\u3400" <= ch <= "\u4dbf"):
            continue
        readings = []
        for r in py.split(","):
            p = toneless(r)
            if p and re.fullmatch(r"[a-z]+", p) and p not in readings:
                readings.append(p)
        if readings:
            table[ch] = readings
    return table

def load_phrases():
    table = {}
    for ln in io.open(os.path.join(SRC, "phrase_pinyin.txt"), encoding="utf-8"):
        if not ln or ln.startswith("#") or ":" not in ln:
            continue
        w, _, py = ln.partition(":")
        w = w.strip()
        p = toneless(py)
        if w and p and re.fullmatch(r"[a-z]+", p) and HAN.match(w):
            table[w] = p
    return table

def load_jieba():
    words = {}
    for ln in io.open(os.path.join(SRC, "jieba_dict.txt"), encoding="utf-8"):
        parts = ln.split()
        if len(parts) < 2:
            continue
        w = parts[0]
        try:
            f = int(parts[1])
        except ValueError:
            continue
        # Keep longer words (technical terms, organisation names, ...). Very long or very rare
        # entries are filtered later; here we only guard against pathological lengths.
        if not HAN.match(w) or len(w) > 16:
            continue
        if w not in words or f > words[w]:
            words[w] = f
    return words

def main():
    chars = load_chars()
    phrases = load_phrases()
    jieba = load_jieba()
    print("chars", len(chars), "phrases", len(phrases), "jieba<=4", len(jieba))

    entries = []
    seen = set()

    def add(py, word, weight):
        key = (py, word)
        if key in seen:
            return
        seen.add(key)
        entries.append((py, word, int(weight)))

    # 1) single characters (all readings from pinyin-data; weight from jieba frequency)
    for ch, readings in chars.items():
        w = jieba.get(ch, 1)
        for idx, r in enumerate(readings):
            # Only the primary reading keeps the full frequency; rare secondary readings are heavily
            # discounted so they cannot outrank the common character for that pinyin
            # (e.g. 而 has a rare "neng" reading that used to beat 能).
            add(r, ch, w if idx == 0 else max(1, w // 100))

    # 2) words from phrase-pinyin-data
    for w, p in phrases.items():
        if len(w) < 2:
            continue
        weight = jieba.get(w, 1)
        add(p, w, weight if weight > 1 else max(1, len(w) * 2))

    # 3) jieba words without phrase pinyin: compose from first reading of each character
    derived = 0
    for w, f in jieba.items():
        if len(w) < 2 or w in phrases or f < 20:
            continue
        parts = []
        ok = True
        for ch in w:
            rs = chars.get(ch)
            if not rs:
                ok = False
                break
            parts.append(rs[0])
        if not ok:
            continue
        add("".join(parts), w, f)
        derived += 1

    # 4) curated everyday conversational phrases (our own MIT-licensed seed). Add missing entries
    # and upgrade existing weights, but never lower a weight that jieba gave us.
    seed_added = seed_upgraded = 0
    non_prefix = set()
    seed_files = [os.path.join(os.path.dirname(OUT), "common_phrases.tsv"),
                  os.path.join(os.path.dirname(OUT), "common_phrases_auto.tsv")]
    for seed_path in seed_files:
        if not os.path.exists(seed_path):
            continue
        auto_only = seed_path.endswith("common_phrases_auto.tsv")
        index = {(py, word): i for i, (py, word, wt) in enumerate(entries)}
        for ln in io.open(seed_path, encoding="utf-8"):
            ln = ln.strip()
            if not ln or ln.startswith("#"):
                continue
            parts = ln.split("\t")
            if len(parts) != 3:
                continue
            py, word, wt_s = parts
            py = py.strip().lower()
            word = word.strip()
            try:
                wt = int(wt_s)
            except ValueError:
                continue
            if not py or not re.fullmatch(r"[a-z]+", py) or not HAN.match(word) or len(word) < 2 or wt <= 0:
                continue
            key = (py, word)
            if key in index:
                i = index[key]
                if wt > entries[i][2]:
                    entries[i] = (py, word, wt)
                    seed_upgraded += 1
            else:
                index[key] = len(entries)
                entries.append((py, word, wt))
                seed_added += 1
                if auto_only:
                    non_prefix.add(key)
    print("seed phrases added", seed_added, "upgraded", seed_upgraded)

    entries.sort(key=lambda e: (e[0], -e[2], e[1]))
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    # Write to a sibling temp file and atomically replace, so an interrupted build cannot leave
    # data/dict.tsv truncated for build.cmd to copy into the running build.
    tmp = OUT + '.tmp'
    with io.open(tmp, "w", encoding="utf-8", newline="\n") as f:
        for py, w, wt in entries:
            if (py, w) in non_prefix:
                f.write("%s\t%s\t%d\tnp\n" % (py, w, wt))
            else:
                f.write("%s\t%s\t%d\n" % (py, w, wt))
    os.replace(tmp, OUT)
    size = os.path.getsize(OUT)
    print("entries", len(entries), "derived", derived, "dict bytes", size)

    # sanity print some queries
    by_py = collections.defaultdict(list)
    for py, w, wt in entries:
        by_py[py].append((wt, w))
    for q in ("ni", "hao", "nihao", "nihaoma", "women", "xihuan", "zhongguo", "sb"):
        top = sorted(by_py.get(q, []), reverse=True)[:8]
        print(q, "->", " ".join(w for _, w in top))

if __name__ == "__main__":
    main()
