#pragma once
#include "ime_common.h"

// Named-pipe IPC between the thin TSF shell (inside every app) and the resident engine process.
// A message is a list of UTF-8 fields. Wire format (little endian):
//   uint32 fieldCount, then for every field: uint32 byteLength + bytes.

struct IpcMessage {
    std::vector<std::string> fields;
    IpcMessage() = default;
    IpcMessage(std::initializer_list<std::string> f) : fields(f) {}
    explicit IpcMessage(const std::vector<std::string>& f) : fields(f) {}
};

// "v1" -> \\.\pipe\TsfIME.Engine.v1 (tests may use another instance name).
std::wstring IpcMakePipeName(const std::wstring& instance);

// Server side (engine, one thread per connection):
// PIPE_UNLIMITED_INSTANCES, byte stream. The pipe gets a Low mandatory label and a DACL that
// allows the current user's apps at any integrity level to connect (an engine started at
// Medium integrity must still be usable from a Low integrity app, and vice versa).
HANDLE IpcCreateServerPipe(const std::wstring& pipeName, std::wstring& error);
bool IpcWriteMessage(HANDLE pipe, const IpcMessage& msg);
bool IpcReadMessage(HANDLE pipe, IpcMessage& msg, DWORD timeoutMs);

// Client side: one request/response round trip on a fresh connection. timeoutMs bounds
// connect + write + read. sawServer is set when a pipe instance existed at all.
enum class IpcCallResult { Ok, NotConnected, Failed };
IpcCallResult IpcCallOnce(const std::wstring& pipeName, const IpcMessage& request, IpcMessage& response,
                          DWORD timeoutMs, std::wstring& error, bool& sawServer);
