#include "Entry.h"
#include <Windows.h>

namespace {
HMODULE g_hSelf = nullptr;
}

extern "C" void __cdecl InitializeASI() {
    cb::StartOnce(g_hSelf, "asi");
}

BOOL APIENTRY DllMain(HMODULE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        g_hSelf = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);
        cb::StartOnce(hinstDLL, "asi");
    }
    return TRUE;
}
