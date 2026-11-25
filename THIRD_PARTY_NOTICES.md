# 第三方组件声明（THIRD_PARTY_NOTICES）

本项目以静态链接方式使用下列第三方库。分发二进制时请随附本文件与各库的许可证原文（M10 打包会生成 `licenses/` 目录）。

| 组件 | 版本 | 许可证 | 版权/来源 | 用途 |
|---|---|---|---|---|
| SDL3 | 3.2.0 | zlib License | Copyright (c) 1997-2025 Sam Lantinga and contributors — https://github.com/libsdl-org/SDL | 窗口/输入/动态库加载 |
| Dear ImGui | 1.92.9-docking | MIT License | Copyright (c) 2014-2025 Omar Cornut — https://github.com/ocornut/imgui | 编辑器 UI |
| entt | 3.15.0 | MIT License | Copyright (c) 2017-2025 Michele Caini — https://github.com/skypjack/entt | ECS |
| glm | 1.0.1 | MIT License | Copyright (c) 2005-2025 G-Truc Creation — https://github.com/g-truc/glm | 数学库 |
| nlohmann/json | 3.12.0 | MIT License | Copyright (c) 2013-2025 Niels Lohmann — https://github.com/nlohmann/json | 场景/项目序列化 |
| spdlog | 1.15.3 | MIT License | Copyright (c) 2016 Gabi Melman — https://github.com/gabime/spdlog | 日志 |
| fmt（spdlog 内置） | 随 spdlog | MIT License | Copyright (c) 2012-present Victor Zverovich — https://github.com/fmtlib/fmt | 格式化（经 spdlog 使用） |
| Assimp | 5.4.3 | BSD-3-Clause | Copyright (c) 2006-2025 Assimp contributors — https://github.com/assimp/assimp | OBJ/GLTF 导入 |
| Jolt Physics | 5.2.0 | MIT License | Copyright (c) 2021-2025 Jorrit Rouwe — https://github.com/jrouwe/JoltPhysics | 物理 |
| miniaudio | 0.11.26 | Public Domain / MIT-0 | Copyright (c) 2023 David Reid — https://github.com/mackron/miniaudio | 音频后端 |
| stb_image | 2.30 | MIT License / Public Domain | Copyright (c) 2017 Sean Barrett — https://github.com/nothings/stb | 纹理导入 |
| ENet | 1.3.18 | MIT License | Copyright (c) 2002-2020 Lee Salzman — https://github.com/lsalzman/enet | 网络传输（M9） |
| Catch2 | 3.7.1 | BSL-1.0 | Copyright (c) 2010-2025 Catch2 Authors — https://github.com/catchorg/Catch2 | 测试框架（不进入发布产物） |
| vcpkg | 使用时锁定 commit | MIT License | Copyright (c) Microsoft Corporation — https://github.com/microsoft/vcpkg | 构建期依赖管理（不链接） |

说明：

- 本项目不包含 GPL/AGPL/LGPL 类传染性许可代码。
- 许可证原文在 M10 打包时从各依赖源码目录复制到 `licenses/`。
