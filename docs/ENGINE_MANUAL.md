# 引擎使用说明（弦界引擎 Stringra）

> **当前状态：M9（网络层）与 M10（发布工程化）代码与文档已交付。**
> 第 1–5、9–11 章按 M8 实现编写并已更新 M9/M10 差异；第 6–8 章为 M7 运行时说明；
> 第 12 章为网络（M9），第 13 章为发布与安装（M10）。所有自动可验证的步骤已在
> Linux 交叉校验中执行，Windows 真机项以【待 Windows 验证】标注。
> 标注【待 Windows 验证】的步骤尚未在你机器上实测（本次交付的自动校验在 Linux 沙箱完成），首次执行后请把结果回传，我据此修正文档与代码。
> 标注 `TODO(M_)` 的内容表示尚未实现，不得当作可用功能。

## 0. 文档约定

| 标记 | 含义 |
|---|---|
| 【待 Windows 验证】 | 命令/步骤已按代码与 CMake 配置编写，但尚未在 Windows 上实测 |
| 【已验证 M1-Linux】 | 已在 Linux 沙箱用 g++ 13 + SDL3 3.2 headless 验证（不等同于 Windows 验证） |
| `> 截图占位：docs/images/xxx.png` | 待补截图的位置与内容说明 |
| `TODO(M_)` | 尚未实现或尚未编写 |

读者分层：

- **使用者**：第 1–5、7–8 章（不需要读引擎源码）
- **逻辑模块开发者**：第 1–6 章
- **引擎贡献者**：全部 + `docs/02-architecture.md`

---

## 1. 环境要求与安装

### 1.1 操作系统与硬件

| 项 | 要求 |
|---|---|
| OS | Windows 10 22H2 / Windows 11 x64 |
| CPU | 4 核以上 |
| 内存 | ≥ 8 GB（首次构建建议 16 GB） |
| 磁盘 | ≥ 30 GB（依赖源码与构建产物） |
| 显卡 | 支持 DirectX 11 Feature Level 11_0（M2 起需要；M1 不需要） |
| 网络 | 首次构建需要访问 GitHub（FetchContent 下载 glm/spdlog/Catch2；vcpkg 下载 SDL3） |

环境准备可用脚本自动检查/安装（Windows PowerShell 5.1）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -CheckOnly
powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -AutoInstall
powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1 -Offline -InstallerCache D:\packages
```

- `-CheckOnly`：只检查并打印依赖表格，缺失时以非零退出码失败；
- `-AutoInstall`：通过 winget 安装缺失依赖；VS Build Tools 需追加 `-InstallVsBuildTools` 并以管理员身份运行；
- `-Offline`：只从 `-InstallerCache` 本地缓存安装，不联网；
- CI（`CI`/`TF_BUILD` 为真）只检查、**不自动安装**，所需工具须由运行器镜像预装。

### 1.2 必装工具

| 工具 | 版本 | 用途 | 安装 |
|---|---|---|---|
| Visual Studio 2022 | 17.8+（MSVC v143） | 编译器/调试器 | 安装器勾选“使用 C++ 的桌面开发” + Windows 10/11 SDK |
| Windows SDK | 10.0.22621.0+ | Win32/D3D11（M2 起） | VS 安装器组件 |
| CMake | 3.28+ | 构建 | `winget install -e --id Kitware.CMake` |
| Ninja | 1.11+ | 构建后端 | `winget install -e --id Ninja-build.Ninja` |
| Git | 2.40+ | 依赖获取 | `winget install -e --id Git.Git` |
| PowerShell | 5.1+（内置即可） | 构建脚本 | 系统自带 |

版本自检：

```powershell
cmake --version
ninja --version
git --version
```

预期：CMake ≥ 3.28，Ninja ≥ 1.11。

> 截图占位：docs/images/install-vs-workloads.png（VS 安装器勾选“使用 C++ 的桌面开发”）

### 1.3 依赖获取（vcpkg + FetchContent）

本项目采用混合策略（见 `docs/03-dependencies.md`）：

- **vcpkg**：SDL3 3.2+、Jolt Physics 5.2+（Windows 默认走 vcpkg；Linux 可用 FetchContent）。
- **FetchContent**：glm 1.0.1、spdlog 1.15.3、Catch2 3.7.1、entt、nlohmann/json、stb、Assimp、ImGui、miniaudio（`cmake/Dependencies.cmake` 中锁定/开关）。

一键引导（推荐）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1
```

脚本会：

1. 检查 `git / cmake / ninja`；
2. 用 `vswhere` 检查 VS2022 的 C++ 工具链；
3. 若 `VCPKG_ROOT` 未设置或 `C:\dev\vcpkg` 不存在，则克隆并 bootstrap vcpkg；
4. 把 `VCPKG_ROOT` 写入当前用户环境变量；
5. 首次生成 `vcpkg-configuration.json`（写入 vcpkg 当前 commit 作为 baseline）。

> 重要：`setx` 写入的环境变量只对**新开的终端**生效；脚本在当前会话也会设置，因此可立即继续构建。

手动等价步骤：

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
C:\dev\vcpkg\bootstrap-vcpkg.bat -disableMetrics
setx VCPKG_ROOT C:\dev\vcpkg
# 重开终端后再构建
```

指定其他路径：`powershell -File tools\bootstrap.ps1 -VcpkgRoot D:\tools\vcpkg`。

离线/内网（M8 补充详细步骤）：可用 `VCPKG_DEFAULT_BINARY_CACHE` 复用二进制缓存；FetchContent 可用 `-DFETCHCONTENT_SOURCE_DIR_GLM=...` 等指向本地源码。

### 1.4 安装验证【待 Windows 验证】

```powershell
cmake --preset windows-x64-debug
```

若配置成功（首次会下载依赖，可能 3–10 分钟），说明工具链、vcpkg、网络均正常。失败请看第 2.6 节。

---

## 2. 构建与运行

### 2.1 构建（推荐用脚本）

Ninja 需要 `cl.exe` 在 `PATH` 中，脚本会自动导入 MSVC 环境：

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Preset windows-x64-debug
```

可选参数：

| 参数 | 说明 |
|---|---|
| `-Preset windows-x64-release` | Release 构建（M10 打包/性能测试用，静态 CRT） |
| `-Clean` | 删除 `out/build/<preset>` 后重新配置 |
| `-SkipConfigure` | 仅构建（修改源码后加速） |
| `-AutoInstall` | 进入构建前先委托 `bootstrap.ps1 -AutoInstall` 检查并安装缺失依赖 |
| `-Offline` / `-InstallerCache <dir>` | 离线安装依赖时只使用本地缓存目录 |

产物：

```
out/build/windows-x64-debug/bin/stringra_editor.exe   # 编辑器（M4 起）
out/build/windows-x64-debug/bin/stringra_player.exe   # 独立 Player（M8）
out/build/windows-x64-debug/bin/sandbox.exe        # 渲染验证宿主（M2）
out/build/windows-x64-debug/bin/stringra_tests_*.exe     # 单元/集成测试
```

### 2.2 手动构建（Developer PowerShell）

若不使用脚本，必须在 **x64 Native Tools Command Prompt 或 Developer PowerShell** 中执行，否则 Ninja 找不到 `cl.exe`：

```powershell
cmake --preset windows-x64-debug
cmake --build --preset windows-x64-debug
```

### 2.3 运行测试

```powershell
powershell -ExecutionPolicy Bypass -File tools\test.ps1 -Preset windows-x64-debug
```

等价命令：

```powershell
ctest --preset windows-x64-debug --output-on-failure
```

只跑某组：`-Filter stringra_tests_math`（脚本参数）或 `ctest --preset ... -R stringra_tests_math`。

M9/M10 的测试规模：Linux 双配置交叉校验 `linux-plat` 117/117、`linux-m4` 113/113 个用例全部通过
（含 core/math/scene/assets/render/physics/audio/logic/editor_core/PIE 稳定性，以及 M9 的协议序列化、
1 server + 2 client 同步、断线重连、版本拒绝、200ms 延迟 + 5% 丢包）；Windows 上同一套 ctest 用例为权威结果。

### 2.4 运行编辑器 / Player / sandbox

打开示例项目：

```powershell
out\build\windows-x64-debug\bin\stringra_editor.exe --project samples\hello_scene\hello_scene.sgrproj
```

不指定 `--project` 时进入未命名内存项目（可 File → Open Project 再打开）。

独立 Player（无编辑器 UI，加载项目直接运行）：

```powershell
out\build\windows-x64-debug\bin\stringra_player.exe --project samples\hello_scene\hello_scene.sgrproj
```

冒烟运行（200 帧后退出，退出码 0）：

```powershell
out\build\windows-x64-debug\bin\stringra_player.exe --project samples\hello_scene\hello_scene.sgrproj --frames 200
```

sandbox 渲染验证宿主（M2 起）：

```powershell
powershell -ExecutionPolicy Bypass -File tools\run-sandbox.ps1
```

自动跑 200 帧后退出：

```powershell
powershell -ExecutionPolicy Bypass -File tools\run-sandbox.ps1 -SandboxArgs "--frames","200"
```

命令行参数见附录 B。`Esc` 或点关闭按钮退出（Player/编辑器/ sandbox 均支持）。

可用交互方式确认输入链路（sandbox，`--log-level debug`）：

- 按任意键 → Console 显示 `key pressed: X`。
- 中文输入法输入文字 → 显示 `text input received: ...`。
- 从资源管理器拖文件进窗口 → 显示 `file dropped: <绝对路径>`。

### 2.5 日志位置

默认（M10 起）：

```
%LOCALAPPDATA%\Stringra\Logs\editor-YYYYMMDD-HHMMSS.log
%LOCALAPPDATA%\Stringra\Logs\player-YYYYMMDD-HHMMSS.log
%LOCALAPPDATA%\Stringra\Logs\stringra_server-YYYYMMDD-HHMMSS.log
```

`--portable` 时改为可执行文件旁 `StringraData\Logs\`。单个文件上限 10 MB，最多保留 3 个。
三个程序都同时输出到控制台与 VS 输出窗口（Windows 构建）。

### 2.6 常见构建错误【待 Windows 验证】

| 现象 | 原因 | 解决 |
|---|---|---|
| `缺少必需依赖` / `依赖检查失败` | 未安装 Git、CMake、Ninja、VS C++ 工作负载、Windows SDK 或 vcpkg | 先 `bootstrap.ps1 -CheckOnly` 查看缺失项；联网时 `bootstrap.ps1 -AutoInstall`；内网用 `bootstrap.ps1 -Offline -InstallerCache <dir>` |
| 依赖自动安装失败（winget / 管理员） | winget 不可用、网络受限，或 VS Build Tools 需要管理员权限 | 安装 App Installer；以管理员运行 `bootstrap.ps1 -AutoInstall -InstallVsBuildTools`；或改用离线缓存 |
| `VCPKG_ROOT 未设置且未找到 C:\dev\vcpkg` | 未运行 bootstrap 或新终端未生效 | 运行 `tools\bootstrap.ps1`；或 `setx VCPKG_ROOT ...` 后重开终端 |
| `Could not find a package configuration file provided by "SDL3"` | vcpkg 未安装 SDL3 / 三元组不对 | 删除 `out\build\<preset>` 重新配置；确认 `VCPKG_TARGET_TRIPLET=x64-windows-static-md` |
| `cl.exe` 找不到 / `CMAKE_CXX_COMPILER not set` | 未导入 MSVC 环境却用 Ninja | 用 `tools\build.ps1`，或在 Developer PowerShell 中执行 |
| vcpkg 下载/编译失败 | 网络、磁盘空间、端口版本 | 看配置输出末尾错误；重试；清理 `out\build\<preset>` |
| CMake 版本低于 3.28 | 工具过旧 | 升级 CMake |
| 首次配置很慢 | 正在编译 SDL3/spdlog/Catch2 | 等待；后续增量与缓存会快很多 |
| 链接错误 `SDL_Init` 等未解析 | SDL3 目标未链接 | 确认 `cmake/PlatformWindows.cmake` 的 `stringra_link_sdl3` 生效，重新配置 |
| PowerShell 提示禁止运行脚本 | 执行策略 | 在命令前加 `-ExecutionPolicy Bypass` |

### 2.7 无平台构建（core/math 测试）

在没有 SDL3 的环境（或 Linux CI）可只构建核心库与测试：

```powershell
cmake -S . -B out/build/core-only -G Ninja -DAX_ENABLE_PLATFORM=OFF -DAX_BUILD_TESTS=ON
cmake --build out/build/core-only
ctest --test-dir out/build/core-only --output-on-failure
```

【已验证 M9/M10-Linux】两条交叉校验配置均通过：`linux-plat`（PLATFORM+PHYSICS+AUDIO+LOGIC+NET，117/117）与 `linux-m4`（RENDER=OFF，113/113）；Windows 上用同样的开关也应可用（MSVC 下未实测）。

### 2.8 打包与分发（M10 / AC-28）

前置：Windows + PowerShell 7（`pwsh`）+ 已安装 Inno Setup 6（仅 `-Installer` 需要）。

```powershell
# 主产物：portable zip（发布构建 /MT 静态 CRT）
pwsh tools\package.ps1 -Preset windows-x64-release

# 可选：符号包 + Inno Setup 安装器
pwsh tools\package.ps1 -SkipBuild -Symbols -Installer
```

脚本依次执行：

0. 做 Package 范围依赖检查；`-AutoInstall` 时先安装缺失依赖（`-Installer` 需要 ISCC，缺失时会按 `-AutoInstall` 安装）；
1. 调用 `tools\build.ps1` 构建 Release（`-SkipBuild` 可跳过）；
2. 用同一套 CMake/Ninja 预构建示例逻辑模块（`/MT`），产物暂存到
   `<project>/Library/Modules/<module>_packaged.dll`；
3. `cmake --install` 安装到 `dist/stringra-mvp-<version>/`，并复制运行时 DLL；
4. 用 `dumpbin /dependents` 硬检查可执行文件：必须找到 dumpbin（PATH 或 vswhere 定位），
   禁止依赖 `VCRUNTIME/MSVCP/ucrtbased/api-ms-win-crt`，并拒绝 `d3dcompiler_*.dll`
   （需用 `STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE=OFF` 构建）；
5. 收集 `_deps`/vcpkg 的许可证到 `licenses/<name>/LICENSE.txt`；
6. 生成 `manifest.json`（版本、commit、生成时间与每个文件的 SHA256）；
7. 压缩为 `dist/stringra-mvp-<version>-portable.zip`，生成 `dist/SHA256SUMS.txt`。

包内布局：

```
stringra-mvp-0.1.0/
  stringra_editor.exe  stringra_player.exe  stringra_server.exe  stringra.png
  README.md  THIRD_PARTY_NOTICES.md  ENGINE_MANUAL.md
  run-editor.bat  run-player.bat  verify.ps1  manifest.json
  licenses/
  samples/hello_scene/     # 含 Library/Modules 预构建模块
  samples/minimal/
```

解压到未安装 Visual Studio / CMake / vcpkg 的机器后，可直接双击 `run-editor.bat` 或
`run-player.bat --project samples\hello_scene\hello_scene.sgrproj` 启动；也可双击
`stringra_editor.exe`，或用 `verify.ps1` 按 `manifest.json` 校验包完整性。
完整发布流程、数据目录与干净机验证见第 13 章。

### 2.9 独立 Player（M8 / AC-01）

`stringra_player.exe` 不依赖 ImGui：加载 `.sgrproj` 与场景后，启动运行时世界
（物理 / 音频 / 逻辑）并直接渲染到交换链。与编辑器共用 `PieController`、
`GpuResourceCache` 与 `SubmitSceneDraws`，因此同一场景在 Play 与 Player 中表现一致。

必需参数 `--project`；场景默认取项目 `defaultScene`，可用 `--scene` 覆盖。
逻辑模块从 `<project>/Library/Modules` 加载（与编辑器 Build & Reload 输出目录相同）。

Player 每秒与退出时向日志写一行 `stat`：

```
[info] [stat] fps=60.0 p95=16.70ms drawCalls=12 triangles=123456 entities=506 physicsBodies=0 audioVoices=0 logicInstances=1 play=1
```

### 2.10 性能基线与稳定性（AC-25 / AC-30）

性能 fixture 位于 `tests/fixtures/`（不随安装包分发）：

```powershell
# 500 实体、约 101 万三角面、1 平行光 + 4 点光，运行 5 秒
out\build\windows-x64-release\bin\stringra_player.exe --project tests\fixtures\perf.sgrproj --duration 5
```

判定（读数取日志 `stat` 行与状态栏）：

- 平均 FPS ≥ 60；帧时间 P95 ≤ 20 ms → 通过；
- 55–60 FPS → 记为 P2，写入已知限制；
- < 55 FPS → P1，阻断。

编辑器内等效做法：打开 `tests\fixtures\perf.sgrproj`，视口固定 1280×720，
按 `Ctrl+Shift+F`（或 View → Write Stats）把当前帧统计写入日志。

稳定性（AC-30）：用 `tests\fixtures\perf.sgrproj` 的 `perf_1000` 场景
（`--scene scenes\perf_1000.sgrscene.json`）连续运行/反复 Play-Stop 10 分钟，
无崩溃、无卡死；内存增量仅供参考。

---

## 3. 编辑器快速上手（M8）

### 3.1 启动与布局

```powershell
out\build\windows-x64-debug\bin\stringra_editor.exe --project samples\hello_scene\hello_scene.sgrproj
```

- 默认 Docking 布局：Hierarchy / Inspector / Viewport / Asset Browser / Console / Stats；
- 拖动停靠、关闭面板后可用 View → Reset Layout 恢复；
- 布局持久化：`%LOCALAPPDATA%\Stringra\editor_layout.ini`（可用 `STRINGRA_EDITOR_INI` 覆盖）；
- 未指定项目时以未命名内存项目启动，File → Open Project 选择 `.sgrproj`。

### 3.2 视口操作

| 操作 | 行为 |
|---|---|
| RMB + WASD / QE（Shift 加速） | 相机飞行（前后左右/下降上升） |
| MMB 拖拽 | 平移 |
| Alt + LMB | 环绕选中/视点 |
| 滚轮 | 推拉 |
| F | 聚焦选中实体 |
| G / R / S | 平移 / 旋转 / 缩放 Gizmo |
| Shift（Gizmo 拖拽时） | 吸附：0.25 m / 15° / 0.1 |

### 3.3 实体与层级

- Hierarchy 右键 → Create → Empty / Cube / Sphere / Camera / Directional Light / Point Light / Audio Source；
- 左键选择、Ctrl+左键加选、视口拖拽框选、点击空白清空；
- Hierarchy 搜索框按名称过滤；拖拽 A 到 B 建立父子（世界位置保持，环检测拒绝）；
- F2 重命名、Ctrl+D 复制、Delete 删除（均进入撤销栈）。

### 3.4 Inspector

- Transform / Camera / Mesh Renderer / 材质 / 灯光 / RigidBody / Collider / AudioSource / AudioListener / LogicModule 均可编辑；
- 组件通过 Add 按钮添加、Remove 移除；
- 非法输入（NaN、负缩放、mass ≤ 0）被拒绝并在 Console 提示；
- Play 中 Inspector 只读，Gizmo 隐藏。

### 3.5 Asset Browser / Console / Stats

- Asset Browser：网格/列表切换，支持从资源管理器拖入导入，拖到 Inspector 槽位引用；
- Console：按级别/分类过滤、搜索、清空（只影响 UI，不影响日志文件）、复制；
- Stats：`FPS (P95)`、`Draw Calls`、`Triangles`、`Entities`、`Runtime (PIE)` 物理体/音频声源/逻辑实例数。

### 3.6 示例项目 hello_scene（AC-21）

```powershell
out\build\windows-x64-debug\bin\stringra_editor.exe --project samples\hello_scene\hello_scene.sgrproj
```

打开后按 F5（Play）可看到：

- 地面（内置 Plane + 棋盘贴图）与静态碰撞体；
- 6 个动态球在重力下落地、相互碰撞；
- 贴图立方体（棋盘纹理）；
- 循环播放的音源（`assets/audio/tone.wav`，可听）；
- `Hello Logic` 实体由 `modules/hello_logic` 驱动绕原点圆周运动，参数 `radius` / `speed` 可在 Inspector 修改；
- 主相机带 AudioListener，作为 3D 音频监听者。

演示脚本（10 分钟版）见 `docs/04-acceptance.md` 第 4 节。

---

## 4. 场景工作流（M8）

### 4.1 新建 / 打开 / 保存

| 快捷键 | 操作 |
|---|---|
| Ctrl+N | 新建场景（当前场景有修改时先提示保存） |
| Ctrl+O | 打开场景（`.sgrscene.json`，路径相对项目根） |
| Ctrl+S | 保存当前场景 |
| Ctrl+Shift+S | 另存为 |

- 保存为原子写入：先写临时文件再替换，避免中途崩溃损坏场景；
- 关闭窗口/新建/打开其他场景/退出时，若有未保存修改会弹出“保存 / 不保存 / 取消”；
- 场景文件字段：实体、组件、父子关系、资产 UUID 引用；顶层带 `schemaVersion`。

### 4.2 撤销 / 重做

- Ctrl+Z / Ctrl+Y；栈上限 200 条，超出后丢弃最旧记录；
- 合并规则：同一字段连续编辑 1 秒内合并为一条；Gizmo 一次拖拽生成一条；
- 覆盖范围：Transform、材质 Albedo、重命名、换父、创建/删除/复制实体；
- 灯光/相机/物理/音频/模块字段的编辑暂不可撤销（见 11.1）。

### 4.3 Play-in-Editor（PIE）

- F5 Play / F6 Pause / F7 Stop；
- Play 时对编辑世界拍 JSON 快照并创建**独立运行时世界**，编辑世界只读；Stop 直接丢弃运行时世界，因此 Play 中的修改不会回写场景；
- Play 中 Inspector 只读、Gizmo 隐藏、Hierarchy 禁止结构变更；
- 运行时世界内挂接物理 / 音频 / 逻辑系统；Stats 面板显示运行时对象计数；
- Play 菜单：Physics Debug Draw、Build & Reload Module；
- 反复 Play/Stop 20 次、1000 实体场景的隔离与对象计数由自动化测试覆盖（AC-16/AC-29/AC-30）。

---

## 5. 资源工作流（M8）

### 5.1 支持格式

| 类型 | 扩展名 | 导入器 |
|---|---|---|
| 纹理 | `.png` `.jpg` `.jpeg` `.tga` | `texture.stb`（sRGB 可配置，默认不开 mip） |
| 网格 | `.obj` `.gltf` `.glb` | `mesh.assimp` |
| 材质 | `.sgrmat`（JSON） | `material.sgrmat` |
| 音频 | `.wav` | `audio.wav`（miniaudio 解码） |

内置资源（Cube/Sphere/Plane、检查器调色板材质）由固定 UUID 提供，不落盘。

### 5.2 `.meta` 规则

- 每个源文件旁的 `<file>.<ext>.meta` 是 **AssetId 的唯一来源**，必须提交到版本库；
- 重新扫描不会改变已有 ID；删除 `.meta` 会导致下次扫描生成新 ID，场景中的旧引用将失效；
- `.meta` 记录 `type`、`sourceHash`、导入器与导入设置。

### 5.3 导入与引用

1. 从资源管理器把文件拖进 Asset Browser（或菜单导入）；
2. 导入器复制到 `assets/`（必要时 `assets/Imported/`）并生成 `.meta`；
3. 在 Inspector 的 Mesh / Material / AudioClip 槽位拖入，或从 Asset Browser 拖拽；
4. 外部修改资源文件后点 Rescan：缓存失效，下次绘制重新导入。

### 5.4 缺失资源

- 保留 `.meta`、删除源文件后重开场景：贴图显示洋红棋盘、网格回退为 Cube；
- Console error 指明 AssetId 与来源实体，场景文件不会被改写；
- 缺失只报一次，避免每帧刷屏。

---

## 6. C++ 逻辑模块（M7）

### 6.1 ABI 约束

- 模块只包含 `engine/logic/include/stringra/logic/ModuleApi.h`，跨边界类型仅限 C POD（`StringraVec3`/`StringraTransform`/`StringraHostApi`/`StringraModuleDesc`）。
- 必须导出唯一入口：

```cpp
extern "C" STRINGRA_MODULE_EXPORT const StringraModuleDesc* StringraGetModuleDesc();
```

- 宿主校验 `abiVersion == STRINGRA_MODULE_ABI_VERSION`、`structSize == sizeof(StringraModuleDesc)`、`name` 非空、`createInstance/destroyInstance/updateInstance` 非空；任一失败拒绝加载并保留旧模块。
- `updateInstance` 抛出的异常不得跨越 ABI；宿主在 create/update 边界捕获异常并记录 Console（模块内仍应自行 try/catch）。
- 字符串参数（`propertiesJson`）只在调用期间有效，模块需自行拷贝。

### 6.2 模块目录与构建

约定目录：

```
<project>/
  modules/sample_game_module/
    CMakeLists.txt
    sample_game_module.cpp
  Library/Modules/            # Build & Reload 的输出（运行时加载）
```

示例见 [samples/minimal/modules/sample_game_module](file:///workspace/samples/minimal/modules/sample_game_module/CMakeLists.txt)。

编辑器 **Play → Build & Reload Module** 依次执行（等价命令）：

```bat
cmake -S "<project>/modules/sample_game_module" -B "<project>/Library/ModuleBuild/sample_game_module" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "<project>/Library/ModuleBuild/sample_game_module" --config Release
```

随后把产物复制到 `<project>/Library/Modules/`，文件名为 `<name>_<时间戳>.<ext>`（Windows `.dll`、Linux `.so`、macOS `.dylib`）。运行时按"模块名前缀 + 最新修改时间"选择版本，因此**不要**手工覆盖正在加载的库。

### 6.3 热重载

- **先加载新库，再替换旧库**：新库加载失败（文件缺失、ABI 不符、入口缺失）时旧模块继续工作。
- Windows 不允许覆盖已加载的 DLL，因此每次构建生成带时间戳的新文件名；旧文件在进程退出后可删除。
- 成功后销毁该模块的全部旧实例、创建新实例；实例内运行时状态（计时器、缓存）会丢失。
- Play 中重载立即生效；未运行时仅完成构建，下次 Play 加载。
- Console 可见行：`module 'x' loaded from ...` / `reloaded from ...` / `reload module 'x' failed: ...`。

### 6.4 宿主服务（StringraHostApi）

`log`、`getTransform/setTransform`、`isKeyDown`、`playAudio/stopAudio`、`spawnEntity/destroyEntity`、`getDeltaTime`。实体以 UUID（`uint64_t`）传递；无效实体返回 0/-1。

### 6.5 已知限制

- 不支持 STL/异常/虚表跨边界；模块与引擎的 C++ 运行时必须一致（Windows 同 CRT）。
- 无模块状态序列化、无热重载迁移回调。
- `update` 内增删实体通过宿主 API 延迟到帧边界生效。

---

## 7. 物理基础（M7）

### 7.1 组件与添加顺序

物理刚体需要同一实体上同时存在 **`RigidBodyComponent` + `ColliderComponent`**；只有其中一个不会创建 Jolt 刚体。

1. Inspector 选择实体 → `Add Collider` → 选择形状并设置尺寸；
2. `Add Rigid Body` → 选择 Motion（Static / Kinematic / Dynamic）；
3. 进入 Play（F5）后物理开始推进；编辑态不会模拟。

### 7.2 参数表

| 组件 | 字段 | 默认 | 说明 |
|---|---|---|---|
| RigidBody | `motion` | Static | Static 不动；Kinematic 按 Transform 移动；Dynamic 受重力/碰撞 |
| | `mass` | 1.0 | 仅 Dynamic 生效，必须 > 0 |
| | `friction` | 0.5 | 0..1 |
| | `restitution` | 0.0 | 0..1，0 不弹 |
| | `useGravity` | true | Dynamic 是否受重力（-9.81 m/s²） |
| Collider | `shape` | Box | Box / Sphere / Capsule |
| | `halfExtents` | (0.5,0.5,0.5) | Box 半尺寸，随实体缩放 |
| | `radius` | 0.5 | Sphere/Capsule 半径 |
| | `height` | 1.0 | Capsule 圆柱段总高 |
| | `offset` | (0,0,0) | 相对实体原点的局部偏移 |
| | `isTrigger` | false | Sensor：不产生接触力，射线默认忽略 |

### 7.3 推荐起步参数

- **地面**：Static + Box，`halfExtents = (20, 0.5, 20)`，`offset = (0, -0.5, 0)`，使顶面与平面网格对齐。
- **落箱**：Dynamic，`mass = 1`，Box `(0.5,0.5,0.5)`，初始 y 高于地面 1~2m。
- **弹球**：Dynamic，`mass = 0.8`，Sphere `radius = 0.5`，`restitution = 0.35`。

固定步长 1/60s，每帧最多 5 个子步；Dynamic 变换使用插值写回，避免高刷新率下的抖动。

### 7.4 调试绘制

Play 菜单勾选 **Physics Debug Draw**（或 Viewport 工具条 `Phys`），视口叠加线框：

- 灰：Static；绿：Dynamic；蓝：Kinematic；红：Trigger/Sensor。

线框按当前运行时世界生成，Stop 后清空。刚体数量可在 Stats 面板 `Runtime (PIE)` 查看。

### 7.5 已知限制

- 无角色控制器、关节、凸包/网格碰撞、碰撞层矩阵与接触事件回调。
- 确定性仅限相同构建与相同步进序列；不保证跨平台逐位一致。
- 编辑态无物理预览，必须进入 Play。

---

## 8. 音频基础（M7）

### 8.1 AudioSource 字段

| 字段 | 默认 | 说明 |
|---|---|---|
| `clip` | 空 | AudioClip 资产（拖入资源槽） |
| `playOnStart` | false | PIE 启动时自动播放 |
| `loop` | true | 循环播放 |
| `volume` | 1.0 | 0..1 |
| `pitch` | 1.0 | 0.1..4 |
| `spatialized` | false | 启用 3D 距离衰减 |
| `minDistance` | 1.0 | 衰减起点 |
| `maxDistance` | 20.0 | 衰减终点 |

### 8.2 监听者规则

- 优先使用带 `AudioListenerComponent` 的实体（Inspector 可 `Add Audio Listener`）；
- 场景中没有监听者时，回退到第一个 `CameraComponent` 实体；
- 单场景仅一个有效监听者，位置/朝向用于 3D 衰减与声像。

监听者与声源在 PIE 每帧 `Update` 时同步；`Pause` 暂停全部声音，`Resume` 恢复。

### 8.3 PIE 中的播放

- `playOnStart` 的 AudioSource 在 Play 启动时统一播放；
- Inspector 的 Play/Stop 按钮用于**资源试听**（编辑器独立音频系统，与 PIE 无关）；
- Stop 会停止所有声音并在销毁运行时世界前释放解码数据。

### 8.4 无设备降级

- 编辑器使用真实默认设备；创建失败时记录 `PIE audio unavailable: ...` 并继续运行（无声音）。
- 单元测试使用 `AudioSystem::Desc::nullDevice = true` 的 `ma_engine_config.noDevice` 引擎，可验证播放状态与边界而不需要声卡。
- `STRINGRA_AUDIO_NULL` 环境变量尚未接入（见 11.1）。

### 8.5 已知限制

- 无混响、滤波、总线/音频事件；每源独立解码，无流式压缩格式支持。
- 无 3D 声锥/多监听者；不支持运行时修改音频设备。

---

## 9. 项目结构说明

### 9.1 仓库目录（M10 实际）

```
CMakeLists.txt            顶层工程
CMakePresets.json         windows-x64-debug / -release / -ci
vcpkg.json                vcpkg manifest（SDL3、Jolt）
vcpkg-configuration.json  由 bootstrap 首次生成（锁定 baseline）
cmake/                    依赖、警告、平台辅助、Packaging.cmake
engine/core/              Result/Log/Assert/UUID/Path/Time/FrameArena
engine/math/              glm 约定 + Transform/Ray/Aabb/Frustum（头文件库）
engine/platform/          SDL3 窗口/输入/动态库（include + src/sdl3）
engine/render/            渲染抽象（IRenderDevice/SceneRenderer/Camera/Mesh/Material）
engine/render_d3d11/      D3D11 后端与内嵌 HLSL
engine/scene/             ECS World、组件、序列化
engine/assets/            AssetDatabase、Importer、.meta
engine/physics/           Jolt 封装
engine/audio/             miniaudio 封装
engine/logic/             C ABI、ModuleHost、LogicSystem
engine/net/               M9 网络：INetTransport/ENetTransport/协议/NetworkRuntime
engine/editor_core/       无 ImGui 核心：Project/PIE/命令栈/Gizmo/GPU 缓存/场景提交
apps/editor/              编辑器（ImGui + Docking，含 Network 面板）
apps/player/              独立 Player（M8，AC-01；M9 支持 --net-host/--net-connect）
apps/server/              StringraServer 无窗口专用服务器（M9）
apps/sandbox/             渲染验证宿主
samples/hello_scene/      示例项目（AC-21）
samples/minimal/          最小示例项目（含示例逻辑模块）
tests/unit/               Catch2 单元/集成测试
tests/fixtures/           性能 fixture（perf_500 / perf_1000）
assets/icon/              应用图标与版本资源（stringra.ico/.rc/.png，M10）
licenses/                 第三方许可证说明（打包时填充原文）
docs/                     需求/架构/依赖/验收/使用说明
tools/                    bootstrap/build/test/package 等脚本
tools/installer/          Inno Setup 安装器脚本（M10）
.github/workflows/        Windows CI 与 tag Release
dist/                     打包产物（gitignore）
out/                      构建产物（gitignore）
```

### 9.2 生成的目录与文件

| 路径 | 内容 | 是否提交 |
|---|---|---|
| `out/build/<preset>/bin/` | exe、DLL（后期）、`Logs/` | 否 |
| `out/build/<preset>/lib/` | 静态库 | 否 |
| `out/build/<preset>/_deps/` | FetchContent 源码与构建 | 否 |
| `vcpkg-configuration.json` | 依赖 baseline | 是（首次 bootstrap 后） |
| `%LOCALAPPDATA%\Stringra\Logs\*.log` | 运行日志（editor/player/server；`--portable` 时在 exe 旁 `StringraData/Logs`） | 否 |
| `<project>/Library/` | 编辑器/Player 的模块与构建缓存 | 否 |
| `dist/stringra-mvp-<ver>/`、`-portable.zip`、`SHA256SUMS.txt` | 打包产物 | 否 |

### 9.3 项目与场景文件

`<name>.sgrproj`（JSON）：

```json
{ "version": 1, "name": "Stringra Hello Scene", "defaultScene": "scenes/main.sgrscene.json" }
```

- `defaultScene` 相对项目根；Player 未传 `--scene` 时使用它；
- 旧名 `.sgrproject.json` 仍可被 `Project::Load` 打开（不校验扩展名）。

`.sgrscene.json`：`schemaVersion` + `entities[]`（`uuid`、`name`、`parent`、`components{}`）；
资产引用一律存 AssetId（十六进制 uint64），不存路径。

`<source>.<ext>.meta`：`id`、`type`、importer、`settings`、`sourceHash`。规则见第 5.2 节。

### 9.4 版本控制建议

- 提交：源码、`CMakeLists.txt`、`CMakePresets.json`、`vcpkg.json`、`vcpkg-configuration.json`（生成后）、`docs/`、`tools/`、`.github/`。
- 忽略：`out/`、`Logs/`、`Library/`、`.vs/`、`.vcpkg-cache/`。
- 依赖版本只在 `cmake/Dependencies.cmake` 与 `vcpkg.json` 中维护。

---

## 10. 故障排查

### 10.1 黑屏 / 视口无画面

| 现象 | 可能原因 | 处理 |
|---|---|---|
| 整个窗口黑屏 | D3D11 设备创建失败 | 看 Console/日志中的 `D3D11 device failed`；加 `--warp` 重试 |
| 视口黑但 UI 正常 | 场景没有相机实体或相机参数异常 | 检查 Hierarchy 是否有 Camera、near/far 是否有效 |
| 视口黑且有相机 | 资源未加载 / 网格在视锥外 | 看 Console 的 asset 报错；按 F 聚焦选中实体 |
| 只有洋红/棋盘格 | 材质或贴图缺失 | 见 10.4 |
| 最小化后画面冻结 | 尺寸为 0 时跳过渲染，属预期 | 恢复窗口 |

编辑器与 Player 使用同一套资源与提交逻辑，若 Player 正常而编辑器异常，优先怀疑视口 RenderTarget 尺寸/布局。

### 10.2 构建失败

- 先看第 2.6 节；
- 配置阶段失败：删除 `out/build/<preset>` 后重跑 `tools\build.ps1 -Clean`；
- 需要完整错误日志：`cmake --preset windows-x64-debug` 的完整输出，以及 `out/build/windows-x64-debug/CMakeFiles/CMakeError.log`；
- 依赖下载失败：检查代理/网络；`git ls-remote https://github.com/g-truc/glm refs/tags/1.0.1` 可验证可达性；
- vcpkg 包编译失败：`out/build/<preset>/vcpkg-manifest-install.log`（vcpkg 会在配置阶段生成）。

### 10.3 热重载失败（M7）

| 现象 | 可能原因 | 处理 |
|---|---|---|
| Console `module source not found` | 项目内没有 `modules/sample_game_module/CMakeLists.txt` | 按第 6.2 节创建或修正目录 |
| `configure error` | 本机无 `cmake`/`ninja`，或源码路径含非法字符 | 确认二者在 PATH；缩短路径 |
| `compile error` | 模块源码编译失败 | 展开 Console 中的 CMake 输出修正代码 |
| `library not found` | 生成器输出目录与预期文件名不符 | 检查 `Library/ModuleBuild/` 产物；确认平台文件名 |
| `reload module 'x' failed` | 新库 ABI/入口校验失败（旧库仍生效） | 确认 `StringraGetModuleDesc`、ABI 版本与结构尺寸 |
| 重载成功但行为未变化 | 修改的是旧库副本或未重新构建 | 重新执行 Build & Reload；核对 `Library/Modules` 时间戳 |
| 断点不命中 | 调试器附加的是旧 DLL/未加载符号 | 用 ReleaseWithDebInfo/Debug 构建模块，并在加载后附加 |

### 10.4 资源加载失败

| 现象 | 可能原因 | 处理 |
|---|---|---|
| 洋红棋盘 | 贴图文件缺失或 `.meta` 指向不存在的源文件 | 恢复源文件或重新导入；Console 有 AssetId 提示 |
| 网格显示为立方体 | 网格导入失败 | 检查 OBJ/GLTF 是否合法；看 `mesh` 分类错误 |
| 场景打开后引用为空 | `.meta` 被删除/重建，AssetId 变化 | 用 `git checkout -- <file>.meta` 恢复；重新指定引用 |
| Rescan 后仍显示旧图 | 已存在的 GPU 句柄不会原地更新 | 重新打开场景；或删除 `Library/` 后重启 |
| 路径越界错误 | 引用路径在项目根之外 | 把资源移入项目目录再导入 |

### 10.5 无声音（M7）

- 检查 Console 是否有 `PIE audio unavailable:`（设备创建失败）或模块加载失败；
- 确认实体有 `AudioSourceComponent` 且 `clip` 指向有效 AudioClip，`volume > 0`；
- `playOnStart` 仅在该实体存在于 PIE 运行时世界时播放；
- 3D 音源检查 `spatialized` 的 min/max distance 与监听者位置（`AudioListenerComponent` 或 Camera）；
- 试听按钮走编辑器独立音频系统，PIE Stop 后不会自动继续；
- 无声卡/CI 环境使用 null 设备（单测路径），不会真正发声。

### 10.6 中文显示为方块

- 编辑器按顺序尝试 `C:/Windows/Fonts/msyh.ttc`、`msyhl.ttc`、`simhei.ttf`，找不到 CJK 字体时回退默认字体并记录 warn；
- 若仍为方块：确认上述字体存在，或安装“微软雅黑”；
- 运行日志中 `editor font loaded: <path>` 表示字体加载成功。

### 10.7 性能问题

1. 先看 Stats：`Draw Calls` / `Triangles` / `Entities` 与 PIE 运行时计数；
2. 关闭 View → Physics Debug Draw（调试线是额外的逐帧几何）；
3. 降低窗口尺寸（视口像素数直接影响填充率）；
4. 用 Player 复测排除编辑器 UI 开销：`stringra_player --project ... --duration 5`，看日志 `stat` 行；
5. 对比 `perf.sgrproj` 基线（第 2.10 节）；若明显偏低，优先检查是否误用 WARP（日志 `warp=true`）。

### 10.8 网络（M9）

| 现象 | 可能原因 | 处理 |
|---|---|---|
| 客户端一直 `Connecting`/`Handshaking` | 服务端未启动、地址/端口错误 | 确认服务端日志 `StringraServer listening on ...`；核对 IP 与端口（默认 7777） |
| `Reject: protocol mismatch` | 客户端与服务端可执行文件版本不同 | 用同一发布包/同一次构建的 editor、player、server；协议版本见 Network 面板 |
| 连接立即断开并循环重连 | 服务端主动踢出、超时（默认 4 s）或端口被占用 | 看服务端 `Last error`；`netstat -ano \| findstr :7777` 查占用 |
| 局域网内无法连接 | Windows 防火墙拦截 | 首次监听时允许“专用网络”；或手动放行 `stringra_server.exe`/TCP+UDP 7777 |
| 实体不同步 | 服务端场景未加载、实体无 Transform、或客户端尚未完成握手 | 服务端加 `--scene`；Network 面板确认 `Connected` 且快照计数增长 |
| 自定义消息收不到 | `entity` UUID 不匹配，或缓冲区不足 | 收发双方使用同一实体 UUID；`netReceive` 返回所需字节数时不弹出消息，扩容后重试 |
| 延迟/丢包模拟无效 | 只在一端设置了模拟 | 延迟/丢包按进程配置；在客户端或服务端面板/参数上分别设置 |
| 日志位置 | 默认 `%LOCALAPPDATA%\Stringra\Logs` | `--portable` 时在可执行文件旁 `StringraData/Logs` |

### 10.9 发布与安装（M10）

| 现象 | 可能原因 | 处理 |
|---|---|---|
| 双击提示缺少 `MSVCP140.dll`/`VCRUNTIME140.dll` | 误用了 Debug 包或非静态 CRT 构建 | 使用 `windows-x64-release` + `STRINGRA_STATIC_CRT=ON` + `x64-windows-static` 重新打包；`package.ps1` 会做 dumpbin 检查 |
| 提示 `0xc000007b`（无法启动） | 混入了 32 位 DLL | 清空安装目录后重新解压；确认只使用 x64 包 |
| 缺少 `SDL3.dll` 等第三方 DLL | 非静态 triplet 构建 | Release 包应由 `x64-windows-static` 生成；若仍提示，把 `out/build/<preset>/bin` 中的 DLL 复制到安装目录 |
| 示例项目打不开 | 解压不完整或被杀毒软件拦截 | 校验 `SHA256SUMS.txt`；重新解压；将安装目录加入杀毒白名单 |
| 配置/布局无法保存 | `%LOCALAPPDATA%\Stringra` 无写权限 | 改用 `--portable`（写入 exe 旁 `StringraData/`），或修复目录权限 |
| 卸载后仍有数据 | `%LOCALAPPDATA%\Stringra` 按设计保留 | 手动删除该目录即可完全清理；安装目录内无残留 |
| 安装包无法生成 | 未安装 Inno Setup 6 | 安装 Inno Setup 6 后重试，或去掉 `-Installer` 只产出 portable zip |
| `verify.ps1` 报 missing/mismatch | 解压不完整或文件被篡改 | 重新解压 portable zip；必要时用 `dist/SHA256SUMS.txt` 核对 zip 本身 |
| 双击 `run-editor.bat` / `run-player.bat` 提示“请完整解压” | 启动脚本与 exe 不在同一目录 | 解压到同一目录后再运行；不要只复制单个 exe |
| 启动脚本窗口一闪而过 | 程序退出码非 0 | 脚本会打印 `%LOCALAPPDATA%\Stringra\Logs` 并 `pause`；查看日志定位原因 |
| `package.ps1` 报未找到 dumpbin | 未导入 MSVC 环境且 VS 安装不完整 | 安装 VS2022 C++ 工作负载；脚本会用 vswhere 定位 `Hostx64\x64\dumpbin.exe`，找不到则直接失败 |
| `package.ps1` 报依赖 d3dcompiler | 发布包仍开启运行期着色器编译 | 使用 `-DSTRINGRA_ENABLE_RUNTIME_SHADER_COMPILE=OFF` 重新构建后再打包 |

---

## 11. 已知限制与后续路线图（M10 定稿）

### 11.1 当前已知限制（M1–M10）

- **平台**：仅 Windows 平台层与 D3D11 后端实现；Linux 构建只用于交叉校验（无编辑器/Player），macOS 未支持。
- **渲染**：单线程、前向 Blinn-Phong；无阴影、后处理、抗锯齿设置、LOD；点光上限 8；无 GPU 粒子。
- **编辑器**：单视口；无动画时间轴、Prefab、材质节点编辑器；布局固定为代码内默认值（可重新停靠但无布局模板）。
- **资源**：无异步加载与热重载（Rescan 只失效缓存）；纹理默认不生成 mip；音频仅 WAV 的 MVP 支持。
- **M6 撤销栈覆盖有限**：仅 Transform、材质 Albedo、重命名、换父、创建/删除/复制实体进入命令栈；灯光/相机/物理/音频/模块字段编辑尚不可撤销。
- **M6 PIE 隔离**：运行时世界与编辑世界完全分离；Play 中的修改不会回写已保存场景。
- **M7 逻辑模块**：跨边界只允许 C POD；无状态序列化，热重载会重建实例并丢失实例内状态；`Build & Reload Module` 当前固定构建项目内 `modules/*` 中的示例模块。
- **M7 物理**：无角色/关节/凸包/碰撞层与接触事件；确定性仅限相同构建。
- **M7 音频**：无混响/滤波/事件；单监听者；`STRINGRA_AUDIO_NULL` 环境变量未实现（Player 可用 `--null-audio`，测试用 `nullDevice`）。
- **M8 Player**：无内嵌资源包（直接读项目目录）、无分辨率/画质菜单、不支持运行时切换场景；窗口尺寸变化不重建交换链。
- **M9 网络**：仅权威服务器 Transform 复制；无客户端预测/回滚、无组件/场景结构复制、无 NAT 穿透、无加密（TLS）、无反作弊、无 MMO 分区分服；默认最多 8 个客户端；物理不承诺跨平台确定性。
- **M9 传输**：MVP 固定 ENet；`INetTransport` 已抽象，替换 GameNetworkingSockets 需自行实现该接口并重新编译。
- **M10 发布**：portable zip 为主产物；Inno Setup 安装器需本机安装 Inno Setup 6；符号包需显式 `-Symbols`；`licenses/` 由脚本尽力收集，正式发布前需人工复核。依赖可通过 `bootstrap.ps1 -AutoInstall` 自动获取；离线/内网使用 `-Offline -InstallerCache <dir>`（缓存需预置安装包，VS Build Tools 仍需管理员权限）。
- **Windows 真机待验证**：D3D11 编辑器内的 Gizmo、PIE 渲染、物理调试线、真实音频设备、DLL 热重载、AC-25 性能、M9 双机联机/Network 面板、M10 干净机解压运行与安装器需在 Windows 上实测；Linux 侧仅完成双配置构建与自动化测试。
- **vcpkg baseline 未入库**：`vcpkg-configuration.json` 由 `bootstrap.ps1` 首次生成并写入当时的 builtin-baseline；建议首次生成后提交该文件以锁定版本（`stb` 已在 `cmake/Dependencies.cmake` 固定到 commit）。

### 11.2 路线图

客户端预测/回滚、GameNetworkingSockets 传输后端、组件级复制与 RPC、NAT 穿透/中继、动画、DX12/Vulkan 后端、多窗口/多视口、任务系统与异步资源、插件系统、Prefab/材质节点编辑器、Linux/macOS 支持。

### 11.3 反馈与问题记录

提 issue 时附：commit、预设名、Windows 版本、完整构建输出、`Logs/` 日志、复现步骤。

---

## 12. 网络（M9）

### 12.1 范围与架构

M9 为引擎增加客户端-服务器网络能力。MVP 使用 **ENet 1.3.18**（MIT，静态链接），
传输层通过 `INetTransport` 抽象，后续可替换为 GameNetworkingSockets 而不改上层逻辑。

| 层 | 位置 | 职责 |
|---|---|---|
| `INetTransport` | `engine/net/include/stringra/net/NetTransport.h` | 监听/连接/收发/轮询/统计/模拟延迟丢包的传输接口 |
| `ENetTransport` | `engine/net/src/ENetTransport.cpp` | ENet 默认实现；可靠/不可靠通道、延迟队列、丢包模拟、RTT |
| 协议与序列化 | `engine/net/include/stringra/net/NetProtocol.h`、`NetSerializer.h` | 消息 ID、握手/心跳/快照结构、小端 `NetWriter/NetReader` |
| `NetworkRuntime` | `engine/net/include/stringra/net/NetworkRuntime.h` | 握手/版本校验/心跳/超时/重连、权威 Transform 复制、自定义消息队列 |
| 专用服务器 | `apps/server`（`stringra_server.exe`） | 无窗口/无渲染，加载场景并作为权威服务器 |

协议约定：

- `kProtocolVersion = 1`；客户端与服务端版本不一致时服务端回 `Reject(ProtocolVersion)`，客户端不再重试。
- 通道 0 可靠：握手、心跳、自定义消息；通道 1 不可靠：Transform 快照（可配置为可靠）。
- 消息 ID：`Hello=1`、`Welcome=2`、`Reject=3`、`Heartbeat=4`、`HeartbeatAck=5`、
  `Snapshot=10`、`EntityDestroy=11`、`Custom=100`。
- 默认端口 `7777`；默认最多 8 个客户端；心跳 500ms、超时 4000ms、重连 1000ms、快照 50ms。

明确不做（MVP 边界）：客户端预测/回滚、组件级复制与 RPC、NAT 穿透/中继、TLS 加密、
反作弊、MMO 分区分服；物理不承诺跨平台确定性。

### 12.2 快速开始：1 个服务器 + 2 个客户端

```powershell
# 终端 A：专用权威服务器（加载示例场景）
out\build\windows-x64-release\bin\stringra_server.exe --scene samples\hello_scene\scenes\main.sgrscene.json --port 7777

# 终端 B / C：两个 Player 客户端（窗口）
out\build\windows-x64-release\bin\stringra_player.exe --project samples\hello_scene\hello_scene.sgrproj --net-connect 127.0.0.1:7777

# 单进程自测：Player 自己作为服务端（再用另一个 Player --net-connect 加入）
out\build\windows-x64-release\bin\stringra_player.exe --project samples\hello_scene\hello_scene.sgrproj --net-host 7777
```

服务端的 Transform 是权威数据；客户端可打开同一项目（本地场景用于补全未复制的组件），
服务器快照到达后会覆盖对应实体的 Transform。

在编辑器中联机：先点击 **Play**（PIE）进入运行时，再打开 **Network** 面板：

1. `Host`：把 PIE 运行时世界作为权威世界开始监听；
2. `Join`：连接 `Address:Port` 指定的服务器，快照写入 PIE 运行时世界；
3. `Disconnect`：停止网络（不影响 PIE）。

> 编辑器要求 PIE 处于活动状态才能 Host/Join；未 Play 时按钮会提示
> `Start Play (PIE) before hosting/joining`。

### 12.3 StringraServer 命令行

| 参数 | 默认 | 说明 |
|---|---|---|
| `--scene <path>` | 空 | 加载 `.sgrscene.json`；空则空世界 |
| `--port <N>` | 7777 | 监听端口 |
| `--address <addr>` | `0.0.0.0` | 监听地址（局域网联机用 `0.0.0.0`） |
| `--latency <ms>` | 0 | 应用层单向延迟模拟 |
| `--loss <percent>` | 0 | 应用层丢包模拟（0–100） |
| `--frames <N>` | 0 | 运行 N 帧后退出（冒烟） |
| `--duration <秒>` | 0 | 运行 N 秒后退出 |
| `--log-level <level>` | `info` | trace/debug/info/warn/error |
| `--portable` | 关 | 日志写入 exe 旁 `Logs/`，否则 `%LOCALAPPDATA%\Stringra\Logs` |
| `--help` | — | 用法 |

服务器每秒输出一行统计：
`clients=… rtt=…ms loss=…% msg_out=… msg_in=… snapshots=…`。

### 12.4 握手、心跳、超时与重连

1. 客户端连接后发送 `Hello{protocolVersion, clientNonce, name}`（可靠通道）；
2. 服务端校验：版本不匹配 → `Reject(ProtocolVersion)`；满员 → `Reject(ServerFull)`；
   通过 → `Welcome{protocolVersion, sessionId}`；
3. 客户端状态：`Disconnected → Connecting → Handshaking → Connected`；
4. 客户端每 500ms 发 `Heartbeat`，服务端回 `HeartbeatAck`，用于计算 RTT；
5. 任一方向超过 4000ms 无有效数据即判定超时并断开；
6. 客户端默认在 1000ms 后自动重连；因协议版本被拒绝时不重试，状态置为 `Failed`；
7. 重连成功后重新握手并全量同步当前已知实体。

### 12.5 权威 Transform 复制

- 服务端每 50ms（`snapshotIntervalMs`）收集所有带 Transform 的实体，向每个已握手客户端
  发送快照：`uuid + position + rotation + scale`；
- 客户端尚不知道的 UUID 会带 `kSnapshotFlagSpawn` 标记（并附实体名称），客户端自动创建
  实体并调用 `ReindexAllUUIDs()`；名称缺失时命名为 `NetEntity`；
- 实体被销毁时服务端发送 `EntityDestroy`，客户端移除对应实体；
- 只复制 Transform；网格/材质/物理/音频等组件不跨网络复制，需客户端本地场景提供；
- 服务端不接收客户端的 Transform 回写（无客户端权威）。

### 12.6 逻辑模块网络 API

逻辑模块不直接链接 ENet，只能通过宿主 API 收发消息（跨 ABI 仅 POD）：

```c
int32_t  netSend(void* user, uint64_t entity, uint16_t messageId,
                 const void* data, uint32_t size);   // 0 成功，<0 失败
uint32_t netReceive(void* user, uint64_t entity, uint16_t* outMessageId,
                    void* buffer, uint32_t capacity); // 返回字节数，0 表示无消息
int      netIsConnected(void* user);                  // 1=已连接/已监听
int      netIsServer(void* user);                     // 1=服务端
```

语义：

- 客户端 `netSend` 发往服务器；服务端 `netSend` 广播给所有已握手客户端；
- `entity` 是目标实体 UUID（通常为发送者实例所在实体）；
- `messageId` 由模块自定义（`uint16`）；
- `netReceive` 只取发往该 UUID 的消息；缓冲区不足时返回所需字节数且不弹出消息，
  扩容后再次调用即可；
- 热重载期间 `NetworkRuntime` 与连接保持，模块重新加载后重新注册回调即可继续收发。

示例（模块 `update` 中）：

```c
if (api->netIsConnected(api->user)) {
    float payload[3] = {1.0f, 2.0f, 3.0f};
    api->netSend(api->user, entityUuid, 42, payload, sizeof(payload));
}

uint16_t messageId = 0;
unsigned char buffer[64];
uint32_t size = api->netReceive(api->user, entityUuid, &messageId, buffer, sizeof(buffer));
if (size > 0 && size <= sizeof(buffer)) {
    /* 处理 messageId 对应的 payload */
}
```

### 12.7 延迟与丢包模拟

- 编辑器 Network 面板：`Latency (ms)` 与 `Loss (%)`，点击 **Apply** 调用
  `NetworkRuntime::SetSimulation`；
- 服务端：`--latency` / `--loss`；Player：`--net-latency` / `--net-loss`；
- 模拟在收发两个方向分别生效，因此面板 RTT 约为设置的单向延迟的 2 倍；
- 丢包按概率丢弃不可靠快照；可靠通道（握手/心跳/自定义消息）由 ENet 重传保证。

对应自动化测试：

```powershell
ctest --test-dir out\build\windows-x64-release -R "Net:" --output-on-failure
```

覆盖：协议序列化往返、1 server + 2 client 同步、服务端重启后重连、协议版本不匹配拒绝、
200ms 延迟 + 5% 丢包下可连接并同步。

### 12.8 Network 面板字段

| 字段 | 含义 |
|---|---|
| Role / State | `Offline/Server/Client` 与客户端连接状态 |
| Endpoint / Protocol | 监听或连接地址、端口、协议版本 |
| RTT / Packet loss | 往返时延与丢包率（含模拟） |
| Messages / Bytes | 收发的消息数与字节数 |
| Snapshots / Simulated drops | 快照数量、模拟丢弃的数据包数 |
| Clients / Reconnects | 服务端客户端数、客户端重连次数 |
| Last error | 最近一次失败原因 |
| Host / Join / Disconnect | 启动服务端 / 连接 / 停止 |

---

## 13. 发布与安装（M10）

### 13.1 发布构建约束

发布包必须满足“下载即用”：不依赖 Visual Studio、CMake、vcpkg、Git、VC++ Redistributable。

- 预设 `windows-x64-release`：`VCPKG_TARGET_TRIPLET=x64-windows-static` + `STRINGRA_STATIC_CRT=ON`；
- MSVC 运行库静态链接（`/MT`），第三方库尽量使用 vcpkg 静态 triplet；
- 着色器以 `EmbeddedShaders.h` 内置，图标/版本信息资源（`assets/icon/stringra.rc`）编入 exe；
- Debug 预设仍为 `/MDd` + `x64-windows-static-md`，**不得用于发布**。

```powershell
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
ctest --preset windows-x64-release --output-on-failure
```

### 13.2 打包产物

```powershell
# 主产物：portable zip + SHA256SUMS.txt
pwsh tools\package.ps1 -Preset windows-x64-release

# 追加符号包（PDB）与 Inno Setup 安装器
pwsh tools\package.ps1 -SkipBuild -Symbols -Installer

# 自动检查/安装打包依赖（含 ISCC；VS Build Tools 需另跑 bootstrap 并加 -InstallVsBuildTools）
pwsh tools\package.ps1 -AutoInstall -Symbols -Installer

# 离线/内网：只从本地缓存安装依赖，绝不联网
pwsh tools\package.ps1 -Offline -InstallerCache D:\packages -Symbols -Installer
```

| 产物 | 说明 |
|---|---|
| `dist/stringra-mvp-<ver>-portable.zip` | **主产物**：解压即用（含 `manifest.json`、`verify.ps1`、`run-*.bat`） |
| `dist/stringra-mvp-<ver>-symbols.zip` | 可选：编辑器/Player/Server/示例模块 PDB |
| `dist/stringra-mvp-<ver>-setup.exe` | 可选：Inno Setup 安装器 |
| `dist/SHA256SUMS.txt` | 上述产物的 SHA256 |
| `licenses/` | 第三方许可证原文（随包分发） |

发布 CI：推送 `v*` 标签（或手动 `workflow_dispatch`）触发
`.github/workflows/release.yml`，依次执行 Release 构建 → ctest → 打包 →
生成校验和 → 上传 GitHub Release（portable/symbols/setup/SHA256SUMS）。

### 13.3 数据目录、portable 与卸载

| 模式 | 配置/布局/日志/最近项目 |
|---|---|
| 默认 | `%LOCALAPPDATA%\Stringra`（日志在其 `Logs/`） |
| `--portable` | 可执行文件旁 `StringraData/`（日志在其 `Logs/`） |

- `--portable` 可同时用于 `stringra_editor.exe`、`stringra_player.exe`、`stringra_server.exe`；
- 环境变量 `STRINGRA_EDITOR_CONFIG_DIR` 可覆盖配置目录，`STRINGRA_EDITOR_INI` 可单独覆盖布局文件；
- 卸载器只删除安装目录；`%LOCALAPPDATA%\Stringra` 按设计保留，手动删除即完全清理；
- 安装目录内的 `StringraData/` 与 `Logs/` 会由卸载器清理（若曾使用 portable 模式）。

### 13.4 干净机验收步骤

在一台未安装 VS/CMake/vcpkg/Git/VC++ Redistributable 的 Windows 10 22H2 或 Windows 11 x64 上：

1. 复制 `stringra-mvp-<ver>-portable.zip`，用 `certutil -hashfile <zip> SHA256`
   与 `SHA256SUMS.txt` 比对；
2. 解压到任意目录，运行 `powershell -ExecutionPolicy Bypass -File verify.ps1`：
   应输出 `PASS`（checked/missing/mismatch 均符合预期）；
3. 双击 `run-editor.bat`（或直接双击 `stringra_editor.exe`）：应直接出现窗口，无缺失 DLL/VC runtime 弹窗；
4. File → Open Project 打开 `samples\hello_scene\hello_scene.sgrproj`，Play 运行；
5. 运行 `run-player.bat --project samples\hello_scene\hello_scene.sgrproj --frames 200`
   与 `stringra_server.exe --scene samples\hello_scene\scenes\main.sgrscene.json --frames 60`；
6. 确认 `%LOCALAPPDATA%\Stringra` 生成；再用 `--portable` 启动，确认写入 exe 旁 `StringraData/`；
7. 若生成安装器，执行安装 → 启动 → 卸载：安装目录被删除，`%LOCALAPPDATA%\Stringra` 保留；
8. 记录构建预设、commit、Windows 版本、截图与日志，回填 `docs/04-acceptance.md`。

### 13.5 发布前检查清单

- [ ] `dumpbin /dependents` 无 `VCRUNTIME/MSVCP/ucrtbased/api-ms-win-crt`；
- [ ] 发布包无 `d3dcompiler_*.dll` 依赖（`package.ps1` 硬门禁）；
- [ ] 三个 exe 均存在，示例项目含预构建模块；
- [ ] `licenses/` 覆盖实际链接的第三方库（含 ENet）；
- [ ] `manifest.json` 覆盖包内文件，`verify.ps1` 输出 `PASS`；
- [ ] `run-editor.bat` / `run-player.bat` 可正常启动或给出用法提示；
- [ ] `SHA256SUMS.txt` 与实际产物一致；
- [ ] 干净机按 13.4 走通；
- [ ] 发布说明标注已知限制（第 11.1 节）。

### 13.6 故障排查：依赖自动安装失败

| 现象 | 可能原因 | 处理 |
|---|---|---|
| `依赖检查失败（缺失 N 项）` | 缺少 Git/CMake/Ninja/VS/SDK/vcpkg | `bootstrap.ps1 -CheckOnly` 查看明细；联网用 `-AutoInstall`，内网用 `-Offline -InstallerCache` |
| `需要管理员权限` / VS Build Tools 未装 | 安装 VS Build Tools 必须提权 | 以管理员身份运行 `bootstrap.ps1 -AutoInstall -InstallVsBuildTools`；脚本会打印可复制命令 |
| `未找到 winget` | 系统未安装 App Installer | 安装 App Installer 后重试，或改用离线缓存 |
| 离线缓存缺少安装包 | `-InstallerCache` 未放齐 | 按 `*cmake*.msi\|*.exe`、`*ninja*.zip`、`*git*.exe`、`vs_BuildTools.exe`、`innosetup*.exe` 准备 |
| CI 中报“只检查、不自动安装” | `CI`/`TF_BUILD` 为真 | 在 CI 运行器镜像中预装依赖；CI 不执行自动安装 |

---

## 附录 A：快捷键总表（M6 定稿）

| 快捷键 | 功能 | 生效范围 |
|---|---|---|
| Ctrl+N / Ctrl+O / Ctrl+S / Ctrl+Shift+S | 新建/打开/保存/另存场景 | 全局 |
| Ctrl+Z / Ctrl+Y | 撤销/重做 | 全局 |
| Ctrl+D | 复制选中实体 | Hierarchy/Viewport |
| Delete | 删除选中实体 | Hierarchy/Viewport |
| F2 | 重命名 | Hierarchy |
| F | 聚焦选中 | Viewport |
| G / R / S | 平移/旋转/缩放 Gizmo | Viewport |
| Shift（拖拽时） | Gizmo 吸附 | Viewport |
| RMB + WASD/QE | 相机飞行 | Viewport |
| Alt+LMB / MMB / 滚轮 | 环绕 / 平移 / 推拉 | Viewport |
| F5 / F6 / F7 | Play / Pause / Stop | 全局（PIE） |
| Ctrl+Shift+F | 写当前帧统计到日志（`stat`） | 全局 |
| Esc | 退出 Player / sandbox；编辑器中取消拖拽/选择 | 全局 |

## 附录 B：命令行参数（M10 实际）

`stringra_editor.exe`：

| 参数 | 默认 | 说明 |
|---|---|---|
| `--project <path>` | 空 | 打开 `.sgrproj`/`.sgrproject.json`；空则未命名项目 |
| `--scene <path>` | 项目 defaultScene | 场景覆盖（相对项目根或绝对） |
| `--frames <N>` | 0 | 自动退出帧数（冒烟/CI） |
| `--log-level <level>` | `info` | trace/debug/info/warn/error |
| `--warp` | 关 | 强制 WARP 软件光栅（无独显/CI） |
| `--no-debug-layer` | — | 关闭 D3D11 调试层 |
| `--portable` | 关 | 配置/布局/日志写入 exe 旁 `StringraData/` |
| `--help` | — | 用法 |

`stringra_player.exe`：

| 参数 | 默认 | 说明 |
|---|---|---|
| `--project <path>` | 必填 | 项目文件 |
| `--scene <path>` | 项目 defaultScene | 场景覆盖 |
| `--frames <N>` | 0 | 运行 N 帧后退出 |
| `--duration <秒>` | 0 | 运行 N 秒后退出（AC-25 用 5） |
| `--log-level <level>` | `info` | trace/debug/info/warn/error |
| `--warp` | 关 | WARP |
| `--debug-layer` | 关 | 打开 D3D11 调试层 |
| `--null-audio` | 关 | 空音频设备（CI/无声卡） |
| `--net-host [addr:]port` | — | Player 作为服务端并开始监听 |
| `--net-connect host[:port]` | — | Player 作为客户端连接服务器（默认端口 7777） |
| `--net-latency <ms>` | 0 | 单向延迟模拟 |
| `--net-loss <percent>` | 0 | 丢包模拟（0–100） |
| `--portable` | 关 | 配置/日志写入 exe 旁 `StringraData/` |
| `--help` | — | 用法 |

`stringra_server.exe`（M9）：

| 参数 | 默认 | 说明 |
|---|---|---|
| `--scene <path>` | 空 | 加载 `.sgrscene.json` |
| `--port <N>` | 7777 | 监听端口 |
| `--address <addr>` | `0.0.0.0` | 监听地址 |
| `--latency <ms>` | 0 | 单向延迟模拟 |
| `--loss <percent>` | 0 | 丢包模拟（0–100） |
| `--frames <N>` | 0 | 运行 N 帧后退出 |
| `--duration <秒>` | 0 | 运行 N 秒后退出 |
| `--log-level <level>` | `info` | trace/debug/info/warn/error |
| `--portable` | 关 | 日志写入 exe 旁 `Logs/` |
| `--help` | — | 用法 |

`sandbox.exe`：

| 参数 | 默认 | 说明 |
|---|---|---|
| `--log-level <level>` | `info` | trace/debug/info/warn/error |
| `--frames <N>` | 0 | 自动退出帧数（冒烟/CI） |
| `--help` | — | 用法 |

## 附录 C：环境变量

| 变量 | 作用 |
|---|---|
| `VCPKG_ROOT` | vcpkg 路径（CMake 预设的 toolchain 使用） |
| `STRINGRA_EDITOR_CONFIG_DIR` | 覆盖配置目录（默认 `%LOCALAPPDATA%\Stringra`）；`--portable` 等价于指向 exe 旁 `StringraData` |
| `STRINGRA_EDITOR_INI` | 覆盖编辑器布局 ini 路径（默认 `<配置目录>\editor_layout.ini`） |
| `STRINGRA_D3D11_WARP` | 设为 `1`/`true` 时强制 WARP（等价 `--warp`） |
| `STRINGRA_AUDIO_NULL` | 未实现（Player 用 `--null-audio`；单测通过 `nullDevice` 显式启用空设备） |
| `SDL_VIDEODRIVER` | SDL3 驱动选择；Linux 校验时用 `offscreen`（Windows 不需要） |

---

## 里程碑覆盖矩阵

| 章节 | M1 | M4 | M5 | M6 | M7 | M8 | M9 | M10 |
|---|---|---|---|---|---|---|---|---|
| 1 环境与安装 | 正文（待 Windows 实测） | — | — | — | — | 复核 | — | 发布包无需安装 |
| 2 构建与运行 | 正文（待 Windows 实测） | — | — | — | — | 打包/Player/性能基线 | 测试规模更新 | 2.8 改为 portable 流程 |
| 3 编辑器上手 | 骨架 | 正文+截图 | 补 Asset Browser | 补 PIE/快捷键 | 补物理/音频/模块 Inspector | 正文 + hello_scene 演示 | Network 面板 | — |
| 4 场景工作流 | — | 骨架 | 补资源引用 | 正文 | 补 PIE 物理/音频/逻辑运行时 | 定稿 | 网络复制边界 | — |
| 5 资源工作流 | — | 骨架 | 正文 | — | — | 定稿 | — | — |
| 6 逻辑模块 | — | — | — | 骨架 | 正文 | 复核 | 12.6 网络宿主 API | — |
| 7 物理 | — | — | — | — | 正文 | 复核 | 12.5 不复制物理 | — |
| 8 音频 | — | — | — | — | 正文 | 复核 | — | — |
| 9 项目结构 | 正文（M1 实际） | 更新 | 更新 | 更新 | 更新 | M8 定格 | 新增 engine/net、apps/server | 新增 assets/icon、tools/installer |
| 10 故障排查 | 10.2 构建类 | UI 类 | 资源类 | 撤销/PIE 类 | 模块/物理/音频类 | 汇总 | 10.8 网络 | 10.9 发布/安装 |
| 11 已知限制/路线图 | 部分正文 | 追加 | 追加 | 追加 | 追加 | 定稿 | 追加网络限制 | M10 定稿 |
| 12 网络（M9） | — | — | — | — | — | — | 正文 | 复核 |
| 13 发布与安装（M10） | — | — | — | — | — | — | — | 正文 |

> 每次填充后：① 实测后才去掉【待 Windows 验证】；② 更新本矩阵；③ 更新 `docs/00-index.md` 文档版本。
