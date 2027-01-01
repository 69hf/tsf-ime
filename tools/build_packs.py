# -*- coding: utf-8 -*-
"""Build external industry dictionary packs (data/dicts/*.tsv) from THUOCL.

THUOCL (https://github.com/thunlp/THUOCL) is MIT licensed; each category file has
'word<TAB>DF'.  We turn each word into 'pinyin<TAB>word<TAB>weight' using the same
phrase-pinyin-data / pinyin-data files as the base dictionary.  Packs are comments +
TSV, loaded by the engine only when selected via config dict_packs=id1,id2,...
"""
import io, os, re, sys, collections, unicodedata

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, '_data_src')
TDIR = os.path.join(SRC, 'thuocl')
OUTDIR = os.path.join(ROOT, 'data', 'dicts')
HAN = re.compile(r'^[\u3400-\u4dbf\u4e00-\u9fff]+$')
PACKS = [
    ('medical', '医学', 'THUOCL_medical.txt', '医学词表'),
    ('it', '计算机', 'THUOCL_IT.txt', '计算机 / IT 词表'),
    ('law', '法律', 'THUOCL_law.txt', '法律词表'),
    ('finance', '财经', 'THUOCL_caijing.txt', '财经词表'),
    ('car', '汽车', 'THUOCL_car.txt', '汽车词表'),
    ('food', '食物', 'THUOCL_food.txt', '食物 / 饮食词表'),
    ('animal', '动物', 'THUOCL_animal.txt', '动物词表'),
    ('place', '地名', 'THUOCL_diming.txt', '地名词表'),
    ('history', '历史名人', 'THUOCL_lishimingren.txt', '历史名人词表'),
    ('poem', '诗词', 'THUOCL_poem.txt', '诗词词表'),
    ('idiom', '成语', 'THUOCL_chengyu.txt', '成语词表'),
]

def toneless(py):
    py = py.strip().replace('\u00fc', 'v').replace('\u00dc', 'V')
    py = unicodedata.normalize('NFD', py)
    py = ''.join(ch for ch in py if unicodedata.category(ch) != 'Mn')
    return py.lower().replace(' ', '').replace("'", '')

def load_chars():
    table = {}
    path = os.path.join(SRC, 'char_pinyin.txt')
    for ln in io.open(path, encoding='utf-8'):
        if not ln.startswith('U+'): continue
        head, _, rest = ln.partition(':')
        py, _, _ = rest.partition('#')
        try: code = int(head[2:], 16)
        except ValueError: continue
        ch = chr(code)
        if not ('\u4e00' <= ch <= '\u9fff' or '\u3400' <= ch <= '\u4dbf'): continue
        rs = [toneless(r) for r in py.split(',')]
        rs = [r for r in rs if r and re.fullmatch(r'[a-z]+', r)]
        if rs: table[ch] = rs
    return table

def load_phrases():
    table = {}
    path = os.path.join(SRC, 'phrase_pinyin.txt')
    for ln in io.open(path, encoding='utf-8'):
        if not ln or ln.startswith('#') or ':' not in ln: continue
        w, _, py = ln.partition(':')
        w = w.strip(); p = toneless(py)
        if w and p and re.fullmatch(r'[a-z]+', p) and HAN.match(w): table[w] = p
    return table

def main():
    chars = load_chars(); phrases = load_phrases()
    os.makedirs(OUTDIR, exist_ok=True)
    grand = 0
    for pid, name, fname, desc in PACKS:
        src = os.path.join(TDIR, fname)
        entries = {}; total = 0; skipped = collections.Counter()
        for ln in io.open(src, encoding='utf-8-sig'):
            ln = ln.strip()
            if not ln: continue
            parts = ln.split('\t')
            w = parts[0].strip()
            try: df = int(parts[1].strip()) if len(parts) > 1 else 1
            except ValueError: df = 1
            if df <= 0: df = 1
            total += 1
            if not HAN.match(w): skipped['not-han'] += 1; continue
            if len(w) < 2: skipped['single-char'] += 1; continue
            if len(w) > 16: skipped['too-long'] += 1; continue
            py = phrases.get(w)
            if not py:
                rs = [chars.get(c) for c in w]
                if any(r is None for r in rs): skipped['missing-char'] += 1; continue
                py = ''.join(r[0] for r in rs)
            if not re.fullmatch(r'[a-z]+', py): skipped['bad-pinyin'] += 1; continue
            key = (py, w)
            if key not in entries or df > entries[key]: entries[key] = df
        rows = sorted(((py, w, wt) for (py, w), wt in entries.items()), key=lambda e: (e[0], -e[2], e[1]))
        out = os.path.join(OUTDIR, pid + '.tsv')
        tmp = out + '.tmp'
        with io.open(tmp, 'w', encoding='utf-8', newline='\n') as f:
            f.write('# TsfIME external dictionary pack\n')
            f.write('# id: %s\n' % pid)
            f.write('# name: %s\n' % name)
            f.write('# desc: %s（THUOCL %s，MIT；词频为文档频 DF）\n' % (desc, fname.replace('THUOCL_', '').replace('.txt', '')))
            f.write('# source: thunlp/THUOCL\n')
            f.write('# license: MIT\n')
            f.write('# entries: %d\n' % len(rows))
            for py, w, wt in rows: f.write('%s\t%s\t%d\n' % (py, w, wt))
        os.replace(tmp, out)
        grand += len(rows)
        print('%-8s %-6s kept=%-6d total=%-6d bytes=%-8d skipped=%s' % (pid, name, len(rows), total, os.path.getsize(out), dict(skipped)))
    print('TOTAL', grand)
    # spot checks
    want = {'medical': ['hesuan', 'tuoyanghetanghesuan'], 'it': ['zifuchuan', 'shuzu'], 'law': ['banquan'], 'finance': ['fazhan'], 'food': ['huoguo'], 'animal': ['da xiong mao']}
    for pid, qs in want.items():
        p = os.path.join(OUTDIR, pid + '.tsv')
        if not os.path.exists(p): continue
        m = collections.defaultdict(list)
        for ln in io.open(p, encoding='utf-8'):
            if ln.startswith('#'): continue
            parts = ln.rstrip('\n').split('\t'); m[parts[0]].append((int(parts[2]), parts[1]))
        for q in qs:
            print(' ', pid, q, '->', sorted(m.get(q, []), reverse=True)[:5])
if __name__ == '__main__': main()