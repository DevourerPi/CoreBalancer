# CoreBalancer

[English Documentation (README.md)](README.md)

**CoreBalancer** 是一个轻量级的 Windows 游戏线程调度插件（支持 x64 与 x86）。它不会像旧版那样盲目重置整个进程的亲和性，而是定期观测高负载线程，只在检测到真实的 Core 0 瓶颈或理想处理器冲突时才进行最小化干预。

> [!CAUTION]
> **仅限单机 / 离线游戏使用**
> 切勿将未签名的 `.asi` 或代理 `.dll` 放入带有反作弊（EAC、BattlEye、Vanguard、nProtect 等）的联网游戏中，否则可能导致无法启动或账号封禁。

---

## 工作原理

1. **观测与诊断（`Mode = 1`，默认）**：
   - 自动探测 CPU 拓扑（Intel 大小核、SMT 超线程兄弟核、L3 缓存域 / AMD X3D V-Cache、WOW64 32 位掩码限制）。
   - 每隔 `ScanIntervalSec` 秒通过 `GetThreadTimes` 采样线程负载，检查高负载线程（单核占用率 `>= 30%`）。
   - 检测高负载线程是否被**硬绑定到 Core 0**，或其**理想处理器**是否落在 Core 0 / 与其他高负载线程挤在同一物理核上。
   - 自动跳过**引擎自管理的一对一绑核线程池**（存在 `>= 3` 个线程分别绑定到不同单核）。
2. **精准修复（`Mode = 2`）**：
   - **解除绑核（Unpin）**：仅放开被硬锁在单核上的高负载线程，恢复到进程允许的核心范围。
   - **理想核重排（RebalanceIdealCore）**：将高负载线程的理想处理器移出 Core 0 及其 SMT 兄弟核，分散到不同物理核（优先 P 核或 V-Cache CCD）。
   - **引擎反抗保护**：若游戏引擎将同一线程连续改回 3 次，CoreBalancer 会自动放弃该线程，避免与引擎拉锯。
   - **可选拓扑与进程选项**：Windows CPU Sets 软偏好（优先 P 核 / 优先 V-Cache + 避开 Core 0）、禁用 EcoQoS、启动时一次性进程优先级（Above Normal / High，无 Watchdog，无 Realtime）。

---

## 安装方式

请根据游戏主程序架构选择 `x64` 或 `x86` 目录下的产物，每款游戏**只选一种**加载方式：

### 方式一：OptiScaler（`.asi`，使用 OptiScaler 时推荐）
1. 将 `CoreBalancer.asi` 放入 `<游戏exe目录>\plugins\`（或 `OptiScaler\plugins\`）。
   - 兼容 OptiScaler 的延迟加载命名：可重命名为 `CoreBalancer-loadlate.asi`，配置文件仍固定读取 `CoreBalancer.ini`。
2. 在 `OptiScaler.ini` 的 `[Plugins]` 段中开启：
   ```ini
   LoadAsiPlugins=true
   ```

### 方式二：Ultimate-ASI-Loader（`.asi`）
- 将 `CoreBalancer.asi` 放入 `<游戏exe目录>\scripts\` 或 `<游戏exe目录>\plugins\`（或与游戏 `.exe` 同目录）。
- 标准导出 `InitializeASI`，兼容 `DontLoadFromDllMain` 的各种设置。

### 方式三：独立 Proxy DLL（`version.dll` / `dinput8.dll`）
- 未安装 ASI 加载器时，将 `version.dll`（默认首选）复制到游戏主 `.exe` 所在目录即可。
- 若目录中已有其他 Mod 占用了 `version.dll`，改用 `dinput8.dll`。

---

## 推荐用法

1. **首次运行（观测模式）**：直接启动游戏，无需手动创建配置。默认以 **`Mode = 1`（仅观测）** 运行，并自动生成 `CoreBalancer.ini` 和 `CoreBalancer.log`（若游戏目录无写权限，自动回退到 `%LOCALAPPDATA%\CoreBalancer\<exe名>\`）。
2. **查看诊断结论**：进入 CPU 负载较高的场景游玩 1–2 分钟，打开 `CoreBalancer.log` 查看 `[Verdict]`。
3. **开启自动修复（`Mode = 2`）**：仅在日志提示检测到 Core 0 瓶颈时，将 `CoreBalancer.ini` 中的 `Mode = 1` 改为 `Mode = 2`。
4. **手动对比验证**：在同一固定场景下使用 PresentMon、CapFrameX 或 RTSS 对比 `Mode = 0` 与 `Mode = 2` 的 1% Low FPS 与 Core 0 占用。

---

## 配置说明（`CoreBalancer.ini`）

所有开关使用 `true` / `false`，所有模式使用整数（`0` / `1` / `2`）。

### `[General]`
| 配置项 | 默认值 | 说明 |
|---|---|---|
| `Mode` | `1` | `0` = 禁用（代理 DLL 仍正常转发），`1` = 仅观测记录日志，`2` = 自动修复 |
| `StartDelaySec` | `10` | 进程启动后等待多少秒开始扫描（`0`–`300`） |
| `ScanIntervalSec` | `2` | 线程扫描间隔秒数（`1`–`60`） |
| `EnableLog` | `true` | 是否写入 `CoreBalancer.log` |

### `[ThreadFix]`
| 配置项 | 默认值 | 说明 |
|---|---|---|
| `UnpinCore0` | `true` | 解除被硬绑定到 Core 0 的高负载线程 |
| `UnpinAnySingleCore` | `false` | 同时解除被硬绑定到任意单个核心的高负载线程 |
| `RebalanceIdealCore` | `true` | 将高负载线程的理想处理器移出 Core 0，并分散到不同物理核 |

### `[Topology]`
| 配置项 | 默认值 | 说明 |
|---|---|---|
| `CorePreference` | `0` | Windows CPU Sets 软偏好：`0` = 系统默认，`1` = 优先 P 核（Intel 大小核），`2` = 优先 V-Cache（AMD X3D 双 CCD） |
| `AvoidCore0` | `false` | 软偏好避开 Core 0 及其 SMT 兄弟核（剩余逻辑核不足 4 个时自动跳过） |

### `[Process]`
| 配置项 | 默认值 | 说明 |
|---|---|---|
| `DisableEcoQoS` | `false` | 禁用 Windows EcoQoS 能效限制（Win11+ 同时禁用后台定时器节流） |
| `PriorityLevel` | `0` | 启动时一次性设置进程优先级：`0` = 不修改，`1` = 高于正常（Above Normal），`2` = 高（High） |
| `ProcessInclude` | *(空)* | 分号分隔的进程通配符白名单（如 `game.exe;*shipping*`）；留空表示处理所有未被排除的进程 |
| `ProcessExclude` | `*launcher*;*crash*;*report*;*easyanticheat*;*battleye*;*setup*` | 分号分隔的进程通配符黑名单 |

---

## 从源码构建（MSVC + CMake）

需要 Visual Studio 2026（MSVC v145）、Windows 11 SDK 与 CMake 3.25+。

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

构建产物位于 `out\x64\` 与 `out\x86\`（包含 `CoreBalancer.asi`、`version.dll`、`dinput8.dll`、`FakeGame.exe`、`CoreBalancerTests.exe`）。
