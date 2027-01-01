#include "completion.h"

std::wstring NormalizeOpenAiEndpoint(const std::wstring& endpoint) {
    const std::wstring trimmed = TrimWide(endpoint);
    if (trimmed.empty()) return trimmed;
    const size_t q = trimmed.find_first_of(L"?#");
    std::wstring base = (q == std::wstring::npos) ? trimmed : trimmed.substr(0, q);
    const std::wstring tail = (q == std::wstring::npos) ? std::wstring() : trimmed.substr(q);
    const size_t scheme = base.find(L"://");
    if (scheme == std::wstring::npos) return trimmed;
    while (!base.empty() && base.back() == L'/') base.pop_back();
    const size_t pathStart = base.find(L'/', scheme + 3);
    const std::wstring path = (pathStart == std::wstring::npos) ? std::wstring() : base.substr(pathStart);
    const std::wstring lowerPath = ToLowerAscii(path);
    static const std::wstring suffix = L"/chat/completions";
    if (lowerPath.size() >= suffix.size() && lowerPath.compare(lowerPath.size() - suffix.size(), suffix.size(), suffix) == 0) {
        return base + tail;
    }
    if (path.empty()) base += L"/v1";
    base += L"/chat/completions";
    return base + tail;
}

bool RequestContinuation(const AiConfig& cfg, const std::wstring& context, std::wstring& outSuggestion, std::wstring& error, const std::wstring& userContext) {
    outSuggestion.clear();
    std::string body;
    std::wstring url = cfg.endpoint;
    std::wstring headers;
    const std::wstring proto = ToLowerAscii(cfg.protocol);
    if (proto == L"ollama") {
        if (!cfg.apiKey.empty()) headers = L"Authorization: Bearer " + cfg.apiKey + L"\r\n";
        body = BuildOllamaRequestJson(cfg, context, userContext);
    } else if (proto == L"anthropic") {
        headers = L"x-api-key: " + cfg.apiKey + L"\r\nanthropic-version: 2023-06-01\r\n";
        body = BuildAnthropicRequestJson(cfg, context, userContext);
    } else if (proto == L"gemini") {
        const size_t mp = url.find(L"{model}");
        if (mp != std::wstring::npos) url.replace(mp, 7, cfg.model);
        if (!cfg.apiKey.empty()) {
            url += (url.find(L'?') == std::wstring::npos) ? L"?" : L"&";
            url += L"key=" + cfg.apiKey;
        }
        body = BuildGeminiRequestJson(cfg, context, userContext);
    } else {
        // OpenAI-compatible: tolerate a bare base URL typed in the settings window.
        url = NormalizeOpenAiEndpoint(url);
        if (!cfg.apiKey.empty()) headers = L"Authorization: Bearer " + cfg.apiKey + L"\r\n";
        body = BuildOpenAiRequestJson(cfg, context, userContext);
    }
    std::string response;
    if (!HttpPostJson(url, body, headers, cfg.timeoutMs, response, error)) return false;
    std::wstring content;
    bool parsed = false;
    if (proto == L"ollama") parsed = ExtractOllamaContent(response, content);
    else if (proto == L"anthropic") parsed = ExtractAnthropicContent(response, content);
    else if (proto == L"gemini") parsed = ExtractGeminiContent(response, content);
    else parsed = ExtractFirstChoiceContent(response, content);
    if (!parsed) {
        error = L"unexpected response json";
        return false;
    }
    outSuggestion = CleanSuggestion(content, context, (size_t)cfg.maxSuggestionChars);
    return true;
}

bool RequestCorrection(const AiConfig& cfg, const std::wstring& context, std::wstring& outCorrection, std::wstring& error) {
    outCorrection.clear();
    // Proofreading may need to echo the full passage. Default continuation limits (64 tokens) are
    // too small for an 80-character correction and can cause silent truncation.
    AiConfig effective = cfg;
    const int wantedTokens = (int)(context.size() * 2 + 32);
    if (effective.maxTokens < wantedTokens) effective.maxTokens = wantedTokens;
    if (effective.maxTokens > 256) effective.maxTokens = 256;
    std::string body;
    std::wstring url = cfg.endpoint;
    std::wstring headers;
    const std::wstring proto = ToLowerAscii(cfg.protocol);
    if (proto == L"ollama") {
        if (!cfg.apiKey.empty()) headers = L"Authorization: Bearer " + cfg.apiKey + L"\r\n";
        body = BuildOllamaProofreadJson(effective, context);
    } else if (proto == L"anthropic") {
        headers = L"x-api-key: " + cfg.apiKey + L"\r\nanthropic-version: 2023-06-01\r\n";
        body = BuildAnthropicProofreadJson(effective, context);
    } else if (proto == L"gemini") {
        const size_t mp = url.find(L"{model}");
        if (mp != std::wstring::npos) url.replace(mp, 7, cfg.model);
        if (!cfg.apiKey.empty()) {
            url += (url.find(L'?') == std::wstring::npos) ? L"?" : L"&";
            url += L"key=" + cfg.apiKey;
        }
        body = BuildGeminiProofreadJson(effective, context);
    } else {
        url = NormalizeOpenAiEndpoint(url);
        if (!cfg.apiKey.empty()) headers = L"Authorization: Bearer " + cfg.apiKey + L"\r\n";
        body = BuildOpenAiProofreadJson(effective, context);
    }
    std::string response;
    if (!HttpPostJson(url, body, headers, cfg.timeoutMs, response, error)) return false;
    std::wstring content;
    bool parsed = false;
    if (proto == L"ollama") parsed = ExtractOllamaContent(response, content);
    else if (proto == L"anthropic") parsed = ExtractAnthropicContent(response, content);
    else if (proto == L"gemini") parsed = ExtractGeminiContent(response, content);
    else parsed = ExtractFirstChoiceContent(response, content);
    if (!parsed) { error = L"unexpected response json"; return false; }
    const size_t maxChars = context.size() + 32;
    outCorrection = CleanCorrection(content, context, maxChars);
    return true;
}
