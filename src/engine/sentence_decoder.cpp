#include "sentence_decoder.h"
#include "pinyin_engine.h"
#include <cmath>

std::wstring BuildSentenceCandidate(const PinyinEngine& engine, const std::wstring& input) {
    const int n = (int)input.size();
    if (n < 8) return std::wstring();
    std::vector<char> boundary((size_t)n + 1, 0);
    boundary[0] = 1;
    for (int i = 0; i < n; ++i) {
        if (!boundary[(size_t)i]) continue;
        for (int len = 1; len <= 6 && i + len <= n; ++len) {
            if (engine.IsSyllable(input.substr((size_t)i, (size_t)len))) boundary[(size_t)(i + len)] = 1;
        }
    }
    if (!boundary[(size_t)n]) return std::wstring();
    if (engine.TopEntryFor(input) != nullptr) return std::wstring(); // exact whole-input word wins

    // Minimum number of syllables that can cover the whole input. Three-syllable whole sentences
    // are allowed only when the pinyin is long enough (>= 8 units), so short inputs like nihaoma
    // keep their word-by-word candidates; the DP still rejects segmentations with >2 single chars.
    const int INF = 1 << 20;
    std::vector<int> minS((size_t)n + 1, INF);
    minS[0] = 0;
    for (int i = 1; i <= n; ++i) {
        for (int len = 1; len <= 6 && i - len >= 0; ++len) {
            if (minS[(size_t)(i - len)] >= INF) continue;
            if (engine.IsSyllable(input.substr((size_t)(i - len), (size_t)len))) {
                minS[(size_t)i] = (std::min)(minS[(size_t)i], minS[(size_t)(i - len)] + 1);
            }
        }
    }
    const int minSyl = minS[(size_t)n] >= INF ? 0 : minS[(size_t)n];
    if (minSyl < 3) return std::wstring();

    const double NEG = -1e18;
    std::vector<double> best((size_t)n + 1, NEG);
    std::vector<int> prevIdx((size_t)n + 1, -1);
    best[0] = 0.0;
    for (int i = 1; i <= n; ++i) {
        if (!boundary[(size_t)i]) continue;
        for (int j = i - 1; j >= 0 && i - j <= 12; --j) {
            if (best[(size_t)j] <= NEG / 2) continue;
            const std::wstring sub = input.substr((size_t)j, (size_t)(i - j));
            const DictEntry* de = engine.TopEntryFor(sub);
            if (!de) continue;
            double sc = best[(size_t)j] + std::log((double)de->weight + 1.0);
            if (de->word.size() == 1) sc -= 9.0;
            if (sc > best[(size_t)i]) {
                best[(size_t)i] = sc;
                prevIdx[(size_t)i] = j;
            }
        }
    }
    if (best[(size_t)n] <= NEG / 2) return std::wstring();
    std::vector<std::wstring> words;
    int pos = n;
    int singles = 0;
    while (pos > 0) {
        const int p = prevIdx[(size_t)pos];
        if (p < 0) return std::wstring();
        const DictEntry* de = engine.TopEntryFor(input.substr((size_t)p, (size_t)(pos - p)));
        if (!de) return std::wstring();
        if (de->word.size() == 1) ++singles;
        words.push_back(de->word);
        pos = p;
    }
    if (words.size() < 2 || singles > 2) return std::wstring();
    std::wstring sentence;
    for (auto it = words.rbegin(); it != words.rend(); ++it) sentence += *it;
    return sentence;
}
