#pragma once

namespace cb::defaults {

inline constexpr int kMode = 1; // 0 = Disabled, 1 = Observe, 2 = Auto
inline constexpr int kStartDelaySec = 10;
inline constexpr int kScanIntervalSec = 2;
inline constexpr bool kEnableLog = true;

inline constexpr bool kUnpinCore0 = true;
inline constexpr bool kUnpinAnySingleCore = false;
inline constexpr bool kRebalanceIdealCore = true;

inline constexpr int kCorePreference = 0; // 0 = System default, 1 = Prefer P-Cores, 2 = Prefer V-Cache
inline constexpr bool kAvoidCore0 = false;

inline constexpr bool kDisableEcoQoS = false;
inline constexpr int kPriorityLevel = 0; // 0 = Unchanged, 1 = Above Normal, 2 = High

inline constexpr const char* kProcessInclude = "";
inline constexpr const char* kProcessExclude = "*launcher*;*crash*;*report*;*easyanticheat*;*battleye*;*setup*";

} // namespace cb::defaults
