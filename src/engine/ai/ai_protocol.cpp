#include "ai_protocol.h"
#include "ai_prompt.h"
#include <cstring>
#include <cstdio>

namespace {
unsigned HexVal(char c) {
    if (c >= '0' && c <= '9') return (unsigned)(c - '0');
    if (c >= 'a' && c <= 'f') return (unsigned)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (unsigned)(c - 'A' + 10);
    return 0;
}

bool ParseUnicodeEscape(const std::string& s, size_t& i, unsigned& cp) {
    if (i + 4 > s.size()) return false;
    unsigned v = 0;
    for (int k = 0; k < 4; ++k) v = (v << 4) | HexVal(s[i + (size_t)k]);
    i += 4;
    cp = v;
    return true;
}

void AppendUtf8(std::string& out, unsigned cp) {
    if (cp <= 0x7F) out.push_back((char)cp);
    else if (cp <= 0x7FF) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

// s[i] must be '"'. Leaves i just past the closing quote.
bool ParseJsonString(const std::string& s, size_t& i, std::string& out) {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    out.clear();
    while (i < s.size()) {
        const unsigned char c = (unsigned char)s[i++];
        if (c == '"') return true;
        if (c == '\\') {
            if (i >= s.size()) return false;
            const char e = s[i++];
            switch (e) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                unsigned cp = 0;
                if (!ParseUnicodeEscape(s, i, cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                        size_t j = i + 2;
                        unsigned lo = 0;
                        if (ParseUnicodeEscape(s, j, lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            i = j;
                        }
                    }
                }
                AppendUtf8(out, cp);
                break;
            }
            default: out.push_back(e); break;
            }
        } else {
            out.push_back((char)c);
        }
    }
    return false;
}

void SkipWs(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
}

std::string JsonEscapeWide(const std::wstring& w) {
    const std::string u = WideToUtf8(w);
    std::string out;
    out.reserve(u.size() + 16);
    for (size_t k = 0; k < u.size(); ++k) {
        const unsigned char c = (unsigned char)u[k];
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8] = { 0 };
                snprintf(buf, sizeof(buf), "\\u%04x", (unsigned)c);
                out += buf;
            } else {
                out.push_back((char)c);
            }
        }
    }
    return out;
}

bool ExtractKeySequence(const std::string& s, std::initializer_list<const char*> keys, std::wstring& out) {
    out.clear();
    size_t pos = 0;
    for (const char* k : keys) {
        const size_t klen = strlen(k);
        size_t p = s.find(k, pos);
        bool found = false;
        // A key must be followed by ':' (skip matches inside string values like "type":"text").
        while (p != std::string::npos) {
            size_t q = p + klen;
            SkipWs(s, q);
            if (q < s.size() && s[q] == ':') {
                pos = q + 1;
                found = true;
                break;
            }
            p = s.find(k, p + 1);
        }
        if (!found) return false;
    }
    SkipWs(s, pos);
    if (s.compare(pos, 4, "null") == 0) return true;
    std::string utf8;
    if (!ParseJsonString(s, pos, utf8)) return false;
    out = Utf8ToWide(utf8);
    return true;
}

} // namespace

std::string BuildOpenAiRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext) {
    const std::wstring sys = ContinuationSystemPrompt();
    const std::wstring user = BuildUserPrompt(context, userContext);
    std::string out;
    out += "{\"model\":\"" + JsonEscapeWide(cfg.model) + "\"";
    out += ",\"messages\":[{\"role\":\"system\",\"content\":\"" + JsonEscapeWide(sys) + "\"}";
    out += ",{\"role\":\"user\",\"content\":\"" + JsonEscapeWide(user) + "\"}],\"max_tokens\":";
    out += std::to_string(cfg.maxTokens);
    out += ",\"temperature\":0.2,\"stream\":false}";
    return out;
}

std::string BuildOllamaRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext) {
    const std::wstring sys = ContinuationSystemPrompt();
    const std::wstring user = BuildUserPrompt(context, userContext);
    std::string out;
    out += "{\"model\":\"" + JsonEscapeWide(cfg.model) + "\"";
    out += ",\"messages\":[{\"role\":\"system\",\"content\":\"" + JsonEscapeWide(sys) + "\"}";
    out += ",{\"role\":\"user\",\"content\":\"" + JsonEscapeWide(user) + "\"}],\"stream\":false";
    out += ",\"options\":{\"num_predict\":" + std::to_string(cfg.maxTokens) + ",\"temperature\":0.2}}";
    return out;
}

std::string BuildAnthropicRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext) {
    const std::wstring sys = ContinuationSystemPrompt();
    const std::wstring user = BuildUserPrompt(context, userContext);
    std::string out;
    out += "{\"model\":\"" + JsonEscapeWide(cfg.model) + "\"";
    out += ",\"max_tokens\":" + std::to_string(cfg.maxTokens);
    out += ",\"temperature\":0.2,\"system\":\"" + JsonEscapeWide(sys) + "\"";
    out += ",\"messages\":[{\"role\":\"user\",\"content\":\"" + JsonEscapeWide(user) + "\"}]}";
    return out;
}

std::string BuildGeminiRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext) {
    const std::wstring sys = ContinuationSystemPrompt();
    const std::wstring user = BuildUserPrompt(context, userContext);
    std::string out;
    out += "{\"system_instruction\":{\"parts\":[{\"text\":\"" + JsonEscapeWide(sys) + "\"}]}";
    out += ",\"contents\":[{\"role\":\"user\",\"parts\":[{\"text\":\"" + JsonEscapeWide(user) + "\"}]}]";
    out += ",\"generationConfig\":{\"maxOutputTokens\":" + std::to_string(cfg.maxTokens) + ",\"temperature\":0.2}}";
    return out;
}


bool ExtractFirstChoiceContent(const std::string& responseJson, std::wstring& outContent) {
    return ExtractKeySequence(responseJson, { "\"choices\"", "\"message\"", "\"content\"" }, outContent);
}

bool ExtractOllamaContent(const std::string& responseJson, std::wstring& outContent) {
    return ExtractKeySequence(responseJson, { "\"message\"", "\"content\"" }, outContent);
}

bool ExtractAnthropicContent(const std::string& responseJson, std::wstring& outContent) {
    return ExtractKeySequence(responseJson, { "\"content\"", "\"text\"" }, outContent);
}

bool ExtractGeminiContent(const std::string& responseJson, std::wstring& outContent) {
    return ExtractKeySequence(responseJson, { "\"candidates\"", "\"parts\"", "\"text\"" }, outContent);
}


std::string BuildOpenAiProofreadJson(const AiConfig& cfg, const std::wstring& text) {
    const std::wstring sys = ProofreadSystemPrompt();
    const std::wstring user = BuildProofreadPrompt(text);
    std::string out;
    out += "{\"model\":\"" + JsonEscapeWide(cfg.model) + "\"";
    out += ",\"messages\":[{\"role\":\"system\",\"content\":\"" + JsonEscapeWide(sys) + "\"}";
    out += ",{\"role\":\"user\",\"content\":\"" + JsonEscapeWide(user) + "\"}],\"max_tokens\":";
    out += std::to_string(cfg.maxTokens);
    out += ",\"temperature\":0.1,\"stream\":false}";
    return out;
}
std::string BuildOllamaProofreadJson(const AiConfig& cfg, const std::wstring& text) {
    const std::wstring sys = ProofreadSystemPrompt();
    const std::wstring user = BuildProofreadPrompt(text);
    std::string out;
    out += "{\"model\":\"" + JsonEscapeWide(cfg.model) + "\"";
    out += ",\"messages\":[{\"role\":\"system\",\"content\":\"" + JsonEscapeWide(sys) + "\"}";
    out += ",{\"role\":\"user\",\"content\":\"" + JsonEscapeWide(user) + "\"}],\"stream\":false";
    out += ",\"options\":{\"num_predict\":" + std::to_string(cfg.maxTokens) + ",\"temperature\":0.1}}";
    return out;
}
std::string BuildAnthropicProofreadJson(const AiConfig& cfg, const std::wstring& text) {
    const std::wstring sys = ProofreadSystemPrompt();
    const std::wstring user = BuildProofreadPrompt(text);
    std::string out;
    out += "{\"model\":\"" + JsonEscapeWide(cfg.model) + "\"";
    out += ",\"max_tokens\":" + std::to_string(cfg.maxTokens);
    out += ",\"temperature\":0.1,\"system\":\"" + JsonEscapeWide(sys) + "\"";
    out += ",\"messages\":[{\"role\":\"user\",\"content\":\"" + JsonEscapeWide(user) + "\"}]}";
    return out;
}
std::string BuildGeminiProofreadJson(const AiConfig& cfg, const std::wstring& text) {
    const std::wstring sys = ProofreadSystemPrompt();
    const std::wstring user = BuildProofreadPrompt(text);
    std::string out;
    out += "{\"system_instruction\":{\"parts\":[{\"text\":\"" + JsonEscapeWide(sys) + "\"}]}";
    out += ",\"contents\":[{\"role\":\"user\",\"parts\":[{\"text\":\"" + JsonEscapeWide(user) + "\"}]}]";
    out += ",\"generationConfig\":{\"maxOutputTokens\":" + std::to_string(cfg.maxTokens) + ",\"temperature\":0.1}}";
    return out;
}
