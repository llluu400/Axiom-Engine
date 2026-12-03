# 01 需求边界（MVP）

## 1. 产品目标

一个可运行、可演示、可继续演进的 3D 游戏引擎与配套可视化编辑器：

- 使用者能在编辑器里新建/选择/修改/变换实体，撤销重做，保存并重新加载场景。
- 能导入基础模型/贴图/音频资源并在视口中看到、听到。
- 点击 Play 能在编辑器内预览，可暂停、可停止，且不污染编辑态场景。
- 物理与音频基础可用；C++ 逻辑模块可加载并热重载。
- 工程可一键构建、可跑自动化测试、文档可按步骤复现。

MVP 的定位是"能证明架构成立的最小闭环"，不是可发布产品。所有未实现能力必须在代码与文档中显式标注 `TODO`，不得隐藏。

## 2. 目标用户与使用场景

| 角色 | 场景 | MVP 是否覆盖 |
|---|---|---|
| 引擎使用者（个人开发者/小团队） | 打开编辑器 → 搭小场景 → 挂逻辑模块 → Play 预览 | 是 |
| 引擎贡献者 | 按模块边界添加后端/系统，跑测试 | 是（架构与测试骨架） |
| 美术/关卡作者 | 只用编辑器，不写代码 | 部分（无材质编辑器、无动画） |
| 主机/发售流程 | 打包独立运行时 | 是（M10 portable zip，可选 Inno Setup 安装器） |

## 3. 硬性约束（来自技术栈）

| 类别 | 约束 |
|---|---|
| 语言标准 | C++20（`/std:c++20`、`/Zc:preprocessor`、`/permissive-`、`/utf-8`） |
| 平台 | Windows 10 22H2 / Windows 11 x64；平台层抽象，Linux/macOS 仅预留接口与 TODO |
| 图形 | DirectX 11（Feature Level 11_0），抽象层预留 DX12/Vulkan/OpenGL 后端 |
| 编辑器 UI | Dear ImGui Docking 分支 |
| 数学 | glm |
| 日志 | spdlog |
| 音频 | miniaudio |
| 模型导入 | Assimp（MVP 可裁剪为 glTF/OBJ） |
| 脚本 | 不引入 Lua/JS/C#；C++ 逻辑模块 DLL + 热重载 |
| 依赖纪律 | 新增依赖必须给出理由、许可证、替代方案 |

## 4. 功能需求

### 4.1 引擎核心（`FR-CORE`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-CORE-01 | 平台初始化/关闭：文件系统根、日志、计时器、动态库加载器；正常退出时 flush 日志并释放 GPU 资源 | 退出码 0；Debug 下无设备/对象泄漏告警 |
| FR-CORE-02 | 主循环：可配置垂直同步与目标帧率；`delta` 上限钳制（防拖拽窗口后物理爆炸） | 拖动窗口后恢复无跳变；帧时间可显示 |
| FR-CORE-03 | 窗口：创建/销毁/尺寸/DPI/最小化/焦点/关闭请求/窗口标题 | 最小化时不渲染；高 DPI 下 UI 不模糊 |
| FR-CORE-04 | 输入：键盘/鼠标状态与边沿、相对鼠标、文本输入、IME、剪贴板、文件拖放 | 中文输入法可输入实体名；拖入 .gltf 能被 Asset Browser 接收 |
| FR-CORE-05 | 日志：分级（trace/debug/info/warn/error/critical）、分类（core/render/scene/asset/physics/audio/logic/editor）、多 sink（编辑器 Console、滚动文件、VS 输出窗口） | Console 能看到分类与级别；日志文件在 `Logs/` 下 |
| FR-CORE-06 | 错误处理：可预期失败返回 `stringra::Result<T>`（错误码+消息），编程错误用断言；异常不得跨模块 DLL 边界 | 加载不存在文件时提示且不崩溃 |
| FR-CORE-07 | 数学：vec/quat/mat、变换合成与分解、射线、AABB/OBB、视锥、投影/反投影 | 单元测试覆盖变换往返、射线求交 |
| FR-CORE-08 | 路径：项目根沙箱、`/` 归一化、拒绝 `..` 越界、大小写不敏感查找（Windows） | 越界路径被拒绝并记录错误 |
| FR-CORE-09 | 动态库：加载/符号查找/卸载，错误信息可读 | 加载失败输出系统错误码 |
| FR-CORE-10 | 时间：单调时钟、帧时间统计（平均/P95）、固定步长累加器 | Play 时物理步长稳定为 1/60 |

### 4.2 场景与组件（`FR-SCENE`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-SCENE-01 | World：创建/延迟销毁实体，稳定 `EntityId`（64 位，序列化为 hex 字符串），UUID↔实体映射 | 删除父实体时子实体按规则处理并记录 |
| FR-SCENE-02 | 层级：父引用 + 世界变换；禁止环；编辑器可拖拽改父子 | 环检测报错；拖动后世界位置正确 |
| FR-SCENE-03 | 组件：见 4.2.1 组件表；组件类型注册表驱动序列化与 Inspector | 新增组件只需注册一处即可存/读/编辑 |
| FR-SCENE-04 | 序列化：`.sgrscene` JSON，含 `schema`/`version`，保存→加载往返一致（数值精度除外） | 往返后层级/组件/资源引用一致 |
| FR-SCENE-05 | 兼容性：未知组件忽略并 warn；版本升级有迁移函数入口 | 手改 JSON 加未知组件不崩 |
| FR-SCENE-06 | 世界生命周期：编辑器世界与运行时世界可独立存在（PIE 隔离） | 停止 Play 后编辑世界恢复原状 |
| FR-SCENE-07 | 拾取/包围盒：MeshRenderer 提供本地 AABB，供选择与 Gizmo 使用 | 空场景点击空白不误选 |

**4.2.1 MVP 组件表**

| 组件 | 必选/自动 | 字段（MVP） | 说明 |
|---|---|---|---|
| `Name` | 自动 | `string` | 层级面板显示名 |
| `Transform` | 自动 | `position(vec3, m)`、`rotation(quat，序列化为欧拉角 XYZ 度)`、`scale(vec3)` | 所有实体都有；单位 1=1m |
| `Parent` | 可选 | `EntityId` | 仅存父引用，子列表由扫描得出 |
| `Active` | 自动 | `bool` | 自身激活；父失活则整棵子树失活 |
| `Camera` | 可选 | `fovY(deg)`、`near`、`far`、`clearColor`、`primary(bool)` | `primary` 决定 Play 用哪个相机 |
| `MeshRenderer` | 可选 | `mesh(AssetId)`、`materials[AssetId]`、`visible` | 多材质槽按 submesh 对应 |
| `Light` | 可选 | `type(Directional/Point)`、`color`、`intensity`、`range` | MVP 无阴影、无聚光灯 |
| `RigidBody` | 可选 | `motion(Static/Kinematic/Dynamic)`、`mass`、`friction`、`restitution`、`useGravity` | 需同时存在 Collider 才生效 |
| `Collider` | 可选 | `shape(Box/Sphere/Capsule)`、`halfExtents`、`radius`、`height`、`offset`、`isTrigger` | MVP 无凸包/三角网格碰撞 |
| `AudioSource` | 可选 | `clip(AssetId)`、`playOnStart`、`loop`、`volume`、`pitch`、`spatialized`、`minDist`、`maxDist` | 每个实体一个音源 |
| `AudioListener` | 可选 | 无字段 | 全场景最多一个生效，默认取 primary Camera 实体 |
| `LogicModule` | 可选 | `module(string)`、`properties(json)` | 实例状态默认不跨热重载保留 |

> 编辑器相机（自由飞行相机）**不属于**场景数据，保存在编辑器上下文，不序列化。场景中必须有 `Camera` 才能 Play。

### 4.3 渲染（`FR-RENDER`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-RENDER-01 | `IRenderDevice` 抽象 + D3D11 实现；交换链、resize、vsync、sRGB backbuffer、深度缓冲 | 窗口缩放不崩、画面比例正确 |
| FR-RENDER-02 | 离屏视口：场景渲染到纹理（R8G8B8A8_UNORM + D24S8），编辑器用 ImGui 显示；Player 直接渲染到交换链 | 视口缩放/停靠后画面正确 |
| FR-RENDER-03 | 网格：顶点/索引缓冲、submesh、多材质槽、动态线渲染 | 导入的 glTF 多部件正确分材质 |
| FR-RENDER-04 | 相机：透视投影、视口宽高比、深度范围 0..1（D3D 约定） | 不同宽高比不变形 |
| FR-RENDER-05 | 光照：1 个平行光 + 最多 8 个点光，Blinn-Phong；方向光可旋转 | 旋转光源方向，明暗正确 |
| FR-RENDER-06 | 材质：`.sgrmat` JSON（baseColor、roughness、metallic、albedo 贴图、tiling） | 改材质参数视口即时变化 |
| FR-RENDER-07 | 贴图：PNG/JPG/TGA 导入，sRGB 采样约定，最近/线性过滤 | 贴图显示无通道错乱 |
| FR-RENDER-08 | 调试绘制：网格地面、物理碰撞线框、选中包围盒 | 可开关物理调试 |
| FR-RENDER-09 | 渲染后端选择走工厂函数；未实现后端返回明确错误 | DX12 后端选择时给出"未实现"错误而非崩溃 |
| FR-RENDER-10 | 无渲染设备/窗口尺寸为 0 时安全跳过渲染 | 最小化不崩 |

**MVP 明确不做（渲染）**：阴影、后处理、HDR/色调映射、IBL、透明物体排序、蒙皮动画、粒子、GPU 粒子、MSAA（保留 TODO）、纹理压缩、异步 GPU 上传、多视口。

### 4.4 资源（`FR-ASSET`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-ASSET-01 | `AssetId`（64 位）+ 每源文件 `.meta` 边车（uuid、importer、settings、源哈希） | 首次扫描生成 `.meta`，后续保持稳定 |
| FR-ASSET-02 | 资源管理器：类型化加载、引用计数句柄、显式重载、卸载 | 场景卸载后资源可被回收 |
| FR-ASSET-03 | 导入：`.gltf/.glb/.obj`（Assimp）、PNG/JPG/TGA（stb_image）、WAV/MP3/FLAC（miniaudio 解码）、`.sgrmat` | 拖入即导入并可在 Inspector 引用 |
| FR-ASSET-04 | 资源引用：场景/材质中以 `AssetId` 存储，运行时按资源库解析路径 | 移动项目目录后仍能加载（相对项目根） |
| FR-ASSET-05 | 缺失资源：洋红棋盘占位 + Console error，占位不写回场景 | 删掉贴图后重新加载场景有明确提示 |
| FR-ASSET-06 | Asset Browser：扫描项目 `assets/`，网格/列表视图，拖拽到 Inspector/视口 | 拖拽到 MeshRenderer 槽生效 |
| FR-ASSET-07 | 资源变化：手动"Reload"按钮/命令（文件监听列为 TODO） | 重新导入贴图后视口更新 |

**MVP 明确不做（资源）**：资产数据库烘焙、依赖图增量构建、压缩纹理、异步加载线程、打包 PAK、FBX 全兼容保证、动画/骨骼导入。

### 4.5 编辑器（`FR-EDITOR`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-EDITOR-01 | Docking 主界面：MenuBar、Hierarchy、Inspector、Viewport、Asset Browser、Console、Stats；默认布局与"重置布局" | 布局可拖拽停靠，重启后恢复 |
| FR-EDITOR-02 | 视口：ImGui 图像显示离屏纹理、停靠即 resize、点击聚焦 | Resize 后无拉伸/黑边 |
| FR-EDITOR-03 | 相机控制：RMB 飞行（WASD/QE，Shift 加速）、MMB 平移、Alt+LMB 环绕、滚轮推拉、F 聚焦选中 | 手感可用，无万向节翻转 |
| FR-EDITOR-04 | Hierarchy：树形展示（父子/激活/选中）、搜索、右键菜单（创建/删除/重命名/复制/解绑父子）、拖拽改父子 | 1000 实体展开不卡顿（>16ms 记为缺陷） |
| FR-EDITOR-05 | 创建/删除实体：空实体、立方体、球、平面、相机、方向光、点光、音频源；删除需可撤销 | 创建后立即可见并选中 |
| FR-EDITOR-06 | Inspector：按组件分组，变换/相机/网格/材质/灯光/刚体/碰撞体/音频/逻辑模块可编辑；只读字段灰显 | 编辑即时反映到视口 |
| FR-EDITOR-07 | 选择：单击、Ctrl 多选、框选（视口）、点击空白取消、选中描边框 | 多选 Inspector 显示"多选"或共性字段 |
| FR-EDITOR-08 | Gizmo：平移/旋转/缩放，本地/世界空间，吸附（位移 0.25m、旋转 15°、缩放 0.1），拖拽为一笔撤销 | 拖拽结束只产生 1 条撤销记录 |
| FR-EDITOR-09 | 命令栈：执行/撤销/重做、事务、合并（连续拖动同一属性 1 条）、上限 200 条 | 撤销栈满后丢弃最旧且不崩 |
| FR-EDITOR-10 | 保存/加载场景：Ctrl+S/Ctrl+Shift+S/Ctrl+O、脏标记、关闭/新建时未保存提示 | 未保存关闭有确认框 |
| FR-EDITOR-11 | Play-in-Editor：Play/Pause/Stop，世界隔离，Play 中禁止编辑场景（Inspector 只读），停止恢复 | 停止后编辑世界与 Play 前一致（逐实体快照对比通过） |
| FR-EDITOR-12 | Console：级别/分类过滤、搜索、自动滚动、清空、复制行、点击定位源文件（MVP 仅日志行） | 错误立即出现 |
| FR-EDITOR-13 | 状态栏：帧时间、实体数、绘制调用数、物理刚体数、当前场景路径、脏标记 | 数值随场景变化 |
| FR-EDITOR-14 | 快捷键：Ctrl+Z/Y、Ctrl+S、Ctrl+D、Delete、F2、F 聚焦、G/R/S 切换 Gizmo、Esc 取消拖拽 | 与使用说明一致 |
| FR-EDITOR-15 | 项目：打开项目对话框、最近项目（MVP 可只记 1 条）、新建项目模板（空场景+地面+相机+灯光） | 打开示例项目即出现可运行场景 |

### 4.6 物理（`FR-PHYS`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-PHYS-01 | 世界初始化：重力可配置，固定步长 1/60，最多补 5 步，渲染插值 | 低帧率下不"瞬移"、不发散 |
| FR-PHYS-02 | 刚体映射：Static/Kinematic/Dynamic；Dynamic 回写 Transform，其余从 Transform 读取 | 动态物体受重力下落并停在地面 |
| FR-PHYS-03 | 碰撞体：Box/Sphere/Capsule，可偏移、可 Trigger（Trigger 仅日志） | 修改 halfExtents 后调试线框同步 |
| FR-PHYS-04 | 材质参数：mass/friction/restitution 生效 | 高弹性球明显回弹 |
| FR-PHYS-05 | 射线检测 API（选择拾取优先用物理射线，失败回退 AABB） | 点击有碰撞体的物体选中正确 |
| FR-PHYS-06 | 调试绘制：碰撞体线框开关、颜色区分运动类型 | 关闭开关后无残留 |
| FR-PHYS-07 | PIE 生命周期：Play 创建物理世界，Stop 销毁；暂停时不步进 | 反复 Play/Stop 20 次无泄漏/崩溃 |

**MVP 明确不做（物理）**：角色控制器、关节/弹簧、连续碰撞检测调参、车辆、布娃娃、多线程 JobSystem、跨平台确定性保证。

### 4.7 音频（`FR-AUDIO`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-AUDIO-01 | 设备初始化/关闭；支持无设备模式（`STRINGRA_AUDIO_NULL=1`）用于 CI | CI 跑音频测试不报错 |
| FR-AUDIO-02 | 音频源：Play/Stop/Pause、volume、pitch、loop、playOnStart | Inspector 里点 Play 能听到 |
| FR-AUDIO-03 | 空间化：监听者取 primary Camera 实体（无则警告），min/max 距离线性衰减 | 远离声源音量减小 |
| FR-AUDIO-04 | 主音量与总静音 | 菜单可调，立即生效 |
| FR-AUDIO-05 | PIE：Play 开始播放 playOnStart，Stop 全部停止并释放 | 反复 Play/Stop 无杂音残留 |

**MVP 明确不做（音频）**：混响/滤波器、音频事件总线、流式大文件优化、多监听者、语音/麦克风、音频线程混音自定义。

### 4.8 逻辑模块与热重载（`FR-LOGIC`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-LOGIC-01 | C ABI：`StringraGetModuleDesc()`，版本与结构尺寸校验；仅 POD 与不透明指针跨边界 | ABI 不匹配时拒绝加载并报错 |
| FR-LOGIC-02 | 生命周期：`create(host, entity)`、`destroy(instance)`、`update(instance, dt)`，可选 `onStart` | 场景加载后实例自动创建 |
| FR-LOGIC-03 | 宿主 API：日志、读/写实体 Transform、查询按键/鼠标、播放/停止本实体音源 | 示例模块可旋转实体并响应按键 |
| FR-LOGIC-04 | 构建加载：编辑器"Build & Reload Module"调用 CMake 目标构建，输出进 Console | 构建失败显示编译错误，不加载旧 DLL |
| FR-LOGIC-05 | 热重载：拷贝到唯一文件名后加载，帧边界切换，旧实例 destroy 后卸载；连续 20 次不崩 | 拖动窗口期间重载也不崩 |
| FR-LOGIC-06 | 状态：热重载默认丢实例内存状态，从 `properties` 重建；文档明确限制 | 重载后属性值保留、运行态计数归零 |
| FR-LOGIC-07 | 调试：模块可生成 PDB；说明文档给出附加进程步骤与限制 | 断点可命中（手动步骤可复现） |

**MVP 明确不做（逻辑）**：托管语言、脚本解释器、模块间依赖解析、模块权限沙箱、模块资源热重载联动、序列化模块内部状态。

### 4.9 工程化（`FR-ENG`）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-ENG-01 | CMake Presets + 构建脚本：`configure/build/test/run` 一键 | 干净机器按 README 可完成构建 |
| FR-ENG-02 | 测试：单元测试 + 集成测试 + 渲染 WARP 冒烟测试 + 无设备音频测试 | `ctest` 全绿，CI 全绿 |
| FR-ENG-03 | CI（GitHub Actions windows-latest）：configure、build、test、上传产物与日志 | PR 触发即跑，缓存依赖 |
| FR-ENG-04 | 示例项目：含场景、材质、贴图、模型、音频、逻辑模块 | 打开即 Play 可演示 |
| FR-ENG-05 | 文档：README（速览）+《引擎使用说明》（详细）+ 本组 M0 文档 | 按步骤可在第二台机器复现 |
| FR-ENG-06 | 打包：Release portable zip（3 个 exe + 内置资源 + 示例项目 + licenses + SHA256） | 解压即运行，不依赖 VS/CMake/vcpkg/VC runtime（M10 静态 CRT） |
| FR-ENG-07 | 可选 Inno Setup 安装器、符号包、tag 触发 CI Release | 安装/卸载无残留（`%LOCALAPPDATA%` 除外）；GitHub Release 产物齐全 |

### 4.10 网络（`FR-NET`，M9）

| 编号 | 需求 | 验收要点 |
|---|---|---|
| FR-NET-01 | 传输抽象 `INetTransport`，MVP 使用 ENet；1 服务器 + 2 客户端 | 两客户端实体 Transform 与服务端一致 |
| FR-NET-02 | 握手、协议版本校验、心跳、超时、自动重连 | 版本不匹配拒绝；服务端重启后客户端自动重连 |
| FR-NET-03 | 权威服务器 Transform 复制（快照 + spawn/destroy） | 客户端缺失实体自动创建，服务端删除同步 |
| FR-NET-04 | Network 面板：状态/RTT/丢包/消息统计/模拟延迟丢包 | 面板数据与实际一致 |
| FR-NET-05 | 逻辑模块宿主 API `netSend/netReceive/netIsConnected/netIsServer`；跨 ABI 仅 POD | 模块可收发自定义消息，热重载保持连接 |
| FR-NET-06 | 模拟 200ms 延迟 + 5% 丢包可运行 | 自动化用例通过 |

**MVP 明确不做（网络）**：客户端预测/回滚、组件级复制与 RPC、NAT 穿透/中继、TLS、反作弊、MMO 分区分服、跨平台物理确定性。

## 5. 非功能需求

| 编号 | 需求 | 度量方式 |
|---|---|---|
| NFR-01 | 编辑器冷启动 < 3 秒（Release、SSD、示例项目、单场景） | 启动日志时间戳差值 |
| NFR-02 | 编辑器视口 1280×720、500 实体、约 100 万三角面、1 平行光 + 4 点光，≥ 60 FPS（基线机：GTX 1660 / RX 5600 级别） | 状态栏帧时间 + `stat` 日志 5 秒平均 |
| NFR-03 | 1000 实体场景保存/加载 < 1 秒 | 日志计时 |
| NFR-04 | 干净构建（8 核 CPU、Debug）< 10 分钟（含依赖首次编译）；增量构建 < 60 秒 | CI 计时 |
| NFR-05 | 单次 Play/Stop 后无 GPU 对象、物理体、音频对象泄漏（Debug 计数归零） | Debug 泄漏断言 + 对象计数日志 |
| NFR-06 | 无全局可变状态（日志单例除外）；公共头不泄漏平台/图形类型（SDL/D3D/Windows 类型不得出现）；第三方类型仅允许 glm、entt（仅 `stringra/scene`）、spdlog 的 fmt 头（仅 `stringra/core/Log.h`，M1 登记例外） | Code Review 检查清单 |
| NFR-07 | 所有"计划命令"在文档中可复制执行并已验证 | 验收时在干净目录复跑 |
| NFR-08 | 任一模块可通过编译期宏禁用（物理/音频/渲染）用于无设备 CI | CI 构建变体构建成功 |
| NFR-09 | 编辑器崩溃不得破坏已保存场景文件；保存采用临时文件+原子替换 | 断电/崩溃模拟（杀进程）后场景文件仍可解析 |

## 6. 明确范围外（MVP 不做，进入路线图）

| 项 | 说明 |
|---|---|
| 动画系统 | 骨骼动画、动画状态机、Timeline 编辑器 |
| 网络 | M9 已实现权威 Transform 复制；预测/回滚、组件级复制、NAT、TLS、反作弊、分区分服仍不做 |
| 插件系统 | 编辑器插件、模块市场、脚本扩展 |
| 多窗口 | 多视口、多显示器独立窗口、独立 Game 窗口 |
| 其他渲染后端 | DX12、Vulkan、OpenGL、Metal 实现 |
| 高级渲染 | 阴影、后处理、IBL、透明排序、GPU 粒子、地形、LOD |
| 编辑器高级功能 | 材质编辑器、Prefab、地形编辑、序列帧、构建流水线、版本控制集成、协作 |
| 平台 | Linux/macOS 实际支持（仅接口预留） |
| 发布 | 安装器已可选实现（M10）；增量更新、崩溃上报、遥测不做 |

## 7. 假设与依赖前提

1. 目标机安装 Windows 10 22H2+ 与 DirectX 11 运行时；显卡支持 FL11_0（WARP 可作为兜底但仅用于测试）。
2. 开发者使用 VS2022 17.8+（含 MSVC v143、Windows SDK 10.0.22621+）、CMake 3.28+、Ninja、Git。
3. 依赖来源可访问 GitHub 与 vcpkg 镜像；CI 使用 GitHub Actions 公共 runner（无 GPU）。
4. MVP 场景规模：≤ 2000 实体、≤ 500MB 资源；不做大世界流式加载。
5. 单进程编辑器；逻辑模块为同进程 DLL，不做沙箱隔离。
6. 中文界面/输入：UI 文案为中文，字体走 ImGui 默认字体 + 中文回退（字体合并方案见 R-07）。

## 8. 术语表

| 术语 | 含义 |
|---|---|
| World | 实体与组件的容器，编辑器世界与运行时世界是两份独立实例 |
| Entity / EntityId | 实体；`EntityId` 为 64 位稳定 ID，JSON 中以 16 进制字符串存储 |
| Component | 挂在实体上的数据块，由组件注册表驱动序列化与 Inspector |
| Asset / AssetId | 可被引用的资源；`AssetId` 为 64 位，0 表示无效 |
| PIE | Play-in-Editor，编辑器内运行预览 |
| Gizmo | 视口中的位移/旋转/缩放手柄 |
| Command | 可撤销操作；命令栈支持合并与事务 |
| Logic Module | 用户 C++ 编译出的 DLL，按实体实例化回调 |
| ABI | DLL 边界上的二进制接口约定（本引擎限定为 C ABI + POD） |
| Staging DLL | 每次热重载拷贝出的唯一文件名 DLL，避免文件占用冲突 |

## 9. 需求追踪

| 模块 | 需求数 | 主要里程碑 | 对应验收项 |
|---|---|---|---|
| CORE | 10 | M1 | AC-01 ~ AC-03、AC-20、AC-29 |
| SCENE | 7 | M3 / M6 | AC-05、AC-13、AC-16、AC-23 |
| RENDER | 10 | M2 | AC-05、AC-06 |
| ASSET | 7 | M3 / M5 | AC-14、AC-15、AC-23 |
| EDITOR | 15 | M4 ~ M6 | AC-04 ~ AC-13、AC-16、AC-24、AC-26、AC-27 |
| PHYS | 7 | M7 | AC-17、AC-30 |
| AUDIO | 5 | M7 | AC-18 |
| LOGIC | 7 | M7 | AC-19、AC-29 |
| ENG | 6 | M1 / M8 | AC-01 ~ AC-03、AC-21、AC-22、AC-25、AC-28 |

合计 74 条功能需求 + 9 条非功能需求，全部映射到 `04-acceptance.md` 的验收项或标注为文档/流程类要求。

> 注：AC 项在 `04-acceptance.md` 中逐条给出操作步骤与预期结果；需求变更须同时更新本表与验收表。
