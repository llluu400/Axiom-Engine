#include "ax/core/FrameArena.h"
#include "ax/core/Log.h"
#include "ax/core/Path.h"
#include "ax/core/Result.h"
#include "ax/core/Time.h"
#include "ax/core/Uuid.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;

TEST_CASE("Result 成功路径", "[core][result]") {
    ax::Result<int> value(42);
    REQUIRE(value.ok());
    REQUIRE(value.value() == 42);
}

TEST_CASE("Result 失败路径携带错误码与消息", "[core][result]") {
    ax::Result<int> value(ax::MakeError(ax::ErrorCode::NotFound, "missing", "a.txt"));
    REQUIRE_FALSE(value.ok());
    REQUIRE(value.error().code == ax::ErrorCode::NotFound);
    REQUIRE(value.error().message == "missing");
    REQUIRE(value.error().context == "a.txt");
    REQUIRE(ax::ToString(ax::ErrorCode::NotFound) == "NotFound");
}

TEST_CASE("Result<void> 默认成功", "[core][result]") {
    ax::Result<void> success;
    REQUIRE(success.ok());

    ax::Result<void> failure(ax::MakeError(ax::ErrorCode::IoError, "disk"));
    REQUIRE_FALSE(failure.ok());
    REQUIRE(failure.error().code == ax::ErrorCode::IoError);
}

TEST_CASE("ID 的十六进制序列化往返", "[core][uuid]") {
    const std::uint64_t id = 0x00000000000000A1u;
    const std::string hex = ax::ToHexId(id);
    REQUIRE(hex == "0x00000000000000a1");

    auto parsed = ax::ParseHexId(hex);
    REQUIRE(parsed.ok());
    REQUIRE(parsed.value() == id);

    auto parsedPlain = ax::ParseHexId("00000000000000a1");
    REQUIRE(parsedPlain.ok());
    REQUIRE(parsedPlain.value() == id);
}

TEST_CASE("ID 解析拒绝非法输入", "[core][uuid]") {
    REQUIRE_FALSE(ax::ParseHexId("").ok());
    REQUIRE_FALSE(ax::ParseHexId("0x").ok());
    REQUIRE_FALSE(ax::ParseHexId("0xzz").ok());
    REQUIRE_FALSE(ax::ParseHexId("0x1234567890abcdef0").ok()); // 17 位
}

TEST_CASE("生成的实体 ID 非零且唯一", "[core][uuid]") {
    std::set<ax::EntityId> ids;
    for (int i = 0; i < 10000; ++i) {
        const ax::EntityId id = ax::GenerateEntityId();
        REQUIRE(id != ax::kInvalidEntityId);
        ids.insert(id);
    }
    REQUIRE(ids.size() == 10000u);
}

TEST_CASE("路径归一化与查询", "[core][path]") {
    REQUIRE(ax::NormalizePath("assets\\textures\\..\\ui\\a.png") == "assets/ui/a.png");
    REQUIRE(ax::NormalizePath("assets//ui/") == "assets/ui");
    REQUIRE(ax::NormalizePath("") == "");

    REQUIRE(ax::IsAbsolutePath("/usr/lib"));
    REQUIRE(ax::IsAbsolutePath("C:/project"));
    REQUIRE_FALSE(ax::IsAbsolutePath("assets/textures"));

    REQUIRE(ax::GetExtensionLower("Textures/WOOD.PNG") == ".png");
    REQUIRE(ax::GetFileStem("scenes/main.axscene") == "main");
    REQUIRE(ax::GetFileName("scenes/main.axscene") == "main.axscene");
    REQUIRE(ax::GetParentPath("scenes/main.axscene") == "scenes");
    REQUIRE(ax::JoinPath("C:/project", "assets/wood.png") == "C:/project/assets/wood.png");
}

TEST_CASE("项目相对路径解析拒绝越界与绝对路径", "[core][path]") {
    auto inside = ax::ResolveProjectPath("C:/project", "assets/textures/wood.png");
    REQUIRE(inside.ok());
    REQUIRE(inside.value() == "C:/project/assets/textures/wood.png");

    REQUIRE_FALSE(ax::ResolveProjectPath("C:/project", "../outside.txt").ok());
    REQUIRE_FALSE(ax::ResolveProjectPath("C:/project", "assets/../../outside.txt").ok());
    REQUIRE_FALSE(ax::ResolveProjectPath("C:/project", "C:/windows/system32").ok());
    REQUIRE_FALSE(ax::ResolveProjectPath("C:/project", "").ok());
}

TEST_CASE("绝对路径转换为项目相对路径", "[core][path]") {
    auto relative = ax::ToProjectRelativePath("C:/project", "C:/project/assets/a.png");
    REQUIRE(relative.ok());
    REQUIRE(relative.value() == "assets/a.png");

    REQUIRE_FALSE(ax::ToProjectRelativePath("C:/project", "D:/other/a.png").ok());
    REQUIRE(ax::IsPathInside("C:/project", "C:/project/assets/a.png"));
    REQUIRE_FALSE(ax::IsPathInside("C:/project", "C:/project2/assets/a.png"));
}

TEST_CASE("FrameArena 对齐、耗尽与重置", "[core][arena]") {
    ax::FrameArena arena(256);

    void* first = arena.Allocate(1, 16);
    REQUIRE(first != nullptr);
    REQUIRE(reinterpret_cast<std::uintptr_t>(first) % 16 == 0);

    void* second = arena.Allocate(32, 8);
    REQUIRE(second != nullptr);
    REQUIRE(reinterpret_cast<std::uintptr_t>(second) % 8 == 0);

    REQUIRE(arena.Used() <= arena.Capacity());

    // 请求超过剩余容量应返回 nullptr，而不是破坏已有数据。
    void* tooLarge = arena.Allocate(1024, 8);
    REQUIRE(tooLarge == nullptr);

    arena.Reset();
    REQUIRE(arena.Used() == 0u);
    void* afterReset = arena.Allocate(64, 16);
    REQUIRE(afterReset == first);
}

TEST_CASE("FrameClock 累计时间与 delta 钳制", "[core][time]") {
    ax::FrameClock clock;

    for (int i = 0; i < 60; ++i) {
        clock.TickForTest(1.0 / 60.0);
    }

    const ax::FrameTimeStats stats = clock.Stats();
    REQUIRE(stats.frameIndex == 60u);
    REQUIRE_THAT(stats.totalSeconds, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(static_cast<double>(stats.deltaSeconds), WithinAbs(1.0 / 60.0, 1e-5));
    REQUIRE(stats.smoothedFps > 30.0f);
    REQUIRE(stats.frameTimeP95Ms > 0.0f);
}

TEST_CASE("FrameClock 将超大 delta 钳制到上限", "[core][time]") {
    ax::FrameClock clock;
    clock.TickForTest(0.5);
    REQUIRE_THAT(static_cast<double>(clock.Stats().deltaSeconds),
                 WithinAbs(static_cast<double>(ax::FrameClock::kMaxDeltaSeconds), 1e-6));
    REQUIRE(clock.Stats().frameIndex == 1u);
}

TEST_CASE("日志初始化写入文件并可关闭", "[core][log]") {
    const auto tempDirectory =
        std::filesystem::temp_directory_path() / "axiom_core_log_test";
    std::filesystem::remove_all(tempDirectory);

    ax::LogConfig config;
    config.level = ax::LogLevel::Debug;
    config.directory = tempDirectory.generic_string();
    config.baseName = "test";
    config.toFile = true;
    config.toDebugger = false;
    config.toStdout = false;

    ax::Log::Initialize(config);
    REQUIRE(ax::Log::IsInitialized());
    REQUIRE_FALSE(ax::Log::GetLogFilePath().empty());
    const std::string logFilePath(ax::Log::GetLogFilePath());
    REQUIRE(std::filesystem::exists(logFilePath));

    AX_LOG_INFO("core", "log test message {}", 7);
    AX_LOG_DEBUG("core", "debug message");
    ax::Log::Flush();

    ax::Log::SetLevel(ax::LogLevel::Warn);
    REQUIRE(ax::Log::GetLevel() == ax::LogLevel::Warn);

    ax::Log::Shutdown();
    REQUIRE_FALSE(ax::Log::IsInitialized());
    REQUIRE(std::filesystem::exists(logFilePath));

    std::filesystem::remove_all(tempDirectory);
}
