# 02 架构设计（M10 实现状态）

> 本文是架构与接口规格，**不含实现代码**。文中的 C++ 片段均为**签名草案**，用于评审边界与依赖方向，M1 起按里程碑落地。
> 任何签名在落地阶段可微调，但**依赖方向与数据模型**不得随意反转；如需反转必须先改本文并记录原因。

## 1. 设计原则与不变量

| 编号 | 原则 | 落地含义 |
|---|---|---|
| P-01 | 引擎不依赖 ImGui | 所有 UI 代码集中在 `apps/editor` 与 `stringra_editor_core`（后者只含无 UI 的编辑器状态机） |
| P-02 | 依赖单向 | 上层依赖下层，禁止反向 include；依赖图见第 2 节 |
| P-03 | 公共头不泄漏平台/图形类型 | 渲染用 POD 句柄，窗口用 `NativeWindowHandle`，SDL/D3D 类型不出现在公共头 |
| P-04 | 无全局可变状态 | 除日志系统（受控单例）外，所有状态由 `EngineContext` 显式传递 |
| P-05 | 世界可拷贝 | 编辑器世界与运行时世界是两份独立实例；PIE 靠"快照 + 新建世界"隔离 |
| P-06 | 稳定引用 | 场景内实体/资源用 64 位 ID 引用，不用指针、不用数组下标 |
| P-07 | 主线程模型 | MVP 仅主线程更新与渲染；只允许模块构建这类外部进程调用走工作线程 |
| P-08 | 帧边界切换 | 热重载、实体销毁、资源卸载都在帧边界生效，避免半更新状态 |
| P-09 | 失败显式化 | 可预期失败返回 `Result`，不得静默吞错；未实现能力返回 `Unsupported` 并 `TODO` |
| P-10 | 先简单后扩展 | MVP 不做反射系统、任务系统、异步加载；但接口预留（见第 15 节） |

## 2. 分层与模块依赖

```
apps/editor        apps/player        apps/sandbox(开发验证宿主)
        │                  │                │
        └──────────── stringra_editor_core ────────┘   （M8 实际：Project/PIE/Gizmo/命令栈/GPU 缓存/场景提交，无 ImGui）
                              │
        ┌──────────┬──────────┼──────────┬──────────┐
     stringra_scene   stringra_assets  stringra_physics  stringra_audio   stringra_logic   （按 M7 开关链接）
        └──────────┴──────────┼──────────┴──────────┘
                          stringra_render                    （IRenderDevice + SceneRenderer）
                              │
                      stringra_render_d3d11                  （D3D11 后端与内嵌 HLSL）
                              │
                        stringra_platform                    （窗口/输入/文件对话框/动态库/进程，SDL3 实现）
                              │
                          stringra_core                      （日志/断言/Result/UUID/时间/路径/FrameArena/AssetId）
                              │
                       stringra_math (INTERFACE, glm)
```

依赖约束：

- `stringra_core` 只依赖标准库 + spdlog；不依赖 glm（`stringra_math` 才依赖 glm），避免底层被迫引入数学库。
- `stringra_scene` 允许在公共头暴露 entt（MVP 取舍），但**渲染/平台/资源模块禁止**暴露 entt。
- `stringra_render` 只允许 `stringra_core`；需要窗口时只接收 `NativeWindowHandle`（POD），不链接 `stringra_platform`。
- `stringra_editor_core` 承担 MVP 的运行时编排（`PieController`：物理/音频/逻辑/固定步长）；规划中的 `stringra_runtime` 未单独拆出，二者职责合并，避免空壳层。
- `stringra_editor_core` 不依赖 ImGui 与具体渲染后端：管线着色器源码由 `apps/*` 传入（`PipelineSources`）。
- `apps/*` 只做入口、窗口循环与 UI；不得包含业务系统逻辑。

## 3. 进程与线程模型

| 进程/线程 | 职责 | MVP 约束 |
|---|---|---|
| `stringra_editor.exe` | 编辑器 + 引擎 + ImGui + 运行时世界 | 单线程主循环；ImGui 与 D3D11 同线程 |
| `stringra_player.exe` | 无 UI 运行时，加载项目与场景直接运行 | 与编辑器共享 `stringra_editor_core` 的 Project/PIE/资源缓存/场景提交与逻辑模块 ABI |
| 模块构建线程 | 调用 CMake 构建逻辑模块，收集 stdout/stderr | 唯一允许的工作线程；结果经原子标志回传主线程，不触碰引擎状态 |
| 逻辑模块 DLL | 同进程加载，在 update 回调中执行用户代码 | 不得创建引擎对象、不得持有跨帧裸指针到引擎内部 |

> 渲染线程、任务系统、异步资源加载均为后续路线图（TODO），接口位置见第 15 节。

## 4. 帧模型

### 4.1 编辑器帧（顺序固定）

1. `Platform::PumpEvents()`：收集输入事件、窗口 resize、文件拖放。
2. `Time::Tick()`：计算 `deltaSeconds`（钳制 ≤ 0.1s）、`frameIndex`、累计固定步长。
3. 若 `PlayState == Playing && !Paused`：
   - 固定步长循环（1/60，最多 5 步）：`PhysicsSystem::Step()` → `LogicSystem::Update(dt)`（对运行时世界）。
   - 计算渲染插值系数 `alpha = accumulator / fixedDt`，供物理驱动实体插值。
4. `SceneRenderer::RenderWorld()` → 渲染到视口离屏 RT（运行时世界或编辑器世界，取决于 Play 状态）。
5. ImGui：`NewFrame` → 所有 Panel `OnDraw(EditorContext&)` → `Render`（DX11 后端着色到交换链）。
6. 帧尾：应用待处理操作（模块 DLL 交换/卸载、延迟销毁实体、延迟资源卸载）、清空边沿输入、统计帧时间。

### 4.2 运行时帧（Player）

1. 事件 → 2. 时间 → 3. 物理/逻辑固定步进 → 4. 渲染到交换链 → 5. 帧尾待处理。无 ImGui。

### 4.3 固定步长与插值约定

- 物理步长常量 `1/60 s`；累加器上限 `5 * fixedDt`，超出则丢弃多余时间并 warn（防"死亡螺旋"）。
- 动态刚体：物理计算结果为权威，写入 `Transform`；渲染使用「上一物理步姿态」与「当前姿态」插值。
- 静态/运动学刚体：以 `Transform` 为权威，每步写入物理世界。

## 5. 核心公共接口草案

### 5.1 Result 与错误

```cpp
namespace stringra {

enum class ErrorCode : std::uint16_t {
    None = 0, InvalidArgument, NotFound, AlreadyExists, IoError,
    ParseError, Unsupported, OutOfMemory, GpuError, ModuleLoadError, Unknown
};

struct Error {
    ErrorCode code = ErrorCode::None;
    std::string message;   // 面向用户
    std::string context;   // 出错位置/路径/模块名

    bool ok() const noexcept;
};

// 轻量 Result：成功持有 T，失败持有 Error。T 不能为空；无返回值场景用 Result<void> 特化。
template <typename T>
class Result {
public:
    Result(T value);                 // 成功
    Result(Error error);             // 失败（隐式转换）
    bool ok() const noexcept;
    explicit operator bool() const noexcept;
    T& value();                      // 调用前须 ok()
    const T& value() const;
    const Error& error() const;
};

} // namespace stringra
```

规则：`Result` 不放异常；第三方库抛出的异常必须在模块边界捕获并转换为 `Result` 或 fatal 日志。

### 5.2 日志、断言、内存

```cpp
namespace stringra {

enum class LogLevel { Trace, Debug, Info, Warn, Error, Critical };

// 分类日志器：Log::Get("render") 返回稳定引用；内部为受控单例。
class Log {
public:
    static void Initialize(const LogConfig& config);   // 文件路径、级别、是否输出到调试器
    static void Shutdown();
    static Logger& Get(std::string_view category);
};

// 宏（内部走 spdlog，编译期保留分类与级别）
// STRINGRA_LOG_INFO("render", "device created: {}", name);
// STRINGRA_LOG_ERROR("asset", "missing asset id={}", id);

// 断言：Debug 断点 + 日志；Release 记录 critical 后终止进程（不静默继续）。
#define STRINGRA_ASSERT(cond, ...) /* M1 落地 */

// 帧内存：每帧重置的线性分配器，用于临时数组；禁止跨帧持有返回指针。
class FrameArena {
public:
    explicit FrameArena(std::size_t capacityBytes);
    void Reset();
    void* Allocate(std::size_t size, std::size_t alignment);
};

} // namespace stringra
```

MVP 不实现自定义通用分配器；`FrameArena` 已足够覆盖编辑器每帧临时数据（拾取结果、材质数组等）。

### 5.3 平台层

```cpp
namespace stringra {

enum class Key { /* A..Z, 0..9, F1..F12, Escape, Space, Shift, Control, Alt, Delete, F2 ... */ };
enum class MouseButton { Left, Right, Middle };

struct NativeWindowHandle { void* hwnd; };            // Win32；其他平台后续扩字段
struct NativeWindowHandle GetNativeHandle(const IWindow& window);

struct WindowDesc {
    std::string title;
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    bool resizable = true;
    bool highDpi = true;
};

class IWindow {
public:
    virtual ~IWindow() = default;
    virtual std::uint32_t GetWidth() const = 0;        // 逻辑像素
    virtual std::uint32_t GetHeight() const = 0;
    virtual float GetDpiScale() const = 0;
    virtual bool IsMinimized() const = 0;
    virtual bool WantsClose() const = 0;
    virtual void SetTitle(std::string_view title) = 0;
};

struct InputState {                                   // 每帧快照，POD + 固定数组
    bool keyDown[/*KeyCount*/];
    bool keyPressed[/*KeyCount*/];                     // 本帧边沿
    bool keyReleased[/*KeyCount*/];
    bool mouseDown[3];
    bool mousePressed[3];
    float mouseX, mouseY;
    float mouseDeltaX, mouseDeltaY;
    float scrollDelta;
    std::string textInput;                             // UTF-8，含 IME 提交
    bool hasFocus;
};

class IFileDialog {
public:
    virtual Result<std::string> OpenFile(const FileDialogDesc&) = 0;
    virtual Result<std::string> SaveFile(const FileDialogDesc&) = 0;
    virtual Result<std::string> PickFolder(const std::string& title) = 0;
};

class IDynamicLibrary {
public:
    static Result<std::unique_ptr<IDynamicLibrary>> Load(const std::string& path);
    virtual Result<void*> FindSymbol(std::string_view name) = 0;
};

class IPlatform {
public:
    static Result<std::unique_ptr<IPlatform>> Create();
    virtual ~IPlatform() = default;

    virtual Result<std::unique_ptr<IWindow>> CreateWindow(const WindowDesc&) = 0;
    virtual const InputState& GetInput() const = 0;
    virtual void SetTextInputEnabled(bool enabled) = 0;   // 打开/关闭 IME
    virtual void PumpEvents() = 0;
    virtual IFileDialog& FileDialog() = 0;
    virtual double GetMonotonicSeconds() const = 0;
    virtual std::vector<std::string> TakeDroppedFiles() = 0;
};

} // namespace stringra
```

### 5.4 时间

```cpp
namespace stringra {

struct FrameClock {
    double totalSeconds = 0.0;
    float deltaSeconds = 0.0f;      // 钳制上限 0.1
    std::uint64_t frameIndex = 0;
    float smoothedFps = 0.0f;
    float frameTimeP95Ms = 0.0f;    // 最近 120 帧滑窗
};

} // namespace stringra
```

### 5.5 标识符

```cpp
namespace stringra {

using EntityId = std::uint64_t;    // 0 = 无效；序列化为 16 进制字符串
using AssetId  = std::uint64_t;    // 0 = 无效；来自 .meta

EntityId GenerateEntityId();       // 随机 64 位，创建时与现有实体查重
std::string ToHexId(std::uint64_t id);
Result<std::uint64_t> ParseHexId(std::string_view text);

} // namespace stringra
```

## 6. 数学与坐标约定

| 项 | 约定 | 理由 |
|---|---|---|
| 坐标系 | 右手系，+Y 向上，相机局部前方 -Z，+X 右 | 与 glm 默认透视/视图矩阵一致，减少手写转置 |
| 单位 | 1 单位 = 1 米；角度运行时用弧度 | 物理参数与 glm 三角函数直接对应 |
| 深度范围 | 0..1（D3D 约定），启用 `GLM_FORCE_DEPTH_ZERO_TO_ONE` | 避免 D3D 与 GL 约定混用 |
| 矩阵存储 | 列主序（glm 原生）；D3D11 上传常量缓冲时统一转置一次，且只在后端做 | 转换点唯一，前端不需要关心 |
| 序列化角度 | 欧拉角 XYZ，单位"度" | 人工编辑可读；加载时转四元数 |
| 变换顺序 | 局部矩阵 = T * R * S；世界矩阵 = 父世界 * 局部 | 与主流引擎一致 |
| 缩放与法线 | 法线用世界矩阵逆转置 | 非等比缩放正确 |

`stringra/math` 提供：`Transform`、`Mat4` 别名、`LocalToWorld`、`WorldToLocal`、射线-AABB/OBB 求交、视锥构建与 AABB 剔除、屏幕坐标 ↔ 世界射线、四元数从欧拉角/矩阵分解。

## 7. 场景数据模型

### 7.1 World 与实体

```cpp
namespace stringra {

class World {                                                   // PIMPL，内部持有 entt::registry
public:
    World();
    ~World();
    World(World&&) noexcept;                                    // 禁止拷贝（PIE 用序列化快照）
    World& operator=(World&&) noexcept;

    EntityId CreateEntity(std::string_view name);               // 自动附加 Name/Transform/Active
    void DestroyEntity(EntityId id);                            // 延迟到帧尾执行
    void FlushPendingDestruction();
    bool IsAlive(EntityId id) const;
    std::size_t EntityCount() const;

    std::string_view GetName(EntityId id) const;
    void SetName(EntityId id, std::string_view name);

    bool GetActiveSelf(EntityId id) const;                      // 不含父链
    void SetActiveSelf(EntityId id, bool active);
    bool IsActiveInHierarchy(EntityId id) const;                // 含父链

    EntityId GetParent(EntityId id) const;                      // 0 = 根
    Result<void> SetParent(EntityId child, EntityId parent);    // 环检测、保持世界变换
    std::vector<EntityId> GetChildren(EntityId id) const;       // 按创建序（MVP 无排序字段）

    Transform& GetTransform(EntityId id);                       // 必有
    glm::mat4 GetWorldMatrix(EntityId id) const;                // 缓存于帧内，父变更时失效
    void MarkTransformDirty(EntityId id);

    // 组件访问：类型安全，未注册类型编译期不可用
    template <typename T> T* TryGet(EntityId id);
    template <typename T> T& Get(EntityId id);                  // 不存在则断言
    template <typename T> T& AddOrGet(EntityId id);
    template <typename T> void Remove(EntityId id);
    template <typename T> auto View();                          // entt view，仅供引擎内部系统使用

    entt::registry& Registry();                                 // 引擎内部/编辑器使用，见依赖约束
    const entt::registry& Registry() const;
};

} // namespace stringra
```

实现取舍（记录，避免后续争论）：

- **不要自研完整 ECS**：MVP 用 entt 提供存储与视图，但**云端层级、UUID 映射、生命周期、序列化、Inspector 元数据全部由引擎自有代码实现**，因此后续替换 entt 的改动被限制在 `World` 内部与 `View()` 调用点。
- 子实体列表不落盘，加载时根据 `Parent` 重建，序列化后按 `name` 排序仅为稳定输出（不影响运行时顺序语义）。

### 7.2 组件注册表（替代反射系统）

```cpp
namespace stringra {

struct ComponentTypeDesc {
    std::string_view name;                                      // "MeshRenderer"
    void (*add)(World&, EntityId);                              // 由 Inspector "Add Component" 使用
    void (*remove)(World&, EntityId);
    bool (*serialize)(const World&, EntityId, std::string& outJson) const;   // 若实体无此组件返回 false
    Result<void> (*deserialize)(World&, EntityId, std::string_view json);
    bool requiredByEntity = false;                               // Name/Transform/Active = true
    bool editorAddable = true;                                   // AudioListener 单选，单独约束
};

class ComponentRegistry {
public:
    static ComponentRegistry& Instance();                        // 唯一注册表，启动期填充
    void Register(const ComponentTypeDesc& desc);
    const ComponentTypeDesc* Find(std::string_view name) const;
    std::span<const ComponentTypeDesc> All() const;
};

} // namespace stringra
```

理由：完整反射（字段级元数据 + 自动 UI）在 MVP 中收益低于成本。Inspector 的 UI 由编辑器侧按组件名注册绘制函数，引擎侧只关心序列化。

> 约束：新增组件必须同时提供 `serialize/deserialize` 与单测往返；否则不允许合入（验收 AC-12 覆盖）。

### 7.3 场景文件格式（`.sgrscene`）

```json
{
  "schema": "stringra.scene",
  "version": 1,
  "nextEntitySequence": 42,
  "entities": [
    {
      "id": "0x00000000000000A1",
      "name": "Ground",
      "active": true,
      "parent": null,
      "components": {
        "Transform": {
          "position": [0.0, 0.0, 0.0],
          "rotationEulerDeg": [0.0, 0.0, 0.0],
          "scale": [10.0, 0.2, 10.0]
        },
        "MeshRenderer": {
          "mesh": "0x00000000000000B1",
          "materials": ["0x00000000000000B2"],
          "visible": true
        },
        "RigidBody": { "motion": "Static", "mass": 0.0, "friction": 0.8,
                       "restitution": 0.0, "useGravity": false },
        "Collider": { "shape": "Box", "halfExtents": [1.0, 0.1, 1.0],
                      "offset": [0.0, 0.0, 0.0], "isTrigger": false }
      }
    }
  ],
  "environment": {
    "ambientColor": [0.08, 0.09, 0.11],
    "clearColor": [0.05, 0.06, 0.08, 1.0]
  }
}
```

序列化规则：

1. 数字统一为 `double` 语义的 JSON number；保存时对 float 做 6 位有效数字裁剪，避免科学计数法噪声。
2. 组件缺少字段时用默认值并在 debug 级别记录；多余未知字段忽略并保留（写回时不丢未知键需额外代码，MVP **不保留**，文档标注）。
3. `AssetId` 一律写 hex 字符串；`EntityId` 同理。
4. 保存采用"临时文件 + 原子替换"，失败时保留原文件（NFR-09）。
5. 加载失败返回 `Result` 与首个错误位置（实体/组件/字段）；编辑器展示在 Console 并保留旧场景。

### 7.4 组件生命周期

- 实体创建时：`Name`、`Transform`、`Active` 立即存在；其他组件按需添加。
- 组件添加/移除通过 `World` 通知订阅者（物理/音频/逻辑系统各自监听），MVP 用**每帧扫描差异**的简单方式，不做事件总线：
  - `PhysicsSystem`：对比上一帧实体集合，创建/销毁 Jolt body。
- 实体销毁：帧尾统一处理；先按固定顺序 `LogicModule → AudioSource → Physics → Children 递归 → 自身组件`，避免悬挂回调。

## 8. 资源数据模型

### 8.1 标识与元数据

```cpp
namespace stringra {

enum class AssetType {
    Unknown, Texture, Mesh, Material, AudioClip, Scene, LogicModule, Shader
};

struct AssetMeta {
    AssetId id;
    AssetType type;
    std::string sourcePath;        // 相对项目根，"/" 分隔
    std::string importer;          // "texture.stb", "mesh.assimp"
    std::string settingsJson;      // 导入参数
    std::string sourceHash;        // 源文件哈希（用于检测改动）
    bool missing = false;
};

} // namespace stringra
```

边车文件命名：`assets/textures/wood.png` → `assets/textures/wood.png.meta`，内容为上述字段的 JSON。`.meta` 是**唯一 ID 来源**；删除 `.meta` 会导致引用失效（Console 报错 + 占位）。

### 8.2 资源管理

```cpp
namespace stringra {

template <typename T> using AssetHandle = std::shared_ptr<const T>;   // 强引用即保活

class AssetManager {
public:
    AssetManager(IPlatform&, Project&);                  // 启动时扫描项目 assets/ 与内置资源
    ~AssetManager();

    Result<void> Rescan();                               // M5 Asset Browser 刷新用
    const std::vector<AssetMeta>& All() const;
    const AssetMeta* Find(AssetId id) const;
    std::optional<AssetId> FindByPath(std::string_view projectRelativePath) const;

    Result<AssetHandle<TextureAsset>>  LoadTexture(AssetId);
    Result<AssetHandle<MeshAsset>>     LoadMesh(AssetId);
    Result<AssetHandle<MaterialAsset>> LoadMaterial(AssetId);
    Result<AssetHandle<AudioClipAsset>>LoadAudioClip(AssetId);

    Result<void> Reload(AssetId);                        // 丢弃缓存 + 重新导入；现有强引用仍指向旧数据（MVP 限制）
    void UnloadUnused();                                 // 仅保留被强引用保活的条目
    std::size_t LoadedBytes() const;                     // 状态栏用

    const TextureAsset* GetFallbackTexture() const;      // 洋红棋盘
};

} // namespace stringra
```

- 缓存键：`AssetId`；同 ID 重复请求返回同一 `shared_ptr`。
- 内存：`AssetHandle` 是 `shared_ptr<const T>`；`Reload` 后旧句柄不会自动更新（文档标注限制），编辑器通过重新赋值句柄解决（Inspector 在 reload 后刷新）。
- 路径：所有项目内路径相对于项目根，禁止绝对路径进入场景文件；编辑器文件对话框返回绝对路径，由资源层转换为项目相对路径并校验沙箱。

### 8.3 导入管线（MVP 同步）

| 类型 | 导入器 | 产物 | MVP 限制 |
|---|---|---|---|
| Texture | stb_image | RGBA8 + mip 关闭 + sRGB 标记 | 不支持压缩格式、DDS、HDR |
| Mesh | Assimp（仅 glTF/GLB/OBJ） | 位置/法线/UV/索引、submesh、材质槽名 | 不做骨骼/动画；FBX 不列入验收 |
| Material | 自研 `.sgrmat` JSON | baseColor/roughness/metallic/albedo 引用 | 无节点图 |
| AudioClip | 资产只存路径；由音频系统按需解码 | `miniaudio` 声音实例 | 每个源独立解码，限制声源数量 |
| Shader | 内置 HLSL（运行时 D3DCompile） | SM5.0 字节码缓存（进程内） | 无自定义 shader 热重载（TODO） |

### 8.4 项目文件（`.sgrproj`）

```json
{
  "schema": "stringra.project",
  "version": 1,
  "name": "Hello Scene",
  "startupScene": "scenes/main.sgrscene",
  "assetRoot": "assets",
  "modules": [
    { "name": "sample_game", "moduleTarget": "sample_game_module", "buildPreset": "windows-x64-release" }
  ],
  "window": { "width": 1280, "height": 720, "vsync": true, "title": "Hello Scene" },
  "physics": { "gravityY": -9.81, "fixedStep": 0.016666667 },
  "audio": { "masterVolume": 1.0 }
}
```

项目根判定：编辑器从命令行参数或"打开项目"对话框获得 `.sgrproj` 路径；向上不允许越界，所有资源路径必须位于项目根之下。

> M7 实现按目录约定发现逻辑模块（`<projectRoot>/modules/<name>/` + `<projectRoot>/Library/Modules/`），上例 `modules` 字段暂未解析。

## 9. 渲染架构

### 9.1 抽象接口

```cpp
namespace stringra {

enum class RenderBackend { D3D11, D3D12, Vulkan, OpenGL };
enum class ShaderStage { Vertex, Pixel };

struct TextureHandle  { std::uint64_t id = 0; };
struct BufferHandle   { std::uint64_t id = 0; };
struct PipelineHandle { std::uint64_t id = 0; };

struct DeviceDesc {
    NativeWindowHandle window;
    std::uint32_t width, height;
    bool vsync = true;
    bool enableDebugLayer = false;     // D3D11 无独立调试层，用 Debug 宏 + 校验返回值
    bool allowWarp = false;            // 测试用
};

struct TextureDesc {
    std::uint32_t width, height;
    enum class Format { Rgba8Unorm, Rgba8UnormSrgb, Depth24Stencil8, Rgba32Float };
    Format format;
    bool renderTarget = false;
    bool sampleLinear = true;
};

struct ViewportDesc {
    TextureHandle colorTarget;         // 0 = 交换链
    std::uint32_t width, height;
    float clearColor[4];
    bool clearDepth = true;
};

struct CameraView {
    glm::mat4 view;                    // 已转置前的列主序矩阵
    glm::mat4 projection;
    glm::vec3 position;
};

struct LineVertex { glm::vec3 position; glm::vec4 color; };

class IRenderDevice {
public:
    virtual ~IRenderDevice() = default;
    virtual Result<void> Resize(std::uint32_t width, std::uint32_t height) = 0;

    virtual Result<TextureHandle> CreateTexture(const TextureDesc&) = 0;
    virtual Result<BufferHandle>  CreateVertexBuffer(const void* data, std::size_t bytes, bool dynamic) = 0;
    virtual Result<BufferHandle>  CreateIndexBuffer(const void* data, std::size_t bytes) = 0;
    virtual Result<PipelineHandle> CreatePipeline(const PipelineDesc&) = 0;

    virtual void BeginFrame() = 0;
    virtual void BeginViewport(const ViewportDesc&, const CameraView&) = 0;
    virtual void DrawMesh(const MeshDraw&) = 0;         // 网格句柄 + 材质参数 + 世界矩阵
    virtual void DrawLines(std::span<const LineVertex>) = 0;
    virtual void EndViewport() = 0;
    virtual void EndFrame() = 0;

    virtual TextureHandle GetViewportColor() const = 0;  // 编辑器显示用（由 SetViewportTexture 描述）
    virtual RenderStats GetStats() const = 0;            // draw calls / tri count
};

Result<std::unique_ptr<IRenderDevice>> CreateRenderDevice(RenderBackend, const DeviceDesc&);

} // namespace stringra
```

未实现后端的工厂返回 `Error{Unsupported, "D3D12 backend not implemented (TODO M9)"}`。

### 9.2 渲染路径（MVP）

1. 视口 RT：`Rgba8Unorm`（后端按 backbuffer 颜色空间转换 sRGB 采样在着色器中做线性化，MVP 用 `Rgba8UnormSrgb` 简化）。
2. 深度：`Depth24Stencil8`。
3. Pass 顺序：清屏 → 地面网格（线渲染，可选开关）→ 不透明网格（按材质排序以减少状态切换）→ 调试线 → 结束。
4. 光照：单常量缓冲打包 1 平行光 + 8 点光（位置改为点光数量 0 则不计算）。
5. 材质：`CBPerObject`（slot 2）携带 albedo/metallic/smoothness，片元着色器据此计算 Blinn-Phong；albedo/normal/metallic 纹理槽待 M5 资源导入接入（无贴图时纯色）。
6. 状态：MVP 关闭 MSAA、关闭混合、深度测试开、背面剔除开（可配置）。
7. 阴影/后处理/IBL：不做，接口无预留（后续加 Pass 抽象）。
8. 像素读回：`IRenderDevice::ReadRenderTargetPixel`（staging texture + Map），会阻塞 GPU，仅供测试/工具使用。

### 9.3 场景到绘制列表

`SceneRenderer` 负责：遍历激活的 `MeshRenderer` → 取世界矩阵（含父链）→ 收集 `Light` → 过滤无 Camera 情况 → 提交 `DrawMesh`。MVP 不做视锥剔除（500 实体规模可接受），保留 `Frustum::Cull` 工具供后续接入（TODO）。

## 10. 编辑器架构

### 10.1 状态与职责

```cpp
namespace stringra::editor {

struct EditorContext {
    // 非持有：生命周期由 EditorApp 控制
    IPlatform* platform;
    AssetManager* assets;
    Project* project;
    World* editorWorld;                 // 编辑态世界
    World* runtimeWorld;                // Play 时非空
    IRenderDevice* renderDevice;

    CommandStack* commands;
    Selection* selection;               // EntityId 集合 + 主选中
    PlaySession* play;
    EditorCameraController* camera;     // 编辑器相机（不属于场景）
    FrameClock* clock;

    std::string scenePath;              // 当前场景相对路径；空 = 未命名
    bool sceneDirty;
    std::string statusMessage;          // 状态栏临时消息
    bool requestViewportFocus;
};

class IEditorPanel {
public:
    virtual ~IEditorPanel() = default;
    virtual std::string_view GetName() const = 0;   // 用于 DockBuilder 布局与设置持久化
    virtual void OnDraw(EditorContext&) = 0;
    virtual bool IsVisible() const = 0;
};

} // namespace stringra::editor {
```

- Panel 列表：`MenuBar`（不属于 Dockspace）、`Hierarchy`、`Inspector`、`Viewport`、`AssetBrowser`、`Console`、`Stats`（可停靠到任意位置）。
- 默认布局在代码中构建一次，`Reset Layout` 重建；布局持久化到 `%LOCALAPPDATA%/Stringra/editor_layout.ini`（可用 `STRINGRA_EDITOR_INI` 环境变量覆盖，便于测试）。

### 10.2 命令栈

```cpp
namespace stringra::editor {

class ICommand {
public:
    virtual ~ICommand() = default;
    virtual std::string_view GetName() const = 0;          // "Move Entity"、"Create Sphere"
    virtual void Execute(EditorContext&) = 0;
    virtual void Undo(EditorContext&) = 0;
    // 返回 true 表示本次编辑已被上一条命令合并（例如同属性连续拖动）
    virtual bool TryMerge(const ICommand& next) { return false; }
    virtual bool IsMergeable() const { return false; }
};

class CommandStack {
public:
    void Execute(EditorContext&, std::unique_ptr<ICommand>);
    void PushExecuted(EditorContext&, std::unique_ptr<ICommand>);   // 已应用，仅入栈
    void Undo(EditorContext&);
    void Redo(EditorContext&);
    void BeginTransaction(EditorContext&, std::string_view name);   // Gizmo 拖拽起点
    void EndTransaction(EditorContext&);                            // 拖拽结束压栈
    void CancelTransaction(EditorContext&);                         // Esc
    void Clear();
    bool CanUndo() const;
    bool CanRedo() const;
    std::string_view GetUndoName() const;
    std::string_view GetRedoName() const;
    std::size_t Count() const;
};

} // namespace stringra::editor {
```

实现策略（关键取舍）：

- **实体创建/删除/复制**：命令保存实体子树快照 JSON（复用序列化），撤销即按快照重建并恢复选中。避免手写逐字段反操作。
- **属性编辑**：命令保存组件 JSON 的 before/after 片段；`IsMergeable` 且键相同且在 1 秒窗口内则合并。
- **变换编辑**：Gizmo 拖拽全程为一个事务，结束时提交一条 `Transform` before/after。
- 栈上限 200，超出丢弃最旧；`Clear` 在场景切换时调用。

### 10.3 选择与拾取

- `Selection` 持有 `std::vector<EntityId>` 与 `primary`；变更时发通知给 Inspector/Hierarchy（MVP 用每帧读取比较，简单可靠）。
- 拾取：视口屏幕坐标反投影成世界射线，逐网格实体把射线变换到局部空间做三角形求交（Möller–Trumbore），取最近命中；无碰撞体/物理查询，AABB 仅用于框选。
- 框选：实体局部包围盒 8 顶点投影到屏幕，任一顶点落入拖拽矩形即入选（不做精确像素级）。
- 选中描边：主渲染 pass 之后追加"扩张法"第二 pass（沿法线外扩、正面剔除、深度写关闭），不改主渲染路径。

### 10.3.1 Hierarchy 结构操作（M5-2）

- 搜索：按名称子串匹配（ASCII 大小写无关），命中实体平铺展示；Ctrl+点击切换选中。
- 拖拽换父：拖拽载荷为 `EntityId`；拒绝拖到自己或自己的后代（环检测在 UI 与 `World::SetParent` 双重拦截，Console 报 warn）。
- 保持世界变换：换父前缓存 `childWorld` 与新父的 `parentWorld`，写回 `inverse(parentWorld) * childWorld`，再分解为 TRS；分解失败（奇异矩阵）只报 warn 不改层级。
- 右键菜单：Rename / Duplicate / Unparent / Delete；Unparent 同样保持世界变换（新父视为单位矩阵）。
- Duplicate（Ctrl+D）：递归深拷贝子树（Transform / MeshRenderer / Camera / DirectionalLight / PointLight），克隆作为原实体的兄弟挂到同一父级，命名加 ` (Copy)`。

### 10.4 Gizmo

- 模式：Translate / Rotate / Scale；空间：World / Local；吸附：Translate 0.25m、Rotate 15°、Scale 0.1。
- 绘制：屏幕空间投影轴（ImGui draw list），固定像素尺寸（随距离缩放），**不做深度遮挡**（MVP 限制，见 R-09）。
- 交互：轴命中阈值 8px；命中后与轴所在平面求交计算位移；旋转用屏幕切线 + 角度累计；缩放用轴方向投影比例。
- 结果写回 `Transform`，经事务合并为单条撤销。

### 10.5 Play-in-Editor（PIE）

```
状态：Stopped ──Play──> Playing ──Pause──> Paused ──Play──> Playing
                          │                                  │
                          └──────────── Stop ─────────────────┘
```

- `Play`：
  1. 校验场景存在且存在 `Camera.primary`（否则 Console error，不进入 Play）。
  2. 序列化 `editorWorld` 为 JSON 快照（内存字符串）。
  3. 新建 `runtimeWorld` 并反序列化该快照（资源 ID 不变，共享资源）。
  4. 初始化 `PhysicsSystem` / `AudioSystem` / `LogicSystem` 绑定 `runtimeWorld`；创建模块实例。
  5. 视口切换到 `runtimeWorld` 的 primary Camera；编辑器面板进入"Play 中只读"（Inspector 禁止修改，Hierarchy 禁止结构变更，Gizmo 隐藏）。
- `Pause`：停止时间累加、物理步进、逻辑 update；保留渲染。
- `Stop`：销毁 `LogicSystem`（逐实例 destroy）→ `AudioSystem`（全部停止）→ `PhysicsSystem` → `runtimeWorld`；视口切回编辑器世界；重建 UI 状态。编辑器世界**未被修改**，因此无需恢复流程。

已知限制（文档 + 代码 TODO）：Play 中修改资源/组件属性不生效（Inspector 只读）；Play 中场景不支持另存；模块运行态内存不保留到 Stop。

### 10.6 Console

- 自定义 spdlog sink 写入固定容量环形缓冲（5000 条），主线程消费；保留 `level/category/message/time/frameIndex`。
- 过滤：级别多选、分类多选、文本搜索、仅错误；自动滚动开关；清空只清 UI 与缓冲，不删日志文件。
- 日志文件：`Logs/editor-YYYYMMDD-HHMMSS.log`（滚动单文件上限 10MB，保留 5 个）。

### 10.7 未保存与退出

- `sceneDirty` 由命令栈执行、属性编辑、实体变更置位；保存后清零。
- 新建/打开/退出/关闭窗口时若有脏标记 → 模态确认（保存 / 不保存 / 取消）。MVP 不做自动保存（TODO）。
- 最近项目：`RecentProjectsFilePath()` 返回 `ConfigDirectory()/recent_projects.json`；每次成功打开项目后 `PushRecentProject` 去重写回，最多保留 8 条。
- File → Open Recent 直接读取 EditorApp 缓存（打开项目后刷新），条目显示文件名、悬停显示完整路径；文件不存在时置灰不可点。切换项目后重载默认场景，Asset Browser 的项目根与场景路径同步刷新。

### 10.8 资源导入管线（M5-4）

- `stringra::AssetDatabase` 扫描 `<projectRoot>/assets/` 的源文件；每个源文件旁生成 `<source>.meta`（JSON：schema/version/id/type/sourcePath/importer/settings/sourceHash）。
- AssetId 首次生成后写入 `.meta` 并长期稳定；重复扫描不改变已有 ID。删除源文件时 `.meta` 保留并将其标记 `missing`。
- 路径约束：`.meta` 的 `sourcePath` 必须是 `assets/` 下的相对路径，拒绝绝对路径与任何 `..` 段；所有文件访问都经 `ResolveProjectPath`。
- 导入器：`texture.stb`（stb_image，PNG/JPG/BMP/TGA → RGBA8）、`mesh.assimp`（glTF/GLB/OBJ，STRINGRA_ENABLE_ASSETS 时启用；无 Assimp 时内置最小 OBJ 回退）、`audio.wav`（RIFF PCM 元数据）、`material.sgrmat`（JSON）。
- Asset Browser：网格/列表两种视图、类型过滤与搜索；OS 文件拖入窗口时调用 `ImportFile`（项目外文件复制到 `assets/Imported/`），浏览器条目可拖到 Inspector 的 Mesh/Material/Audio/Texture 槽。
- 视口引用：`GpuResourceCache` 按 AssetId 缓存网格/材质/纹理；材质由 `.sgrmat` 解析并按其 `albedo` 路径查找纹理。缺失纹理使用 64×64 洋红/黑棋盘占位，并以 `asset` 分类记录 error（含 AssetId、路径与来源实体），场景文件不被改写。
- 音频：`AudioSourceComponent` 承载 `clip` 与播放参数（序列化）；M7 起由 `stringra_audio`（miniaudio）负责资源试听与 PIE 播放。

## 11. 物理（Jolt）

```cpp
namespace stringra {

struct LineVertex { glm::vec3 position; glm::vec3 color; };
struct RayHit { bool hit; float distance; EntityId entity; glm::vec3 point; glm::vec3 normal; };

class PhysicsSystem {
public:
    struct Desc {
        glm::vec3 gravity{0.f, -9.81f, 0.f};
        float fixedStep = 1.f / 60.f;
        int   maxSubSteps = 5;
    };

    explicit PhysicsSystem(scene::World& world);
    explicit PhysicsSystem(scene::World& world, const Desc&);

    void Step(float deltaSeconds);                  // 累加器 + 固定步进（clamp maxSubSteps）
    void SyncBodiesFromWorld();                     // 创建/更新/移除 Jolt 刚体
    void WriteBackTransforms(float alpha);          // Dynamic 位姿插值写回 Transform
    void SetDebugDrawEnabled(bool);
    std::vector<LineVertex> BuildDebugLines() const;

    RayHit Raycast(const Ray&, float maxDistance, bool includeTriggers = false) const;
    std::size_t BodyCount() const;
    int   StepCount() const;
    float Accumulator() const;
    float FixedStep() const;
};

} // namespace stringra {
```

实现要点：

- Jolt 全局注册（`RegisterDefaultAllocator`/`Factory`/`PhysicsSystem` 等）用互斥锁 + 引用计数，保证进程内反复构造/析构不重复注册、不提前反注册；`JoltRuntimeGuard` 是 `Impl` 首个成员，确保注册先于 Jolt 对象构造。
- JobSystem：`JobSystemSingleThreaded`（MVP），接口留出后续 `JobSystemThreadPool` 替换点。
- Layers：`NON_MOVING` / `MOVING` 两层，MVP 不提供矩阵编辑；Sensor（Trigger）不产生接触力，射线默认忽略。
- 同步方向：Dynamic 由物理写 Transform；Static/Kinematic 由 Transform 写物理。
- 插值：保存上一步 `position/rotation`，渲染用 `alpha` 混合（quat 用 `glm::slerp`）。
- 调试：直接按 Collider 形状生成线段（Box 12 边、Sphere 3 圆、Capsule 圆 + 母线），不依赖 Jolt `DebugRenderer` 生命周期。
- PIE：每会话一个 `PhysicsSystem`；Stop 时析构，反复 Play/Stop 用于泄漏验收（AC-29/AC-30）。

## 12. 音频（miniaudio）

```cpp
namespace stringra::audio {

class AudioSystem {
public:
    struct Desc {
        float masterVolume = 1.0f;
        bool  nullDevice = false;                              // noDevice 引擎，供 CI/无设备
        std::function<std::string(stringra::AssetId)> resolveClip;   // AssetId -> 绝对路径
    };

    explicit AudioSystem(scene::World& world);
    explicit AudioSystem(scene::World& world, Desc desc);
    ~AudioSystem();

    bool IsValid() const;
    std::string LastError() const;

    Result<void> Play(EntityId);                              // 幂等
    Result<void> PlayOneShot(stringra::AssetId clip, float volume = 1.0f);
    void StopPreview();
    void Stop(EntityId); void Pause(EntityId); void Resume(EntityId);
    void StopAll(); void PauseAll(); void ResumeAll(); void PlayAllOnStart();

    void Update(float deltaSeconds);                          // 监听者姿态 + 源状态
    void SetMasterVolume(float); float MasterVolume() const;
    bool IsPlaying(EntityId) const;
    std::size_t ActiveVoiceCount() const;
    std::size_t DecodedVoiceCount() const;
};

} // namespace stringra::audio {
```

- 每个 `AudioSource` 惰性创建 `ma_sound`（从资源解析出的绝对路径加载）；`playOnStart` 在 PIE 启动时触发一次。
- 监听者：`AudioListenerComponent` 实体优先，否则第一个 Camera 实体；每帧同步位置/朝向到引擎监听者。
- 空间化衰减：线性（`minDistance`~`maxDistance`），`spatialized=true` 时启用；音量 clamp 0..1，pitch clamp 0.1..4。
- 设备失败（无声卡/RDP）：记录 warn 并继续无声运行（编辑器不崩溃）；单元测试用 `nullDevice` 验证状态机。
- PIE：`Pause/Resume` 映射 `PauseAll/ResumeAll`；Stop 时先 `StopAll` 再释放 `ma_engine`。

## 13. 逻辑模块与热重载

### 13.1 ABI 契约

实际实现以 `engine/logic/include/stringra/logic/ModuleApi.h` 为准（仅 C POD，禁止 `<string>/<vector>/glm/entt`）：

```cpp
#define STRINGRA_MODULE_ABI_VERSION 1u

typedef struct StringraVec3 { float x, y, z; } StringraVec3;
typedef struct StringraTransform {
    StringraVec3 position;
    float  rotation[4];   // x, y, z, w
    StringraVec3 scale;
} StringraTransform;

typedef struct StringraHostApi {
    uint32_t structSize;
    void*    user;

    void (*log)(void* user, int level, const char* message);
    int  (*getTransform)(void* user, uint64_t entity, StringraTransform* out);
    int  (*setTransform)(void* user, uint64_t entity, const StringraTransform* in);
    int  (*isKeyDown)(void* user, int key);
    int  (*playAudio)(void* user, uint64_t entity);
    void (*stopAudio)(void* user, uint64_t entity);
    uint64_t (*spawnEntity)(void* user, const char* name);
    int  (*destroyEntity)(void* user, uint64_t entity);
    float (*getDeltaTime)(void* user);
} StringraHostApi;

typedef struct StringraModuleDesc {
    uint32_t abiVersion;
    uint32_t structSize;
    const char* name;
    void* (*createInstance)(const StringraHostApi* host, uint64_t entity,
                            const char* propertiesJson);
    void  (*destroyInstance)(void* instance);
    void  (*updateInstance)(void* instance, float deltaSeconds);
} StringraModuleDesc;

// 每个模块库必须导出：
STRINGRA_MODULE_EXPORT const StringraModuleDesc* StringraGetModuleDesc();
```

规则（违反即崩溃，写入使用说明）：

1. 模块不得在 `updateInstance` 内直接调用 `createInstance/destroyInstance`；增删实体走宿主 API 并在帧边界生效。
2. 模块内部分配的内存必须由模块自己释放；不得把模块内指针交给宿主长期持有。
3. C++ 异常不得跨越 ABI；模块内部自行捕获。
4. `propertiesJson` 只在 `createInstance` 有效，模块必须拷贝需要的数据。
5. 宿主 API 指针表在模块生命周期内稳定（热重载期间不变）。

### 13.2 宿主实现边界

`ModuleHost` 把 ABI 函数指针转为对 `World` 的调用：

- `getTransform/setTransform`：读写 `TransformComponent` 的**局部变换**（MVP 不处理父链世界矩阵）。
- `isKeyDown`：转发编辑器/平台键盘查询（未接线时返回 0）。
- `playAudio/stopAudio`：转发 PIE `AudioSystem`，无音频系统时返回失败码。
- `spawnEntity/destroyEntity`：通过 `World` 延迟创建/销毁，实体以 UUID 传递。
- 全部 API 在无对应系统时返回失败（模块必须检查返回值）。

### 13.3 热重载状态机

实现为**同步**流程（在编辑器 UI 线程执行，构建期间界面短暂阻塞）：

```
Idle
 └─(Build & Reload)→ Building   （RunProcessCapture: cmake configure + build，输出进 Console）
        └─(成功)→ Staging      （拷贝产物到 <project>/Library/Modules/<name>_<timestamp>.<ext>）
              └─(Play 中)→ Reloading   （先 Load 新库 → 校验 ABI/入口 → 销毁旧实例 → 替换 → CreateInstances）
                    └─(成功)→ Idle
                    └─(失败)→ 保留旧模块，Console error，实例继续运行
```

失败路径：任意步骤失败 → 保留当前在运行的模块（若存在），Console error 并输出编译/加载错误；**不得**出现"新旧模块并行更新同一实体"。

其他规则：

- 先加载新库再替换旧库（与早期"延迟卸载旧 DLL"方案不同）；本实现直接在 `LoadDynamicLibrary` 成功后替换句柄。
- 卸载前调用旧实例 `destroyInstance`；旧实例的 `update` 与新模块不会在同一帧交错。
- 模块名 → 实体实例映射由 `LogicSystem` 维护；热重载后从组件 `propertiesJson` 重建实例，运行态内存丢失（文档标注）。
- 连续 20 次重载为验收项（AC-19）。

## 14. 错误处理 / 日志 / 断言 / 资源生命周期

| 场景 | 处理 |
|---|---|
| 文件缺失/解析失败 | `Result` + Console error + 占位资源（贴图洋红、网格空） |
| GPU 创建失败 | `Result` + 弹窗（编辑器启动阶段）或状态栏错误；不允许半初始化继续 |
| 模块 ABI 不匹配 | Console error，拒绝加载，保持旧模块 |
| 断言失败 | Debug 断点；Release 写 critical 日志 + `std::abort`（不产生半一致状态） |
| 设备丢失（TDR） | MVP 仅日志 + 提示重启（TODO 自动重建） |
| 帧内临时数组 | `FrameArena`，帧尾 Reset |
| 资源卸载 | 强引用 `shared_ptr` 归零即释放；编辑器场景切换调用 `UnloadUnused()` |

## 15. 跨平台预留

| 能力 | Windows（MVP 实现） | 预留方式 | Linux/macOS |
|---|---|---|---|
| 窗口/输入 | SDL3 | `IPlatform` 接口；SDL3 本身跨平台 | 基本可复用（原创代码少） |
| 原生句柄 | HWND | `NativeWindowHandle` 带平台标签 | X11/Wayland/Cocoa 字段 |
| 文件对话框 | Win32 `IFileOpenDialog` | `IFileDialog` 接口 | 后续 portal / Cocoa |
| 动态库 | `LoadLibraryW` | `IDynamicLibrary` | `dlopen` |
| 渲染 | D3D11 | `IRenderDevice` + 工厂 | Vulkan/OpenGL 后端 TODO |
| 进程（模块构建） | `CreateProcessW` | `IProcess`（stdout 捕获） | `posix_spawn` TODO |
| 高 DPI | SDL3 + 每显示器 DPI | 已抽象 | 复用 SDL3 |
| 路径 | `std::filesystem` + 沙箱校验 | 已抽象 | 大小写敏感差异需测试 |

## 16. 工程结构

### 16.1 CMake 目标

| 目标 | 类型 | 依赖 | 说明 |
|---|---|---|---|
| `stringra_core` | STATIC | spdlog | Result/Log/Assert/UUID/Path/FrameArena |
| `stringra_math` | INTERFACE | glm | 头文件数学库 |
| `stringra_platform` | STATIC | stringra_core, SDL3::SDL3 | 窗口/输入/对话框/动态库/进程 |
| `stringra_render` | STATIC | stringra_core, stringra_math | 抽象接口 + SceneRenderer/Camera/Mesh/Material |
| `stringra_render_d3d11` | STATIC | stringra_render, d3d11, dxgi, d3dcompiler | D3D11 后端与内嵌 HLSL |
| `stringra_scene` | STATIC | stringra_core, stringra_math, entt | World/组件/序列化 |
| `stringra_assets` | STATIC | stringra_core, stringra_platform, assimp, stb | 资源管理 + 导入器 |
| `stringra_physics` | STATIC | stringra_core, stringra_math, stringra_scene, Jolt | 可被 `STRINGRA_ENABLE_PHYSICS=OFF` 关闭 |
| `stringra_audio` | STATIC | stringra_core, stringra_scene, stringra_assets, miniaudio | 可被 `STRINGRA_ENABLE_AUDIO=OFF` 关闭 |
| `stringra_logic` | STATIC | stringra_core, stringra_platform, stringra_scene | 模块宿主/管理 |
| `stringra_net` | STATIC | stringra_core, stringra_scene, enet（M9） | `INetTransport`/ENet/协议/NetworkRuntime |
| `stringra_editor_core` | STATIC | stringra_core, stringra_math, stringra_scene, stringra_assets, stringra_render（+phys/audio/logic/net 可选） | 命令栈/选择/PIE/Gizmo/GPU 缓存/场景提交（无 ImGui） |
| `stringra_editor` | EXE | imgui, stringra_editor_core, stringra_render_d3d11, SDL3 | 编辑器（含 Network 面板） |
| `stringra_player` | EXE | stringra_editor_core, stringra_platform, stringra_render_d3d11, stringra_assets | 运行时（支持 `--net-host/--net-connect`） |
| `stringra_server` | EXE | stringra_core, stringra_scene, stringra_net（M9） | 无窗口/无渲染专用服务器 |
| `sandbox` | EXE | stringra_render_d3d11, stringra_platform, stringra_assets | 开发验证宿主（非交付物） |
| `sample_game_module` | SHARED | stringra/logic/ModuleApi.h + 无引擎链接 | 示例逻辑模块 |
| `stringra_tests_*` | EXE | Catch2 v3 | 单元/集成测试 |

### 16.2 目录树（M10 实际；括号内为首次创建里程碑）

```
/workspace
├─ CMakeLists.txt                              (M1)
├─ CMakePresets.json                           (M1)
├─ vcpkg.json                                  (M1)
├─ vcpkg-configuration.json                    (M1)
├─ .gitignore                                  (M1)
├─ README.md                                   (M1 速览 / M8 定稿)
├─ docs/
│  ├─ 00-index.md                              (M0 ✔)
│  ├─ 01-requirements.md                       (M0 ✔)
│  ├─ 02-architecture.md                       (M0 ✔)
│  ├─ 03-dependencies.md                       (M0 ✔)
│  ├─ 04-acceptance.md                         (M0 ✔)
│  ├─ ENGINE_MANUAL.md                         (M0 大纲 → M1/M4/M6/M7/M8 递增)
│  └─ images/                                  (M4)
├─ cmake/
│  ├─ Dependencies.cmake                       (M1)
│  ├─ CompilerOptions.cmake                    (M1)
│  ├─ PlatformWindows.cmake                    (M1)
│  └─ Packaging.cmake                          (M8)
├─ engine/
│  ├─ core/include/stringra/core/
│  │  ├─ Result.h  Log.h  Assert.h  Types.h  Uuid.h  AssetId.h  Time.h  Path.h  FrameArena.h
│  │  └─ src/                                  (M1)
│  ├─ math/include/stringra/math/
│  │  ├─ Math.h  Transform.h  Ray.h  Aabb.h  Frustum.h  ScreenRay.h
│  │  └─ src/                                  (M1)
│  ├─ platform/include/stringra/platform/
│  │  ├─ Platform.h  Window.h  Input.h  FileDialog.h  DynamicLibrary.h  Process.h  NativeHandle.h
│  │  └─ src/sdl3/ · src/win32/                (M1)
│  ├─ render/include/stringra/render/
│  │  ├─ RenderDevice.h  RenderTypes.h  SceneRenderer.h  LineRenderer.h
│  │  └─ src/d3d11/ · SceneRenderer.cpp        (M2)
│  ├─ scene/include/stringra/scene/
│  │  ├─ World.h  EntityId.h  Components.h  ComponentRegistry.h  Hierarchy.h  SceneSerializer.h
│  │  └─ src/                                  (M3)
│  ├─ assets/include/stringra/assets/
│  │  ├─ AssetManager.h  AssetTypes.h  Project.h  Importers.h
│  │  └─ src/importers/                        (M3)
│  ├─ physics/include/stringra/physics/{PhysicsSystem.h,PhysicsTypes.h}      (M7)
│  ├─ audio/include/stringra/audio/{AudioSystem.h,AudioTypes.h}              (M7)
│  ├─ logic/include/stringra/logic/{ModuleApi.h,ModuleHost.h,ModuleManager.h,LogicSystem.h}
│  │  └─ src/                                  (M7)
│  ├─ net/include/stringra/net/{NetTypes.h,NetSerializer.h,NetProtocol.h,NetTransport.h,NetworkRuntime.h}
│  │  └─ src/{ENetTransport.cpp,NetworkRuntime.cpp}   (M9)
│  ├─ runtime/include/stringra/runtime/{EngineContext.h,Runtime.h,Config.h}
│  │  └─ src/                                  (M2 起逐步)
│  └─ editor_core/include/stringra/editor/
│     ├─ EditorContext.h  Command.h  CommandStack.h  Selection.h  PlaySession.h
│     ├─ Gizmo.h  EditorCamera.h  ComponentInspector.h
│     └─ src/                                  (M6)
├─ apps/
│  ├─ editor/src/{main.cpp,EditorApp.h,EditorApp.cpp}                  (M4)
│  ├─ editor/src/panels/{MenuBar,Hierarchy,Inspector,Viewport,AssetBrowser,Console,Stats}Panel.cpp (M4–M5)
│  ├─ player/src/main.cpp                                               (M8)
│  ├─ server/src/main.cpp                                               (M9)
│  └─ sandbox/src/main.cpp                                              (M1)
├─ samples/minimal/modules/sample_game_module/                          (M7)
│  ├─ CMakeLists.txt  sample_game_module.cpp
├─ samples/hello_scene/                                                 (M8)
│  ├─ hello_scene.sgrproj  scenes/main.sgrscene
│  ├─ assets/{meshes,textures,materials,audio}/
│  └─ Library/            (生成物，gitignore)
├─ assets/builtin/
│  ├─ shaders/{lit.hlsl,line.hlsl}
│  ├─ materials/default.sgrmat
│  └─ textures/{fallback_checker.png,white.png}
├─ assets/icon/{stringra.ico,stringra.png,stringra.rc}                            (M10)
├─ tests/
│  ├─ unit/{core_tests.cpp,math_tests.cpp,scene_tests.cpp,asset_tests.cpp,
│  │        physics_tests.cpp,audio_tests.cpp,logic_tests.cpp,editor_core_tests.cpp,net_tests.cpp}
│  ├─ integration/{scene_roundtrip_tests.cpp,render_smoke_warp.cpp,module_hot_reload_tests.cpp}
│  └─ fixtures/{perf.sgrproj,scenes/{perf_500,perf_1000}.sgrscene.json,assets/,modules/}
├─ licenses/                               (M8，打包时填充第三方许可证原文)
├─ tools/
│  ├─ bootstrap.ps1  build.ps1  test.ps1  run-editor.ps1  package.ps1    (M1 / M8 / M10)
│  ├─ installer/stringra.iss                                               (M10)
│  ├─ gen_perf_fixtures.py                                              (M8)
│  └─ ci/
├─ dist/                                  (M8/M10 打包产物，gitignore)
├─ out/                                   (生成物，gitignore)
│  └─ build/<preset>/{bin,lib,Logs/}
├─ .github/workflows/windows-ci.yml        (M1)
└─ .github/workflows/release.yml           (M10)
```

### 16.3 构建与产物约定

- 预设：`windows-x64-debug`、`windows-x64-release`、`windows-x64-ci`（Ninja + MSVC 环境）。
- 生成目录：`out/build/<preset>/`；可执行与 DLL 在 `out/build/<preset>/bin/`；库在 `.../lib/`；
  运行日志默认在 `%LOCALAPPDATA%\Stringra\Logs\`（`--portable` 时在 exe 旁 `StringraData\Logs\`）。
- 引擎内置资源 `assets/builtin/` 构建时复制到 `bin/assets/builtin/`。
- 模块 DLL 输出到项目 `Library/Modules/`（示例项目内），构建产物可在 `Library/ModuleBuild/`，热重载时拷贝。
- 编译选项：`/W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc`，引擎目标 `-WX`（警告即错误），第三方目标不启用。
- 调试信息：Debug/RelWithDebInfo 生成 PDB；Release 生成 `/DEBUG:FULL` 以便模块调试。

## 17. 已知架构风险

| 编号 | 风险 | 影响 | 缓解 |
|---|---|---|---|
| R-01 | SDL3 + ImGui 后端 + D3D11 三者版本耦合（docking 分支 API 变动） | M4 卡住 | 锁定 ImGui commit；M4 前先做最小"SDL3 窗口 + ImGui + D3D11"验证样例 |
| R-02 | 热重载卸载后旧函数指针仍被调用导致 AV | 崩溃 | 先加载新库再替换；替换前销毁旧实例，旧更新不跨帧保留；ABI 不提供跨帧回调 |
| R-03 | Jolt 编译时间长、二进制大 | 首次构建慢 | 只编译必要源文件；CI 缓存；Release 预设关闭断言 |
| R-04 | Assimp 体积大、FBX 许可/质量差异 | 构建体积与预期不符 | vcpkg 仅启用 glTF/OBJ；FBX 不列入验收 |
| R-05 | GitHub Actions 无 GPU | 渲染测试无法直跑 | WARP 设备 + 离屏读回像素断言 |
| R-06 | 中文字体缺失（ImGui 默认字体无 CJK） | 中文界面显示方块 | M4 加载系统字体 `C:\Windows\Fonts\msyh.ttc`（可回退 Noto），并合并字形范围 |
| R-07 | 每帧 ImGui + 场景并存的 D3D11 状态污染 | 画面错乱/黑屏 | 后端集中设置状态，不依赖 ImGui 后端的隐式恢复；Debug 下加状态校验 |
| R-08 | Gizmo 无深度遮挡，穿模时视觉误导 | 使用体验 | 文档标注；后续接入深度测试变体（TODO） |
| R-09 | PIE 快照遗漏未序列化字段导致行为不一致 | 验收失败 | 所有运行时组件字段必须可序列化；用逐实体 JSON 对比验收（AC-16） |
| R-10 | 场景 JSON 大文件加载 > 1s | NFR-03 不达标 | M8 若超标再做可选的二进制缓存（TODO） |
| R-11 | 模块构建依赖编辑器进程外的 CMake 配置 | 重载失败 | 记录预设名到项目文件；构建命令失败时输出完整 stderr 与建议 |
| R-12 | 音频设备在 RDP/CI 不可用 | 启动失败 | 创建失败记录 warn 并继续无声运行；单测使用 `nullDevice` |
| R-13 | ENet 使用 UDP，企业/校园网防火墙可能拦截 | 联机失败 | 文档给出端口放行与 `--address 0.0.0.0` 说明；握手失败在 Network 面板显示 Last error |
| R-14 | 示例模块若用 `/MD` 而宿主用 `/MT`，CRT 冲突 | 加载崩溃 | `package.ps1` 预构建模块强制 `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`；文档要求发布构建一致 |

## 18. 后续路线图对应的接口预留

| 能力 | 预留点 | 不做的部分 |
|---|---|---|
| 动画 | `MeshRenderer` 增 `skinnedMesh(AssetId)` + `Animator` 组件（M9） | 骨骼/动画图/编辑器时间轴 |
| 网络 | M9 已实现：`stringra_net` + `INetTransport` + `NetworkRuntime`（ENet 默认，可替换 GameNetworkingSockets） | 客户端预测/回滚、组件级复制、NAT 穿透、TLS、分区分服 |
| 插件系统 | `IEditorPanel` 已是接口；`ComponentTypeDesc` 可按模块注册 | 动态加载 UI 插件、权限 |
| 多窗口 | `IRenderDevice` 的 `ViewportDesc` 已参数化 target | 多 swapchain/多 ImGui context |
| 后端扩展 | `RenderBackend` 枚举 + 工厂 | DX12/Vulkan/GL 实现 |
| 异步资源 | `AssetManager` 方法返回 `Result`，后续可加 `Future<AssetHandle>` | 线程池、依赖图烘焙 |

## 19. M1 落地偏差与验证记录（2026-11-04）

### 19.1 与第 5 节草案的差异（均已记录，方向不变）

| 项 | 草案 | 落地 | 原因 |
|---|---|---|---|
| 窗口所有权 | `Result<unique_ptr<IWindow>>` | `Result<IWindow*>`，平台持有窗口 | 避免平台内部窗口表与调用方双重所有权 |
| `stringra_math` | STATIC 目标 | INTERFACE 头文件库（inline 实现） | 无源文件，减少空库；警告由使用方目标统一施加 |
| 日志格式化 | 未定 | `Log.h` 公开包含 `<spdlog/fmt/fmt.h>`，`stringra_core` PUBLIC 链接 spdlog | 类型安全的 `{}` 格式化；登记为 NFR-06 第三方头例外（仅此一处） |
| 动态库 | `IDynamicLibrary` 抽象 | `SDL_LoadObject/SDL_LoadFunction/SDL_UnloadObject` 实现；`FindSymbol` 返回 `void*` | 避免在公共头暴露 SDL 类型；函数指针经等宽 union 转 `void*`（Windows/Linux 成立） |
| 可执行目录 | 未定 | `stringra::GetExecutableDirectory()`（`SDL_GetBasePath`） | 日志目录解析需要在 `CreatePlatform` 之前可用 |
| 平台开关 | 无 | `STRINGRA_ENABLE_PLATFORM`（Windows 默认 ON，其他平台默认 OFF） | 支持无 SDL3 环境构建 core/math + 测试（跨平台预留与本地校验） |
| 构建入口 | "CMake + Ninja" | Ninja 预设 + `tools/build.ps1` 自动导入 `VsDevCmd.bat` | 裸跑 `cmake --preset` 需 Developer PowerShell，脚本消除该门槛 |
| 日志文件名 | `editor-YYYYMMDD-HHMMSS.log` | `<baseName>-YYYYMMDD-HHMMSS.log` + 旋转（10MB×3） | 与模块/进程共用实现；baseName 由应用传入 |

### 19.2 已完成的验证（Linux 沙箱，非 Windows）

- 工具链：CMake 3.28.3、Ninja、g++ 13.3（`-Wall -Wextra -Wpedantic -Wshadow -Werror`）。
- `STRINGRA_ENABLE_PLATFORM=OFF`：`stringra_core` + `stringra_math` 构建通过；Catch2 用例 **22/22** 通过（含路径沙箱、ID 往返、FrameClock 钳制、Transform 分解、射线/OBB、视锥剔除、日志落盘）。
- `STRINGRA_ENABLE_PLATFORM=ON` + `STRINGRA_SDL3_FETCHCONTENT=ON`（SDL3 `release-3.2.0`，headless 构建）：`stringra_platform` 与 `sandbox` 编译链接通过。
- `sandbox --frames 40`（`SDL_VIDEODRIVER=offscreen`）退出码 0，日志写入 `bin/Logs/`。
- **未验证**：MSVC/Windows 上的 AC-01/02/03（vcpkg 三元组、Ninja + 环境导入、真实窗口/DPI/IME）。由使用者在 Windows 执行并回传结果。

### 19.3 新增 TODO（不属于 M1 范围）

- 文件对话框（M4）、外部进程与 stdout 捕获（M7）尚未实现 `IFileDialog` / `IProcess`。
- 输入轴（gamepad）与 IME 候选框精确定位（M4 用 ImGui 时设置 `SDL_SetTextInputArea`）。
- `IDynamicLibrary::FindSymbol` 的函数指针转换需在 MSVC 上确认（理论上等宽；M7 加载首模块时验证）。

## 20. M9 网络层与 M10 发布工程（实现增补）

### 20.1 网络分层与依赖方向

```
apps/editor ─┐
apps/player ─┼─> stringra_editor_core ─> stringra_net ─> stringra_scene / stringra_core
apps/server ─┘                       └─> enet（仅 ENetTransport.cpp 包含）
```

- `stringra_net` 公共头不暴露 ENet 类型；替换传输只需实现 `INetTransport` 并改 `CreateENetTransport()` 调用点。
- 所有网络推进在**主线程**：`NetworkRuntime::Tick()` → `INetTransport::Poll()` →
  连接/断开/收包事件 → 握手、心跳、快照、自定义消息队列；无独立网络线程。
- 逻辑模块通过 `StringraHostApi` 的 `netSend/netReceive/netIsConnected/netIsServer` 访问网络，
  跨 ABI 仅使用整数与 POD 字节；ABI 版本保持 1（只在结构末尾追加函数指针）。
- 热重载：`NetworkRuntime` 生命周期由宿主（EditorApp/Player main）持有，模块卸载不关闭连接；
  模块重载后重新注册回调即可继续收发。
- 复制模型：服务端权威、客户端只读；快照仅含 Transform，客户端缺失 UUID 自动创建实体，
  服务端发送 `EntityDestroy` 删除；服务端不接收客户端 Transform 回写。
- 时间：心跳 500ms、超时 4000ms、重连 1000ms、快照 50ms；超时判断使用饱和比较，
  避免无符号时间差下溢导致误判。

### 20.2 发布工程

| 项 | 决策 |
|---|---|
| Release CRT | `/MT`（`STRINGRA_STATIC_CRT=ON`），与 `x64-windows-static` 匹配，无 VC redist 依赖 |
| Debug CRT | `/MDd` + `x64-windows-static-md`，仅用于开发，不进发布包 |
| 第三方 | vcpkg 静态 triplet + FetchContent 静态目标；ENet/GLM/entt/json 等全静态 |
| 内置资源 | 着色器 `EmbeddedShaders.h`；图标/版本资源 `assets/icon/stringra.rc` 编入 exe |
| 数据目录 | 默认 `%LOCALAPPDATA%\Stringra`（配置/布局/日志/最近项目）；`--portable` → exe 旁 `StringraData` |
| 主产物 | `dist/stringra-mvp-<ver>-portable.zip` + `SHA256SUMS.txt` |
| 可选产物 | `-Symbols` PDB zip；`-Installer` Inno Setup `setup.exe` |
| 许可证 | `licenses/<name>/LICENSE.txt`，含 ENet；`THIRD_PARTY_NOTICES.md` 同步 |
| CI | `.github/workflows/release.yml` 由 `v*` tag 触发：构建 → ctest → 打包 → 校验和 → GitHub Release |

发布包安装布局：

```
stringra-mvp-<ver>/
  stringra_editor.exe  stringra_player.exe  stringra_server.exe  stringra.png
  README.md  THIRD_PARTY_NOTICES.md  ENGINE_MANUAL.md
  licenses/
  samples/hello_scene/  samples/minimal/
```

干净机验证与故障排查见《引擎使用说明》第 13 章与第 10.9 节。
