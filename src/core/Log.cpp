#include "Log.h"
#include "Config.h"

#include <cstdio>

namespace cb {

namespace {

FILE* g_logFile = nullptr;
std::wstring g_logPath;

} // namespace

bool Log::Initialize(HMODULE hSelf) {
    if (g_logFile != nullptr) {
        return true;
    }

    const std::wstring logName = std::wstring(CB_BRAND_W) + L".log";
    const std::wstring modDir = GetModuleDirectoryW(hSelf);
    if (!modDir.empty()) {
        std::wstring candidate = modDir + L"\\" + logName;
        if (_wfopen_s(&g_logFile, candidate.c_str(), L"wb") == 0 && g_logFile != nullptr) {
            g_logPath = candidate;
            return true;
        }
    }

    std::wstring fallbackDir = GetLocalAppDataDirW(GetExecutableStemW());
    std::wstring fallback = fallbackDir + L"\\" + logName;
    if (_wfopen_s(&g_logFile, fallback.c_str(), L"wb") == 0 && g_logFile != nullptr) {
        g_logPath = fallback;
        return true;
    }

    g_logFile = nullptr;
    return false;
}

void Log::Write(std::string_view tag, std::string_view message) {
    if (g_logFile == nullptr) {
        return;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);

    char header[64];
    int headerLen = std::snprintf(
        header, sizeof(header),
        "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%.*s] ",
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        static_cast<int>(tag.size()), tag.data());

    if (headerLen > 0) {
        std::fwrite(header, 1, static_cast<size_t>(headerLen), g_logFile);
    }
    if (!message.empty()) {
        std::fwrite(message.data(), 1, message.size(), g_logFile);
    }
    std::fwrite("\n", 1, 1, g_logFile);
    std::fflush(g_logFile);
}

const std::wstring& Log::Path() {
    return g_logPath;
}

} // namespace cb
