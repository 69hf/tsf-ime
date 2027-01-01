// Offline tests for the AI completion module: prompt JSON, parsing, cleaning,
// and a live HTTP round-trip against a mock OpenAI-compatible server.
//   test_completion                 -> unit checks only
//   test_completion <endpoint-url>  -> also performs a real request
#include "completion.h"
#include "pinyin_engine.h"
#include <cstdio>
#include <string>

HINSTANCE g_hInst = nullptr;
const CLSID g_clsidTextService = { 0 };
const GUID g_guidProfile = { 0 };
const GUID g_guidDisplayAttrInput = { 0 };
const wchar_t* const kServiceDesc = L"TsfIME";

static int g_failed = 0;

static void Check(bool ok, const char* name) {
    printf("%s %s\n", ok ? "[PASS]" : "[FAIL]", name);
    if (!ok) ++g_failed;
}

int wmain(int argc, wchar_t** argv) {
    if (argc >= 4 && wcscmp(argv[1], L"--config") == 0) {
        AiConfig lc = LoadAiConfig(argv[2]);
        std::wstring ctx = argv[3];
        for (int i = 4; i < argc; ++i) { ctx += L" "; ctx += argv[i]; }
        std::wstring sug, err;
        std::wstring userCtx;
        {
            std::wstring cfgPath = argv[2];
            size_t slash = cfgPath.find_last_of(L"\\/");
            std::wstring dir = slash == std::wstring::npos ? std::wstring() : cfgPath.substr(0, slash + 1);
            FILE* cf = nullptr;
            if (_wfopen_s(&cf, (dir + L"context.txt").c_str(), L"rb") == 0 && cf) {
                fseek(cf, 0, SEEK_END); long len = ftell(cf); fseek(cf, 0, SEEK_SET);
                if (len > 0 && len <= 65536) { std::string raw((size_t)len, '\0'); if (fread(&raw[0], 1, (size_t)len, cf) == (size_t)len) userCtx = Utf8ToWide(raw); }
                fclose(cf);
            }
        }
        const bool ok = RequestContinuation(lc, ctx, sug, err, userCtx);
        std::wstring rep;
        rep += L"endpoint=" + lc.endpoint + L"\nmodel=" + lc.model + L"\ncontext=" + ctx + L"\nok=";
        rep += ok ? L"1" : L"0";
        rep += L"\nuserCtxLen=" + std::to_wstring(userCtx.size()) + L"\nsuggestion=" + sug + L"\nerror=" + err + L"\n";
        FILE* rf = nullptr;
        _wfopen_s(&rf, L"completion_real.txt", L"wb");
        if (rf) { const std::string u = WideToUtf8(rep); fwrite(u.data(), 1, u.size(), rf); fclose(rf); }
        printf("real_request ok=%d\n", ok ? 1 : 0);
        return ok ? 0 : 1;
    }
    // Build a request with tricky characters and verify the escaped JSON.
    AiConfig cfg;
    cfg.model = L"test-model";
    const std::string req = BuildOpenAiRequestJson(cfg, L"他说\"明天\"\\去\n北京");
    Check(req.find("\\\"明天\\\"") != std::string::npos, "json escapes quotes");
    Check(req.find("\\\\去") != std::string::npos, "json escapes backslash");
    Check(req.find("\\n北京") != std::string::npos, "json escapes newline");
    { FILE* rf = nullptr; _wfopen_s(&rf, L"completion_request.json", L"wb"); if (rf) { fwrite(req.data(), 1, req.size(), rf); fclose(rf); } }
    Check(req.find("\"},{\"role\":\"user\"") != std::string::npos, "system message object closed");

    std::wstring content;
    const std::string resp =
        "{\"id\":\"x\",\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"\\u4e0b\\u5348\\u53bb\\u516c\\u56ed\\u5427，\\\"好\\\"\"}}],\"usage\":{}}";
    Check(ExtractFirstChoiceContent(resp, content), "extract content");
    Check(content == L"下午去公园吧，\"好\"", "content unicode + ascii escapes");

    std::wstring empty;
    Check(ExtractFirstChoiceContent("{\"choices\":[{\"message\":{\"content\":null}}]}", empty) && empty.empty(), "content null -> empty");

    bool threw = false;
    try { ExtractFirstChoiceContent("not json", empty); } catch (...) { threw = true; }
    Check(!threw, "garbage input does not throw");

    Check(CleanSuggestion(L"  “，我们可以先测试一下。”\n", L"今天就到这里", 40) == L"，我们可以先测试一下。", "strip quotes + newline");
    Check(CleanSuggestion(L"续写：，我们去吃饭", L"中午了", 40) == L"，我们去吃饭", "strip label prefix");
    Check(CleanSuggestion(L"今天就到这里", L"今天就到这里", 40).empty(), "echo is rejected");
    Check(CleanSuggestion(L"一二三四五六七八九十", L"", 4) == L"一二三四", "truncate to max chars");

    Check(CleanCorrection(L"我明天去核酸检测", L"我明天去核算检测", 30) == L"我明天去核酸检测", "proofread fixes homophone");
    Check(CleanCorrection(L"修正：你好", L"你号", 20) == L"你好", "proofread strips label prefix");
    Check(CleanCorrection(L"今天天气不错", L"今天天气不错", 30).empty(), "proofread unchanged -> no suggestion");
    Check(CleanCorrection(L"一二三四五六七八九十", L"一", 5).empty(), "proofread runaway output rejected");
    Check(CleanCorrection(L"我明天去", L"我明天去核算检测", 30).empty(), "proofread truncated output rejected");
    Check(CleanCorrection(L"抱歉，我无法完成", L"我明天去核算检测", 30).empty(), "proofread refusal rejected");
    {
        AiConfig pc; pc.model = L"m";
        const std::string preq = BuildOpenAiProofreadJson(pc, L"我明天去核算检测");
        Check(preq.find("待校对文本") != std::string::npos && preq.find("校对") != std::string::npos, "proofread request carries proofread prompt");
    }
    Check(NormalizeOpenAiEndpoint(L"https://api.deepseek.com") == L"https://api.deepseek.com/v1/chat/completions", "openai base url -> /v1/chat/completions");
    Check(NormalizeOpenAiEndpoint(L"https://api.deepseek.com/v1") == L"https://api.deepseek.com/v1/chat/completions", "openai /v1 base -> /v1/chat/completions");
    Check(NormalizeOpenAiEndpoint(L"http://127.0.0.1:1234") == L"http://127.0.0.1:1234/v1/chat/completions", "lm studio base -> /v1/chat/completions");
    Check(NormalizeOpenAiEndpoint(L"http://localhost:1234/v1/chat/completions?x=1") == L"http://localhost:1234/v1/chat/completions?x=1", "full endpoint with query unchanged");
    {
        AiConfig c2; c2.model = L"m";
        const std::string oreq = BuildOllamaRequestJson(c2, L"x");
        Check(oreq.find("\"options\"") != std::string::npos && oreq.find("\"stream\":false") != std::string::npos, "ollama request json");
        const std::string areq = BuildAnthropicRequestJson(c2, L"x");
        Check(areq.find("\"system\"") != std::string::npos && areq.find("\"max_tokens\"") != std::string::npos, "anthropic request json");
        const std::string greq = BuildGeminiRequestJson(c2, L"x");
        Check(greq.find("system_instruction") != std::string::npos && greq.find("generationConfig") != std::string::npos, "gemini request json");
        std::wstring oc;
        Check(ExtractOllamaContent("{\"message\":{\"role\":\"assistant\",\"content\":\"好\"}}", oc) && oc == L"好", "ollama response parse");
        Check(ExtractAnthropicContent("{\"content\":[{\"type\":\"text\",\"text\":\"不错\"}]}", oc) && oc == L"不错", "anthropic response parse");
        Check(ExtractGeminiContent("{\"candidates\":[{\"content\":{\"parts\":[{\"text\":\"可以\"}]}}]}", oc) && oc == L"可以", "gemini response parse");
    }
    if (argc >= 2) {
        AiConfig live;
        live.endpoint = argv[1];
        live.timeoutMs = 3000;
        std::wstring suggestion, error;
        const bool ok = RequestContinuation(live, L"明天早上我", suggestion, error);
        const std::string s8 = WideToUtf8(suggestion);
        const std::string e8 = WideToUtf8(error);
        printf("live ok=%d suggestion=%s error=%s\n", ok ? 1 : 0, s8.c_str(), e8.c_str());
        Check(ok, "live request");
        Check(suggestion == L"，想先去学校把手续办了", "live suggestion matches mock");
        std::wstring correction, cerr;
        const bool cok = RequestCorrection(live, L"我明天去核算检测", correction, cerr);
        const std::string c8 = WideToUtf8(correction);
        printf("live proofread ok=%d correction=%s error=%s\n", cok ? 1 : 0, c8.c_str(), WideToUtf8(cerr).c_str());
        Check(cok && correction == L"我明天去核酸检测", "live proofread matches mock");    }
    printf("failed=%d\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
