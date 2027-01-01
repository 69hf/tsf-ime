#pragma once
#include "ime_common.h"

// Prompt / persona: the model must finish the USER's sentence in the user's voice, never answer as an assistant.
const wchar_t* ContinuationSystemPrompt();
std::wstring BuildUserPrompt(const std::wstring& context, const std::wstring& userContext);

// Proofreading (F8): fix likely homophone / typo errors in a short recent passage, no rewriting.
const wchar_t* ProofreadSystemPrompt();
std::wstring BuildProofreadPrompt(const std::wstring& text);
std::wstring CleanCorrection(const std::wstring& raw, const std::wstring& original, size_t maxChars);

// Trim/normalize a raw model reply into text that is safe to show as a suggestion.
std::wstring CleanSuggestion(const std::wstring& raw, const std::wstring& context, size_t maxChars);
