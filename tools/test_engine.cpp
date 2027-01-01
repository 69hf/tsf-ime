#include "pinyin_engine.h"
#include <cstdio>
#include <string>
#include <vector>

HINSTANCE g_hInst = nullptr;

static void PrintUtf8(const std::wstring& s) {
    const std::string u = WideToUtf8(s);
    fwrite(u.data(), 1, u.size(), stdout);
}

static int g_failed = 0;
static int g_passed = 0;
static std::wstring g_report;

static void Check(bool ok, const std::wstring& name) {
    g_report += ok ? L"[PASS] " : L"[FAIL] ";
    g_report += name + L"\n";
    if (ok) ++g_passed; else ++g_failed;
}

static std::wstring PyOf(const std::vector<Candidate>& v, size_t i) {
    return i < v.size() ? v[i].word : std::wstring(L"<none>");
}

static int RunSelfTest(PinyinEngine& eng, const std::wstring& reportPath) {
    auto top = [&](const std::wstring& q) -> std::wstring {
        const auto v = eng.Query(q, 10);
        return v.empty() ? std::wstring() : v[0].word;
    };
    struct Case { const wchar_t* py; const wchar_t* expect; };
    static const Case cases[] = {
        { L"nihao", L"你好" }, { L"women", L"我们" }, { L"xihuan", L"喜欢" }, { L"zhongguo", L"中国" },
        { L"shijie", L"世界" }, { L"pengyou", L"朋友" }, { L"shouji", L"手机" }, { L"jintian", L"今天" },
        { L"mingtian", L"明天" }, { L"zenme", L"怎么" }, { L"shenme", L"什么" }, { L"weishenme", L"为什么" },
        { L"zenmeyang", L"怎么样" }, { L"keyi", L"可以" }, { L"xiexie", L"谢谢" }, { L"duibuqi", L"对不起" },
        { L"meiguanxi", L"没关系" }, { L"zhidao", L"知道" }, { L"juede", L"觉得" }, { L"wenti", L"问题" },
        { L"gongzuo", L"工作" }, { L"shenghuo", L"生活" }, { L"kaixin", L"开心" }, { L"xingfu", L"幸福" },
        { L"mafan", L"麻烦" }, { L"bangmang", L"帮忙" }, { L"yuding", L"预定" }, { L"fangan", L"方案" },
        { L"ma", L"吗" }, { L"de", L"的" }, { L"le", L"了" }, { L"ni", L"你" },
    };
    for (const Case& c : cases) {
        const std::wstring got = top(c.py);
        Check(got == c.expect, L"top(" + std::wstring(c.py) + L") = " + c.expect + L"  [got " + got + L"]");
    }

    // Partial commit: nihaoma -> 你好 consumes "nihao", leaves "ma".
    {
        const auto v = eng.Query(L"nihaoma", 20);
        bool found = false;
        for (const Candidate& c : v) {
            if (c.word == L"你好") { found = (c.consume == 5 && c.kind == 2); break; }
        }
        Check(found, L"nihaoma: 你好 consumes 5 letters (leaves ma)");
        Check(top(L"ma") == L"吗", L"remainder ma -> 吗");
    }
    // Incomplete word prefix: niha -> 你好 consumes the whole input.
    {
        const auto v = eng.Query(L"niha", 20);
        Check(!v.empty() && v[0].word == L"你好" && v[0].consume == 4 && v[0].kind == 1, L"niha -> 你好 (prefix of longer word, consumes all)");
    }
    // Obscure low-frequency prefix completions must not jump ahead of partial-commit candidates.
    {
        const auto v = eng.Query(L"nengbu", 10);
        bool obscure = false;
        for (const Candidate& c : v) if (c.word == L"能不称官") obscure = true;
        Check(!obscure && !v.empty() && v[0].word == L"能" && v[0].consume == 4 && v[0].kind == 2,
            L"nengbu -> 能 (partial commit) instead of obscure weight-3 completion");
        const auto vn = eng.Query(L"neng", 10);
        bool hasNengli = false, hasNenggou = false;
        for (const Candidate& c : vn) {
            if (c.word == L"能力" && c.kind == 1) hasNengli = true;
            if (c.word == L"能够" && c.kind == 1) hasNenggou = true;
        }
        Check(hasNengli && hasNenggou, L"neng still offers common prefix completions 能力/能够");
    }
    // Repeated same letters must not dead-end the candidate bar (BUG1: ss had no candidates and
    // Space then committed raw "ss" into the document).
    {
        const auto ss = eng.Query(L"ss", 20);
        bool hasSearch = false;
        for (const Candidate& c : ss) if (c.word == L"搜索") hasSearch = true;
        Check(!ss.empty() && ss[0].kind == 0 && ss[0].consume == 2, L"ss: abbreviation candidates consume both letters");
        Check(hasSearch, L"ss: includes 搜索 (简拼 shou-suo)");
        const auto dd = eng.Query(L"dd", 10);
        const auto zzz = eng.Query(L"zzzz", 10);
        Check(!dd.empty() && dd[0].consume == 2, L"dd: abbreviation candidates (e.g. 得到/等等/到底)");
        const auto zzzAbbr = eng.Query(L"zzzz", 10);
        Check(!zzzAbbr.empty() && zzzAbbr[0].kind == 0 && zzzAbbr[0].consume == 4, L"zzzz: abbreviation candidates (重中之重 etc.)");
        const auto qw = eng.Query(L"qwertyui", 10);
        Check(!qw.empty() && qw[0].word == L"qwertyui" && qw[0].kind == 3, L"qwertyui -> literal first (not a pinyin word)");
        bool qPrefix = false;
        for (const Candidate& c : qw) if (c.kind == 2 && c.consume == 1) qPrefix = true;
        Check(qPrefix, L"qwertyui: still offers prefix 'q' candidates after the literal");
        Check(top(L"nihaoma") == L"你好", L"nihaoma still 你好 (fallback does not disturb normal input)");
    }
    // English words can be typed in Chinese mode: the literal letters are a candidate.
    {
        const auto hello = eng.Query(L"hello", 20);
        Check(!hello.empty() && hello[0].word == L"hello" && hello[0].kind == 3 && hello[0].consume == 5, L"hello -> literal 'hello' first (no mode switch needed)");
        const auto mte = eng.Query(L"mte", 20);
        Check(!mte.empty() && mte[0].word == L"mte" && mte[0].kind == 3, L"mte -> literal 'mte' first (no 呣/唔 rare-char dead end)");
        const auto no = eng.Query(L"no", 20);
        Check(!no.empty() && no[0].word == L"no" && no[0].kind == 3, L"no -> literal 'no' first");
        const auto ni = eng.Query(L"ni", 15);
        Check(!ni.empty() && ni[0].word == L"你", L"ni -> 你 still first (literal does not disturb pinyin)");
        const auto neng = eng.Query(L"neng", 20);
        Check(!neng.empty() && neng[0].word == L"能", L"neng -> 能 still first");
        const auto xx = eng.Query(L"nihao", 20);
        Check(!xx.empty() && xx[0].word == L"你好", L"nihao -> 你好 still first");
        // The feature is optional: literalCandidates=false restores the old behaviour.
        const auto helloOff = eng.Query(L"hello", 20, false);
        bool anyLiteral = false;
        for (const Candidate& c : helloOff) if (c.kind == 3) anyLiteral = true;
        Check(!anyLiteral && (helloOff.empty() || helloOff[0].word != L"hello"), L"literal candidates off -> hello is not offered as literal");
        Check(eng.Query(L"vvvv", 10, false).empty(), L"literal candidates off -> vvvv has no candidates");
    }
    // Typo-tolerant pinyin fallback (one edit, optional, guarded English literals).
    {
        const auto t1 = eng.Query(L"zhognguo", 20);
        Check(!t1.empty() && t1[0].word == L"中国" && t1[0].kind == 4 && t1[0].consume == 8, L"typo zhognguo -> 中国 (kind 4)");
        const auto t2 = eng.Query(L"zongguo", 20);
        Check(!t2.empty() && t2[0].word == L"中国" && t2[0].kind == 4, L"typo zongguo -> 中国 (kind 4)");
        const auto t3 = eng.Query(L"zhonggup", 20);
        Check(!t3.empty() && t3[0].word == L"中国" && t3[0].kind == 4, L"typo zhonggup -> 中国 (kind 4)");
        const auto t4 = eng.Query(L"zhognguo", 20, true, false);
        Check(t4.empty() || t4[0].word != L"中国", L"typo candidates off -> zhognguo not corrected");
        const auto h = eng.Query(L"hello", 20);
        Check(!h.empty() && h[0].word == L"hello" && h[0].kind == 3, L"guarded English hello stays literal first");
        const auto nb = eng.Query(L"nengbu", 10);
        Check(!nb.empty() && nb[0].word == L"能" && nb[0].kind == 2, L"typo correction does not override nengbu -> 能");
    }
    // Empty / impossible inputs.
    Check(eng.Query(L"", 10).empty(), L"empty query -> no candidates");
    Check(!eng.Query(L"zzzz", 10).empty(), L"zzzz -> prefix fallback candidates (no silent raw commit on Space)");
    Check(!eng.Query(L"vvvv", 10).empty() && eng.Query(L"vvvv", 10)[0].word == L"vvvv" && eng.Query(L"vvvv", 10)[0].kind == 3, L"vvvv -> literal candidate (English passthrough)");
    // No duplicate words, sensible consume, kinds in non-decreasing order, maxCount respected.
    for (const wchar_t* q : { L"ni", L"n", L"nihao", L"nihaoma", L"women", L"xihuan", L"zhongguo", L"a" }) {
        const auto v = eng.Query(q, 15);
        bool dup = false;
        bool bounds = true;
        bool order = true;
        int lastKind = -1;
        for (size_t i = 0; i < v.size(); ++i) {
            for (size_t j = i + 1; j < v.size(); ++j) if (v[i].word == v[j].word) dup = true;
            if (v[i].consume < 1 || v[i].consume > (int)wcslen(q)) bounds = false;
            if (v[i].kind < lastKind) order = false;
            lastKind = v[i].kind;
        }
        Check(!dup && bounds && order && v.size() <= 15, std::wstring(L"invariants(") + q + L")");
    }
    // Sentence conversion (only when confident, and never displacing an exact whole-input word).
    Check(top(L"womenyiqiquchifan") == L"我们一起去吃饭", L"sentence( womenyiqiquchifan ) = 我们一起去吃饭");
    Check(top(L"woxihuanni") == L"我喜欢你", L"sentence( woxihuanni ) = 我喜欢你");
    Check(top(L"zhongguorenmin") == L"中国人民", L"sentence( zhongguorenmin ) = 中国人民");
    Check(top(L"nihaoma") == L"你好", L"nihaoma -> 你好 (7-unit 3-syllable input stays word-by-word)");
    Check(top(L"mingtian") == L"明天", L"exact word beats sentence( mingtian )");
    Check(top(L"nihao") == L"你好", L"exact word beats sentence( nihao )");
    Check(top(L"woshi") == L"我是", L"daily phrase: woshi -> 我是 (not 卧室)");
    Check(top(L"woyao") == L"我要", L"daily phrase: woyao -> 我要 (not typo candidates)");
    Check(top(L"haode") == L"好的", L"daily phrase: haode -> 好的");
    Check(top(L"zheshi") == L"这是", L"daily phrase: zheshi -> 这是");
    Check(top(L"zaiganma") == L"在干嘛", L"three-syllable sentence: zaiganma -> 在干嘛");
    Check(top(L"woshishui") == L"我是谁", L"three-syllable sentence: woshishui -> 我是谁");
    Check(top(L"shiyanhou") == L"实验后", L"three-syllable sentence: shiyanhou -> 实验后");
    Check(top(L"nihai") == L"你还", L"auto phrase exact match: nihai -> 你还");
    Check(top(L"nengbuneng") == L"能不能", L"auto phrase exact match: nengbuneng -> 能不能");
    // User dictionary: a learned word is persisted and becomes the top candidate for its pinyin.
    {
        std::wstring dir = reportPath;
        const size_t sl = dir.find_last_of(L"\\/");
        dir = sl == std::wstring::npos ? L"" : dir.substr(0, sl + 1);
        const std::wstring upath = dir + L"user_dict_selftest.tsv";
        DeleteFileW(upath.c_str());
        PinyinEngine e2;
        e2.LoadFromFile(dir + L"dict.tsv");
        e2.LoadUserDictionary(upath);
        const auto before = e2.Query(L"ayuan", 5);
        Check(before.empty() || before[0].word != L"阿远", L"userdict: 阿远 not top before learning");
        e2.LearnWord(L"ayuan", L"阿远");
        e2.LearnWord(L"ayuan", L"阿远");
        const auto after = e2.Query(L"ayuan", 5);
        Check(!after.empty() && after[0].word == L"阿远" && after[0].consume == 5, L"userdict: 阿远 top after learning (persisted)");
        Check(GetFileAttributesW(upath.c_str()) != INVALID_FILE_ATTRIBUTES, L"userdict: file written");
        // Ranking regression (screenshot: typing bu showed learned 不见/不行/不再 before 不):
        // learned longer-prefix words must not displace the exact built-in word for the typed pinyin.
        e2.LearnWord(L"bujian", L"不见");
        e2.LearnWord(L"buxing", L"不行");
        e2.LearnWord(L"buzai", L"不再");
        const auto bu = e2.Query(L"bu", 20);
        Check(!bu.empty() && bu[0].word == L"不" && bu[0].consume == 2, L"userdict: bu -> 不 is top (learned long words do not displace exact words)");
        bool learnedLongInFirstPage = false;
        for (size_t i = 0; i < bu.size() && i < 6; ++i) {
            if (bu[i].word == L"不见" || bu[i].word == L"不行" || bu[i].word == L"不再") learnedLongInFirstPage = true;
        }
        Check(!learnedLongInFirstPage, L"userdict: learned long-prefix words are not in the first 6 candidates for bu");
        const auto bujian = e2.Query(L"bujian", 20);
        Check(!bujian.empty() && bujian[0].word == L"不见", L"userdict: full pinyin bujian -> 不见 still tops");
        DeleteFileW(upath.c_str());
    }
    // Multi-reading single characters work for each reading.
    Check(!eng.Query(L"zhang", 5).empty(), L"zhang has candidates");
    Check(!eng.Query(L"chang", 5).empty(), L"chang has candidates");
    Check(!eng.Query(L"hang", 5).empty(), L"hang has candidates");

    // F8 correction range math: trailing whitespace stays outside the replaced passage and an
    // emoji cut at the 80-unit boundary never starts with a lone low surrogate.
    {
        const CorrectionEdit t = ComputeCorrectionEdit(L"我明天去核算检测 ");
        Check(t.ok && t.text == L"我明天去核算检测" && t.trailingWs == 1 && t.replaceBack == 9,
            L"correction span keeps trailing space outside replacement");
        const CorrectionEdit nl = ComputeCorrectionEdit(L" 我明天去核算检测\r\n");
        Check(nl.ok && nl.text == L"我明天去核算检测" && nl.trailingWs == 2 && nl.replaceBack == 10,
            L"correction span keeps trailing newline and drops leading whitespace");
        std::wstring emoji;
        for (int i = 0; i < 41; ++i) emoji += L"😀";
        emoji += L"A你好";
        const CorrectionEdit em = ComputeCorrectionEdit(emoji, 80);
        Check(em.ok && em.replaceBack == 81 && em.text.size() == 81 &&
            em.text[0] >= 0xD800 && em.text[0] <= 0xDBFF,
            L"correction span does not cut an emoji surrogate pair at the 80-unit boundary");
        Check(!ComputeCorrectionEdit(L"   \r\n\t").ok, L"correction span rejects whitespace-only text");
    }

    FILE* f = nullptr;
    _wfopen_s(&f, reportPath.c_str(), L"wb");
    if (f) {
        const std::string u = WideToUtf8(g_report);
        fwrite(u.data(), 1, u.size(), f);
        fclose(f);
    }
    return g_failed;
}

static std::wstring ExeDir() {
    wchar_t b[MAX_PATH] = { 0 };
    const DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH);
    std::wstring s(b, n);
    const size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"" : s.substr(0, p + 1);
}

int wmain(int argc, wchar_t** argv) {
    const std::wstring dir = ExeDir();
    std::wstring dictPath;
    if (argc >= 2 && wcscmp(argv[1], L"--selftest") != 0) dictPath = argv[1];
    else dictPath = dir + L"dict.tsv";

    PinyinEngine eng;
    if (!eng.LoadFromFile(dictPath)) {
        wprintf(L"failed to load dict: %s\n", dictPath.c_str());
        return 1;
    }
    if (argc == 1 || wcscmp(argv[1], L"--selftest") == 0) {
        const int failed = RunSelfTest(eng, dir + L"engine_selftest.txt");
        printf("selftest entries=%zu failed=%d\n", eng.EntryCount(), failed);
        return failed == 0 ? 0 : 1;
    }
    wprintf(L"entries: %zu\n", eng.EntryCount());
    for (int i = 2; i < argc; ++i) {
        const std::wstring q = argv[i];
        const auto cands = eng.Query(q, 20);
        PrintUtf8(L"[" + q + L"] ");
        for (const auto& c : cands) {
            PrintUtf8(c.word);
            PrintUtf8(L"(" + std::to_wstring(c.consume) + L"/" + std::to_wstring(c.kind) + L"/" + std::to_wstring(c.weight) + L") ");
        }
        PrintUtf8(L"\n");
    }
    return 0;
}
