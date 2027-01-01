#pragma once
#include "ai_config.h"

std::string BuildOpenAiRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext = L"");
std::string BuildOllamaRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext = L"");
std::string BuildAnthropicRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext = L"");
std::string BuildGeminiRequestJson(const AiConfig& cfg, const std::wstring& context, const std::wstring& userContext = L"");

// Proofreading variants (F8): same protocol wrappers, proofreading system prompt.
std::string BuildOpenAiProofreadJson(const AiConfig& cfg, const std::wstring& text);
std::string BuildOllamaProofreadJson(const AiConfig& cfg, const std::wstring& text);
std::string BuildAnthropicProofreadJson(const AiConfig& cfg, const std::wstring& text);
std::string BuildGeminiProofreadJson(const AiConfig& cfg, const std::wstring& text);

// Response parsers for the supported protocols.
bool ExtractFirstChoiceContent(const std::string& responseJson, std::wstring& outContent); // OpenAI-compatible
bool ExtractOllamaContent(const std::string& responseJson, std::wstring& outContent);
bool ExtractAnthropicContent(const std::string& responseJson, std::wstring& outContent);
bool ExtractGeminiContent(const std::string& responseJson, std::wstring& outContent);
