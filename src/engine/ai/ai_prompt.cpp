#include "ai_prompt.h"
#include <algorithm>

namespace {
const wchar_t* kSystemPrompt =
    L"你是用户正在使用的输入法里的“续写器官”：替用户把他/她正在打的这句话接着写下去，就像用户本人会打出的文字一样。\n"
    L"规则：\n"
    L"1. 用第一人称（或与上文一致的人称、身份）续写，保持和上文相同的语气、称呼和用词习惯；不要扮演客服或助手。\n"
    L"2. 即使上文是问句或请求（比如“能不能做个”），也要把用户这句话写完（比如“自动补全的输入法”），不要用“当然可以”“好的”“我来帮你”这类话去回答。\n"
    L"3. 只输出紧接在上文后面的那一小段文字，不要引号、不要解释、不要换行、不要重复已有内容。\n"
    L"4. 参考“用户背景”理解说话人的身份与话题，参考“已有内容”保持衔接自然。\n"
    L"5. 不确定就少写（几个字到一句话）；无法自然续写就输出空字符串。\n"
    L"示例（左为已有内容，右为你要输出的续写部分）：\n"
    L"能不能做个 → 自动补全的输入法\n"
    L"明天早上我 → 打算去图书馆复习\n"
    L"这个周末你有空吗，我想 → 约你一起去看电影\n"
    L"你觉得这个方案怎么样，我 → 个人觉得还可以再简化一点";

} // namespace

const wchar_t* ContinuationSystemPrompt() { return kSystemPrompt; }

std::wstring BuildUserPrompt(const std::wstring& context, const std::wstring& userContext) {
    std::wstring user;
    if (!userContext.empty()) {
        user += L"用户背景（关于用户本人/当前场景的备注，仅用于理解身份，不要直接输出）：\n";
        user += userContext;
        user += L"\n\n";
    }
    user += L"已有内容：\n" + context + L"\n续写：";
    return user;
}

std::wstring CleanSuggestion(const std::wstring& raw, const std::wstring& context, size_t maxChars) {
    std::wstring s = TrimWide(raw);
    if (s.empty()) return std::wstring();
    // Only the first line is used; continuation must stay on one line.
    const size_t nl = s.find_first_of(L"\r\n");
    if (nl != std::wstring::npos) s = TrimWide(s.substr(0, nl));
    auto stripQuotes = [](std::wstring& t) {
        while (t.size() >= 2) {
            const wchar_t a = t.front(), b = t.back();
            if ((a == L'"' && b == L'"') || (a == L'\'' && b == L'\'') || (a == (wchar_t)0x60 && b == (wchar_t)0x60) ||
                (a == 0x201C && b == 0x201D) || (a == 0x300C && b == 0x300D)) {
                t = TrimWide(t.substr(1, t.size() - 2));
            } else {
                break;
            }
        }
    };
    stripQuotes(s);
    if (s.empty()) return std::wstring();
    // Model echoed the context: not a continuation.
    if (!context.empty() && context.size() >= s.size() && context.compare(context.size() - s.size(), s.size(), s) == 0) {
        return std::wstring();
    }
    // Remove a leading "续写：" style label if the model ignored the instruction.
    for (const wchar_t* prefix : { L"续写：", L"续写:", L"回答：", L"回答:" }) {
        const size_t n = wcslen(prefix);
        if (s.size() > n && s.compare(0, n, prefix) == 0) {
            s = TrimWide(s.substr(n));
            break;
        }
    }
    stripQuotes(s);
    if (maxChars > 0 && s.size() > maxChars) s.resize(maxChars);
    s = TrimWide(s);
    return s;
}


namespace {
const wchar_t* kProofreadPrompt =
    L"你是输入法里的“同音字/错别字校对员”。用户会给你刚刚打的一小段文本，只找明显的输入错误：\n"
    L"1. 同音或近音字选错（例如 在/再、的/地/得、做/作、核算/核酸 等，必须结合上下文判断）；\n"
    L"2. 明显的错别字、漏字、多字。\n"
    L"规则：\n"
    L"· 只输出修正后的完整文本，不要解释、不要引号、不要“修正：”等标签，不要换行。\n"
    L"· 只改确实有把握的错误；不要润色、不要扩写、不要改变语气、不要改人名/数字/专有名词（除非明显错字）。\n"
    L"· 保持原长度和标点；没有发现明显错误时，原样输出待校对文本。\n"
    L"示例：\n"
    L"待校对文本：我明天去核算检测\n校对结果：我明天去核酸检测\n"
    L"待校对文本：这个方案在好不过了\n校对结果：这个方案再好不过了\n"
    L"待校对文本：今天天气不错\n校对结果：今天天气不错";
} // namespace

const wchar_t* ProofreadSystemPrompt() { return kProofreadPrompt; }

std::wstring BuildProofreadPrompt(const std::wstring& text) {
    return L"待校对文本：\n" + text + L"\n校对结果：";
}

std::wstring CleanCorrection(const std::wstring& raw, const std::wstring& original, size_t maxChars) {
    std::wstring s = TrimWide(raw);
    if (s.empty()) return std::wstring();
    const size_t nl = s.find_first_of(L"\r\n");
    if (nl != std::wstring::npos) s = TrimWide(s.substr(0, nl));
    auto stripQuotes = [](std::wstring& t) {
        while (t.size() >= 2) {
            const wchar_t a = t.front(), b = t.back();
            if ((a == L'\"' && b == L'\"') || (a == L'\'' && b == L'\'') || (a == (wchar_t)0x60 && b == (wchar_t)0x60) ||
                (a == 0x201C && b == 0x201D) || (a == 0x300C && b == 0x300D)) {
                t = TrimWide(t.substr(1, t.size() - 2));
            } else {
                break;
            }
        }
    };
    stripQuotes(s);
    for (const wchar_t* prefix : { L"校对结果：", L"校对结果:", L"修正：", L"修正:", L"纠正：", L"纠正:", L"结果：", L"结果:" }) {
        const size_t n = wcslen(prefix);
        if (s.size() > n && s.compare(0, n, prefix) == 0) { s = TrimWide(s.substr(n)); break; }
    }
    stripQuotes(s);
    if (s.empty()) return std::wstring();
    const std::wstring orig = TrimWide(original);
    if (orig.size() < 2 || s == orig) return std::wstring(); // no error found or unchanged
    // Reject a completely rewritten passage / runaway output: a correction should stay close to
    // the length of the text it replaces. A truncated response or a refusal is not a correction.
    if (maxChars > 0 && s.size() > maxChars) return std::wstring();
    if (s.size() + 2 < orig.size() || orig.size() + 2 < s.size()) return std::wstring();
    // Small Levenshtein bound (UTF-16 code units). This accepts a few homophone substitutes while
    // rejecting rewritten paragraphs, refusals and truncated completions.
    const size_t n = orig.size(), m = s.size();
    if (n > 256 || m > 256) return std::wstring();
    size_t prev[257], cur[257];
    for (size_t j = 0; j <= m; ++j) prev[j] = j;
    for (size_t i = 1; i <= n; ++i) {
        cur[0] = i;
        for (size_t j = 1; j <= m; ++j) {
            const size_t cost = (orig[i - 1] == s[j - 1]) ? 0 : 1;
            size_t v = prev[j] + 1;
            if (cur[j - 1] + 1 < v) v = cur[j - 1] + 1;
            if (prev[j - 1] + cost < v) v = prev[j - 1] + cost;
            cur[j] = v;
        }
        for (size_t j = 0; j <= m; ++j) prev[j] = cur[j];
    }
    const size_t allowed = (std::max)(size_t(2), orig.size() / 12);
    if (prev[m] > allowed) return std::wstring();
    return s;
}
