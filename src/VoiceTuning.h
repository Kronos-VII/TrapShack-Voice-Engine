#pragma once

#include <array>
#include <algorithm>
#include <cmath>

namespace tve {

// Complementary broad bands sum to the input at unity. Their state is kept
// warm while tuning is active, and changing gains never changes the filters.
class VoiceEQ {
    std::array<float, 2> low{}, mid{};
    std::array<float, 3> desired{}, target{}, gain{};
    float lowAlpha = 0.f;
    float midAlpha = 0.f;
    float smoothing = 0.f;
    bool active = false;
    bool ramping = false;

public:
    void prepare(double sr) noexcept {
        low.fill(0.f);
        mid.fill(0.f);
        desired.fill(0.f);
        target.fill(0.f);
        gain.fill(0.f);
        active = ramping = false;
        lowAlpha = 1.f - std::exp(-6.283185307f * 240.f / static_cast<float>(sr));
        midAlpha = 1.f - std::exp(-6.283185307f * 2400.f / static_cast<float>(sr));
        smoothing = 1.f - std::exp(-1.f / (0.015f * static_cast<float>(sr)));
    }

    void setGains(std::array<float, 3> db, bool immediate) noexcept {
        if (db != desired) {
            desired = db;
            for (std::size_t i = 0; i < db.size(); ++i)
                target[i] = db[i] != 0.f ? std::pow(10.f, db[i] / 20.f) - 1.f : 0.f;
        }
        for (std::size_t i = 0; i < db.size(); ++i) {
            if (immediate || std::abs(gain[i] - target[i]) < 0.0001f) gain[i] = target[i];
        }
        ramping = gain != target;
        const bool wasActive = active;
        active = ramping || target != std::array<float, 3>{};
        if (active && !wasActive) {
            low.fill(0.f);
            mid.fill(0.f);
        }
    }

    bool isActive() const noexcept { return active; }
    bool isRamping() const noexcept { return ramping; }

    void advance() noexcept {
        for (std::size_t i = 0; i < gain.size(); ++i)
            gain[i] += smoothing * (target[i] - gain[i]);
    }

    float process(float x, std::size_t channel) noexcept {
        auto& lo = low[channel];
        auto& mi = mid[channel];
        lo += lowAlpha * (x - lo);
        mi += midAlpha * (x - mi);
        return x + gain[0] * lo + gain[1] * (mi - lo) + gain[2] * (x - mi);
    }
};

class CompressorCurve {
    static constexpr float kneeBottom = 0.707945784f; // -3 dB relative to threshold
    static constexpr float kneeTop = 1.412537545f;    // +3 dB relative to threshold
    static constexpr float kneeWidth = kneeTop - kneeBottom;
    float previousThreshold = 0.f;
    float previousRatio = 0.f;
    float inverseThreshold = 1.f;
    float exponent = 0.f;
    float quadratic = 0.f;
    float cubic = 0.f;

public:
    CompressorCurve() noexcept = default;
    CompressorCurve(float threshold, float ratio) noexcept { setParameters(threshold, ratio); }

    void setParameters(float threshold, float ratio) noexcept {
        if (threshold == previousThreshold && ratio == previousRatio) return;

        previousThreshold = threshold;
        previousRatio = ratio;
        inverseThreshold = 1.f / threshold;
        exponent = 1.f / ratio - 1.f;

        // Interpolate in linear gain with the value and slope of each
        // adjoining segment. The knee then needs no per-sample logs or powers.
        const float endGain = std::pow(kneeTop, exponent);
        const float endSlope = kneeWidth * exponent * endGain / kneeTop;
        const float change = endGain - 1.f;
        quadratic = 3.f * change - endSlope;
        cubic = endSlope - 2.f * change;
    }

    float gain(float peak) const noexcept {
        const float over = peak * inverseThreshold;
        if (exponent == 0.f || over <= kneeBottom) return 1.f;
        if (over >= kneeTop) return std::pow(over, exponent);

        const float t = (over - kneeBottom) / kneeWidth;
        return 1.f + t * t * (quadratic + t * cubic);
    }
};
}
