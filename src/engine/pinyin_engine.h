#pragma once
#include "ime_common.h"
#include "candidate.h"
#include "user_dictionary.h"
#include <unordered_set>

struct DictEntry {
    std::wstring pinyin;
    std::wstring word;
    int weight = 0;
    // Auto-extracted phrases are exact-match/DP units only; they must not hijack partial pinyin
    // input or abbreviation candidates (e.g. niha should still offer 你好 before 你还).
    bool prefixable = true;
};

// Built-in dictionary + query logic. Sentence conversion lives in sentence_decoder,
// the personal dictionary lives in user_dictionary.
class PinyinEngine {
public:
    bool LoadFromFile(const std::wstring& path);
    bool LoadFromText(const std::wstring& text);
    std::vector<Candidate> Query(const std::wstring& input, size_t maxCount = 81, bool literalCandidates = true, bool typoCandidates = true);
    // Words that should keep the literal/English candidate first (e.g. hello, test) even though
    // they are one edit away from a valid pinyin. Loaded from data\english_guard.txt.
    void LoadTypoGuard(const std::wstring& path);
    void LoadUserDictionary(const std::wstring& path) { user_.Load(path); }
    bool LearnWord(const std::wstring& pinyin, const std::wstring& word) { return user_.Learn(pinyin, word); }
    size_t EntryCount() const { return entries_.size(); }
    bool IsSyllable(const std::wstring& s) const;
    // Highest-frequency dictionary entry whose pinyin is exactly py, or nullptr.
    const DictEntry* TopEntryFor(const std::wstring& py) const;
private:
    // Syllable-initial abbreviation index (简拼), built lazily the first time a query has no
    // full-pinyin candidates (e.g. ss/dd/zz...).
    void EnsureInitials();
    // Add one-edit pinyin corrections (insert/delete/adjacent substitution/transposition) at the
    // front of out when the input has no full match. kind 4 = typo-corrected (not learned).
    void AppendTypoCorrections(const std::wstring& input, size_t maxCount, std::vector<Candidate>& out) const;
    std::vector<DictEntry> entries_;
    std::vector<std::wstring> pinyins_;
    std::vector<std::pair<size_t, size_t>> ranges_;
    UserDictionary user_;
    std::unordered_map<std::wstring, std::vector<size_t>> initials_;
    bool initialsBuilt_ = false;
    std::unordered_set<std::wstring> englishGuard_;
};
