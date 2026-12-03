#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace stringra {

struct FrameTimeStats {
    double totalSeconds = 0.0;
    float deltaSeconds = 0.0f;
    std::uint64_t frameIndex = 0;
    float smoothedFps = 0.0f;
    float frameTimeP95Ms = 0.0f;
};

class FrameClock {
public:
    static constexpr float kMaxDeltaSeconds = 0.1f;
    static constexpr std::size_t kSampleWindow = 120;

    FrameClock();

    // 使用单调时钟推进一帧（引擎主循环使用）。
    void Tick();

    // 确定性推进一帧（测试使用；仍会钳制 delta 上限）。
    void TickForTest(double deltaSeconds);

    [[nodiscard]] const FrameTimeStats& Stats() const noexcept { return stats_; }

private:
    void Accumulate(double deltaSeconds);

    FrameTimeStats stats_{};
    double lastSeconds_ = -1.0;
    std::array<float, kSampleWindow> samples_{};
    std::size_t sampleCount_ = 0;
    std::size_t sampleCursor_ = 0;
    float averageFrameMs_ = 0.0f;
};

} // namespace stringra
