#include "user_dictionary.h"
#include <algorithm>
#include <fstream>
#include <iterator>

namespace {
constexpr int kMaxUserWeight = 1000000;
constexpr size_t kMaxUserPinyinLength = 128;
constexpr size_t kMaxUserWordLength = 64;

bool IsSafeUserWord(const std::wstring& word) {
    if (word.empty() || word.size() > kMaxUserWordLength) return false;
    for (wchar_t c : word) {
        if (c < 0x20 || c == 0x7F || c == 0x2028 || c == 0x2029) return false;
    }
    return true;
}
int ClampUserWeight(int w) { return w < 1 ? 1 : (w > kMaxUserWeight ? kMaxUserWeight : w); }

// Cross-process write lock shared with tools\WordEditor.ps1. Windows mutexes are recursive for
// the owning thread, so Learn -> ReloadIfChanged can re-enter safely. Readers (Query) take it too,
// which keeps engine appends and editor read-modify-write from interleaving.
class NamedMutexGuard {
public:
    explicit NamedMutexGuard(const wchar_t* name, DWORD timeoutMs = 2500) {
        h_ = CreateMutexW(nullptr, FALSE, name);
        if (!h_) return;
        const DWORD r = WaitForSingleObject(h_, timeoutMs);
        acquired_ = (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED);
    }
    ~NamedMutexGuard() {
        if (h_) { if (acquired_) ReleaseMutex(h_); CloseHandle(h_); }
    }
    bool acquired() const { return acquired_; }
    NamedMutexGuard(const NamedMutexGuard&) = delete;
    NamedMutexGuard& operator=(const NamedMutexGuard&) = delete;
private:
    HANDLE h_ = nullptr;
    bool acquired_ = false;
};
} // namespace

void UserDictionary::Load(const std::wstring& path) {
    path_ = path;
    ReloadIfChanged(true);
}

void UserDictionary::ReloadIfChanged(bool force) {
    if (path_.empty()) return;
    NamedMutexGuard lock(L"Local\\TsfIME.UserDictWrite");
    if (!lock.acquired()) return; // keep the previous entries and retry on the next call
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(path_.c_str(), GetFileExInfoStandard, &fad)) {
        if (force || stamp_ != -1) { entries_.clear(); stamp_ = -1; }
        return;
    }
    const long long stamp = ((long long)fad.ftLastWriteTime.dwHighDateTime << 32) | (unsigned long long)fad.ftLastWriteTime.dwLowDateTime;
    if (!force && stamp == stamp_) return;
    // Read/parse into a fresh map first; only swap and record the stamp once the read succeeded.
    // A transiently locked or partially written file must not wipe the learned words until its
    // mtime changes again (the previous code did exactly that).
    std::ifstream f(path_.c_str(), std::ios::binary);
    if (!f) return;
    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (f.bad()) return;
    std::wstring text = Utf8ToWide(raw);
    std::unordered_map<std::wstring, std::vector<std::pair<std::wstring, int>>> fresh;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos) eol = text.size();
        std::wstring line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty() || line[0] == L'#' || line[0] == L';') continue;
        size_t t1 = line.find(L'\t');
        if (t1 == std::wstring::npos) continue;
        size_t t2 = line.find(L'\t', t1 + 1);
        std::wstring py = ToLowerAscii(line.substr(0, t1));
        std::wstring word = line.substr(t1 + 1, (t2 == std::wstring::npos ? line.size() : t2) - t1 - 1);
        if (py.size() > kMaxUserPinyinLength || !IsLowerAsciiPinyin(py) || !IsSafeUserWord(word)) continue;
        int w = 1;
        if (t2 != std::wstring::npos) { try { w = std::stoi(line.substr(t2 + 1)); } catch (...) { w = 1; } }
        w = ClampUserWeight(w);
        auto& vec = fresh[py];
        bool found = false;
        for (auto& pr : vec) {
            if (pr.first == word) {
                pr.second = (pr.second > kMaxUserWeight - w) ? kMaxUserWeight : pr.second + w;
                found = true;
                break;
            }
        }
        if (!found) vec.emplace_back(word, w);
    }
    for (auto& kv : fresh) {
        std::sort(kv.second.begin(), kv.second.end(), [](const std::pair<std::wstring, int>& a, const std::pair<std::wstring, int>& b) { return a.second > b.second; });
    }
    entries_.swap(fresh);
    stamp_ = stamp;
}

bool UserDictionary::Learn(const std::wstring& pinyinIn, const std::wstring& word) {
    const std::wstring pinyin = ToLowerAscii(pinyinIn);
    if (pinyin.size() > kMaxUserPinyinLength || !IsLowerAsciiPinyin(pinyin) || !IsSafeUserWord(word)) return false;
    NamedMutexGuard lock(L"Local\\TsfIME.UserDictWrite");
    if (!lock.acquired()) return false;
    ReloadIfChanged(true);
    auto& vec = entries_[pinyin];
    bool found = false;
    for (auto& pr : vec) {
        if (pr.first == word) {
            pr.second = (pr.second > kMaxUserWeight - 2) ? kMaxUserWeight : pr.second + 2;
            found = true;
            break;
        }
    }
    if (!found) vec.emplace_back(word, 2);
    std::sort(vec.begin(), vec.end(), [](const std::pair<std::wstring, int>& a, const std::pair<std::wstring, int>& b) { return a.second > b.second; });
    if (path_.empty()) return true;
    // If the file was edited without a trailing newline, terminate the old last line first so the
    // appended entry cannot be glued onto it (which would corrupt both lines on the next reload).
    std::string line = WideToUtf8(pinyin + L"\t" + word + L"\t2\n");
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (GetFileAttributesExW(path_.c_str(), GetFileExInfoStandard, &fad) && (fad.nFileSizeHigh != 0 || fad.nFileSizeLow != 0)) {
        std::ifstream in(path_.c_str(), std::ios::binary);
        if (in) {
            char last = 0;
            in.seekg(-1, std::ios::end);
            if (in.get(last) && last != '\n') line = "\n" + line;
        }
    }
    std::ofstream f(path_.c_str(), std::ios::binary | std::ios::app);
    if (f) {
        f.write(line.data(), (std::streamsize)line.size());
        f.close();
    }
    // Keep the in-memory state in sync with the line we just appended (no double counting on reload).
    if (GetFileAttributesExW(path_.c_str(), GetFileExInfoStandard, &fad)) {
        stamp_ = ((long long)fad.ftLastWriteTime.dwHighDateTime << 32) | (unsigned long long)fad.ftLastWriteTime.dwLowDateTime;
    }
    return true;
}

const std::vector<std::pair<std::wstring, int>>* UserDictionary::Find(const std::wstring& pinyin) const {
    auto it = entries_.find(pinyin);
    return it == entries_.end() ? nullptr : &it->second;
}