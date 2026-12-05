# CoreBalancer

[中文文档 (README_CN.md)](README_CN.md)

**CoreBalancer** is a lightweight, thread-level CPU scheduling plugin for Windows PC games (x64 & x86). Instead of blindly shaking process-wide affinity masks, it periodically observes heavy game threads and applies targeted fixes only when an actual Core 0 bottleneck or ideal-processor contention is detected.

> [!CAUTION]
> **Single-Player / Offline Games Only**
> Never drop unsigned `.asi` or proxy `.dll` files into online games protected by kernel-level or user-mode anti-cheat (Easy Anti-Cheat, BattlEye, Vanguard, nProtect, etc.). Doing so can trigger launch failures or account bans.

---

## How It Works

1. **Observe & Diagnose (`Mode = 1`, default)**:
   - Probes CPU topology (P/E-cores, SMT siblings, L3 cache domains / AMD X3D V-Cache, WOW64 32-bit mask limits).
   - Scans process threads every `ScanIntervalSec` seconds using `GetThreadTimes` and inspects heavy threads (`>= 30%` of one logical core).
   - Detects if a heavy thread is **hard-pinned to Core 0** or has its **ideal processor** on Core 0 / colliding with another heavy thread on the same physical core.
   - Automatically skips **engine-managed 1-to-1 worker pools** (`>= 3` threads pinned to distinct single cores).
2. **Targeted Fix (`Mode = 2`)**:
   - **Unpin**: Releases hard-pinned heavy threads back to the process's allowed cores.
   - **Ideal Core Rebalance**: Spreads heavy threads' ideal processors off Core 0 (and its SMT sibling) and across distinct physical cores (preferring P-cores / V-Cache CCD when applicable).
   - **Fight-Back Protection**: If the game engine reverts a thread 3 times, CoreBalancer backs off and abandons that thread.
   - **Optional Topology & Process Tuning**: Soft CPU Sets preference (`Prefer P-Cores` / `Prefer V-Cache` + `AvoidCore0`), EcoQoS disable, and one-shot process priority (`Above Normal` / `High`, no Watchdog, no Realtime).

---

## Installation

Match the architecture (`x64` or `x86`) to the game executable. Choose **only one** loading method per game:

### Option 1: OptiScaler (`.asi`, Recommended with OptiScaler)
1. Copy `CoreBalancer.asi` into `<GameExeDir>\plugins\` (or `OptiScaler\plugins\`).
   - Supports OptiScaler's late-loading naming convention: you may rename it to `CoreBalancer-loadlate.asi` — it will still read `CoreBalancer.ini`.
2. In `OptiScaler.ini` under `[Plugins]`, set:
   ```ini
   LoadAsiPlugins=true
   ```

### Option 2: Ultimate-ASI-Loader (`.asi`)
- Copy `CoreBalancer.asi` into `<GameExeDir>\scripts\` or `<GameExeDir>\plugins\` (or next to the game `.exe` depending on your UAL setup).
- Exports standard `InitializeASI` and is safe regardless of `DontLoadFromDllMain`.

### Option 3: Standalone Proxy DLL (`version.dll` / `dinput8.dll`)
- If you do not use an ASI loader, copy `version.dll` (default choice) into the same folder as the game `.exe`.
- If the game folder already has a `version.dll` mod, use `dinput8.dll` instead.

---

## Recommended Workflow

1. **First run (Observe)**: Launch the game without creating an INI file. CoreBalancer runs in **`Mode = 1` (Observe)** and generates `CoreBalancer.ini` (and `CoreBalancer.log`, falling back to `%LOCALAPPDATA%\CoreBalancer\<exe>\` if the game folder is read-only).
2. **Check verdict**: Play a CPU-heavy scene for 1–2 minutes, then open `CoreBalancer.log` and look for `[Verdict]`.
3. **Enable Auto fix (`Mode = 2`)**: Only if a Core 0 bottleneck is detected, change `Mode = 2` in `CoreBalancer.ini`.
4. **Verify manually**: Compare `Mode = 0` vs `Mode = 2` in the same repeatable scene using PresentMon, CapFrameX, or RTSS (focus on 1% Low FPS and Core 0 utilization).

---

## Configuration Reference (`CoreBalancer.ini`)

All switches use `true` / `false`; all modes use integers (`0` / `1` / `2`).

### `[General]`
| Key | Default | Description |
|---|---|---|
| `Mode` | `1` | `0` = Disabled (proxy still forwards), `1` = Observe only (log diagnostics, no changes), `2` = Auto fix |
| `StartDelaySec` | `10` | Seconds to wait after launch before scanning threads (`0`–`300`) |
| `ScanIntervalSec` | `2` | Seconds between thread scans (`1`–`60`) |
| `EnableLog` | `true` | Write diagnostics to `CoreBalancer.log` |

### `[ThreadFix]`
| Key | Default | Description |
|---|---|---|
| `UnpinCore0` | `true` | Unpin heavy threads hard-locked to Core 0 |
| `UnpinAnySingleCore` | `false` | Also unpin heavy threads hard-locked to any single core |
| `RebalanceIdealCore` | `true` | Spread heavy threads' ideal processors off Core 0 and off shared physical cores |

### `[Topology]`
| Key | Default | Description |
|---|---|---|
| `CorePreference` | `0` | Soft CPU Sets preference: `0` = System default, `1` = Prefer P-Cores (Intel hybrid), `2` = Prefer V-Cache (AMD X3D dual-CCD) |
| `AvoidCore0` | `false` | Steer soft CPU Sets preference away from Core 0 and its SMT sibling (skipped if fewer than 4 LPs remain) |

### `[Process]`
| Key | Default | Description |
|---|---|---|
| `DisableEcoQoS` | `false` | Disable Windows EcoQoS (`EXECUTION_SPEED`) and background timer throttling (`IGNORE_TIMER_RESOLUTION` on Win11+) |
| `PriorityLevel` | `0` | One-shot priority at startup: `0` = Unchanged, `1` = Above Normal, `2` = High |
| `ProcessInclude` | *(empty)* | Semicolon-separated wildcard whitelist (e.g. `game.exe;*shipping*`). Empty = target all non-excluded processes |
| `ProcessExclude` | `*launcher*;*crash*;*report*;*easyanticheat*;*battleye*;*setup*` | Semicolon-separated wildcard blacklist |

---

## Building from Source (MSVC + CMake)

Requires Visual Studio 2026 (MSVC v145) with Windows 11 SDK and CMake 3.25+.

```powershell
# x64
cmake --preset msvc-x64
cmake --build --preset msvc-x64-release
ctest --preset msvc-x64-release

# x86 (Win32)
cmake --preset msvc-x86
cmake --build --preset msvc-x86-release
ctest --preset msvc-x86-release
```

Outputs are written to `out\x64\` and `out\x86\` (`CoreBalancer.asi`, `version.dll`, `dinput8.dll`, `FakeGame.exe`, `CoreBalancerTests.exe`).
