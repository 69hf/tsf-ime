#pragma once
#include "ime_common.h"

// Personal dictionary: build\user_dict.tsv (UTF-8, pinyin<TAB>word<TAB>weight).
// Every word the user commits is remembered (+2) and always outranks built-in candidates.
// The file is re-read whenever its modification time changes, so other writer processes
// (and manual edits) are picked up without restarting the engine.
class UserDictionary {
public:
    void Load(const std::wstring& path);
    void ReloadIfChanged(bool force = false);
    // Returns false (and changes nothing) for malformed pinyin / control characters / overlong words.
    bool Learn(const std::wstring& pinyin, const std::wstring& word);
    const std::vector<std::pair<std::wstring, int>>* Find(const std::wstring& pinyin) const;
    const std::unordered_map<std::wstring, std::vector<std::pair<std::wstring, int>>>& Entries() const { return entries_; }
private:
    std::wstring path_;
    long long stamp_ = -1;
    std::unordered_map<std::wstring, std::vector<std::pair<std::wstring, int>>> entries_;
};
