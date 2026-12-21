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

enum class Stage { idle, listening, complete, rejected };
enum class CalibrationIssue { none, clipping, tooQuiet, tooShort };

inline bool isCapturing(Stage stage) noexcept { return stage == Stage::listening; }

// One step: the user talks normally until enough speech has been heard. The
// speech detector picks the frames, so pauses, clicks and typing are ignored
// and nothing depends on speaking during a fixed slot.
class CalibrationCapture {
public:
    // What the speech detector knows about the current moment.
    struct Heard { float probability = 0.f, syllableDb = -200.f; };

private:
    static constexpr int framesPerSecond = 50;
    static constexpr int neededFrames = 4 * framesPerSecond;
    static constexpr int enoughFrames = 3 * framesPerSecond / 2;
    static constexpr int longestCapture = 30 * framesPerSecond;
    static constexpr int lowestDb = -100;
    static constexpr int quietestVoiceDb = -58;
    // Typical spacing between soft, normal and raised voices on one mic.
    static constexpr float typicalSoftDrop = 14.f;
    static constexpr float typicalLoudRise = 10.f;
    using Histogram = std::array<int, 1 - lowestDb>;

    float framePeak = 0.f, previousFloorDb = -58.f;
    int frameSize = 960, samples = 0, frames = 0;
    int voicedFrames = 0, clippedFrames = 0, roomFrames = 0, sinceSpeech = 0;
    bool cleanRoomProfile = false, analyzeTone = false;
    std::array<double, 2> energy{};
    Histogram speechLevels{}, roomLevels{}, syllables{};
    std::array<float, 4> analysisAlpha{};
    std::array<std::array<float, 4>, 2> analysisFilter{};
    std::array<std::array<double, 3>, 2> frameBands{};
    std::array<double, 3> roomBands{}, speechBands{};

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
        if (!analyzeTone || voicedFrames == 0) return;

        std::array<float, 3> voice{}, noise{};
        for (std::size_t i = 0; i < voice.size(); ++i) {
            noise[i] = cleanRoomProfile ? static_cast<float>(roomBands[i] / roomFrames) : 0.f;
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

    static void count(Histogram& h, float db) noexcept {
        ++h[static_cast<std::size_t>(std::clamp(static_cast<int>(std::lround(db)), lowestDb, 0) - lowestDb)];
    }
    static int percentile(const Histogram& h, float fraction, int from = lowestDb) noexcept {
        int total = 0, seen = 0;
        for (int db = from; db <= 0; ++db) total += h[static_cast<std::size_t>(db - lowestDb)];
        const int rank = std::max(1, static_cast<int>(std::ceil(fraction * static_cast<float>(total))));
        for (int db = from; db <= 0; ++db)
            if ((seen += h[static_cast<std::size_t>(db - lowestDb)]) >= rank) return db;
        return lowestDb;
    }
    // Median of the nearest voice. Quieter talkers in the background are left out.
    static int nearVoice(const Histogram& h) noexcept {
        return percentile(h, 0.5f, std::max(lowestDb, percentile(h, 0.9f) - 12));
    }

    void finish() noexcept {
        if (clippedFrames * 10 > voicedFrames) { reject(CalibrationIssue::clipping); return; }
        const int level = nearVoice(speechLevels);
        if (level < quietestVoiceDb) { reject(CalibrationIssue::tooQuiet); return; }
        result.voiceDb = static_cast<float>(std::min(-8, level));
        // The gaps between words are the room. With too few, keep the last one.
        const int floor = percentile(roomLevels, 0.25f);
        const bool heardRoom = roomFrames >= 15 && floor <= level - 6;
        // A room level close to the voice would be refused when the preset loads.
        result.floorDb = std::clamp(heardRoom ? static_cast<float>(floor)
                                              : std::min(previousFloorDb, result.voiceDb - 6.f), -90.f, -30.f);
        cleanRoomProfile = heardRoom && floor <= level - 15;
        result.quietDb = std::clamp(result.voiceDb - typicalSoftDrop,
                                    std::min(result.voiceDb, std::max(-69.f, result.floorDb + 6.f)), result.voiceDb);
        result.loudDb = std::min(-3.f, result.voiceDb + typicalLoudRise);
        finishTone();
        stage = Stage::complete;
    }

    void reject(CalibrationIssue reason) noexcept {
        issue = reason;
        stage = Stage::rejected;
    }

public:
    Stage stage = Stage::idle;
    CalibrationIssue issue = CalibrationIssue::none;
    Calibration result{};

    void start(double sampleRate, float currentFloorDb = -58.f) noexcept {
        *this = {};
        frameSize = static_cast<int>(std::lround(sampleRate / framesPerSecond));
        previousFloorDb = currentFloorDb;
        analyzeTone = sampleRate >= 16000.;
        constexpr std::array<float, 4> bands{85.f, 240.f, 2200.f, 6200.f};
        for (std::size_t i = 0; i < bands.size(); ++i)
            analysisAlpha[i] = 1.f - std::exp(-6.283185307f * bands[i] / static_cast<float>(sampleRate));
        stage = Stage::listening;
    }

    // The user's level as the gate measures it.
    float gateVoiceDb() const noexcept { return static_cast<float>(nearVoice(syllables)); }
    float progress() const noexcept { return static_cast<float>(voicedFrames) / static_cast<float>(neededFrames); }

    // Update the capture only at frame boundaries.
    bool observe(const std::array<float, 2>& input, float peak, const Heard& heard) noexcept {
        if (stage != Stage::listening) return false;
        framePeak = std::max(framePeak, peak);
        if (analyzeTone) measureTone(input);
        energy[0] += input[0] * input[0];
        energy[1] += input[1] * input[1];
        if (++samples < frameSize) return false;

        // Read the stronger channel so a silent second input doesn't skew the reference.
        const std::size_t dominant = energy[1] > energy[0] ? 1u : 0u;
        const float power = static_cast<float>(energy[dominant] / frameSize);
        const float level = 10.f * std::log10(std::max(1.e-10f, power));
        const bool speaking = heard.probability > 0.8f && heard.syllableDb > lowestDb;
        sinceSpeech = heard.probability > 0.2f ? 0 : sinceSpeech + 1;
        std::array<double, 3>* totals = nullptr;
        if (speaking) {
            ++voicedFrames;
            clippedFrames += framePeak >= 0.999f;
            count(speechLevels, level);
            count(syllables, heard.syllableDb);
            totals = &speechBands;
        } else if (sinceSpeech > 5) {
            ++roomFrames;
            count(roomLevels, level);
            totals = &roomBands;
        }
        if (totals != nullptr)
            for (std::size_t i = 0; i < totals->size(); ++i)
                (*totals)[i] += frameBands[dominant][i] / frameSize;

        framePeak = 0.f;
        energy.fill(0.);
        frameBands = {};
        samples = 0;
        ++frames;
        if (voicedFrames >= neededFrames) finish();
        else if (frames >= longestCapture) {
            if (voicedFrames >= enoughFrames) finish();
            else reject(CalibrationIssue::tooShort);
        }
        return true;
    }
};
}
