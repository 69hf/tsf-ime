#pragma once
#include "ime_common.h"

// Synchronous HTTP helpers (call from a worker thread, never the UI thread).
bool HttpPostJson(const std::wstring& url, const std::string& body, const std::wstring& extraHeaders,
                  int timeoutMs, std::string& response, std::wstring& error);
bool HttpGetJson(const std::wstring& url, const std::wstring& extraHeaders,
                 int timeoutMs, std::string& response, std::wstring& error);
