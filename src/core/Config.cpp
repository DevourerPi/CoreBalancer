#include "Config.h"
#include "Defaults.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cwctype>
#include <sstream>
#include <vector>

namespace cb {

namespace {

std::string_view Trim(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return sv;
}

std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string_view StripInlineComment(std::string_view sv) {
    for (size_t i = 0; i < sv.size(); ++i) {
        if ((sv[i] == ';' || sv[i] == '#') && (i == 0 || sv[i - 1] == ' ' || sv[i - 1] == '\t')) {
            return sv.substr(0, i);
        }
    }
    return sv;
}

bool TryParseBool(std::string_view val, bool& out) {
    std::string lower = ToLowerAscii(Trim(val));
    if (lower == "true" || lower == "1" || lower == "yes") {
        out = true;
        return true;
    }
    if (lower == "false" || lower == "0" || lower == "no") {
        out = false;
        return true;
    }
    return false;
}

bool TryParseInt(std::string_view val, int& out) {
    val = Trim(val);
    if (val.empty()) {
        return false;
    }
    int parsed = 0;
    const char* begin = val.data();
    const char* end = val.data() + val.size();
    auto [ptr, ec] = std::from_chars(begin, end, parsed, 10);
    if (ec != std::errc{} || ptr != end) {
        return false;
    }
    out = parsed;
    return true;
}

bool FileExistsW(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool ReadFileUtf8W(const std::wstring& path, std::string& out) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(hFile, &size) || size.QuadPart < 0 || size.QuadPart > 1024 * 1024) {
        CloseHandle(hFile);
        return false;
    }

    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD bytesRead = 0;
    bool ok = true;
    if (!out.empty()) {
        ok = ReadFile(hFile, out.data(), static_cast<DWORD>(out.size()), &bytesRead, nullptr) != FALSE;
        if (ok) {
            out.resize(bytesRead);
        }
    }
    CloseHandle(hFile);
    return ok;
}

bool WriteFileUtf8W(const std::wstring& path, std::string_view content) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                               CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    BOOL ok = WriteFile(hFile, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    CloseHandle(hFile);
    return ok != FALSE && written == content.size();
}

void EnsureDirectoryRecursiveW(const std::wstring& dir) {
    if (dir.empty()) {
        return;
    }
    DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return;
    }
    size_t pos = dir.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 0) {
        EnsureDirectoryRecursiveW(dir.substr(0, pos));
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

} // namespace

Config MakeDefaultConfig() {
    Config cfg;
    cfg.mode = defaults::kMode;
    cfg.startDelaySec = defaults::kStartDelaySec;
    cfg.scanIntervalSec = defaults::kScanIntervalSec;
    cfg.enableLog = defaults::kEnableLog;
    cfg.unpinCore0 = defaults::kUnpinCore0;
    cfg.unpinAnySingleCore = defaults::kUnpinAnySingleCore;
    cfg.rebalanceIdealCore = defaults::kRebalanceIdealCore;
    cfg.corePreference = defaults::kCorePreference;
    cfg.avoidCore0 = defaults::kAvoidCore0;
    cfg.disableEcoQoS = defaults::kDisableEcoQoS;
    cfg.priorityLevel = defaults::kPriorityLevel;
    cfg.processInclude = defaults::kProcessInclude;
    cfg.processExclude = defaults::kProcessExclude;
    return cfg;
}

Config ParseIniText(std::string_view utf8Text) {
    Config cfg = MakeDefaultConfig();

    if (utf8Text.size() >= 3 &&
        static_cast<unsigned char>(utf8Text[0]) == 0xEF &&
        static_cast<unsigned char>(utf8Text[1]) == 0xBB &&
        static_cast<unsigned char>(utf8Text[2]) == 0xBF) {
        utf8Text.remove_prefix(3);
    }

    std::string currentSection;
    size_t pos = 0;
    while (pos < utf8Text.size()) {
        size_t nl = utf8Text.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
            ? utf8Text.substr(pos)
            : utf8Text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? utf8Text.size() : nl + 1;

        line = Trim(StripInlineComment(line));
        if (line.empty()) {
            continue;
        }

        if (line.front() == '[' && line.back() == ']') {
            currentSection = ToLowerAscii(Trim(line.substr(1, line.size() - 2)));
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }

        std::string key = ToLowerAscii(Trim(line.substr(0, eq)));
        std::string_view val = Trim(line.substr(eq + 1));

        if (currentSection == "general") {
            if (key == "mode") {
                int v = 0;
                if (TryParseInt(val, v)) {
                    cfg.mode = std::clamp(v, 0, 2);
                }
            } else if (key == "startdelaysec") {
                int v = 0;
                if (TryParseInt(val, v)) {
                    cfg.startDelaySec = std::clamp(v, 0, 300);
                }
            } else if (key == "scanintervalsec") {
                int v = 0;
                if (TryParseInt(val, v)) {
                    cfg.scanIntervalSec = std::clamp(v, 1, 60);
                }
            } else if (key == "enablelog") {
                bool b = false;
                if (TryParseBool(val, b)) {
                    cfg.enableLog = b;
                }
            }
        } else if (currentSection == "threadfix") {
            if (key == "unpincore0") {
                bool b = false;
                if (TryParseBool(val, b)) {
                    cfg.unpinCore0 = b;
                }
            } else if (key == "unpinanysinglecore") {
                bool b = false;
                if (TryParseBool(val, b)) {
                    cfg.unpinAnySingleCore = b;
                }
            } else if (key == "rebalanceidealcore") {
                bool b = false;
                if (TryParseBool(val, b)) {
                    cfg.rebalanceIdealCore = b;
                }
            }
        } else if (currentSection == "topology") {
            if (key == "corepreference") {
                int v = 0;
                if (TryParseInt(val, v)) {
                    cfg.corePreference = std::clamp(v, 0, 2);
                }
            } else if (key == "avoidcore0") {
                bool b = false;
                if (TryParseBool(val, b)) {
                    cfg.avoidCore0 = b;
                }
            }
        } else if (currentSection == "process") {
            if (key == "disableecoqos") {
                bool b = false;
                if (TryParseBool(val, b)) {
                    cfg.disableEcoQoS = b;
                }
            } else if (key == "prioritylevel") {
                int v = 0;
                if (TryParseInt(val, v)) {
                    cfg.priorityLevel = std::clamp(v, 0, 2);
                }
            } else if (key == "processinclude") {
                cfg.processInclude = std::string(val);
            } else if (key == "processexclude") {
                cfg.processExclude = std::string(val);
            }
        }
    }

    return cfg;
}

std::string GenerateDefaultIniTemplate() {
    auto bstr = [](bool b) { return b ? "true" : "false"; };
    std::ostringstream oss;
    oss << "; =============================================================================\n"
        << "; " << CB_BRAND_A << " Configuration\n"
        << "; =============================================================================\n"
        << "; Switches : true / false\n"
        << "; Modes    : integer (see options above each setting)\n"
        << "; =============================================================================\n\n"
        << "[General]\n"
        << "; Operating mode:\n"
        << ";   0 = Disabled      (do nothing; proxy DLL still forwards calls)\n"
        << ";   1 = Observe only  (diagnose & write log, make NO changes)  [Default]\n"
        << ";   2 = Auto fix      (automatically rebalance problematic threads)\n"
        << "Mode = " << defaults::kMode << "\n\n"
        << "; Seconds to wait after launch before starting thread scans\n"
        << "StartDelaySec = " << defaults::kStartDelaySec << "\n\n"
        << "; Seconds between scans\n"
        << "ScanIntervalSec = " << defaults::kScanIntervalSec << "\n\n"
        << "; Write log to " << CB_BRAND_A << ".log\n"
        << "EnableLog = " << bstr(defaults::kEnableLog) << "\n\n\n"
        << "[ThreadFix]\n"
        << "; Unpin heavy threads hard-locked to Core 0\n"
        << "UnpinCore0 = " << bstr(defaults::kUnpinCore0) << "\n\n"
        << "; Also unpin heavy threads hard-locked to any single core (not just Core 0)\n"
        << "UnpinAnySingleCore = " << bstr(defaults::kUnpinAnySingleCore) << "\n\n"
        << "; Spread heavy threads' ideal processors off Core 0 and off shared physical cores\n"
        << "RebalanceIdealCore = " << bstr(defaults::kRebalanceIdealCore) << "\n\n\n"
        << "[Topology]\n"
        << "; Preferred core group via Windows CPU Sets (soft preference):\n"
        << ";   0 = System default  (no restriction)                       [Default]\n"
        << ";   1 = Prefer P-Cores  (Intel hybrid CPUs)\n"
        << ";   2 = Prefer V-Cache  (AMD X3D dual-CCD CPUs)\n"
        << "CorePreference = " << defaults::kCorePreference << "\n\n"
        << "; Also steer soft preference away from Core 0 (+ its SMT sibling)\n"
        << "AvoidCore0 = " << bstr(defaults::kAvoidCore0) << "\n\n\n"
        << "[Process]\n"
        << "; Disable Windows Efficiency Mode (EcoQoS) & background timer throttling\n"
        << "DisableEcoQoS = " << bstr(defaults::kDisableEcoQoS) << "\n\n"
        << "; Process priority applied once at startup (no Realtime, no watchdog):\n"
        << ";   0 = Unchanged                                              [Default]\n"
        << ";   1 = Above Normal\n"
        << ";   2 = High\n"
        << "PriorityLevel = " << defaults::kPriorityLevel << "\n\n"
        << "; Process name filters (semicolon-separated wildcards, e.g. game.exe;*shipping*)\n"
        << "; Leave ProcessInclude empty to target all processes not matching ProcessExclude\n"
        << "ProcessInclude = " << defaults::kProcessInclude << "\n"
        << "ProcessExclude = " << defaults::kProcessExclude << "\n";
    return oss.str();
}

bool WildcardMatch(std::wstring_view pattern, std::wstring_view text) {
    size_t p = 0;
    size_t t = 0;
    size_t starIdx = std::wstring_view::npos;
    size_t matchIdx = 0;

    while (t < text.size()) {
        if (p < pattern.size() &&
            (pattern[p] == L'?' || std::towlower(pattern[p]) == std::towlower(text[t]))) {
            ++p;
            ++t;
        } else if (p < pattern.size() && pattern[p] == L'*') {
            starIdx = p++;
            matchIdx = t;
        } else if (starIdx != std::wstring_view::npos) {
            p = starIdx + 1;
            t = ++matchIdx;
        } else {
            return false;
        }
    }

    while (p < pattern.size() && pattern[p] == L'*') {
        ++p;
    }
    return p == pattern.size();
}

static bool MatchesPatternList(std::string_view listUtf8, std::wstring_view exeName) {
    std::wstring listW = Utf8ToWide(listUtf8);
    size_t pos = 0;
    while (pos < listW.size()) {
        size_t semi = listW.find(L';', pos);
        std::wstring_view pat = (semi == std::wstring_view::npos)
            ? std::wstring_view(listW).substr(pos)
            : std::wstring_view(listW).substr(pos, semi - pos);
        pos = (semi == std::wstring_view::npos) ? listW.size() : semi + 1;

        while (!pat.empty() && (pat.front() == L' ' || pat.front() == L'\t')) pat.remove_prefix(1);
        while (!pat.empty() && (pat.back() == L' ' || pat.back() == L'\t')) pat.remove_suffix(1);
        if (!pat.empty() && WildcardMatch(pat, exeName)) {
            return true;
        }
    }
    return false;
}

bool ShouldManageProcess(const Config& cfg, std::wstring_view exeName) {
    if (!cfg.processExclude.empty() && MatchesPatternList(cfg.processExclude, exeName)) {
        return false;
    }
    if (!cfg.processInclude.empty()) {
        return MatchesPatternList(cfg.processInclude, exeName);
    }
    return true;
}

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

static std::wstring GetPathFromModule(HMODULE hMod) {
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        DWORD len = GetModuleFileNameW(hMod, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) {
            return {};
        }
        if (len < buf.size() - 1) {
            buf.resize(len);
            return buf;
        }
        buf.resize(buf.size() * 2);
    }
}

std::wstring GetModuleDirectoryW(HMODULE hMod) {
    std::wstring path = GetPathFromModule(hMod);
    size_t pos = path.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? path.substr(0, pos) : L"";
}

std::wstring GetExecutablePathW() {
    return GetPathFromModule(nullptr);
}

std::wstring GetExecutableNameW() {
    std::wstring path = GetExecutablePathW();
    size_t pos = path.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? path.substr(pos + 1) : path;
}

std::wstring GetExecutableStemW() {
    std::wstring name = GetExecutableNameW();
    size_t dot = name.find_last_of(L'.');
    return (dot != std::wstring::npos) ? name.substr(0, dot) : name;
}

std::wstring GetLocalAppDataDirW(std::wstring_view exeStem) {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    std::wstring base = (len > 0 && len < MAX_PATH) ? std::wstring(buf, len) : L".";
    std::wstring dir = base + L"\\" + CB_BRAND_W;
    if (!exeStem.empty()) {
        dir += L"\\";
        dir += exeStem;
    }
    EnsureDirectoryRecursiveW(dir);
    return dir;
}

ConfigLoadResult LoadOrCreateConfig(HMODULE hSelf) {
    ConfigLoadResult res;
    res.config = MakeDefaultConfig();

    const std::wstring iniName = std::wstring(CB_BRAND_W) + L".ini";
    const std::wstring modDir = GetModuleDirectoryW(hSelf);
    const std::wstring exeDir = GetModuleDirectoryW(nullptr);
    const std::wstring exeStem = GetExecutableStemW();

    std::vector<std::wstring> searchPaths;
    if (!modDir.empty()) {
        searchPaths.push_back(modDir + L"\\" + iniName);
    }
    if (!exeDir.empty() && exeDir != modDir) {
        searchPaths.push_back(exeDir + L"\\" + iniName);
    }
    const std::wstring appDataDir = GetLocalAppDataDirW(exeStem);
    searchPaths.push_back(appDataDir + L"\\" + iniName);

    for (const auto& candidate : searchPaths) {
        if (FileExistsW(candidate)) {
            std::string content;
            if (ReadFileUtf8W(candidate, content)) {
                res.config = ParseIniText(content);
                res.loadedPath = candidate;
                return res;
            }
        }
    }

    const std::string tmpl = GenerateDefaultIniTemplate();
    if (!modDir.empty()) {
        std::wstring modIni = modDir + L"\\" + iniName;
        if (WriteFileUtf8W(modIni, tmpl)) {
            res.loadedPath = modIni;
            res.generatedTemplate = true;
            return res;
        }
    }

    std::wstring fallbackIni = appDataDir + L"\\" + iniName;
    if (WriteFileUtf8W(fallbackIni, tmpl)) {
        res.loadedPath = fallbackIni;
        res.generatedTemplate = true;
    }
    return res;
}

} // namespace cb
