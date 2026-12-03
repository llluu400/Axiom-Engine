# 03 依赖对比与推荐（M0）

> 本文所有版本号均为**锁定目标**，M1 落地时以实际拉取到的提交/版本为准，并把准确值写回本文与 `cmake/Dependencies.cmake`。
> 三个带 ⚠ 的小节是**阻塞决策**，需你确认后 M1 才能锁定工程骨架。

## 1. 依赖获取策略

| 方案 | 可重复性 | 首次构建耗时 | 离线/内网 | 版本升级 | 运维成本 | 适用 |
|---|---|---|---|---|---|---|
| **vcpkg manifest（推荐用于编译型依赖）** | 高：`builtin-baseline` 锁定，版本集中 | 高（首次编译，CI 可二进制缓存） | 需预拉取/镜像 | 改 baseline + 版本约束，可审 | 中：需 bootstrap 与三元组约定 | SDL3、Assimp、Jolt |
| FetchContent（推荐用于 header-only / 分支依赖） | 高：锁定 commit | 低（头文件库几乎零成本） | 需 Git 可访问 | 改 GIT_TAG | 低 | glm、entt、spdlog、nlohmann_json、ImGui(docking)、stb、miniaudio、Catch2 |
| Git submodule | 高 | 低 | 好 | 改指针 | 中（子模块纪律） | 备选，不采用（增加协作摩擦） |
| 系统包 / 手工拷贝 | 低 | — | — | 不可控 | 高 | 不采用 |

**结论（D-04）**：混合方案。

- 需要真正编译且平台相关的：`vcpkg.json` manifest + `x64-windows-static-md` 三元组（静态库 + 动态 CRT，减少运行时 DLL 数量）。
- header-only 或必须锁分支的：`FetchContent`，固定 commit，集中在 `cmake/Dependencies.cmake`。
- 若某 vcpkg 端口在静态三元组下有兼容问题（如 Assimp 可选特性），回退三元组 `x64-windows` 并在打包时复制 DLL，文档记录。

## 2. ✅ 决策 D-01（已确认）：窗口与输入库 —— SDL3 vs GLFW

| 维度 | SDL3 ≥ 3.2 | GLFW 3.4 | 对 MVP 的影响 |
|---|---|---|---|
| 许可证 | zlib（宽松） | zlib（宽松） | 均合规 |
| 体积/依赖 | 较大（多子系统，含音频/线程等） | 很小，专注窗口/输入 | 构建体积差 ≪ 1 分钟，可接受 |
| 键盘/鼠标 | 完整，键码为 SDL 定义 | 完整，键码为 GLFW 定义 | 均满足 |
| **IME / 中文输入** | `SDL_StartTextInput` + 候选框定位 `SDL_SetTextInputArea` | 仅有字符回调，**无候选框定位** | 编辑器重命名实体需要中文输入；SDL3 明显占优 |
| **文件拖放** | `SDL_DROP_FILE` 事件（拖入 glTF 直接导入） | `GLFW` drop callback | 两者均有；SDL3 事件信息更完整 |
| 剪贴板 | 文本 + 主选择区 | 文本 | 均满足 |
| 手柄/热插拔 | 完整（后续路线图需要） | 无 | SDL3 一次到位 |
| 高 DPI / 多显示器 | 每显示器缩放、DPI 事件 | 内容缩放回调 | 均满足，SDL3 更完整 |
| 触摸/触控笔 | 支持 | 不支持 | 非 MVP 需求 |
| **ImGui 官方后端** | `imgui_impl_sdl3.cpp`（1.91+） | `imgui_impl_glfw.cpp`（更成熟） | 两者可用；GLFW 后端历史更长，SDK 侧更稳；本项目已按 SDL3 后端落地（M4，ImGui v1.92.9-docking） |
| ABI 稳定性 | SDL3 自 3.2.0 承诺 ABI 稳定 | 3.x ABI 稳定 | 均满足 |
| 维护状态 | 活跃（2025 起 3.x 持续发布） | 活跃（3.4 稳定） | 均满足 |
| 未来平台 | 桌面/移动/主机覆盖广 | 桌面为主 | SDL3 更适合"后续扩展 Linux/macOS" |
| 与本项目耦合面 | 仅 `stringra/platform/sdl3` | 仅 `stringra/platform/glfw` | 切换成本约 300–500 行 + ImGui 后端切换 |

**推荐：SDL3 ≥ 3.2**（D-01 建议确认）。

理由排序：① IME 候选框定位与中文输入是编辑器刚需，本项目主要使用者为中文环境；② 拖放/剪贴板/手柄一次覆盖，减少后续返工；③ 跨平台预留最完整；④ 许可证与 ABI 稳定。

代价与缓解：SDL3 比 GLFW 大、API 面更宽，但所有使用被限制在 `stringra/platform/sdl3/` 内；ImGui 使用官方 SDL3 后端，遇版本问题可回退 GLFW 而不影响上层。**不选 GLFW 的核心理由**：中文输入体验与手柄支持缺失，后续必然要换。

## 3. ✅ 决策 D-02（已确认）：场景体系 —— entt vs 自研场景树

| 维度 | entt 3.15（推荐） | 自研轻量场景树 |
|---|---|---|
| 许可证 | MIT | 自有 |
| 代码量（引擎侧） | 存储/视图开箱即用；仍需自写层级、ID 映射、序列化、注册表 | 需自写存储、迭代、增删安全、组件容器、层级、序列化、注册表，约 2000–4000 行 |
| 性能 | sparse set，遍历缓存友好，成熟 | 朴素实现通常更慢；要追平需做大量优化 |
| 删除/迭代安全 | 已解决（版本号、deferred destroy 模式有成熟用法） | 易在删除/迭代器失效细节出 bug——编辑器高频增删，风险高 |
| 层级树 | **无原生层级**，需 `Parent` 组件 + 自有子列表索引（两种方案都要写） | 原生树形，父子操作直观 |
| 序列化 | 需自写组件注册表（两种方案都要写） | 同左 |
| 编辑器需求匹配 | 需要一层"领域封装"（World）来提供 UUID/层级/Inspector 元数据 | 天然贴合编辑器 |
| 调试体验 | 模板错误信息长；但使用面窄（仅 World 内部） | 完全可控，易读 |
| 依赖风险 | header-only、无编译成本、社区广、版本稳定 | 无外部风险 |
| 更换成本 | 被隔离在 `World` 内部与 `View()` 调用点，约 20 处 | 无更换问题，但初期开发成本高 |
| 对 MVP 时间的影响 | 省下 2–3 天的存储/生命周期调试时间 | 多花时间，且不是产品差异化 |

**推荐：entt 3.15 + 引擎自有场景层**（D-02 建议确认）。

理由：ECS 存储不是本项目的差异化价值，把时间花在渲染、编辑器、热重载上更合理；entt 的存储/迭代成熟可靠。关键是在 `World` 外部封装中把**层级、UUID、生命周期、序列化、组件注册**全部掌握在自己手里，为后续替换留出切口（见 `02-architecture.md` 第 7 节）。

不选自研的核心理由：编辑器对"创建/删除/撤销/重载"的稳定性要求高，自研存储在删除与迭代安全上最容易出隐蔽 bug；且自研并不能减少层级/序列化的工作量。

## 4. ✅ 决策 D-03（已确认）：物理 —— Jolt vs Box2D

| 维度 | Jolt Physics 5.x（推荐） | Box2D 3.x |
|---|---|---|
| 维度支持 | **3D** | **仅 2D**（v3 为重写，仍是 2D） |
| 与 MVP 场景匹配 | 3D 相机 + 3D 网格 + 重力落地，直接匹配 | **不匹配**：无法实现"球体落在 3D 地面上"的验收 |
| 许可证 | MIT | MIT |
| 维护状态 | 活跃（Jorrit Rouwe / Horizon 生产使用） | 活跃（Erin Catto） |
| 性能 | 高，支持多线程（MVP 用单线程 JobSystem） | 高（2D 场景） |
| 形状/功能 | Box/Sphere/Capsule/Convex/Mesh/Heightfield、约束、角色、车辆、布娃娃 | 2D 多边形/圆、关节、射线 |
| 集成成本 | 中：需注册 Allocator/Factory、编译源文件、DebugRenderer 适配 | 低：单库、API 简洁 |
| 编译时间/体积 | 较大（数百个源文件），首次构建慢 | 很小 |
| 替代方案 | Bullet3（zlib，老旧）、PhysX 5（BSD-3，体积大/GPU）、ReactPhysics3D（zlib，较小但生态弱） | 不适用于 3D |

**推荐：Jolt Physics 5.x**（D-03 建议确认）。

理由：MVP 是 3D 引擎，2D 物理无法满足验收底线（"动态球受重力落地并停在地面"、"碰撞体调试线框"）。Jolt 许可证宽松、维护活跃、形状覆盖满足 MVP，且其右手 Y-up 坐标系与本项目一致，减少转换。

代价与缓解：编译体积/时间（R-03）——只启用必要源文件、CI 缓存；MVP 只暴露 Box/Sphere/Capsule、Static/Kinematic/Dynamic、射线、Trigger 日志，不做角色/约束/车辆。

若你希望 MVP 面向 2D 游戏，则选 Box2D 并把渲染与相机降为 2.5D，这会改变验收清单——**不建议**，请明确否决 3D 验收项。

## 5. 全量依赖清单

### 5.1 工具链

| 名称 | 版本 | 许可证 | 用途 | 获取 |
|---|---|---|---|---|
| Visual Studio 2022（MSVC v143） | 17.8+（19.38+） | 商业/EULA（免费社区版） | 编译器、调试器、PDB | 官方安装器，勾选"使用 C++ 的桌面开发" + Windows SDK |
| Windows SDK | 10.0.22621.0+ | Microsoft EULA | D3D11/DXGI/D3DCompile、Win32 API | VS 安装器组件 |
| CMake | 3.28+ | BSD-3-Clause | 构建 | 官方安装器 / winget |
| Ninja | 1.11+ | Apache-2.0 | 构建后端 | 官方 / winget / VS 自带 |
| Git | 2.40+ | GPL-2.0（工具，不链接分发） | 依赖获取 | 官方 |
| vcpkg | 2024.12+（锁 commit） | MIT | 编译型依赖管理 | 仓库自带/官方 bootstrap |
| PowerShell | 5.1+（CI 用 7.x） | Microsoft | 构建脚本 | 系统自带 |

#### 5.1.1 自动获取（M10 补充）

`tools/DependencyCheck.psm1` 统一提供依赖检查与安装，`bootstrap.ps1`、`build.ps1`、`package.ps1` 复用：

| 依赖 | winget 包 ID / 获取方式 | 离线缓存文件（`-InstallerCache`） |
|---|---|---|
| Git | `Git.Git`（先 `--scope user`，失败再默认范围） | `*git*.exe` |
| CMake | `Kitware.CMake`（先 `--scope user`，失败再默认范围） | `*cmake*.msi` 或 `*cmake*.exe` |
| Ninja | `Ninja-build.Ninja`（先 `--scope user`，失败再默认范围） | `*ninja*.zip` |
| VS2022 C++ 工作负载 / Windows SDK | 下载 `vs_BuildTools.exe`，加 `VCTools` + `Windows11SDK.22621`（需管理员） | `vs_BuildTools.exe` |
| vcpkg | `git clone` + `bootstrap-vcpkg.bat`（`VCPKG_ROOT` 或 `C:\dev\vcpkg`） | 预置 `VCPKG_ROOT` |
| Inno Setup 6（仅 `-Installer`） | `JRSoftware.InnoSetup` | `innosetup*.exe` |

说明：

- 默认 `bootstrap.ps1` 只检查并在缺失时报错；`-AutoInstall` 才安装，VS Build Tools 需显式 `-InstallVsBuildTools` 且以管理员运行。
- `-Offline -InstallerCache <dir>` 绝不联网，只在缓存目录递归匹配上表文件并静默安装；缺失项汇总后报错。
- CI（`CI`/`TF_BUILD` 为真）只检查、不自动安装，依赖须由运行器镜像预置。
- 安装完成后脚本合并 Machine+User 的 PATH 刷新当前会话，并提示“新开终端后生效”。

### 5.2 库依赖

| 名称 | 版本（锁定目标） | 许可证 | 获取 | 用途 | 新增? | 替代方案（为何不选） |
|---|---|---|---|---|---|---|
| SDL3 | 3.2.x | zlib | vcpkg | 窗口/输入/IME/拖放/动态库辅助 | 已定（待确认） | GLFW（见 D-01） |
| glm | 1.0.1 | MIT | FetchContent | 数学 | 已定 | DirectXMath（仅 Windows、API 割裂）、自研（不必要） |
| entt | 3.15.x | MIT | FetchContent | 组件存储/迭代 | 待确认 | 自研（见 D-02） |
| spdlog | 1.15.x | MIT（内置 fmt） | FetchContent | 日志 | 已定 | 自研日志（丧失格式化/滚动能力） |
| Dear ImGui（docking 分支） | `v1.92.9-docking`（tag 锁定，非分支） | MIT | FetchContent | 编辑器 UI | 已接入（M4） | Qt（重、许可证/体积）、自绘（不可行） |
| nlohmann/json | 3.12.x | MIT | FetchContent | 场景/材质/项目序列化 | **新增** | rapidjson（更底层、无异常友好错误）、simdjson（只读）、自研（错误处理成本高）；理由：可读错误信息 + header-only + 与测试配合好 |
| stb_image | 2.30 | Public Domain / MIT | FetchContent（单头） | PNG/JPG/TGA 解码 | **新增** | Windows WIC（平台绑定，破坏跨平台预留）；理由：单头文件、零构建成本、跨平台 |
| Assimp | 5.4.x | BSD-3-Clause | vcpkg（仅 glTF/OBJ importer） | 模型导入 | 已定（可选） | cgltf + tinyobjloader（更小，但需两套；M8 可评估替换） |
| miniaudio | 0.11.x | MIT-0 / Public Domain（双许可） | FetchContent（单头） | 音频播放/空间化/解码 | 已定 | SoLoud（zlib，功能多但依赖多）、FMOD（商业许可）、自研（不可行） |
| Jolt Physics | 5.2.0 | MIT | vcpkg（Windows）/ FetchContent（Linux） | 3D 物理 | 已定 | Box2D（2D）、Bullet3（老旧）、PhysX（体积/许可复杂度） |
| ENet | 1.3.18 | MIT | FetchContent（静态） | 网络传输（M9） | **新增（M9）** | GameNetworkingSockets（功能强但依赖 Steam 生态，后续经 `INetTransport` 替换）；理由：轻量、MIT、跨平台、易嵌入 |
| Catch2 | 3.8.x | BSL-1.0 | FetchContent | 单元/集成测试 | **新增（测试）** | doctest（更轻、编译更快，但断言/报告生态略弱）；理由：CMake 集成成熟、CI 报告易接入 |
| vcpkg | 锁 commit | MIT | 仓库 | 依赖管理 | 工具 | 手工管理（不可接受） |

> 说明：ImGui docking 分支不在 vcpkg 官方端口中提供 docking 变体，因此必须 FetchContent 锁 commit；这是采用混合获取策略的直接原因。

### 5.3 许可证合规要求

- 允许：MIT / BSD-2/3 / zlib / BSL-1.0 / Public Domain / Apache-2.0（仅工具）。
- **禁止**引入 GPL / AGPL / LGPL / SSPL 类传染性许可（Git 仅作为工具，不链接进产物）。
- 交付根目录 `THIRD_PARTY_NOTICES.md`（M1 创建）：逐条列出库名、版本、许可证、版权声明原文链接。
- Assimp（BSD-3）、SDL3（zlib）、Jolt（MIT）、ENet（MIT）等均要求保留版权与许可声明，随二进制分发时放入 `licenses/`（M10 打包包含）。
- miniaudio 选择 MIT-0 许可版本，避免"公有领域"在不同司法辖区的解释差异。

## 6. 新增依赖准入流程（后续必须遵守）

1. 说明用途与不可替代性；优先用现有依赖组合解决。
2. 明确许可证（必须是允许清单内）与版权声明存放位置。
3. 给出至少 1 个替代方案与不选原因。
4. 评估构建成本（首次编译时间 / 二进制体积 / 运行时 DLL 数量）与 CI 影响。
5. 锁定版本（commit 或精确版本），在 `cmake/Dependencies.cmake` 单点维护，并更新本文件 5.2 表。

## 7. 版本锁定与升级策略

- 所有第三方版本集中在 `cmake/Dependencies.cmake`（FetchContent）与 `vcpkg.json` + `vcpkg-configuration.json`（vcpkg baseline）。
- M1 实际拉取并完成 Linux 编译校验的版本：glm `1.0.1`、spdlog `v1.15.3`、Catch2 `v3.7.1`、SDL3 `release-3.2.0`（headless 构建）。Windows 下 vcpkg 端口的具体版本在首次构建后补记。
- 升级走独立 PR：必须跑全量测试 + 手动验收 AC-05/AC-13/AC-17/AC-19（渲染/资源/物理/热重载是回归热点）。
- ImGui docking 分支升级需要人工比对 `imgui_impl_sdl3` / `imgui_impl_dx11` 变更；升级记录写入本文附录（M1 起）。
- 不允许 `GIT_TAG master/main` 或 `vcpkg` 无 baseline。
- 当前状态：`stb` 已固定到 commit `6b5799b`；`vcpkg-configuration.json` 仍由 `bootstrap.ps1` 首次生成（写入运行时 baseline），建议生成后提交入库以锁定。

## 8. 决策状态（2026-11-04 已确认）

1. **D-01 窗口库**：SDL3 ≥ 3.2（已确认）。
2. **D-02 场景体系**：entt 3.15 + 引擎自有场景层（已确认）。
3. **D-03 物理**：Jolt Physics 5.x（3D）（已确认）。

已确认的默认项：vcpkg 三元组 `x64-windows-static-md`；测试框架 Catch2 v3；场景 JSON；引擎工作名 弦界引擎 Stringra / 命名空间 `stringra`；`stringra_editor_core` 不依赖 ImGui。

后续若需变更任意一项，必须走第 6 节"新增依赖准入流程"并同步更新 `01-requirements.md`、`04-acceptance.md`。
