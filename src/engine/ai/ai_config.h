#pragma once
#include "ime_common.h"

// Configuration for the optional AI continuation feature (build\config.ini next to the engine).
struct AiConfig {
    // Fail closed: a missing/unreadable config must never silently enable network AI requests.
    bool enabled = false;
    std::wstring protocol = L"openai"; // openai | ollama | anthropic | gemini
    std::wstring endpoint = L"http://127.0.0.1:11434/v1/chat/completions";
    std::wstring model = L"qwen2.5:1.5b-instruct";
    std::wstring apiKey;
    int timeoutMs = 2500;
    int idleMs = 700;
    int maxTokens = 64;
    int contextChars = 300;
    int maxSuggestionChars = 60;
    int uiFontPt = 16;
    bool debugLog = false;
    bool contextBufferOnly = false;
    // Show the typed letters as a candidate when they are not a complete pinyin word/syllable sequence
    // (e.g. hello -> hello), so English can be typed without leaving Chinese mode. Optional.
    bool englishCandidates = true;
    // Guess one-edit pinyin typos (zongguo -> 中国) when no complete candidate exists.
    bool typoCandidates = true;
    // Comma-separated external dictionary pack ids under build\dicts\ (e.g. "medical,it").
    // Empty = base dictionary only. Re-read per query; the engine hot-reloads packs.
    std::wstring dictPacks;
};

AiConfig LoadAiConfig(const std::wstring& path);
