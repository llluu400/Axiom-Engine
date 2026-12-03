#include "stringra/core/FrameArena.h"
#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/core/Result.h"
#include "stringra/core/Time.h"
#include "stringra/core/Uuid.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;

TEST_CASE("Result 成功路径", "[core][result]") {
    stringra::Result<int> value(42);
    REQUIRE(value.ok());
    REQUIRE(value.value() == 42);
}

TEST_CASE("Result 失败路径携带错误码与消息", "[core][result]") {
    stringra::Result<int> value(stringra::MakeError(stringra::ErrorCode::NotFound, "missing", "a.txt"));
    REQUIRE_FALSE(value.ok());
    REQUIRE(value.error().code == stringra::ErrorCode::NotFound);
    REQUIRE(value.error().message == "missing");
    REQUIRE(value.error().context == "a.txt");
    REQUIRE(stringra::ToString(stringra::ErrorCode::NotFound) == "NotFound");
}

TEST_CASE("Result<void> 默认成功", "[core][result]") {
    stringra::Result<void> success;
    REQUIRE(success.ok());

    stringra::Result<void> failure(stringra::MakeError(stringra::ErrorCode::IoError, "disk"));
    REQUIRE_FALSE(failure.ok());
    REQUIRE(failure.error().code == stringra::ErrorCode::IoError);
}

TEST_CASE("ID 的十六进制序列化往返", "[core][uuid]") {
    const std::uint64_t id = 0x00000000000000A1u;
    const std::string hex = stringra::ToHexId(id);
    REQUIRE(hex == "0x00000000000000a1");

    auto parsed = stringra::ParseHexId(hex);
    REQUIRE(parsed.ok());
    REQUIRE(parsed.value() == id);

    auto parsedPlain = stringra::ParseHexId("00000000000000a1");
    REQUIRE(parsedPlain.ok());
    REQUIRE(parsedPlain.value() == id);
}

TEST_CASE("ID 解析拒绝非法输入", "[core][uuid]") {
    REQUIRE_FALSE(stringra::ParseHexId("").ok());
    REQUIRE_FALSE(stringra::ParseHexId("0x").ok());
    REQUIRE_FALSE(stringra::ParseHexId("0xzz").ok());
    REQUIRE_FALSE(stringra::ParseHexId("0x1234567890abcdef0").ok()); // 17 位
}

TEST_CASE("生成的实体 ID 非零且唯一", "[core][uuid]") {
    std::set<stringra::EntityId> ids;
    for (int i = 0; i < 10000; ++i) {
        const stringra::EntityId id = stringra::GenerateEntityId();
        REQUIRE(id != stringra::kInvalidEntityId);
        ids.insert(id);
    }
    REQUIRE(ids.size() == 10000u);
}

TEST_CASE("路径归一化与查询", "[core][path]") {
    REQUIRE(stringra::NormalizePath("assets\\textures\\..\\ui\\a.png") == "assets/ui/a.png");
    REQUIRE(stringra::NormalizePath("assets//ui/") == "assets/ui");
    REQUIRE(stringra::NormalizePath("") == "");

    REQUIRE(stringra::IsAbsolutePath("/usr/lib"));
    REQUIRE(stringra::IsAbsolutePath("C:/project"));
    REQUIRE_FALSE(stringra::IsAbsolutePath("assets/textures"));

    REQUIRE(stringra::GetExtensionLower("Textures/WOOD.PNG") == ".png");
    REQUIRE(stringra::GetFileStem("scenes/main.sgrscene") == "main");
    REQUIRE(stringra::GetFileName("scenes/main.sgrscene") == "main.sgrscene");
    REQUIRE(stringra::GetParentPath("scenes/main.sgrscene") == "scenes");
    REQUIRE(stringra::JoinPath("C:/project", "assets/wood.png") == "C:/project/assets/wood.png");
}

TEST_CASE("项目相对路径解析拒绝越界与绝对路径", "[core][path]") {
    auto inside = stringra::ResolveProjectPath("C:/project", "assets/textures/wood.png");
    REQUIRE(inside.ok());
    REQUIRE(inside.value() == "C:/project/assets/textures/wood.png");

    REQUIRE_FALSE(stringra::ResolveProjectPath("C:/project", "../outside.txt").ok());
    REQUIRE_FALSE(stringra::ResolveProjectPath("C:/project", "assets/../../outside.txt").ok());
    REQUIRE_FALSE(stringra::ResolveProjectPath("C:/project", "C:/windows/system32").ok());
    REQUIRE_FALSE(stringra::ResolveProjectPath("C:/project", "").ok());
}

TEST_CASE("绝对路径转换为项目相对路径", "[core][path]") {
    auto relative = stringra::ToProjectRelativePath("C:/project", "C:/project/assets/a.png");
    REQUIRE(relative.ok());
    REQUIRE(relative.value() == "assets/a.png");

    REQUIRE_FALSE(stringra::ToProjectRelativePath("C:/project", "D:/other/a.png").ok());
    REQUIRE(stringra::IsPathInside("C:/project", "C:/project/assets/a.png"));
    REQUIRE_FALSE(stringra::IsPathInside("C:/project", "C:/project2/assets/a.png"));
}

TEST_CASE("FrameArena 对齐、耗尽与重置", "[core][arena]") {
    stringra::FrameArena arena(256);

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
    stringra::FrameClock clock;

    for (int i = 0; i < 60; ++i) {
        clock.TickForTest(1.0 / 60.0);
    }

    const stringra::FrameTimeStats stats = clock.Stats();
    REQUIRE(stats.frameIndex == 60u);
    REQUIRE_THAT(stats.totalSeconds, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(static_cast<double>(stats.deltaSeconds), WithinAbs(1.0 / 60.0, 1e-5));
    REQUIRE(stats.smoothedFps > 30.0f);
    REQUIRE(stats.frameTimeP95Ms > 0.0f);
}

TEST_CASE("FrameClock 将超大 delta 钳制到上限", "[core][time]") {
    stringra::FrameClock clock;
    clock.TickForTest(0.5);
    REQUIRE_THAT(static_cast<double>(clock.Stats().deltaSeconds),
                 WithinAbs(static_cast<double>(stringra::FrameClock::kMaxDeltaSeconds), 1e-6));
    REQUIRE(clock.Stats().frameIndex == 1u);
}

TEST_CASE("日志初始化写入文件并可关闭", "[core][log]") {
    const auto tempDirectory =
        std::filesystem::temp_directory_path() / "stringra_core_log_test";
    std::filesystem::remove_all(tempDirectory);

    stringra::LogConfig config;
    config.level = stringra::LogLevel::Debug;
    config.directory = tempDirectory.generic_string();
    config.baseName = "test";
    config.toFile = true;
    config.toDebugger = false;
    config.toStdout = false;

    stringra::Log::Initialize(config);
    REQUIRE(stringra::Log::IsInitialized());
    REQUIRE_FALSE(stringra::Log::GetLogFilePath().empty());
    const std::string logFilePath(stringra::Log::GetLogFilePath());
    REQUIRE(std::filesystem::exists(logFilePath));

    STRINGRA_LOG_INFO("core", "log test message {}", 7);
    STRINGRA_LOG_DEBUG("core", "debug message");
    stringra::Log::Flush();

    stringra::Log::SetLevel(stringra::LogLevel::Warn);
    REQUIRE(stringra::Log::GetLevel() == stringra::LogLevel::Warn);

    stringra::Log::Shutdown();
    REQUIRE_FALSE(stringra::Log::IsInitialized());
    REQUIRE(std::filesystem::exists(logFilePath));

    std::filesystem::remove_all(tempDirectory);
}
