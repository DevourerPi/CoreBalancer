#include "Entry.h"
#include <Windows.h>
#include <string>

extern "C" FARPROC g_OrigFuncs[6];

namespace {

constexpr const char* kExportNames[6] = {
    "DirectInput8Create",
    "DllCanUnloadNow",
    "DllGetClassObject",
    "DllRegisterServer",
    "DllUnregisterServer",
    "GetdfDIJoystick",
};

INIT_ONCE g_proxyInitOnce = INIT_ONCE_STATIC_INIT;

void WINAPI MissingExportAbort() {
    FatalAppExitW(1, L"CoreBalancer dinput8.dll proxy: failed to resolve system export.");
}

BOOL CALLBACK LoadSystemDinput8Proc(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t sysDir[MAX_PATH]{};
    UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 16) {
        return FALSE;
    }

    std::wstring path(sysDir, len);
    path += L"\\dinput8.dll";

    HMODULE hOrig = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    for (int i = 0; i < 6; ++i) {
        FARPROC fn = hOrig ? GetProcAddress(hOrig, kExportNames[i]) : nullptr;
        g_OrigFuncs[i] = fn ? fn : reinterpret_cast<FARPROC>(&MissingExportAbort);
    }
    return TRUE;
}

} // namespace

extern "C" {

FARPROC g_OrigFuncs[6] = {};

void __cdecl EnsureProxyLoaded() {
    InitOnceExecuteOnce(&g_proxyInitOnce, LoadSystemDinput8Proc, nullptr, nullptr);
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

DEFINE_PROXY_THUNK(0, DirectInput8Create)
DEFINE_PROXY_THUNK(1, DllCanUnloadNow)
DEFINE_PROXY_THUNK(2, DllGetClassObject)
DEFINE_PROXY_THUNK(3, DllRegisterServer)
DEFINE_PROXY_THUNK(4, DllUnregisterServer)
DEFINE_PROXY_THUNK(5, GetdfDIJoystick)
#endif

} // extern "C"

BOOL APIENTRY DllMain(HMODULE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        cb::StartOnce(hinstDLL, "dinput8");
    }
    return TRUE;
}
