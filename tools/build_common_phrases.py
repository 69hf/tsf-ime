# -*- coding: utf-8 -*-
"""Build data/common_phrases_auto.tsv from Tatoeba Mandarin sentences.

Source: https://downloads.tatoeba.org/exports/per_language/cmn/cmn_sentences.tsv.bz2
Tatoeba sentences are CC BY 2.0 FR (https://creativecommons.org/licenses/by/2.0/fr/).
Only word/phrase frequency statistics are derived; no full sentence is stored.

Requirements: Python 3.9+ and zhconv (`python -m pip install zhconv`).
Usage: python tools/build_common_phrases.py --corpus cmn_sentences.tsv.bz2
"""
import argparse, bz2, collections, io, os, re, sys
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--corpus', required=True, help='Tatoeba cmn_sentences.tsv or .bz2')
    ap.add_argument('--out', default=os.path.join('data', 'common_phrases_auto.tsv'))
    args = ap.parse_args()
    try:
        import zhconv
    except ImportError:
        sys.exit('Install zhconv first: python -m pip install zhconv')
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    dict_path = os.path.join(root, 'data', 'dict.tsv')
    word_py = {}
    for ln in io.open(dict_path, encoding='utf-8'):
        parts = ln.rstrip('\n').split('\t')
        if len(parts) < 3 or (len(parts) >= 4 and parts[3] == 'np'):
            continue  # skip auto-only phrases when using the lexicon for segmentation
        py, word, wt = parts[0], parts[1], int(parts[2])
        if word not in word_py or wt > word_py[word][1]:
            word_py[word] = (py, wt)
    han = re.compile(r'^[\u4e00-\u9fff]+$')
    vocab = set(w for w in word_py if 2 <= len(w) <= 8 and han.match(w))
    maxlen = max((len(w) for w in vocab), default=2)
    def fmm(text):
        toks = []; i = 0; n = len(text)
        while i < n:
            hit = None
            for ln in range(min(maxlen, n - i), 1, -1):
                w = text[i:i+ln]
                if w in vocab: hit = w; break
            if hit: toks.append(hit); i += len(hit)
            else: toks.append(text[i]); i += 1
        return toks
    # Character readings for words not present in the base dict.
    char_rd = {}
    char_path = os.path.join(root, '_data_src', 'char_pinyin.txt')
    if os.path.exists(char_path):
        for ln in io.open(char_path, encoding='utf-8'):
            if not ln.startswith('U+'): continue
            head, _, rest = ln.partition(':'); py, _, _ = rest.partition('#')
            try: ch = chr(int(head[2:], 16))
            except ValueError: continue
            rs = []
            for r in py.split(','):
                r = r.strip().lower().replace(' ', '')
                if r and re.fullmatch(r'[a-z]+', r) and r not in rs: rs.append(r)
            if rs: char_rd[ch] = rs
    name_stop = {'汤姆','玛丽','玛莉','萨米','约翰','麦可','麦克','迈克','彼得','大卫','保罗','安娜','丽莎','杰克','凯特','珍妮','南希','鲍勃','托尼','史蒂夫','罗伯特','威廉','詹姆士','詹姆斯','玛丽亚','伊丽莎白','汤姆森','汤姆士'}
    def pinyin_of(phrase):
        toks = fmm(phrase); out = []
        for t in toks:
            if t in word_py: out.append(word_py[t][0])
            elif len(t) == 1 and t in char_rd: out.append(char_rd[t][0])
            else: return None
        return ''.join(out) if all(out) else None
    opener = (lambda p: bz2.open(p, 'rt', encoding='utf-8')) if args.corpus.lower().endswith('.bz2') else (lambda p: io.open(p, encoding='utf-8'))
    cnt = collections.Counter()
    with opener(args.corpus) as f:
        for ln in f:
            parts = ln.rstrip('\n').split('\t')
            if len(parts) < 3: continue
            s = zhconv.convert(parts[2].strip(), 'zh-cn')
            if re.search(r'[A-Za-z0-9]', s): continue
            s = ''.join(ch for ch in s if '\u4e00' <= ch <= '\u9fff')
            if len(s) < 2: continue
            toks = fmm(s)
            for n in (2, 3):
                for i in range(len(toks) - n + 1):
                    gram = toks[i:i+n]
                    if not all(han.match(t) for t in gram): continue
                    phrase = ''.join(gram)
                    if 2 <= len(phrase) <= 8 and not any(x in phrase for x in name_stop):
                        cnt[(phrase, n)] += 1
    selected = []
    for n, quota, threshold in ((2, 2200, 20), (3, 1200, 5)):
        rows = [(c, p) for (p, nn), c in cnt.items() if nn == n and c >= threshold]
        rows.sort(key=lambda x: (-x[0], x[1]))
        selected += [(p, n, c) for c, p in rows[:quota]]
    out_rows = []; seen = set()
    for phrase, n, c in selected:
        py = pinyin_of(phrase)
        if not py or not re.fullmatch(r'[a-z]+', py): continue
        if (py, phrase) in seen: continue
        seen.add((py, phrase))
        wt = min(25000, max(900, c * 45)) if n == 2 else min(18000, max(500, c * 55))
        out_rows.append((py, phrase, wt))
    out_rows.sort(key=lambda x: (x[0], -x[2], x[1]))
    out_path = os.path.join(root, args.out) if not os.path.isabs(args.out) else args.out
    with io.open(out_path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Common everyday phrases extracted from Tatoeba Mandarin sentences (CC BY 2.0 FR).\n')
        f.write('# Source: https://downloads.tatoeba.org/exports/per_language/cmn/cmn_sentences.tsv.bz2\n')
        for py, phrase, wt in out_rows:
            f.write('%s\t%s\t%d\n' % (py, phrase, wt))
    print('wrote', len(out_rows), 'phrases to', out_path)
if __name__ == '__main__':
    main()