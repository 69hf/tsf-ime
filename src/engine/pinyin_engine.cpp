#include "pinyin_engine.h"
#include "sentence_decoder.h"
#include <fstream>
#include <sstream>
#include <iterator>
#include <cwchar>

namespace {

std::unordered_set<std::wstring> BuildSyllableSet() {
    static const wchar_t* kList =
        L"a ai an ang ao ba bai ban bang bao bei ben beng bi bian biao bie bin bing bo bu "
        L"ca cai can cang cao ce cen ceng cha chai chan chang chao che chen cheng chi chong chou chu chua chuai chuan chuang chui chun chuo ci cong cou cu cuan cui cun cuo "
        L"da dai dan dang dao de dei den deng di dia dian diao die ding diu dong dou du duan dui dun duo "
        L"e ei en eng er fa fan fang fei fen feng fo fou fu "
        L"ga gai gan gang gao ge gei gen geng gong gou gu gua guai guan guang gui gun guo "
        L"ha hai han hang hao he hei hen heng hong hou hu hua huai huan huang hui hun huo "
        L"ji jia jian jiang jiao jie jin jing jiong jiu ju juan jue jun "
        L"ka kai kan kang kao ke ken keng kong kou ku kua kuai kuan kuang kui kun kuo "
        L"la lai lan lang lao le lei leng li lia lian liang liao lie lin ling liu lo long lou lu lv lue lve luan lue lun luo "
        L"ma mai man mang mao me mei men meng mi mian miao mie min ming miu mo mou mu "
        L"na nai nan nang nao ne nei nen neng ni nian niang niao nie nin ning niu nong nou nu nv nve nue nuan nuo "
        L"o ou pa pai pan pang pao pei pen peng pi pian piao pie pin ping po pou pu "
        L"qi qia qian qiang qiao qie qin qing qiong qiu qu quan que qun "
        L"ran rang rao re ren reng ri rong rou ru rua ruan rui run ruo "
        L"sa sai san sang sao se sen seng sha shai shan shang shao she shei shen sheng shi shou shu shua shuai shuan shuang shui shun shuo si song sou su suan sui sun suo "
        L"ta tai tan tang tao te teng ti tian tiao tie ting tong tou tu tuan tui tun tuo "
        L"wa wai wan wang wei wen weng wo wu "
        L"xi xia xian xiang xiao xie xin xing xiong xiu xu xuan xue xun "
        L"ya yan yang yao ye yi yin ying yo yong you yu yuan yue yun "
        L"za zai zan zang zao ze zei zen zeng zha zhai zhan zhang zhao zhe zhei zhen zheng zhi zhong zhou zhu zhua zhuai zhuan zhuang zhui zhun zhuo zi zong zou zu zuan zui zun zuo "
        L"m n ng hm hng eh";
    std::unordered_set<std::wstring> set;
    std::wstringstream ss(kList);
    std::wstring s;
    while (ss >> s) set.insert(s);
    return set;
}

// Built-in "prefix of a longer word" completions below this frequency are noise for a partial
// input (e.g. typing nengbu used to offer the weight-3 能不称官 ahead of the partial-commit 能).
constexpr int kMinPrefixCompletionWeight = 50;

const std::unordered_set<std::wstring>& Syllables() {
    static const std::unordered_set<std::wstring> set = BuildSyllableSet();
    return set;
}

} // namespace

bool PinyinEngine::IsSyllable(const std::wstring& s) const {
    return Syllables().find(s) != Syllables().end();
}

bool PinyinEngine::LoadFromFile(const std::wstring& path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return false;
    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (raw.empty()) return false;
    const bool ok = LoadFromText(Utf8ToWide(raw));
    if (ok) {
        const size_t slash = path.find_last_of(L"\\/");
        LoadTypoGuard(slash == std::wstring::npos ? L"english_guard.txt" : path.substr(0, slash + 1) + L"english_guard.txt");
    }
    return ok;
}

bool PinyinEngine::LoadFromText(const std::wstring& text) {
    entries_.clear(); pinyins_.clear(); ranges_.clear(); initials_.clear(); initialsBuilt_ = false;
    size_t pos = 0;
    const size_t n = text.size();
    if (n > 0 && text[0] == 0xFEFF) pos = 1;
    while (pos < n) {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos) eol = n;
        std::wstring line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty() || line[0] == L'#') continue;
        size_t t1 = line.find(L'\t');
        if (t1 == std::wstring::npos) continue;
        size_t t2 = line.find(L'\t', t1 + 1);
        size_t t3 = (t2 == std::wstring::npos) ? std::wstring::npos : line.find(L'\t', t2 + 1);
        std::wstring py = line.substr(0, t1);
        std::wstring word = line.substr(t1 + 1, (t2 == std::wstring::npos ? line.size() : t2) - t1 - 1);
        int weight = 1;
        if (t2 != std::wstring::npos) { try { weight = std::stoi(line.substr(t2 + 1, (t3 == std::wstring::npos ? line.size() : t3) - t2 - 1)); } catch (...) { weight = 1; } }
        bool prefixable = true;
        if (t3 != std::wstring::npos) {
            const std::wstring flag = TrimWide(line.substr(t3 + 1));
            if (flag == L"np" || flag == L"auto") prefixable = false;
        }
        py = ToLowerAscii(py);
        if (!IsLowerAsciiPinyin(py) || word.empty()) continue;
        entries_.push_back(DictEntry{ py, word, weight, prefixable });
    }
    std::sort(entries_.begin(), entries_.end(), [](const DictEntry& a, const DictEntry& b) {
        if (a.pinyin != b.pinyin) return a.pinyin < b.pinyin;
        if (a.weight != b.weight) return a.weight > b.weight;
        return a.word < b.word;
    });
    for (size_t i = 0; i < entries_.size();) {
        size_t j = i + 1;
        while (j < entries_.size() && entries_[j].pinyin == entries_[i].pinyin) ++j;
        pinyins_.push_back(entries_[i].pinyin);
        ranges_.emplace_back(i, j);
        i = j;
    }
    return !entries_.empty();
}


void PinyinEngine::LoadTypoGuard(const std::wstring& path) {
    englishGuard_.clear();
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return;
    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (raw.empty()) return;
    std::wstring text = Utf8ToWide(raw);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos) eol = text.size();
        std::wstring line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty() || line[0] == L'#') continue;
        englishGuard_.insert(ToLowerAscii(line));
    }
}

void PinyinEngine::AppendTypoCorrections(const std::wstring& input, size_t maxCount, std::vector<Candidate>& out) const {
    const int n = (int)input.size();
    if (n < 4 || n > 48) return;
    for (wchar_t c : input) if (c < L'a' || c > L'z') return;
    struct Hit { std::wstring word; int weight; int tier; };
    std::unordered_map<std::wstring, int> variants;
    auto put = [&variants, &input](const std::wstring& v, int tier) {
        if (v == input) return;
        auto it = variants.find(v);
        if (it == variants.end() || tier < it->second) variants[v] = tier;
    };
    static const wchar_t* rows[] = { L"qwertyuiop", L"asdfghjkl", L"zxcvbnm" };
    auto adjacent = [](wchar_t a, wchar_t b) {
        for (const wchar_t* row : rows) {
            const wchar_t* pa = wcschr(row, a);
            const wchar_t* pb = wcschr(row, b);
            if (pa && pb && (pa - pb == 1 || pb - pa == 1)) return true;
        }
        return false;
    };
    // One edit: missing key (insert), extra key (delete), wrong key (substitute; adjacent keys
    // rank higher), or swapped adjacent keys. Fuzzy syllables (zh/z, in/ing, ...) are just
    // insert/delete/substitute edits at the letter level.
    for (int i = 0; i <= n; ++i) {
        for (wchar_t c = L'a'; c <= L'z'; ++c) {
            std::wstring v = input;
            v.insert(v.begin() + i, c);
            put(v, 1);
        }
    }
    for (int i = 0; i < n; ++i) {
        std::wstring del = input.substr(0, (size_t)i) + input.substr((size_t)i + 1);
        put(del, 1);
        for (wchar_t c = L'a'; c <= L'z'; ++c) {
            if (c == input[(size_t)i]) continue;
            std::wstring v = input;
            v[(size_t)i] = c;
            put(v, adjacent(input[(size_t)i], c) ? 1 : 2);
        }
        if (i + 1 < n && input[(size_t)i] != input[(size_t)i + 1]) {
            std::wstring v = input;
            std::swap(v[(size_t)i], v[(size_t)i + 1]);
            put(v, 1);
        }
    }
    std::vector<Hit> hits;
    std::unordered_set<std::wstring> seen;
    for (const auto& kv : variants) {
        auto it = std::lower_bound(pinyins_.begin(), pinyins_.end(), kv.first);
        if (it == pinyins_.end() || *it != kv.first) continue;
        const auto& rg = ranges_[(size_t)(it - pinyins_.begin())];
        size_t take = 0;
        for (size_t k = rg.first; k < rg.second && take < 3; ++k, ++take) {
            const DictEntry& e = entries_[k];
            if (seen.count(e.word)) continue;
            seen.insert(e.word);
            hits.push_back(Hit{ e.word, e.weight, kv.second });
        }
    }
    if (hits.empty()) return;
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        if (a.tier != b.tier) return a.tier < b.tier;
        if (a.weight != b.weight) return a.weight > b.weight;
        return a.word < b.word;
    });
    const size_t limit = (std::min)((size_t)12, hits.size());
    std::vector<Candidate> prefix;
    prefix.reserve(limit);
    std::unordered_set<std::wstring> chosen;
    for (size_t i = 0; i < limit; ++i) {
        prefix.push_back(Candidate{ hits[i].word, n, hits[i].weight, 4 });
        chosen.insert(hits[i].word);
    }
    // A corrected word may already be present as a shorter-prefix fallback (e.g. zhongguo was
    // offered for the bogus prefix "zho" of zhognguo). Promote it to the full-input typo candidate
    // instead of skipping it as a duplicate or leaving two copies.
    out.erase(std::remove_if(out.begin(), out.end(), [&chosen](const Candidate& c) { return chosen.count(c.word) != 0; }), out.end());
    out.insert(out.begin(), prefix.begin(), prefix.end());
    if (out.size() > maxCount) out.resize(maxCount);
}
const DictEntry* PinyinEngine::TopEntryFor(const std::wstring& py) const {
    auto it = std::lower_bound(pinyins_.begin(), pinyins_.end(), py);
    if (it == pinyins_.end() || *it != py) return nullptr;
    return &entries_[ranges_[(size_t)(it - pinyins_.begin())].first];
}

void PinyinEngine::EnsureInitials() {
    if (initialsBuilt_) return;
    initialsBuilt_ = true;
    initials_.clear();
    // Cache per pinyin string: many entries share the same pinyin.
    std::unordered_map<std::wstring, std::wstring> cache;
    for (size_t idx = 0; idx < entries_.size(); ++idx) {
        const DictEntry& e = entries_[idx];
        if (!e.prefixable) continue;
        const size_t need = e.word.size();
        if (need < 2 || need > 8) continue;
        auto itC = cache.find(e.pinyin);
        std::wstring ini;
        if (itC != cache.end()) {
            ini = itC->second;
        } else {
            const int n = (int)e.pinyin.size();
            const int K = (int)need;
            std::vector<std::vector<char>> dp((size_t)K + 1, std::vector<char>((size_t)n + 1, 0));
            std::vector<std::vector<int>> prev((size_t)K + 1, std::vector<int>((size_t)n + 1, -1));
            dp[0][0] = 1;
            for (int k = 0; k < K; ++k) {
                for (int i = 0; i < n; ++i) {
                    if (!dp[(size_t)k][(size_t)i]) continue;
                    for (int len = 1; len <= 6 && i + len <= n; ++len) {
                        if (dp[(size_t)k + 1][(size_t)(i + len)]) continue;
                        if (IsSyllable(e.pinyin.substr((size_t)i, (size_t)len))) {
                            dp[(size_t)k + 1][(size_t)(i + len)] = 1;
                            prev[(size_t)k + 1][(size_t)(i + len)] = i;
                        }
                    }
                }
            }
            if (dp[(size_t)K][(size_t)n]) {
                std::vector<std::wstring> syls;
                int pos = n;
                bool ok = true;
                for (int k = K; k >= 1; --k) {
                    const int p = prev[(size_t)k][(size_t)pos];
                    if (p < 0) { ok = false; break; }
                    syls.emplace_back(e.pinyin.substr((size_t)p, (size_t)(pos - p)));
                    pos = p;
                }
                if (ok) {
                    for (auto it = syls.rbegin(); it != syls.rend(); ++it) ini.push_back((*it)[0]);
                }
            }
            cache.emplace(e.pinyin, ini);
        }
        if (!ini.empty()) initials_[ini].push_back(idx);
    }
    for (auto& kv : initials_) {
        std::sort(kv.second.begin(), kv.second.end(), [this](size_t a, size_t b) {
            if (entries_[a].weight != entries_[b].weight) return entries_[a].weight > entries_[b].weight;
            return entries_[a].word < entries_[b].word;
        });
    }
}

std::vector<Candidate> PinyinEngine::Query(const std::wstring& input, size_t maxCount, bool literalCandidates, bool typoCandidates) {
    std::vector<Candidate> out;
    user_.ReloadIfChanged();
    if (input.empty() || entries_.empty()) return out;
    const int n = (int)input.size();
    std::vector<char> boundary((size_t)n + 1, 0);
    boundary[0] = 1;
    for (int i = 0; i < n; ++i) {
        if (!boundary[(size_t)i]) continue;
        for (int len = 1; len <= 6 && i + len <= n; ++len) {
            if (IsSyllable(input.substr((size_t)i, (size_t)len))) boundary[(size_t)(i + len)] = 1;
        }
    }
    // 0) exact whole-input words from the user dictionary win over everything. Longer learned
    //    words (pinyin starts with the input) are added later, after built-in candidates.
    if (const auto* exactUser = user_.Find(input)) {
        for (const auto& pr : *exactUser) {
            if (out.size() >= maxCount) break;
            out.push_back(Candidate{ pr.first, n, 1000000 + pr.second, 0 });
        }
    }
    auto addWord = [&out](const DictEntry& e, int consume, int kind) {
        for (const Candidate& c : out) if (c.word == e.word) return;
        out.push_back(Candidate{ e.word, consume, e.weight, kind });
    };
    // 1) whole-sentence conversion (word-frequency DP, see sentence_decoder.cpp).
    if (out.size() < maxCount) {
        const std::wstring sentence = BuildSentenceCandidate(*this, input);
        if (!sentence.empty()) addWord(DictEntry{ input, sentence, 0 }, n, 0);
    }
    // 2) exact match of the whole input
    auto it = std::lower_bound(pinyins_.begin(), pinyins_.end(), input);
    if (it != pinyins_.end() && *it == input) {
        const auto& rg = ranges_[(size_t)(it - pinyins_.begin())];
        for (size_t k = rg.first; k < rg.second && out.size() < maxCount; ++k) addWord(entries_[k], n, 0);
    }
    // 3) words whose pinyin starts with the whole input (typed a prefix of a longer word)
    if (out.size() < maxCount) {
        std::vector<std::pair<int, size_t>> cands;
        auto it2 = std::lower_bound(pinyins_.begin(), pinyins_.end(), input);
        for (; it2 != pinyins_.end(); ++it2) {
            if (it2->compare(0, input.size(), input) != 0) break;
            if (it2->size() == input.size()) continue;
            const auto& rg = ranges_[(size_t)(it2 - pinyins_.begin())];
            for (size_t k = rg.first; k < rg.second; ++k) {
                if (!entries_[k].prefixable || entries_[k].weight < kMinPrefixCompletionWeight) continue;
                cands.emplace_back(entries_[k].weight, k);
            }
        }
        size_t remain = maxCount - out.size();
        if (cands.size() > remain) {
            std::partial_sort(cands.begin(), cands.begin() + (std::ptrdiff_t)remain, cands.end(),
                [](const std::pair<int, size_t>& a, const std::pair<int, size_t>& b) { return a.first > b.first; });
            cands.resize(remain);
        } else {
            std::sort(cands.begin(), cands.end(),
                [](const std::pair<int, size_t>& a, const std::pair<int, size_t>& b) { return a.first > b.first; });
        }
        for (const auto& p : cands) { if (out.size() >= maxCount) break; addWord(entries_[p.second], n, 1); }
    }
    // 4) longer words from the user dictionary (typed pinyin is a prefix of a learned word).
    //    Ranked AFTER built-in exact/prefix candidates so a learned long word can never displace
    //    the exact built-in word for the typed pinyin (e.g. bu -> 不, not 不见). Sorted by learned
    //    weight, and words already present from the built-in dictionary are skipped.
    if (out.size() < maxCount) {
        std::vector<std::pair<std::wstring, int>> learnedLong;
        for (const auto& kv : user_.Entries()) {
            if (kv.first.size() > input.size() && kv.first.compare(0, input.size(), input) == 0) {
                for (const auto& pr : kv.second) learnedLong.emplace_back(pr.first, pr.second);
            }
        }
        std::sort(learnedLong.begin(), learnedLong.end(),
            [](const std::pair<std::wstring, int>& a, const std::pair<std::wstring, int>& b) {
                if (a.second != b.second) return a.second > b.second;
                return a.first < b.first;
            });
        for (const auto& pr : learnedLong) {
            if (out.size() >= maxCount) break;
            bool dup = false;
            for (const Candidate& c : out) if (c.word == pr.first) { dup = true; break; }
            if (!dup) out.push_back(Candidate{ pr.first, n, 1000000 + pr.second, 1 });
        }
    }
    // 5) shorter prefixes that end on a syllable boundary; the rest of the input stays in composition
    for (int i = n - 1; i >= 1 && out.size() < maxCount; --i) {
        if (!boundary[(size_t)i]) continue;
        std::wstring prefix = input.substr(0, (size_t)i);
        if (const auto* prefixUser = user_.Find(prefix)) {
            for (const auto& pr : *prefixUser) {
                if (out.size() >= maxCount) break;
                out.push_back(Candidate{ pr.first, i, 1000000 + pr.second, 2 });
            }
        }
        auto it3 = std::lower_bound(pinyins_.begin(), pinyins_.end(), prefix);
        if (it3 != pinyins_.end() && *it3 == prefix) {
            const auto& rg = ranges_[(size_t)(it3 - pinyins_.begin())];
            size_t take = 0;
            for (size_t k = rg.first; k < rg.second && out.size() < maxCount && take < 12; ++k) {
                if (!entries_[k].prefixable) continue;
                addWord(entries_[k], i, 2);
                ++take;
            }
        }
    }
    // 6) No full-pinyin candidates at all (e.g. repeated same letters such as ss/dd/zz):
    //    fall back to syllable-initial abbreviation matching (简拼: ss -> 搜索/事实/...).
    if (out.empty()) {
        EnsureInitials();
        auto itI = initials_.find(input);
        if (itI != initials_.end()) {
            for (size_t idx : itI->second) {
                if (out.size() >= maxCount) break;
                const DictEntry& e = entries_[idx];
                out.push_back(Candidate{ e.word, n, e.weight, 0 });
            }
        }
    }
    // 7) Still nothing: fall back to the longest shorter prefix that has built-in candidates,
    //    so the candidate bar does not vanish and Space never commits raw letters by surprise.
    if (out.empty() && n >= 2) {
        for (int i = n - 1; i >= 1 && out.empty(); --i) {
            const std::wstring prefix = input.substr(0, (size_t)i);
            auto it3 = std::lower_bound(pinyins_.begin(), pinyins_.end(), prefix);
            std::vector<std::pair<int, size_t>> cands;
            for (; it3 != pinyins_.end(); ++it3) {
                if (it3->compare(0, prefix.size(), prefix) != 0) break;
                const auto& rg = ranges_[(size_t)(it3 - pinyins_.begin())];
                for (size_t k = rg.first; k < rg.second; ++k) {
                    if (!entries_[k].prefixable || entries_[k].weight < kMinPrefixCompletionWeight) continue;
                    cands.emplace_back(entries_[k].weight, k);
                }
            }
            if (cands.empty()) continue;
            const size_t remain = maxCount - out.size();
            if (cands.size() > remain) {
                std::partial_sort(cands.begin(), cands.begin() + (std::ptrdiff_t)remain, cands.end(),
                    [](const std::pair<int, size_t>& a, const std::pair<int, size_t>& b) { return a.first > b.first; });
                cands.resize(remain);
            } else {
                std::sort(cands.begin(), cands.end(),
                    [](const std::pair<int, size_t>& a, const std::pair<int, size_t>& b) { return a.first > b.first; });
            }
            for (const auto& pc : cands) { if (out.size() >= maxCount) break; addWord(entries_[pc.second], i, 2); }
        }
    }
    // Typo-tolerant fallback for hand slips (zhognguo -> zhongguo, zongguo -> zhongguo,
    // nihap -> nihao). Only runs when there is no complete exact/prefix candidate, and never for
    // guarded English words (hello/test) or short fragments (mte/no). The corrected candidates
    // go in front so the intended word is the first thing Space commits.
    if (typoCandidates && n >= 4 && n <= 48 && !englishGuard_.count(input)) {
        // Do not override a nearly-complete normal phrase such as nengbu -> 能 (consume 4 of 6).
        // Real typos leave only much shorter prefix candidates (zhognguo -> 中 at consume 3 of 8).
        bool hasGood = false;
        for (const Candidate& c : out) {
            // Any complete exact/prefix word wins, regardless of its frequency; for a partial
            // candidate require it to be close to complete and reasonably common (nengbu -> 能).
            if (c.consume == n && (c.kind == 0 || c.kind == 1)) { hasGood = true; break; }
            // Only let a near-complete partial candidate block typo correction when the whole
            // input is still a valid syllable sequence (nengbu); zhonggup (trailing p) is a slip.
            if (boundary[(size_t)n] && c.consume + 2 >= n && c.weight >= 500 && c.kind == 2) { hasGood = true; break; }
        }
        if (!hasGood) AppendTypoCorrections(input, maxCount, out);
    }
    // Literal typed letters as a candidate: English words can be typed without leaving Chinese mode
    // (hello -> hello). If the input is not a complete pinyin syllable sequence (hello/mte/qwertyui),
    // or is a very short 1-2 letter token with no full match (no/hi), the literal comes FIRST.
    // For normal pinyin input it is only a last-resort candidate at the end. kind 3 = literal;
    // the shell does not learn it into the user dictionary.
    if (literalCandidates) {
        const bool hasFullMatch = !out.empty() && out[0].kind == 0 && out[0].consume == n;
        Candidate literal;
        literal.word = input;
        literal.consume = n;
        literal.kind = 3;
        bool dup = false;
        for (const Candidate& c : out) if (c.word == literal.word) { dup = true; break; }
        if (!dup) {
            const bool weakFallback = out.empty() || out[0].weight < 50; // e.g. mte -> 呣(weight 4) only
            const bool hasTypoGuess = !out.empty() && out[0].kind == 4;
            // Short (<=3 letters) non-word tokens stay literal even when industry packs give a rare
            // homophone a large weight (e.g. mte -> 呣 with packs enabled).
            if (!hasFullMatch && !hasTypoGuess && (!boundary[(size_t)n] || n <= 3 || weakFallback)) {
                out.insert(out.begin(), literal);
                if (out.size() > maxCount) out.resize(maxCount);
            } else if (out.size() < maxCount) {
                out.push_back(literal);
            }
        }
    }
    return out;
}
