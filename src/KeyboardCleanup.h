#pragma once
#include <array>
#include <cstddef>
#include <memory>
#include <vector>

struct DenoiseState;

namespace tve {

// Decides, once per 10 ms frame, whether the frame about to be played belongs
// to speech. Level alone cannot do this: a keystroke has as much voice-band
// energy as a soft word. Opening needs all of
//   1. accumulated speech evidence from the RNNoise speech probability,
//   2. an audible, not bass-dominated, voice band left after denoising, and
//   3. a voice band that mostly survived denoising. Rapid, dull keys can fool
//      the probability while the denoiser still removes 25 dB or more of them.
// A phone on speaker or someone across the room is speech too, so the gate also
// learns how loud the user is at this mic and ignores voices well below that.
class SpeechGate {
public:
    struct Config {
        float evidence=5.f;         // log-odds needed while a conversation is under way
        float idleEvidence=7.5f;    // and after a longer silence, when typing is likelier
        float levelDb=-60.f;        // denoised 250-4000 Hz level that counts as audible
        int holdFrames=16;
        float bodyDropDb=8.f;       // much thinner than the user means a small loudspeaker
        float thinRangeDb=1.f;
        float echoDb=8.f;           // extra loss to the denoiser allowed at the user's level
        float rangeDb=0.f;          // how far below the user's voice still opens; 0 ignores it
    };
    static constexpr float unknown=-200.f;
    void reset() noexcept;          // keeps the learned voice
    // The user's voice level in the denoised voice band, or unknown.
    void setVoice(float db,float lowEnd=unknown) noexcept {voice=db;body=lowEnd;learned=db>unknown?settled:0;}
    float voiceDb() const noexcept {return voice;}
    float bodyDb() const noexcept {return body;}
    float syllableDb() const noexcept {return syllable;}
    struct Frame {float probability,voiceDb,bassDb,rawVoiceDb,bodyDb=-120.f;};
    bool update(const Frame&,const Config&) noexcept;
private:
    static constexpr int settled=300;   // 3 s of speech
    void learn(float probability) noexcept;
    float evidence=0.f;
    float syllable=unknown;             // peak level over roughly the last syllable
    float voice=unknown;
    float bodyPower=0.f, voicePower=0.f; // averaged over about 300 ms of speech
    int bodyFrames=0;
    float body=unknown;                  // the user's usual low end against the voice band
    int hold=0, audible=0, idle=0, spoken=0, near=0, learned=0;
};

// RNNoise v0.2 behind a fixed, sample-exact delay at any host rate.
// prepare() allocates. reset() and process() never allocate, lock or do I/O.
class KeyboardCleanup {
public:
    static constexpr int frameSize=480;
    static constexpr int maxDelay=8192;
    // 10 ms framing plus RNNoise's 10 ms overlap and 10 ms lookahead.
    static constexpr int modelDelay=3*frameSize;
    // 2 ms so the gate has faded in before the first speech frame plays.
    static constexpr int fadeLead=96;

    KeyboardCleanup();
    ~KeyboardCleanup();
    void prepare(double sampleRate,int channels);
    void reset() noexcept;
    int latency() const noexcept {return delay;}
    void setGate(const SpeechGate::Config& c) noexcept {gateConfig=c;}
    // One sample per channel in, the denoised sample from latency() earlier out.
    void process(const std::array<float,2>& in,std::array<float,2>& out) noexcept;
    void setVoice(float db,float lowEnd=SpeechGate::unknown) noexcept {gate.setVoice(db,lowEnd);}
    const SpeechGate& speech() const noexcept {return gate;}
    bool speechOpen() const noexcept {return open;}
    float speechProbability() const noexcept {return probability;}
    float reductionDb() const noexcept {return reduction;}

private:
    struct Deleter {void operator()(DenoiseState*) const noexcept;};
    using State=std::unique_ptr<DenoiseState,Deleter>;
    static constexpr int halfTaps=24;       // at the lower of the two rates
    static constexpr int ringSize=2048;     // 48 kHz output history, power of two
    struct Band {float hp=0,lp=0,bass=0,rawHp=0,rawLp=0;std::array<float,4> body{};};
    struct Channel {
        State state;
        std::array<float,frameSize> in{};
        std::array<float,ringSize> out{};
        std::vector<float> history;         // host-rate input, stored twice for contiguous reads
        std::array<float,2> pendingEnergy{},pendingVoice{};
        Band band;
    };
    // Windowed-sinc rows, one per rational phase.
    struct Bank {std::vector<float> taps; int length=0, phases=1;};
    static void design(Bank&,int phases,int length,double cutoff,double scale);

    void push48(const std::array<float,2>&) noexcept;
    void frame() noexcept;
    void copyState(Channel& to,const Channel& from) noexcept;

    std::array<Channel,2> channel{};
    State pristine;
    std::vector<float> scratch;
    Bank down,up;
    SpeechGate gate;
    SpeechGate::Config gateConfig;
    float probability=0.f, reduction=0.f;
    float hpAlpha=0,lpAlpha=0,bassAlpha=0;
    int channels=1, delay=modelDelay+fadeLead, fill=0, writeRing=0, readRing=0;
    bool direct=true, open=false, linked=true;
    int identicalFrames=0;
    int stepNum=1, stepDen=1;               // host samples per 48 kHz sample
    int historySize=0, historyPos=0;
    int downCountdown=0, downPhase=0, upPhase=0;
};
}
