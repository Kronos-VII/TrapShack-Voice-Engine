#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace tve {
struct Calibration {
    float floorDb = -58.f;
    float voiceDb = -24.f;
    float quietDb = 0.f;
    float loudDb = 0.f;
    std::array<float, 3> eqDb{};
    bool eqMeasured = false;

    bool guided() const noexcept { return quietDb < 0.f && loudDb < 0.f; }
};

enum class Stage { idle, room, normal, quiet, loud, complete, rejected };
enum class CalibrationIssue { none, clipping, roomNoise, tooQuiet, tooShort, speakSofter };

inline bool isCapturing(Stage stage) noexcept {
    return stage >= Stage::room && stage <= Stage::loud;
}

class CalibrationCapture {
    static constexpr int framesPerSecond = 50;
    static constexpr int settlingFrames = 20;
    static constexpr int lowestDb = -100;

    int frameSize = 960;
    int samples = 0;
    int frames = 0;
    int voicedFrames = 0;
    int loudestRoomFrame = lowestDb;
    bool cleanRoomProfile = false;
    std::array<double, 2> energy{};
    std::array<int, 1 - lowestDb> histogram{};
    std::array<float, 4> analysisAlpha{};
    std::array<std::array<float, 4>, 2> analysisFilter{};
    std::array<std::array<double, 3>, 2> frameBands{};
    std::array<double, 3> roomBands{}, speechBands{};
    int roomBandFrames = 0;
    bool analyzeTone = false;

    void measureTone(const std::array<float, 2>& input) noexcept {
        for (std::size_t ch = 0; ch < input.size(); ++ch) {
            auto& filter = analysisFilter[ch];
            for (std::size_t i = 0; i < filter.size(); ++i)
                filter[i] += analysisAlpha[i] * (input[ch] - filter[i]);

            const std::array<float, 3> bands = {filter[1] - filter[0],
                                               filter[2] - filter[1],
                                               filter[3] - filter[2]};
            for (std::size_t i = 0; i < bands.size(); ++i)
                frameBands[ch][i] += bands[i] * bands[i];
        }
    }

    void finishTone() noexcept {
        if (!analyzeTone || roomBandFrames == 0 || voicedFrames == 0) return;

        std::array<float, 3> voice{}, noise{};
        for (std::size_t i = 0; i < voice.size(); ++i) {
            noise[i] = static_cast<float>(roomBands[i] / roomBandFrames);
            const float measured = static_cast<float>(speechBands[i] / voicedFrames);
            voice[i] = std::max(1.e-10f, measured - (cleanRoomProfile ? noise[i] : 0.f));
        }
        if (voice[1] < 1.e-6f) return;

        // Use broad, restrained corrections. Band balance varies naturally
        // between speakers, so treat these reference tilts as a starting point.
        const float body = 10.f * std::log10(voice[0] / voice[1]);
        const float air = 10.f * std::log10(voice[2] / voice[1]);
        const bool bodyConfidence = cleanRoomProfile && voice[0] > 6.f * noise[0] && body > -22.f;
        const bool airConfidence = cleanRoomProfile && voice[2] > 8.f * noise[2] && air > -27.f;
        const float surround = 10.f * std::log10((3.16f * voice[0] + 20.f * voice[2]) / (2.f * voice[1]));
        result.eqDb = {
            std::clamp((-5.f - body) * 0.30f, -3.f, bodyConfidence ? 1.5f : 0.f),
            std::clamp((surround + 3.f) * 0.25f, -1.5f, 0.f),
            std::clamp((-13.f - air) * 0.28f, -3.f, airConfidence ? 2.f : 0.f)
        };
        result.eqMeasured = true;
    }

    int percentile(float fraction) const noexcept {
        const int rank = std::max(1, static_cast<int>(std::ceil(fraction * voicedFrames)));
        int seen = 0;
        for (std::size_t i = 0; i < histogram.size(); ++i) {
            seen += histogram[i];
            if (seen >= rank) return lowestDb + static_cast<int>(i);
        }
        return lowestDb;
    }

    int durationFrames() const noexcept {
        return (stage == Stage::normal ? 4 : 3) * framesPerSecond;
    }

    void advance(Stage next) noexcept {
        stage = next;
        samples = frames = voicedFrames = 0;
        energy.fill(0.);
        frameBands = {};
        analysisFilter = {};
        histogram.fill(0);
    }

    void finishStage() noexcept {
        const int middle = percentile(0.50f);
        switch (stage) {
            case Stage::room: {
                const int floor = percentile(0.35f);
                if (floor > -32 || percentile(0.70f) - floor > 6) {
                    reject(CalibrationIssue::roomNoise);
                    return;
                }
                // A brief interruption may leave a usable floor without
                // leaving a representative average spectrum.
                cleanRoomProfile = percentile(0.90f) - floor <= 6 && loudestRoomFrame - floor <= 14;
                result.floorDb = static_cast<float>(std::max(-90, floor));
                advance(Stage::normal);
                return;
            }
            case Stage::normal:
                if (middle < -47) {
                    reject(voicedFrames < 8 ? CalibrationIssue::tooShort : CalibrationIssue::tooQuiet);
                    return;
                }
                if (voicedFrames < 45) {
                    reject(CalibrationIssue::tooShort);
                    return;
                }
                result.voiceDb = static_cast<float>(std::min(-8, middle));
                finishTone();
                advance(Stage::quiet);
                return;
            case Stage::quiet:
                if (voicedFrames < 30) {
                    reject(voicedFrames < 8 ? CalibrationIssue::tooQuiet : CalibrationIssue::tooShort);
                    return;
                }
                if (middle > result.voiceDb + 3.f) {
                    reject(CalibrationIssue::speakSofter);
                    return;
                }
                result.quietDb = std::min(result.voiceDb, static_cast<float>(middle));
                advance(Stage::loud);
                return;
            case Stage::loud:
                if (voicedFrames < 25) {
                    reject(CalibrationIssue::tooShort);
                    return;
                }
                // A mic with hardware compression may report the same level in both steps.
                result.loudDb = std::clamp(static_cast<float>(percentile(0.80f)), result.voiceDb, -3.f);
                stage = Stage::complete;
                return;
            default:
                return;
        }
    }

    void reject(CalibrationIssue reason) noexcept {
        issue = reason;
        stage = Stage::rejected;
    }

public:
    Stage stage = Stage::idle;
    CalibrationIssue issue = CalibrationIssue::none;
    Calibration result{};

    void start(double sampleRate) noexcept {
        frameSize = static_cast<int>(std::lround(sampleRate / framesPerSecond));
        loudestRoomFrame = lowestDb;
        cleanRoomProfile = false;
        analyzeTone = sampleRate >= 16000.;
        constexpr std::array<float, 4> bands{85.f, 240.f, 2200.f, 6200.f};
        for (std::size_t i = 0; i < bands.size(); ++i)
            analysisAlpha[i] = 1.f - std::exp(-6.283185307f * bands[i] / static_cast<float>(sampleRate));
        roomBands.fill(0.);
        speechBands.fill(0.);
        roomBandFrames = 0;
        result = {};
        issue = CalibrationIssue::none;
        advance(Stage::room);
    }

    bool canUseRoomSpectrum() const noexcept { return cleanRoomProfile; }

    bool roomReady() const noexcept { return stage == Stage::room && frames >= settlingFrames; }

    float progress() const noexcept {
        return static_cast<float>(frames) / static_cast<float>(durationFrames());
    }

    // Result changes only on a frame boundary or a clipped sample.
    bool observe(const std::array<float, 2>& input, float peak) noexcept {
        if (peak >= 0.999f) {
            reject(CalibrationIssue::clipping);
            return true;
        }

        const bool measuringTone = analyzeTone && (stage == Stage::room || stage == Stage::normal);
        if (measuringTone) measureTone(input);

        energy[0] += input[0] * input[0];
        energy[1] += input[1] * input[1];
        if (++samples < frameSize) return false;

        const std::size_t dominant = energy[1] > energy[0] ? 1u : 0u;
        const float power = static_cast<float>(energy[dominant] / frameSize);
        const int level = std::clamp(static_cast<int>(std::lround(10.f * std::log10(std::max(1.e-10f, power)))), lowestDb, 0);
        energy.fill(0.);
        samples = 0;
        if (frames >= settlingFrames) {
            // Read the stronger channel so a silent second input doesn't skew the reference.
            const float margin = stage == Stage::normal ? 10.f : 6.f;
            const float minimum = stage == Stage::quiet ? -69.f : -56.f;
            if (stage == Stage::room || level >= std::max(minimum, result.floorDb + margin)) {
                ++histogram[static_cast<std::size_t>(level - lowestDb)];
                ++voicedFrames;
                if (measuringTone) {
                    auto& totals = stage == Stage::room ? roomBands : speechBands;
                    for (std::size_t i = 0; i < totals.size(); ++i)
                        totals[i] += frameBands[dominant][i] / frameSize;
                    if (stage == Stage::room) ++roomBandFrames;
                }
            }
            if (stage == Stage::room) loudestRoomFrame = std::max(loudestRoomFrame, level);
        }

        frameBands = {};
        if (++frames == durationFrames()) finishStage();
        return true;
    }
};
}
