#pragma once
#include <Windows.h>
#include <string>
#include <string_view>

namespace cb {

class Log {
public:
    static bool Initialize(HMODULE hSelf);
    static void Write(std::string_view tag, std::string_view message);
    static const std::wstring& Path();
};

} // namespace cb
