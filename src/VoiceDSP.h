#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <bit>
#include "Calibration.h"
#include "KeyboardCleanup.h"
#include "VoiceTuning.h"

namespace tve {
constexpr float pi = 3.14159265358979323846f;
inline float clamp(float x,float a,float b) noexcept { return std::clamp(x,a,b); }
inline float db(float x) noexcept { return 20.f*std::log10(std::max(1.e-8f,x)); }
inline float amp(float x) noexcept { return std::pow(10.f,x/20.f); }
inline float finite(float x) noexcept {return std::isfinite(x)?clamp(x,-16.f,16.f):0.f;}
inline float coeff(float ms,double sr) noexcept {return std::exp(-1.f/(0.001f*ms*static_cast<float>(sr)));}

struct Settings {
    bool enabled=true, denoise=true, gate=true, tone=true, compressor=true, gain=true, deesser=true;
    float noiseAmount=0.72f, gateAmount=0.75f, warmth=0.f, compression=0.55f, targetDb=-20.f, ceilingDb=-1.f;
    float gateThresholdTrimDb=0.f;
    bool autoEQ=true, autoCompressor=true;
    std::array<float,3> eqDb{};
    float compressorThresholdDb=-20.f, compressorRatio=2.5f;
};
struct Meter {
    std::atomic<float> input{-100}, output{-100}, gateReduction{0}, noiseReduction{0}, compressionReduction{0}, autoGain{0}, cpu{0}, progress{0};
    std::atomic<float> compressorThresholdDb{-21.4f}, compressorRatio{2.65f};
    std::atomic<Stage> stage{Stage::idle};
    std::atomic<float> voiceLevelDb{SpeechGate::unknown}; // learned by the gate
    std::atomic<CalibrationIssue> calibrationIssue{CalibrationIssue::none};
    std::atomic<std::uint64_t> blocks{0};
    std::atomic<std::uint64_t> clippedBlocks{0};
};

struct LearnedVoice {float levelDb=SpeechGate::unknown, lowEndDb=SpeechGate::unknown;};

class Engine {
    KeyboardCleanup cleanup;
    VoiceEQ equalizer;
    CompressorCurve compressorCurve;
    std::array<std::array<float,KeyboardCleanup::maxDelay>,2> dry{};
    std::array<float,2> hpX{},hpY{},presenceLP{},essLP{};
    double sr=48000; int channels=1, delay=KeyboardCleanup::modelDelay+KeyboardCleanup::fadeLead, pos=0;
    float gateGain=1, compGain=1, autoGain=1, deessGain=1, wet=1, limitGain=1;
    float hpA=0,presenceA=0,essA=0,compA=0,compR=0,agcA=0,essAcoef=0,essRcoef=0,wetA=0,limitR=0;
    float gateThreshold=amp(-58)*2.25f, voiceAmp=amp(-24), compThreshold=voiceAmp*1.35f;
    float autoRatioRange=3.f, autoThresholdDb=db(compThreshold);
    // Linear position of the gate fade. The audible gain is its smoothstep, so
    // both ends are click-free and the closed end is exactly zero.
    float gateFade=1.f, gateOpenStep=0.f, gateCloseStep=0.f;
    float original=0.f, originalSmoothing=0.f;     // share of the unprocessed mic in the clean path
    int warmup=0;
    bool cleaning=false;
    float toneMix=0.f, tonePresence=0.f, toneSmoothing=0.f;
    bool firstBlock=true;
    enum class CalibrationCommand { none, start, cancel };
    std::atomic<CalibrationCommand> calibrationCommand{CalibrationCommand::none};

    // Four readings in 0.05 dB steps, three gains in 0.1 dB steps, and two
    // flags fit in a lock-free word. Saved state still uses separate properties.
    static constexpr auto restoreBit=std::uint64_t{1}<<63;
    static constexpr auto eqMeasuredBit=std::uint64_t{1}<<62;
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static constexpr std::uint64_t encodeLevel(float level) noexcept {
        return static_cast<std::uint64_t>(-20.f*level+0.5f);
    }
    static constexpr std::uint64_t encodeEQ(float gain) noexcept {
        return static_cast<std::uint64_t>(10.f*(gain+3.f)+0.5f);
    }
    static constexpr std::uint64_t pack(Calibration c) noexcept {
        return encodeLevel(c.floorDb)|(encodeLevel(c.voiceDb)<<11)
               |(encodeLevel(c.quietDb)<<22)|(encodeLevel(c.loudDb)<<33)
               |(encodeEQ(c.eqDb[0])<<44)|(encodeEQ(c.eqDb[1])<<50)|(encodeEQ(c.eqDb[2])<<56)
               |(c.eqMeasured?eqMeasuredBit:0u);
    }
    static float decodeLevel(std::uint64_t state, int shift) noexcept {
        return -static_cast<float>((state>>shift)&0x7ffu)/20.f;
    }
    static float decodeEQ(std::uint64_t state, int shift) noexcept {
        return static_cast<float>(static_cast<int>((state>>shift)&0x3fu)-30)/10.f;
    }
    static Calibration unpack(std::uint64_t state) noexcept {
        return {decodeLevel(state,0),decodeLevel(state,11),decodeLevel(state,22),decodeLevel(state,33),
                {decodeEQ(state,44),decodeEQ(state,50),decodeEQ(state,56)},(state&eqMeasuredBit)!=0};
    }
    std::atomic<std::uint64_t> calibrationState{pack({})};
    // The gate's idea of the user, handed over as one word: two floats.
    static constexpr std::uint64_t noVoice=~std::uint64_t{0};
    static std::uint64_t packVoice(float level,float lowEnd) noexcept {
        return (std::uint64_t{std::bit_cast<std::uint32_t>(level)}<<32)|std::bit_cast<std::uint32_t>(lowEnd);
    }
    LearnedVoice voiceBefore{};
    std::atomic<std::uint64_t> restoredVoice{noVoice}, knownVoice{packVoice(SpeechGate::unknown,SpeechGate::unknown)};
    Stage stage=Stage::idle;
    CalibrationCapture capture;
    Calibration actual{};

    void applyCalibration(Calibration c) noexcept {
        // Keep the DSP on the same quantized values that are saved/restored.
        actual=unpack(pack(c));
        c=actual;
        const float floorAmp=amp(c.floorDb);
        voiceAmp=amp(c.voiceDb);
        if(c.guided()){
            const float quietAmp=amp(c.quietDb);
            const float roomMargin=std::max(floorAmp*2.25f,quietAmp*0.22f);
            gateThreshold=std::max(floorAmp*1.50f,std::min(quietAmp*0.65f,roomMargin));
            compThreshold=std::clamp(amp(c.loudDb)*0.60f,voiceAmp*1.35f,voiceAmp*2.2f);
            const float spread=clamp((c.loudDb-c.voiceDb)/16.f,0.f,1.f);
            autoRatioRange=1.6f+2.4f*spread;
        } else {
            gateThreshold=std::min(voiceAmp*0.40f,std::max(floorAmp*2.25f,amp(-65)));
            compThreshold=voiceAmp*1.35f;
            autoRatioRange=3.f;
        }
        autoThresholdDb=db(compThreshold);
    }
    // Strength asks for more speech evidence and lets go sooner. It does not
    // raise the level needed, which is what used to cut off soft words.
    SpeechGate::Config gateConfig(float strength,float trimDb) const noexcept {
        const float focus=clamp((strength-0.75f)/0.25f,0.f,1.f);
        const float base=clamp(strength/0.75f,0.f,1.f);
        SpeechGate::Config c;
        c.evidence=2.5f+2.5f*base+3.f*focus;
        c.idleEvidence=2.5f+5.f*base+4.5f*focus;
        c.levelDb=db(gateThreshold)-7.f+2.f*focus+(std::isfinite(trimDb)?clamp(trimDb,-9.f,12.f):0.f);
        c.holdFrames=16-static_cast<int>(5.f*focus);
        // Voices this far below the user's stay out. Trim moves the same limit.
        const float range=strength<0.75f?18.f-7.f*clamp((strength-0.5f)/0.25f,0.f,1.f):11.f-5.f*focus;
        c.rangeDb=strength<0.5f?0.f:std::max(4.f,range-(std::isfinite(trimDb)?clamp(trimDb,-9.f,12.f):0.f));
        // Raising the trim also tightens the limit for phone speakers.
        c.thinRangeDb-=std::isfinite(trimDb)?clamp(trimDb,0.f,12.f):0.f;
        return c;
    }
    void acceptCalibration(Calibration c) noexcept {
        auto expected=pack(actual);
        if(calibrationCommand.load(std::memory_order_relaxed)==CalibrationCommand::none
           &&calibrationState.compare_exchange_strong(expected,pack(c),std::memory_order_relaxed)){
            applyCalibration(c);
            setStage(Stage::complete);
        } else {
            // A state restore requested while processing takes precedence.
            setStage(Stage::idle);
        }
    }
    void setStage(Stage s) noexcept {stage=s;meter.stage.store(s,std::memory_order_release);}
    void calTick(const std::array<float,2>& raw,float peak) noexcept {
        const auto& gate=cleanup.speech();
        if(!capture.observe(raw,peak,{cleanup.speechProbability(),gate.syllableDb()}))return;

        if(capture.stage==Stage::complete) {
            meter.progress.store(1.f,std::memory_order_relaxed);
            cleanup.setVoice(capture.gateVoiceDb(),cleanup.speech().bodyDb());
            acceptCalibration(capture.result);
        } else if(capture.stage==Stage::rejected){
            meter.calibrationIssue.store(capture.issue,std::memory_order_relaxed);
            cleanup.setVoice(voiceBefore.levelDb,voiceBefore.lowEndDb);
            setStage(Stage::rejected);
        } else {
            meter.progress.store(capture.progress(),std::memory_order_relaxed);
            if(capture.stage!=stage)setStage(capture.stage);
        }
    }
public:
    Meter meter{};
    // Allocates for the cleanup stage. Call it off the audio thread.
    void prepare(double sampleRate,int channelCount) {
        sr=std::isfinite(sampleRate)?std::clamp(sampleRate,8000.,192000.):48000.;channels=std::clamp(channelCount,1,2);
        cleanup.prepare(sr,channels);
        equalizer.prepare(sr);
        for(auto& d:dry)d.fill(0);
        delay=cleanup.latency();pos=0;hpX.fill(0);hpY.fill(0);presenceLP.fill(0);essLP.fill(0);
        gateGain=compGain=autoGain=deessGain=wet=limitGain=1;firstBlock=true;
        gateFade=1.f;original=0.f;warmup=0;cleaning=false;
        gateOpenStep=static_cast<float>(1/(0.003*sr));gateCloseStep=static_cast<float>(1/(0.012*sr));
        originalSmoothing=1.f-coeff(8.f,sr);
        toneMix=tonePresence=0.f;
        toneSmoothing=1.f-coeff(12.f,sr);
        hpA=std::exp(-2.f*pi*75.f/static_cast<float>(sr));presenceA=std::exp(-2.f*pi*1600.f/static_cast<float>(sr));essA=std::exp(-2.f*pi*5500.f/static_cast<float>(sr));
        compA=coeff(5,sr);compR=coeff(95,sr);agcA=coeff(1200,sr);
        essAcoef=coeff(1,sr);essRcoef=coeff(55,sr);wetA=coeff(8,sr);limitR=coeff(60,sr);
        meter.calibrationIssue.store(CalibrationIssue::none);
        setStage(Stage::idle);meter.progress.store(0);
        applyCalibration(calibration());
    }
    int latency() const noexcept {return delay;}
    LearnedVoice learnedVoice() const noexcept {
        const auto v=knownVoice.load(std::memory_order_relaxed);
        return {std::bit_cast<float>(static_cast<std::uint32_t>(v>>32)),std::bit_cast<float>(static_cast<std::uint32_t>(v))};
    }
    void restoreVoice(LearnedVoice v) noexcept {
        if(!std::isfinite(v.levelDb)||v.levelDb<-90.f||v.levelDb>0.f)v={};
        if(!std::isfinite(v.lowEndDb)||v.lowEndDb<-90.f||v.lowEndDb>40.f)v.lowEndDb=SpeechGate::unknown;
        const auto packed=packVoice(v.levelDb,v.lowEndDb);
        knownVoice.store(packed,std::memory_order_relaxed);
        restoredVoice.store(packed,std::memory_order_relaxed);
        meter.voiceLevelDb.store(v.levelDb,std::memory_order_relaxed);
    }
    void startCalibration() noexcept {calibrationCommand.store(CalibrationCommand::start,std::memory_order_relaxed);}
    void cancelCalibration() noexcept {calibrationCommand.store(CalibrationCommand::cancel,std::memory_order_relaxed);}
    Stage calibrationStage() const noexcept {
        const auto command=calibrationCommand.load(std::memory_order_relaxed);
        if(command==CalibrationCommand::start)return Stage::listening;
        if(command==CalibrationCommand::cancel)return Stage::idle;
        return meter.stage.load(std::memory_order_acquire);
    }
    Calibration calibration() const noexcept {
        return unpack(calibrationState.load(std::memory_order_relaxed));
    }
    void restore(Calibration c) noexcept {
        c.floorDb=std::isfinite(c.floorDb)?clamp(c.floorDb,-90,-30):-58.f;
        c.voiceDb=std::isfinite(c.voiceDb)?clamp(c.voiceDb,-58,-8):-24.f;
        const bool validGuided=std::isfinite(c.quietDb)&&std::isfinite(c.loudDb)
            &&c.quietDb>=-69.f&&c.quietDb>=c.floorDb+6.f&&c.quietDb<=c.voiceDb
            &&c.loudDb>=c.voiceDb&&c.loudDb<=-3.f;
        if(!validGuided)c.quietDb=c.loudDb=0.f;
        c.eqMeasured=c.eqMeasured&&validGuided;
        for(auto& gain:c.eqDb){
            if(!std::isfinite(gain))c.eqMeasured=false;
            else gain=clamp(gain,-3.f,3.f);
        }
        if(!c.eqMeasured)c.eqDb={};
        calibrationState.store(pack(c)|restoreBit,std::memory_order_relaxed);
    }
    // Constant latency even with module switching and internal bypass. No allocations, locks or I/O.
    void process(float* const* audio,int nc,int samples,const Settings& p) noexcept {
        if(samples<=0||nc<=0)return;
        if(std::min(nc,channels)==1)processChannels<1>(audio,samples,p);
        else processChannels<2>(audio,samples,p);
    }

private:
    // Specialize the hot loop for the two supported layouts. In mono the
    // compiler can keep the channel state local and remove the channel loops.
    template<std::size_t nc>
    void processChannels(float* const* audio,int samples,const Settings& p) noexcept {
        const bool initialize=firstBlock;
        if(initialize){wet=p.enabled?1.f:0.f;firstBlock=false;}
        if(calibrationState.load(std::memory_order_relaxed)&restoreBit){
            const auto state=calibrationState.fetch_and(~restoreBit,std::memory_order_relaxed);
            applyCalibration(unpack(state));
            setStage(Stage::idle);
            meter.progress.store(0,std::memory_order_relaxed);
        }
        if(const auto v=restoredVoice.exchange(noVoice,std::memory_order_relaxed);v!=noVoice)
            cleanup.setVoice(std::bit_cast<float>(static_cast<std::uint32_t>(v>>32)),std::bit_cast<float>(static_cast<std::uint32_t>(v)));
        const auto command=calibrationCommand.exchange(CalibrationCommand::none,std::memory_order_relaxed);
        if(command==CalibrationCommand::start){
            capture.start(sr,actual.floorDb);
            // Learn from scratch during setup. Cancelling brings the old voice back.
            if(!isCapturing(stage))voiceBefore={cleanup.speech().voiceDb(),cleanup.speech().bodyDb()};
            cleanup.setVoice(SpeechGate::unknown);
            meter.calibrationIssue.store(CalibrationIssue::none,std::memory_order_relaxed);
            meter.progress.store(0,std::memory_order_relaxed);
            setStage(Stage::listening);
        }
        if(command==CalibrationCommand::cancel){
            if(isCapturing(stage))cleanup.setVoice(voiceBefore.levelDb,voiceBefore.lowEndDb);
            setStage(Stage::idle);meter.progress.store(0);}
        const bool processing=p.enabled||wet>0.001f;
        const float noiseAmount=p.denoise&&std::isfinite(p.noiseAmount)?clamp(p.noiseAmount,0,1):0;
        const float gateAmount=p.gate&&std::isfinite(p.gateAmount)?clamp(p.gateAmount,0,1):0;
        const float compAmount=p.compressor?clamp(p.compression,0,1):0;
        const bool gating=gateAmount>0.f;
        // Mic setup listens through the same speech detector as the gate.
        const bool clean48=(processing&&(noiseAmount>0.f||gating))||isCapturing(stage);
        if(clean48&&!cleaning){
            // The model idles while it is not needed. Restart it from a clean
            // state and keep the current sound until its output is valid.
            if(!initialize){cleanup.reset();warmup=delay+static_cast<int>(0.04*sr);}
        }
        // Once it is switched off, keep it running until the original mic has faded in.
        cleaning=clean48||(cleaning&&original!=1.f);
        if(!cleaning)warmup=0;
        cleanup.setGate(gateConfig(gateAmount,p.gateThresholdTrimDb));
        // From half strength up, a closed gate is digital silence.
        const float closedGain=gateAmount>=0.5f?0.f:amp(-120.f*gateAmount);
        if(initialize)gateFade=gating&&processing?0.f:1.f;
        const float originalTarget=noiseAmount>0.f?(noiseAmount<1.f?amp(-60.f*noiseAmount):0.f):1.f;
        if(initialize)original=processing?originalTarget:1.f;
        const float ceiling=amp(clamp(p.ceilingDb,-12,-0.1f));
        const float target=amp(clamp(p.targetDb,-28,-14));
        const float gainTarget=p.gain?clamp(target/std::max(0.008f,voiceAmp),0.45f,2.8f):1.f;
        const float manualDb=std::isfinite(p.compressorThresholdDb)?clamp(p.compressorThresholdDb,-45.f,-6.f):-20.f;
        const float threshold=p.autoCompressor?compThreshold:amp(manualDb);
        const float manualRatio=std::isfinite(p.compressorRatio)?clamp(p.compressorRatio,1.f,6.f):2.5f;
        const float ratio=p.autoCompressor?1.f+autoRatioRange*compAmount:
            (p.compressor?manualRatio:1.f);
        compressorCurve.setParameters(threshold,processing?ratio:1.f);
        const float toneTarget=p.tone?1.f:0.f;
        // Preserve the original Presence control as a broad trim over the EQ.
        const float presence=0.10f+0.10f*clamp(p.warmth,-1,1);
        if(initialize||std::abs(toneMix-toneTarget)<0.0001f)toneMix=toneTarget;
        if(initialize||std::abs(tonePresence-presence)<0.0001f)tonePresence=presence;
        const bool smoothTone=toneMix!=toneTarget||tonePresence!=presence;
        std::array<float,3> eqDb{};
        if(p.tone&&processing){
            eqDb=p.autoEQ?actual.eqDb:p.eqDb;
            for(auto& gain:eqDb)gain=std::isfinite(gain)?clamp(gain,-6.f,6.f):0.f;
        }
        equalizer.setGains(eqDb,initialize);
        const bool eqActive=equalizer.isActive();
        const bool smoothEQ=equalizer.isRamping();
        float inPeak=0,outPeak=0,gr=0,cr=0;
        for(int i=0;i<samples;++i) {
            std::array<float,2> raw{},clean{},delayed{};
            const bool capturing=isCapturing(stage);
            float inputPeak=0,signalPeak=0,essPeak=0;
            if(smoothEQ)equalizer.advance();
            if(smoothTone){
                toneMix+=toneSmoothing*(toneTarget-toneMix);
                tonePresence+=toneSmoothing*(presence-tonePresence);
            }
            for(std::size_t ch=0;ch<nc;++ch) {
                raw[ch]=finite(audio[ch][i]);
                inputPeak=std::max(inputPeak,std::abs(raw[ch]));
                delayed[ch]=dry[ch][pos];dry[ch][pos]=raw[ch];
            }
            // Cleaned and original audio share the same delay.
            if(cleaning)cleanup.process(raw,clean);
            const float originalGoal=clean48&&warmup==0?originalTarget:1.f;
            if(original!=originalGoal){
                original+=originalSmoothing*(originalGoal-original);
                if(std::abs(original-originalGoal)<1.e-5f)original=originalGoal;
            }
            for(std::size_t ch=0;ch<nc;++ch) {
                clean[ch]+=original*(delayed[ch]-clean[ch]);
                const float hp=hpA*(hpY[ch]+clean[ch]-hpX[ch]);hpX[ch]=clean[ch];hpY[ch]=std::abs(hp)<1.e-20f?0:hp;
                presenceLP[ch]=presenceA*presenceLP[ch]+(1-presenceA)*hp;
                clean[ch]+=toneMix*(hp+tonePresence*(hp-presenceLP[ch])-clean[ch]);
                if(eqActive)clean[ch]=equalizer.process(clean[ch],ch);
                essLP[ch]=essA*essLP[ch]+(1-essA)*clean[ch];
                signalPeak=std::max(signalPeak,std::abs(clean[ch]));
                essPeak=std::max(essPeak,std::abs(clean[ch]-essLP[ch]));
            }
            if(++pos==delay)pos=0;
            if(capturing)calTick(raw,inputPeak);
            inPeak=std::max(inPeak,inputPeak);
            // The gate decision arrives together with the frame it was made for.
            const bool speechOpen=!gating||!cleaning||warmup>0||cleanup.speechOpen();
            gateFade=speechOpen?std::min(1.f,gateFade+gateOpenStep):std::max(0.f,gateFade-gateCloseStep);
            gateGain=closedGain+(1.f-closedGain)*gateFade*gateFade*(3.f-2.f*gateFade);
            const float eg=p.deesser&&essPeak>0.018f&&essPeak>0.45f*signalPeak?clamp(0.45f*signalPeak/(essPeak+1.e-8f),0.55f,1.f):1.f;
            deessGain+=(1-(eg<deessGain?essAcoef:essRcoef))*(eg-deessGain);
            float preCompressorPeak=0;
            for(std::size_t ch=0;ch<nc;++ch) {
                // The compressor listens to the actual gated, de-essed signal.
                const float hi=clean[ch]-essLP[ch];
                clean[ch]=(clean[ch]-(1-deessGain)*hi)*gateGain;
                preCompressorPeak=std::max(preCompressorPeak,std::abs(clean[ch]));
            }
            const float cg=compressorCurve.gain(preCompressorPeak);
            compGain+=(1-(cg<compGain?compA:compR))*(cg-compGain);
            autoGain+=(1-agcA)*(gainTarget-autoGain);
            wet+=(1-wetA)*((p.enabled&&(warmup==0||wet>0.001f)?1.f:0.f)-wet);
            if(!p.enabled && wet<0.001f)wet=0;
            // Land exactly on processed audio, or silence would keep a trace of the mic.
            if(p.enabled && wet>0.9999f)wet=1;
            if(warmup>0)--warmup;
            const float makeup=compGain*autoGain;
            const float peak=preCompressorPeak*makeup;
            const float limitTarget=peak>ceiling?ceiling/peak:1.f;
            limitGain=limitTarget<limitGain?limitTarget:limitGain+(1-limitR)*(limitTarget-limitGain);
            for(std::size_t ch=0;ch<nc;++ch) {
                const float processed=clean[ch]*makeup*limitGain;
                const float y=wet==1.f?finite(processed):finite(delayed[ch]+wet*(processed-delayed[ch]));
                audio[ch][i]=y;outPeak=std::max(outPeak,std::abs(y));
            }
            gr=std::max(gr,1-gateGain);cr=std::max(cr,1-compGain);
        }
        meter.input.store(db(inPeak),std::memory_order_relaxed);meter.output.store(db(outPeak),std::memory_order_relaxed);
        meter.gateReduction.store(std::min(100.f,-db(1-gr)),std::memory_order_relaxed);meter.compressionReduction.store(-db(1-cr),std::memory_order_relaxed);
        meter.compressorThresholdDb.store(p.autoCompressor?autoThresholdDb:manualDb,std::memory_order_relaxed);
        meter.compressorRatio.store(ratio,std::memory_order_relaxed);
        meter.noiseReduction.store(noiseAmount>0&&cleaning?cleanup.reductionDb():0.f,std::memory_order_relaxed);
        if(restoredVoice.load(std::memory_order_relaxed)==noVoice){
            knownVoice.store(packVoice(cleanup.speech().voiceDb(),cleanup.speech().bodyDb()),std::memory_order_relaxed);
            meter.voiceLevelDb.store(cleanup.speech().voiceDb(),std::memory_order_relaxed);
        }
        meter.autoGain.store(db(autoGain),std::memory_order_relaxed);
        if(inPeak>=0.999f)meter.clippedBlocks.fetch_add(1,std::memory_order_relaxed);
        meter.blocks.fetch_add(1,std::memory_order_relaxed);
    }
};
}
