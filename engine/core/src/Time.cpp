#include "stringra/core/Time.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace stringra {

FrameClock::FrameClock() = default;

void FrameClock::Tick() {
    using Clock = std::chrono::steady_clock;
    const double nowSeconds =
        std::chrono::duration<double>(Clock::now().time_since_epoch()).count();

    double delta = 0.0;
    if (lastSeconds_ >= 0.0) {
        delta = nowSeconds - lastSeconds_;
    }
    lastSeconds_ = nowSeconds;

    Accumulate(delta);
}

void FrameClock::TickForTest(double deltaSeconds) {
    Accumulate(deltaSeconds);
}

void FrameClock::Accumulate(double deltaSeconds) {
    const double clamped = std::clamp(deltaSeconds, 0.0, static_cast<double>(kMaxDeltaSeconds));

    stats_.deltaSeconds = static_cast<float>(clamped);
    stats_.totalSeconds += clamped;
    ++stats_.frameIndex;

    const float frameMs = static_cast<float>(clamped * 1000.0);
    samples_[sampleCursor_] = frameMs;
    sampleCursor_ = (sampleCursor_ + 1) % kSampleWindow;
    if (sampleCount_ < kSampleWindow) {
        ++sampleCount_;
    }

    // 一阶低通，避免 FPS 数字跳动；首帧的平均值从 0 开始收敛。
    averageFrameMs_ = averageFrameMs_ + (frameMs - averageFrameMs_) * 0.1f;
    stats_.smoothedFps = averageFrameMs_ > 0.0f ? 1000.0f / averageFrameMs_ : 0.0f;

    if (sampleCount_ > 0) {
        std::array<float, kSampleWindow> sorted = samples_;
        std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sampleCount_));
        const std::size_t index = static_cast<std::size_t>(
            std::ceil(0.95 * static_cast<double>(sampleCount_))) - 1;
        stats_.frameTimeP95Ms = sorted[std::min(index, sampleCount_ - 1)];
    }
}

} // namespace stringra
