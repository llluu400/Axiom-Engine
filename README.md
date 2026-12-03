# 弦界引擎 Stringra

> 曾用名 Axiom Engine；2026-12 起统一为「弦界引擎（Stringra）」，代码前缀 `stringra`。

通用 3D 游戏引擎与可视化编辑器的 MVP 实现。当前阶段：**M9 网络层 + M10 发布工程化**。

## 当前可用内容（M10）

- **渲染**：D3D11（FL11_0）后端、Blinn-Phong 材质、内置网格与着色器、纹理、方向光 + 最多 8 个点光、WARP 降级
- **场景**：entt ECS、层级、`.sgrscene.json` 序列化、场景往返
- **资源**：`.meta` 旁车、AssetId、PNG/OBJ/GLTF/`.sgrmat`/WAV 导入、缺失资源洋红占位
- **编辑器**（`stringra_editor.exe`）：Docking 布局、Hierarchy/Inspector/Viewport/Asset Browser/Console/Stats/Network 面板、Gizmo、命令栈撤销/重做、PIE
- **运行时**：Jolt 物理（固定步长 1/60 + 插值 + 调试线）、miniaudio 3D 音频、C ABI 逻辑模块与热重载
- **网络（M9）**：ENet + `INetTransport` 抽象、握手/心跳/超时/重连、协议版本校验、权威 Transform 复制、延迟/丢包模拟、Network 面板、`stringra_server.exe`
- **Player**（`stringra_player.exe`）：加载项目/场景直接运行；支持 `--net-host`/`--net-connect` 与 `--portable`
- **示例**：`samples/hello_scene`（地面、动态球堆、贴图模型、音频、示例逻辑模块）、`samples/minimal`
- **发布（M10）**：Release `/MT` + `x64-windows-static`，不依赖 VC runtime；portable zip 为主产物，可选符号包与 Inno Setup 安装器，附 `SHA256SUMS.txt` 与 `licenses/`
- Catch2 单元/集成测试、GitHub Actions Windows CI 与 tag Release

## 环境要求

- Windows 10 22H2+ / Windows 11 x64
- Visual Studio 2022 17.8+（工作负载“使用 C++ 的桌面开发”，含 Windows SDK）
- CMake 3.28+、Ninja、Git、vcpkg（首次运行引导脚本会自动拉取）
- 网络可访问 GitHub（首次构建需要下载依赖）

## 快速开始

```powershell
# 1) 引导：检查工具链、准备 vcpkg、写入 VCPKG_ROOT
powershell -ExecutionPolicy Bypass -File tools\bootstrap.ps1

# 2) 构建（脚本会自动导入 MSVC 环境，Ninja 必需）
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Preset windows-x64-debug

# 3) 启动编辑器并打开示例项目
out\build\windows-x64-debug\bin\stringra_editor.exe --project samples\hello_scene\hello_scene.sgrproj

# 4) 直接运行示例（Player，ESC 退出；--frames 200 用于冒烟）
out\build\windows-x64-debug\bin\stringra_player.exe --project samples\hello_scene\hello_scene.sgrproj --frames 200

# 5) 测试
powershell -ExecutionPolicy Bypass -File tools\test.ps1 -Preset windows-x64-debug
```

打包（AC-28）：

```powershell
pwsh tools\package.ps1 -Preset windows-x64-release
# 产物：dist/stringra-mvp-0.1.0-portable.zip + dist/SHA256SUMS.txt

# 可选：符号包 + Inno Setup 安装器（需安装 Inno Setup 6）
pwsh tools\package.ps1 -SkipBuild -Symbols -Installer
```

联机（1 服务器 + 2 客户端）：

```powershell
# 终端 A：无窗口权威服务器
out\build\windows-x64-release\bin\stringra_server.exe --scene samples\hello_scene\scenes\main.sgrscene.json --port 7777

# 终端 B / C：两个客户端
out\build\windows-x64-release\bin\stringra_player.exe --project samples\hello_scene\hello_scene.sgrproj --net-connect 127.0.0.1:7777
```

也可在编辑器 Play 后通过 Network 面板 Host/Join；详见《引擎使用说明》第 12 章（网络）与第 13 章（发布与安装）。

若不使用脚本，必须在 **x64 Native Tools / Developer PowerShell** 中执行：

```powershell
cmake --preset windows-x64-debug
cmake --build --preset windows-x64-debug
ctest --preset windows-x64-debug --output-on-failure
```

## 已知限制（M10）

- 仅 Windows 平台层实现；Linux 构建仅用于双配置交叉校验（无 D3D11 编辑器/Player）。
- 无动画、DX12/Vulkan 后端、多视口、Prefab、材质节点编辑器；单线程主循环。
- 逻辑模块跨边界仅 C POD；热重载会重建实例并丢失实例内状态。
- 网络仅权威服务器 Transform 复制：无客户端预测/回滚、组件级复制、NAT 穿透、TLS、反作弊。
- 详细清单见《引擎使用说明》第 11.1 节。

## 文档

- 需求与边界：[docs/01-requirements.md](docs/01-requirements.md)
- 架构与接口：[docs/02-architecture.md](docs/02-architecture.md)
- 依赖决策：[docs/03-dependencies.md](docs/03-dependencies.md)
- 验收清单：[docs/04-acceptance.md](docs/04-acceptance.md)
- 使用说明：[docs/ENGINE_MANUAL.md](docs/ENGINE_MANUAL.md)
