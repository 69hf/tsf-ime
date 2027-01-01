#include "ai_config.h"
#include <fstream>
#include <iterator>

AiConfig LoadAiConfig(const std::wstring& path) {
    AiConfig cfg;
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return cfg;
    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::wstring text = Utf8ToWide(raw);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find(L'\n', pos);
        if (eol == std::wstring::npos) eol = text.size();
        std::wstring line = TrimWide(text.substr(pos, eol - pos));
        pos = eol + 1;
        if (line.empty() || line[0] == L'#' || line[0] == L';' || line[0] == L'[') continue;
        const size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        const std::wstring key = ToLowerAscii(TrimWide(line.substr(0, eq)));
        const std::wstring val = TrimWide(line.substr(eq + 1));
        auto toInt = [](const std::wstring& v, int def) {
            try { return std::stoi(v); } catch (...) { return def; }
        };
        auto isOn = [](const std::wstring& v) {
            return v == L"1" || ToLowerAscii(v) == L"true" || ToLowerAscii(v) == L"yes" || ToLowerAscii(v) == L"on";
        };
        if (key == L"ai_enabled") cfg.enabled = isOn(val);
        else if (key == L"ai_protocol" && !val.empty()) cfg.protocol = ToLowerAscii(val);
        else if (key == L"ai_endpoint" && !val.empty()) cfg.endpoint = val;
        else if (key == L"ai_model" && !val.empty()) cfg.model = val;
        else if (key == L"ai_api_key") cfg.apiKey = val;
        else if (key == L"ai_timeout_ms") cfg.timeoutMs = toInt(val, cfg.timeoutMs);
        else if (key == L"ai_idle_ms") cfg.idleMs = toInt(val, cfg.idleMs);
        else if (key == L"ai_max_tokens") cfg.maxTokens = toInt(val, cfg.maxTokens);
        else if (key == L"ai_context_chars") cfg.contextChars = toInt(val, cfg.contextChars);
        else if (key == L"ai_max_suggestion_chars") cfg.maxSuggestionChars = toInt(val, cfg.maxSuggestionChars);
        else if (key == L"ui_font_pt") cfg.uiFontPt = toInt(val, cfg.uiFontPt);
        else if (key == L"debug_log") cfg.debugLog = isOn(val);
        else if (key == L"ai_context_buffer_only") cfg.contextBufferOnly = isOn(val);
        else if (key == L"english_candidates") cfg.englishCandidates = isOn(val);
        else if (key == L"typo_candidates") cfg.typoCandidates = isOn(val);
        else if (key == L"dict_packs") cfg.dictPacks = val;
    }
    if (cfg.timeoutMs < 300) cfg.timeoutMs = 300;
    if (cfg.idleMs < 150) cfg.idleMs = 150;
    if (cfg.maxTokens < 4) cfg.maxTokens = 4;
    if (cfg.maxTokens > 256) cfg.maxTokens = 256;
    if (cfg.contextChars < 8) cfg.contextChars = 8;
    if (cfg.contextChars > 800) cfg.contextChars = 800;
    if (cfg.maxSuggestionChars < 4) cfg.maxSuggestionChars = 4;
    if (cfg.maxSuggestionChars > 200) cfg.maxSuggestionChars = 200;
    if (cfg.uiFontPt < 8) cfg.uiFontPt = 8;
    if (cfg.uiFontPt > 48) cfg.uiFontPt = 48;
    return cfg;
}
