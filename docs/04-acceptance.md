# 04 MVP 验收清单与测试策略（M0）

> 目标：把"验收底线"拆成可执行、可观察、可复现的条目。每条 AC 都必须在对应里程碑实测通过，否则不得进入下一阶段（门禁见第 6 节）。
> 本文中带"计划命令"的条目在 M1 实际验证后回填为确定命令；未验证前不得声称已通过。

## 1. 验收环境基线

| 项 | 要求 |
|---|---|
| OS | Windows 11 x64（另需在 Windows 10 22H2 上做一次冒烟） |
| CPU/GPU | 4 核+ / GTX 1660 或同级（FL11_0） |
| 磁盘 | SSD，工程与依赖预留 ≥ 30 GB |
| 工具 | VS2022 17.8+、CMake 3.28+、Ninja、Git、vcpkg（基线锁定） |
| 显示器 | 1080p 100% 缩放 + 一次 150% 缩放验证（DPI） |
| 音频 | 可用输出设备；另需一次"无声卡/RDP"场景验证降级 |
| 干净机 | AC-22 使用一台未装依赖的机器（或全新用户目录）按文档复现 |

## 2. MVP 验收清单

图例：类型 `A`=自动化（ctest/脚本）、`M`=手动；里程碑为首次应通过的阶段。

### 2.1 构建与工程

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-01 | M1 | A | 干净配置与构建 | `powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Preset windows-x64-debug` | 退出码 0；M1 阶段产物为 `out/build/windows-x64-debug/bin/sandbox.exe` 与测试程序；`axiom_editor.exe`/`axiom_player.exe` 分别在 M4/M8 出现 |
| AC-02 | M1 | A | 测试全绿 | `ctest --preset windows-x64-debug --output-on-failure` | 0 失败；M10 目标 ≥ 110 个用例；Linux 交叉校验最新结果：`linux-plat` 117/117、`linux-m4` 113/113 |
| AC-03 | M1 | A | CI 通过 | 推送分支触发 `.github/workflows/windows-ci.yml` | configure/build/test 三步绿；构建日志与产物可下载；缓存命中后总时长 < 15 分钟 |
| AC-28 | M8/M10 | A | 打包可运行 | `pwsh tools/package.ps1 -Preset windows-x64-release` | 产出 `dist/axiom-mvp-<ver>-portable.zip` 与 `SHA256SUMS.txt`；解压到无 VS/VC runtime 的机器可运行编辑器与示例项目，`licenses/` 存在 |

### 2.2 编辑器核心

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-04 | M4 | M | 编辑器启动与布局 | 启动 `axiom_editor.exe`，打开示例项目 | 3 秒内出窗口；默认布局含 Hierarchy/Inspector/Viewport/Asset Browser/Console/Stats；拖动停靠、关闭面板、`Reset Layout` 均正常；重启后布局保持 |
| AC-05 | M2/M4 | M | 视口渲染 | 打开 `scenes/main.axscene` | 视口显示地面网格、立方体、球、方向光效果；无闪烁/黑屏；缩放窗口画面比例正确 |
| AC-06 | M4 | M | 创建/删除实体 | Hierarchy 右键 → Create → Cube/Sphere/Empty/Camera/Directional Light/Point Light/Audio Source | 实体立即出现且被选中；删除后消失；删除父实体时子实体按文档规则处理并有 Console 提示 |
| AC-07 | M5 | M | 选择 | 视口左键点实体、Ctrl+左键加选、拖拽框选、点击空白 | 选中描边出现；多选时 Inspector 显示多选状态；点击空白清空选择 |
| AC-08 | M5 | M | Hierarchy 操作 | 搜索名称；拖拽 A 到 B；右键 Rename/Duplicate/Unparent/Delete | 拖拽后世界位置保持；环检测拒绝并报错；1000 实体展开/滚动不卡（>16ms 记为 P1 缺陷） |
| AC-09 | M5 | M | Inspector 编辑 | 修改 Transform/相机/网格/材质/灯光/刚体参数 | 视口即时更新；非法输入（NaN/负缩放）被拒绝并提示 |
| AC-10 | M4 | M | 相机操作 | RMB+WASD/QE（Shift 加速）、MMB 平移、Alt+LMB 环绕、滚轮、F 聚焦 | 无翻转/跳变；聚焦后选中实体居中 |
| AC-11 | M6 | M | Gizmo | 切换 G/R/S；本地/世界；开吸附拖动 | 轴命中准确；拖动平滑；吸附步长符合 0.25m/15°/0.1；拖拽只产生 1 条撤销 |
| AC-12 | M6 | M | 撤销/重做 | 依次执行：创建实体→改 Transform→改材质颜色→重命名→改父子→删除实体；连续 Ctrl+Z 到底，再 Ctrl+Y 到底 | 每步状态与操作前/后一致；撤销栈名称正确；栈上限 200 条后丢弃最旧且不崩 |
| AC-13 | M3/M6 | M | 保存/加载场景 | Ctrl+S 保存 → 关闭场景 → 重新打开 | 层级、组件字段、材质/网格/音频引用一致；无"丢失组件"warning；保存为原子写入（见 AC-23） |
| AC-24 | M6 | M | 未保存提示 | 修改场景后关闭窗口/新建/打开其他场景 | 出现"保存/不保存/取消"模态；取消后不丢失修改；不保存后脏标记清除 |
| AC-26 | M5 | M | 项目打开 | 菜单 File → Open Project；重新启动编辑器 | 项目对话框可用；最近项目列表可再次打开；项目切换后 Asset Browser/场景路径刷新 |
| AC-27 | M6 | M | 快捷键一致性 | 对照《引擎使用说明》快捷键表逐项操作 | 全部一致；无冲突（如 Ctrl+D 与 Delete 行为明确） |
| AC-20 | M4 | M | Console | 触发 error（如缺失资源）；切换级别/分类过滤；搜索；清空；复制 | 日志即时出现且带 category/level；过滤正确；清空只影响 UI；`bin/Logs/*.log` 有同一记录 |

### 2.3 资源

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-14 | M5 | M | 资源导入 | 将 PNG、GLTF/OBJ、WAV、`.axmat` 从资源管理器窗口拖入 Asset Browser；再从 Asset Browser 拖到 Inspector 的 Mesh/Material/Audio 槽 | 生成 `.meta`；资源出现在浏览器（可网格/列表切换）；引用后视口出现模型/贴图；音频可播放 |
| AC-15 | M3/M5 | M | 缺失资源 | 删除一个已被引用的贴图文件（保留 `.meta` 或一并删除），重开场景 | 洋红棋盘占位；Console error 指明 AssetId 与来源实体；场景文件不被改写 |
| AC-23 | M3/M7 | M | 异常路径 | ① 打开手工改坏 JSON 的场景 ② 加载错误架构的模块 DLL ③ 打开不存在项目 | 三种情况都给出明确错误且不崩溃；① 保留旧场景/空场景；② 拒绝加载并保持旧模块；③ 回到欢迎/上一项目 |
| AC-29 | M7 | A/M | 泄漏与对象计数 | Debug 构建反复 Play/Stop 10 次后查看对象计数日志 | GPU 资源、物理体、音频声源、模块实例计数归零；无 D3D Live Object 警告（若启用） |

### 2.4 PIE / 物理 / 音频 / 逻辑

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-16 | M6 | M | Play-in-Editor | 记录编辑态场景 JSON 快照 → Play → 暂停 → 继续 → Stop；再次导出快照并对比 | 视口显示运行时世界；Play 中 Inspector 只读、Gizmo 隐藏；停止后两份 JSON 逐字段一致；反复 20 次无崩溃 |
| AC-17 | M7 | M | 物理基础 | 场景中地面（Static Box）+ 动态球（Dynamic Sphere，mass=1）；Play | 球受重力下落并停在地面，不穿透；调 friction/restitution 有明显效果；调试线框开关正确；暂停不步进；低帧率（拖动窗口）不瞬移发散 |
| AC-18 | M7 | M | 音频基础 | 导入 WAV → AudioSource（playOnStart/loop/volume/spatialized）→ Play；移动相机远离 | 有声；调 volume 生效；空间化下距离越远越轻；Stop 后无声；无设备环境降级为警告不崩溃 |
| AC-19 | M7 | M | 逻辑模块与热重载 | 打开示例项目 → Build & Reload Module；修改模块源码中的旋转角速度 → 再次 Build & Reload；重复 20 次；中途拖拽窗口 | 首次加载后实体按模块逻辑旋转；热重载后行为按新参数；Console 显示构建输出；20 次无崩溃/无 AV；ABI 不匹配的 DLL 被拒绝 |
| AC-30 | M7 | M | 稳定性 | 1000 实体场景 + 反复 PIE + 连续拖拽窗口/停靠 + 反复重载 10 分钟 | 无崩溃、无卡死；内存增长 < 50MB（任务管理器观察，作为参考而非硬门禁） |

### 2.5 文档与示例

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-21 | M8 | M | 示例项目 | 打开 `samples/hello_scene/hello_scene.axproj`，直接 Play | 演示内容含地面、动态球堆、贴图模型、音频、示例逻辑模块；第 4 节的演示脚本可完整走通 |
| AC-22 | M8 | M | 文档复现 | 在一台干净机（仅装 Git）按《引擎使用说明》第 1–2 章从零构建并启动示例 | 全部命令可复制执行；无隐藏手工步骤；Windows 版本/VS 组件/CMake/Ninja 版本检查通过 |
| AC-25 | M8 | A/M | 性能基线 | Release 构建，1280×720 视口，500 实体/约 100 万三角面，1 平行光 + 4 点光，站立 5 秒 | 平均 FPS ≥ 60；帧时间 P95 ≤ 20ms；日志 `stat` 有记录（测量方法见第 5 节） |

### 2.6 Player 与打包

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-01P | M8 | A | Player 冒烟 | `axiom_player.exe --project samples\hello_scene\hello_scene.axproj --frames 200` | 退出码 0；日志含场景加载/资源索引/`stat` 行；窗口显示场景（含物理/音频/逻辑运行时） |
| AC-01L | M8 | A | 逻辑模块加载 | Player 打开 hello_scene，观察 `Hello Logic` 实体 | 实体按圆周运动；日志无 `module` 加载错误 |
| AC-28P | M8 | M | 打包目录 | `pwsh tools\package.ps1 -Preset windows-x64-release` | `dist/axiom-mvp-<ver>/` 含三个 exe、示例项目、`licenses/`；ZIP 可解压 |

### 2.7 网络（M9）

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-31 | M9 | A/M | 1 server + 2 client 同步 | `axiom_server --scene samples\hello_scene\scenes\main.axscene.json`，两个 `axiom_player --net-connect 127.0.0.1:7777` | 两个客户端均 `Connected`；服务端客户端数为 2；实体 Transform 在两端一致更新 |
| AC-32 | M9 | A/M | 断线重连 | 运行服务端与客户端，关闭服务端后重启 | 客户端进入重连循环；服务端恢复后自动重连并重新同步实体；`Reconnects` 增长 |
| AC-33 | M9 | A | 协议版本不匹配拒绝 | 用不同协议版本的客户端连接服务端（自动化用例覆盖） | 服务端回 `Reject(ProtocolVersion)`；客户端 `Failed` 且不再重试 |
| AC-34 | M9 | A | 200ms 延迟 + 5% 丢包 | 服务端 `--latency 200 --loss 5`（或两端面板设置），连接并运行 | 握手成功、实体持续同步；面板 RTT 约 400ms、丢包率接近设置值 |
| AC-35 | M9 | M | Network 面板 | 编辑器 Play 后 Host/Join，观察面板 | Role/State/Endpoint/Protocol/RTT/丢包/消息/字节/快照/客户端/重连/Last error 数据正确；模拟延迟丢包立即生效 |

### 2.8 发布工程化（M10）

| 编号 | 里程碑 | 类型 | 检查项 | 操作步骤 | 预期结果 |
|---|---|---|---|---|---|
| AC-36 | M10 | M | 干净机双击可运行 | 在未装 VS/CMake/vcpkg/Git 的 Windows 上解压 portable zip，双击 `axiom_editor.exe` | 正常出窗口；不弹缺失 DLL/VC runtime 提示 |
| AC-37 | M10 | A | 无 VC runtime 依赖 | `dumpbin /dependents` 检查三个 exe（`package.ps1` 自动执行） | 无 `VCRUNTIME/MSVCP/ucrtbased/api-ms-win-crt` 依赖 |
| AC-38 | M10 | M | 示例项目可打开 | 干净机打开 `samples\hello_scene\hello_scene.axproj` 并 Play | 场景、预构建逻辑模块、资源均可加载 |
| AC-39 | M10 | M | 安装/卸载无残留 | 运行 `-Installer` 生成的 setup → 卸载 | 安装目录被删除；`%LOCALAPPDATA%\Axiom` 按设计保留，删除后完全清理 |
| AC-40 | M10 | A | tag CI Release | 推送 `v*` 标签（或手动触发 release workflow） | Release 构建、ctest、打包、SHA256、上传 GitHub Release 全绿 |
| AC-41 | M10 | A | portable 数据目录 | 分别默认与 `--portable` 启动 editor/player/server | 默认写 `%LOCALAPPDATA%\Axiom`；`--portable` 写 exe 旁 `AxiomData` |
| AC-42 | M10 | A | 构建期着色器预编译 | Release 构建后 `dumpbin /dependents` 检查三个 exe，并确认包内无 `d3dcompiler_47.dll` | 不依赖 `d3dcompiler`；着色器由构建期 `fxc` 预编译内嵌 |
| AC-43 | M10 | A | 依赖检查/自动安装 | 在缺少 CMake/Ninja 的 Windows 上先 `bootstrap.ps1 -CheckOnly`，再 `bootstrap.ps1 -AutoInstall` | CheckOnly 列出缺失并以退出码 1 结束；AutoInstall 后检查通过；CI 下拒绝安装 |
| AC-44 | M10 | A | 离线/内网安装 | 断网机器执行 `bootstrap.ps1 -AutoInstall -Offline -InstallerCache <dir>` | 仅用本地缓存安装；缺包时汇总缺失清单并以非 0 退出 |
| AC-45 | M10 | A | 包完整性校验 | 解压 portable zip 后运行 `verify.ps1`；篡改任一文件再运行 | PASS 退出 0；缺文件/篡改退出 1 并列出条目 |
| AC-46 | M10 | M | 启动失败提示 | 制造启动失败后双击 `run-editor.bat` / `run-player.bat`；再以 `--frames` 运行 | 前者弹窗显示退出码与日志目录；后者不弹窗（自动化不阻塞） |

## 3. 自动化测试清单

| 测试目标 | 覆盖内容 | 类型 | 关联 AC |
|---|---|---|---|
| `ax_tests_core` | `Result` 错误传播、UUID 唯一性/hex 往返、路径沙箱拒绝 `..`、`FrameArena` 对齐与 Reset、日志分级过滤 | 单元 | AC-02 |
| `ax_tests_math` | Transform 合成/分解往返、四元数↔欧拉角、射线-AABB/OBB、视锥剔除边界（含/不含） | 单元 | AC-02 |
| `ax_tests_scene` | 创建/延迟销毁、父子与环检测、世界矩阵、组件注册表、场景 JSON 往返、未知组件忽略、缺失字段默认值 | 单元 | AC-12/19 |
| `ax_tests_assets` | `.meta` 生成稳定（两次扫描 ID 不变）、路径越界拒绝、缺失资源占位、资源句柄保活/释放 | 单元 | AC-14/24 |
| `ax_tests_physics` | 球体落地静止（误差 ≤ 1cm，1/60 步长）、射线命中/未命中、Trigger 日志、插值 alpha 边界 | 单元 | AC-17 |
| `ax_tests_audio` | null 设备初始化、Play/Stop/Pause 状态机、master volume 边界、无系统时优雅失败 | 单元 | AC-18 |
| `ax_tests_editor_core` | 命令执行/撤销/重做、事务提交/取消、合并窗口、栈上限、选择集、PIE 状态机迁移、运行时系统跨 20 次 Play-Stop 复位、1000 实体稳定性、hello_scene 物理/音频/逻辑加载、perf fixture 规模校验 | 单元 | AC-11/12/16/21/25/29/30 |
| `ax_tests_logic` | ABI 版本/尺寸校验拒绝、`AxGetModuleDesc` 缺失报错、宿主 API 空系统失败码、实例创建/销毁配对 | 单元 | AC-19 |
| `ax_it_scene_roundtrip` | 磁盘场景 → 加载 → 世界 → 保存 → 再加载，实体数/层级/组件字段一致 | 集成 | AC-13 |
| `ax_it_render_smoke_warp` | WARP 设备创建、离屏 RT 清屏像素读回（期望清屏色）、单三角形绘制后中心像素非背景色 | 集成（CI 可跑） | AC-05 |
| `ax_it_pie_isolation` | Play 快照→运行时世界→停止→编辑器世界 JSON 与快照完全一致；重复 20 次 | 集成 | AC-16 |
| `ax_it_module_hot_reload` | 加载测试模块 20 次（拷贝唯一名）→ 实例创建/更新/销毁计数正确 → 无泄漏 | 集成 | AC-19 |
| `ax_it_project_open` | 坏 JSON/缺字段/不存在路径三类输入返回明确 `ErrorCode` | 集成 | AC-23 |
| `ax_tests_net` | 协议序列化往返、1 server + 2 client Transform 同步、断线重连、协议版本不匹配拒绝、200ms 延迟 + 5% 丢包 | 单元/集成 | AC-31/32/33/34 |

约定：

- 渲染相关测试强制 `--allow-warp`；音频测试强制 `AX_AUDIO_NULL=1`，CI 中两者默认开启。
- 单元测试不得依赖真实窗口/显卡/声卡；集成测试可依赖临时目录。
- 测试用例命名 `Test_Case` 中文描述 + 英文标识，失败信息必须包含输入与期望值。
- 测试目标数在 M1 建立基线（≥ 40 个断言用例），M8 前增加到 ≥ 90；本表列出的每个目标必须有实际测试文件。

## 4. 手动演示脚本（"验收底线" 10 分钟版）

| 步骤 | 操作 | 预期 |
|---|---|---|
| 1 | 双击 `axiom_editor.exe`，打开 `samples/hello_scene` | 3 秒内出现默认布局，Console 包含 `editor started` 与项目扫描日志 |
| 2 | 视口 RMB 飞行 + 滚轮推拉 + F 聚焦地面 | 相机响应顺滑，无穿地/翻转 |
| 3 | Hierarchy 右键 Create → Cube；Inspector 改 Position 到 (0, 1, 0)、Scale 到 (0.5, 0.5, 0.5) | 立方体出现在视口并被选中 |
| 4 | 按 G 显示 Gizmo，拖动 Y 轴向上；按 Ctrl+Z 一次 | Gizmo 拖动生效；一次撤销回到原位置 |
| 5 | 将 `assets/textures/checker.png` 拖到 Inspector 的 Material 槽 | 立方体贴图变化，Console 无 error |
| 6 | Ctrl+S；关闭场景；File → Open Scene 重新打开 | 立方体位置/材质/层级全部保持 |
| 7 | 给立方体 Add Component → RigidBody(Dynamic, mass=1) + Collider(Box 0.25) | Inspector 显示两组参数 |
| 8 | 点击 Play | 立方体落下并停在地面；Console 显示物理初始化与逻辑实例创建 |
| 9 | Pause → Play → Stop | 暂停画面静止；继续恢复；停止后场景回到编辑态（位置为步骤 6 保存值） |
| 10 | 打开 Console，过滤 error，最后 Clear | 无未处理 error；清空后列表为空，日志文件仍有记录 |

> 该脚本对应 AC-04…AC-19 的核心路径，M8 前需在 Release 构建上完整走通并截图（截图存 `docs/images/`）。

## 5. 性能与稳定性测量方法

1. 使用 Release 预设构建，关闭 VS 调试器，关闭浏览器等后台负载。
2. 加载 `tests/fixtures/perf.axproj`（默认 `scenes/perf_500.axscene.json`：500 实体、网格复用、约 101 万三角面、1 平行光 + 4 点光）。
   也可直接用 Player：`axiom_player.exe --project tests\fixtures\perf.axproj --duration 5`。
3. 视口固定 1280×720（不要最大化），保持相机静止，运行 5 秒。
4. 读取 Stats 面板：`FPS`、`P95`、`Draw Calls`、`Triangles`；按 `Ctrl+Shift+F`（View → Write Stats）把 `stat` 行写入 `Logs/editor-*.log`。Player 每秒自动写 `stat`，退出时再写一次。
5. 判定：平均 ≥ 60 FPS 且 P95 ≤ 20ms 为通过；55–60 FPS 记录为 P2 性能缺陷并列入 M8 修复清单；< 55 FPS 为 P1。
6. 稳定性（AC-30）：用 `tests/fixtures/scenes/perf_1000.axscene.json`（约 202 万三角面），按脚本循环 PIE/拖拽/重载，10 分钟无崩溃；内存增量记录供参考。自动化已覆盖 10 次 Play-Stop × 50 body（`PIE: 1000-entity stability across repeated play-stop`）。

## 6. 阶段门禁（Exit Criteria）

| 门禁 | 必须通过 | 允许带入下一阶段的已知缺陷 |
|---|---|---|
| G1（M1 退出） | AC-01、AC-02、AC-03；窗口可开、日志落盘、主循环稳定 60 帧、单元测试 ≥ 15 例 | 无渲染、无编辑器 |
| G2（M2 退出） | AC-05（sandbox 中显示网格/材质/光照）；`ax_it_render_smoke_warp` 通过 | 无编辑器 UI、无资源导入（硬编码测试资源） |
| G3（M3 退出） | 场景往返测试、资源导入测试、缺失资源占位、AC-23 场景部分 | 无编辑器 |
| G4（M4 退出） | AC-04、AC-05、AC-06、AC-10、AC-20；Docking 布局持久化 | Inspector 只读展示、无 Gizmo |
| G5（M5 退出） | AC-07、AC-08、AC-09、AC-14、AC-15、AC-26 | 无撤销、无 PIE |
| G6（M6 退出） | AC-11、AC-12、AC-13、AC-16、AC-24、AC-27；命令栈测试全绿 | 物理/音频/逻辑可缺失 |
| G7（M7 退出） | AC-17、AC-18、AC-19、AC-29、AC-30 | 打包/文档未定稿 |
| G8（MVP 完成） | AC-01…AC-30 全部通过（含 AC-21、AC-22、AC-25、AC-28） | 第 8 节路线图项、文档中标注的 MVP 限制 |
| G9（M9 退出） | AC-31…AC-34 自动化通过（Linux 侧已 PASS）；AC-35 Network 面板 Windows 实测 | 双机联机体验、防火墙配置 |
| G10（M10 退出 / M11 启动前置） | AC-36…AC-46 全部通过（干净机、无 VC runtime/d3dcompiler、示例项目、安装卸载、tag CI、portable 数据目录、包校验、依赖自动化） | 无；G10 未关闭不得启动 M11 |

## 7. 缺陷分级与阻断规则

| 级别 | 定义 | 处置 |
|---|---|---|
| P0 | 崩溃、数据丢失（场景文件损坏）、无法启动 | 立即修复，阻断所有里程碑 |
| P1 | 验收项不通过、功能错误、内存/资源泄漏超标 | 阻断当前里程碑退出 |
| P2 | 性能/体验缺陷、有明确绕过方式 | 记录到 M8 清单，可带入下一阶段但必须写入文档"已知限制" |
| P3 | 文案/布局细节、非关键 TODO | 进入待办，不阻断 |

规则：任何"已知限制"必须同时写入 `ENGINE_MANUAL.md` 的"已知限制"章节与对应代码 `TODO` 注释；**只在代码里写 TODO 不算完成**。

## 8. 验收记录模板

```
验收阶段：M__
日期：____  构建预设：windows-x64-____  版本/commit：____
执行人：____  机器：CPU/GPU/OS/DPI：____

AC 编号 | 结果(PASS/FAIL/SKIP) | 证据(日志/截图路径) | 备注
-------|---------------------|--------------------|-----
AC-01  |                     |                    |
...

失败项汇总：
已知限制新增：
结论（可进入下一阶段 / 不允许）：
```

## 9. 与文档的联动

- 每条 AC 的操作步骤必须能在《引擎使用说明》中找到对应章节与可复制命令（M8 前逐条核对，核对结果记入 AC-22）。
- 需求变更 → 更新 `01-requirements.md` 追踪表 → 更新本文件 AC 编号 → 更新使用说明对应章节，三处必须同步。

## 10. M8 验证记录（2026-11-08，Linux 侧自动化）

| 项目 | 结果 | 证据 |
|---|---|---|
| 双配置构建 | PASS | `linux-plat`（PLATFORM/PHYSICS/AUDIO/LOGIC）与 `linux-m4`（RENDER=OFF）均构建成功、零警告 |
| ctest | PASS | `linux-plat` 112/112、`linux-m4` 108/108 |
| AC-16/AC-29 PIE 隔离 | PASS | `PIE: runtime systems reset across 20 play-stop cycles` |
| AC-30 稳定性 | PASS | `PIE: 1000-entity stability across repeated play-stop`（10 次循环 × 50 body） |
| AC-21 示例项目 | PASS（资源层） | `Hello scene loads with physics, audio and logic`：13 实体、8 刚体/碰撞体、音源/监听者/逻辑模块与三项资产索引通过；编辑器内手动演示待在 Windows 完成 |
| AC-25 fixture | PASS（规模） | `Perf fixture loads 500 entities with ~1M triangles`：506 实体、500 MeshRenderer、1 平行光 + 4 点光、约 101 万三角面；真机 FPS/P95 待测 |
| AC-02 用例规模 | PASS | ≥ 90（112/108） |

Windows 真机待执行（阻断 G8 关闭）：

- AC-01：`axiom_editor.exe` / `axiom_player.exe` 产物与启动；
- AC-05/AC-17/AC-18：D3D11 视口、物理调试线、真实音频输出；
- AC-19：DLL 热重载（Windows 时间戳命名路径）；
- AC-21：hello_scene 手动演示脚本；
- AC-25：Release 真机 FPS/P95 读数与 `stat` 日志；
- AC-28：`tools\package.ps1` 打包、解压到无 VS 机器运行；
- AC-22：干净机按第 1–2 章复现。

## 11. M9/M10 验证记录（2026-11-14，Linux 侧自动化）

| 项目 | 结果 | 证据 |
|---|---|---|
| 双配置构建 | PASS | `linux-plat`（PLATFORM/PHYSICS/AUDIO/LOGIC/NET）与 `linux-m4`（RENDER=OFF）均构建成功、零警告 |
| ctest | PASS | `linux-plat` 117/117、`linux-m4` 113/113 |
| AC-31 1 server + 2 client | PASS | `Net: one server replicates transforms to two clients` |
| AC-32 断线重连 | PASS | `Net: reconnect after server restarts` |
| AC-33 版本拒绝 | PASS | `Net: protocol version mismatch is rejected` |
| AC-34 200ms + 5% 丢包 | PASS | `Net: runs with 200ms latency and 5% packet loss` |
| 协议序列化 | PASS | `Net: protocol serializer round-trip` |
| AC-35 Network 面板 | 待 Windows 验证 | 面板代码已编译接入；需在 Windows 编辑器 PIE 中核对显示值 |
| AC-36/38 干净机运行 | 待 Windows 验证 | 需在无 VS/CMake/vcpkg 的 Windows 上解压 portable zip 实测 |
| AC-37 无 VC runtime 依赖 | 待 Windows 验证 | `package.ps1` 的 `dumpbin /dependents` 检查需在 Windows Release 构建执行 |
| AC-39 安装/卸载残留 | 待 Windows 验证 | Inno Setup 安装器需在 Windows 生成并实测 |
| AC-40 tag CI Release | 待验证 | `.github/workflows/release.yml` 已就绪，需推送 tag 触发 |
| AC-41 portable 数据目录 | 待 Windows 验证 | `--portable` 路径逻辑已实现；需实测 `%LOCALAPPDATA%\Axiom` 与 `AxiomData` |

Windows 真机待执行（M9/M10 门禁）：

- AC-31/35：两台机器或本机双进程联机，核对 Network 面板 RTT/丢包/客户端数；
- AC-34：真机设置 200ms + 5% 丢包，确认可运行且 RTT 约 400ms；
- AC-36/37/38：干净 Windows 虚拟机解压 portable zip，双击编辑器并打开 hello_scene；
- AC-39/41：Inno Setup 安装/卸载与 `--portable` 数据目录；
- AC-40：推送 `v*` 标签验证 Release workflow 与 GitHub Release 产物。

### 11.1 M10 收尾与依赖自动化（2026-11-30，Linux 侧）

| 项目 | 结果 | 证据 |
|---|---|---|
| 着色器构建期预编译 | PASS（脚本级） | 假 `fxc` 生成 4 个 `.cso` 与 `EmbeddedShaderBytecode/Sources.inl`；`EmbeddedShaderBlobs.cpp` 在宏 ON/OFF 下 `g++ -std=c++20 -Wall -Wextra` 语法通过 |
| 运行时编译开关 | PASS（配置级） | Release 预设默认 `AX_ENABLE_RUNTIME_SHADER_COMPILE=OFF`，`d3dcompiler` 不参与链接；Debug 默认 ON |
| Linux 交叉校验 | PASS | `RENDER=OFF` 配置构建零警告，ctest 113/113 |
| 依赖自动检查/安装脚本 | PASS（语法 + 模块冒烟） | 8 个 `.ps1/.psm1` 解析 0 错误；`Get-AxiomDependencyReport`/`-CheckOnly`/CI 拒绝安装/离线缺包分支均按预期报错 |
| 包完整性校验 | PASS（脚本级） | `verify.ps1` 对合成 manifest 的 PASS/缺文件/篡改分别返回 0/1/1 |
| Server portable 日志路径 | PASS | `axiom_server --portable --frames 2` 写入 `<exe>/AxiomData/Logs` |
| AC-42/43/44/45/46 | 待 Windows 验证 | 需 Windows + winget + VS/SDK 实际执行；Linux 无 D3D11/dumpbin |

遗留（不阻断，已记入使用说明 11.1）：`stb` 仍为 `GIT_TAG master`（离线无法取得可锁定 commit）；
`vcpkg-configuration.json` 由 `bootstrap.ps1` 首次生成，提交锁定需在联网环境完成。
