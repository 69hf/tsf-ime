#pragma once
// Convenience umbrella header for the AI completion module.
#include "ai_config.h"
#include "ai_prompt.h"
#include "ai_protocol.h"
#include "http_client.h"

// Convenience for OpenAI-compatible services: accept a base URL (https://api.deepseek.com,
// https://api.deepseek.com/v1, http://127.0.0.1:1234) and turn it into .../chat/completions.
// A full endpoint URL (including /chat/completions) is returned unchanged.
std::wstring NormalizeOpenAiEndpoint(const std::wstring& endpoint);

// Build request -> HTTP -> parse, blocking (worker thread).
bool RequestContinuation(const AiConfig& cfg, const std::wstring& context, std::wstring& outSuggestion, std::wstring& error, const std::wstring& userContext = L"");
// F8 proofreading: returns the corrected short passage, or empty if nothing should change.
bool RequestCorrection(const AiConfig& cfg, const std::wstring& context, std::wstring& outCorrection, std::wstring& error);