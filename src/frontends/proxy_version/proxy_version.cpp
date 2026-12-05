#include "Entry.h"
#include <Windows.h>
#include <string>

extern "C" FARPROC g_OrigFuncs[17];

namespace {

constexpr const char* kExportNames[17] = {
    "GetFileVersionInfoA",
    "GetFileVersionInfoByHandle",
    "GetFileVersionInfoExA",
    "GetFileVersionInfoExW",
    "GetFileVersionInfoSizeA",
    "GetFileVersionInfoSizeExA",
    "GetFileVersionInfoSizeExW",
    "GetFileVersionInfoSizeW",
    "GetFileVersionInfoW",
    "VerFindFileA",
    "VerFindFileW",
    "VerInstallFileA",
    "VerInstallFileW",
    "VerLanguageNameA",
    "VerLanguageNameW",
    "VerQueryValueA",
    "VerQueryValueW",
};

INIT_ONCE g_proxyInitOnce = INIT_ONCE_STATIC_INIT;

void WINAPI MissingExportAbort() {
    FatalAppExitW(1, L"CoreBalancer version.dll proxy: failed to resolve system export.");
}

BOOL CALLBACK LoadSystemVersionProc(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t sysDir[MAX_PATH]{};
    UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 16) {
        return FALSE;
    }

    std::wstring path(sysDir, len);
    path += L"\\version.dll";

    HMODULE hOrig = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    for (int i = 0; i < 17; ++i) {
        FARPROC fn = hOrig ? GetProcAddress(hOrig, kExportNames[i]) : nullptr;
        g_OrigFuncs[i] = fn ? fn : reinterpret_cast<FARPROC>(&MissingExportAbort);
    }
    return TRUE;
}

} // namespace

extern "C" {

FARPROC g_OrigFuncs[17] = {};

void __cdecl EnsureProxyLoaded() {
    InitOnceExecuteOnce(&g_proxyInitOnce, LoadSystemVersionProc, nullptr, nullptr);
}

#ifndef _WIN64
#define DEFINE_PROXY_THUNK(idx, name) \
__declspec(naked) void __cdecl ProxyStub_##name() { \
    __asm { cmp dword ptr [g_OrigFuncs + idx * 4], 0 } \
    __asm { jnz short fast_##name } \
    __asm { pushfd } \
    __asm { pushad } \
    __asm { call EnsureProxyLoaded } \
    __asm { popad } \
    __asm { popfd } \
    fast_##name: \
    __asm { jmp dword ptr [g_OrigFuncs + idx * 4] } \
}

DEFINE_PROXY_THUNK(0, GetFileVersionInfoA)
DEFINE_PROXY_THUNK(1, GetFileVersionInfoByHandle)
DEFINE_PROXY_THUNK(2, GetFileVersionInfoExA)
DEFINE_PROXY_THUNK(3, GetFileVersionInfoExW)
DEFINE_PROXY_THUNK(4, GetFileVersionInfoSizeA)
DEFINE_PROXY_THUNK(5, GetFileVersionInfoSizeExA)
DEFINE_PROXY_THUNK(6, GetFileVersionInfoSizeExW)
DEFINE_PROXY_THUNK(7, GetFileVersionInfoSizeW)
DEFINE_PROXY_THUNK(8, GetFileVersionInfoW)
DEFINE_PROXY_THUNK(9, VerFindFileA)
DEFINE_PROXY_THUNK(10, VerFindFileW)
DEFINE_PROXY_THUNK(11, VerInstallFileA)
DEFINE_PROXY_THUNK(12, VerInstallFileW)
DEFINE_PROXY_THUNK(13, VerLanguageNameA)
DEFINE_PROXY_THUNK(14, VerLanguageNameW)
DEFINE_PROXY_THUNK(15, VerQueryValueA)
DEFINE_PROXY_THUNK(16, VerQueryValueW)
#endif

} // extern "C"

BOOL APIENTRY DllMain(HMODULE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        cb::StartOnce(hinstDLL, "version");
    }
    return TRUE;
}
