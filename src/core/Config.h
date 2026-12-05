#pragma once
#include <Windows.h>
#include <string>
#include <string_view>

namespace cb {

struct Config {
    int mode = 1;
    int startDelaySec = 10;
    int scanIntervalSec = 2;
    bool enableLog = true;

    bool unpinCore0 = true;
    bool unpinAnySingleCore = false;
    bool rebalanceIdealCore = true;

    int corePreference = 0;
    bool avoidCore0 = false;

    bool disableEcoQoS = false;
    int priorityLevel = 0;

    std::string processInclude;
    std::string processExclude;
};

struct ConfigLoadResult {
    Config config;
    std::wstring loadedPath;
    bool generatedTemplate = false;
};

Config MakeDefaultConfig();
Config ParseIniText(std::string_view utf8Text);
std::string GenerateDefaultIniTemplate();

bool WildcardMatch(std::wstring_view pattern, std::wstring_view text);
bool ShouldManageProcess(const Config& cfg, std::wstring_view exeName);

std::wstring Utf8ToWide(std::string_view utf8);
std::string WideToUtf8(std::wstring_view wide);

std::wstring GetModuleDirectoryW(HMODULE hMod);
std::wstring GetExecutablePathW();
std::wstring GetExecutableNameW();
std::wstring GetExecutableStemW();
std::wstring GetLocalAppDataDirW(std::wstring_view exeStem);

ConfigLoadResult LoadOrCreateConfig(HMODULE hSelf);

} // namespace cb
