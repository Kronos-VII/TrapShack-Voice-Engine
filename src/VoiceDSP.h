#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include "Calibration.h"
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
    bool autoEQ=true, autoCompressor=true;
    std::array<float,3> eqDb{};
    float compressorThresholdDb=-20.f, compressorRatio=2.5f;
};
struct Meter {
    std::atomic<float> input{-100}, output{-100}, gateReduction{0}, noiseReduction{0}, compressionReduction{0}, autoGain{0}, cpu{0}, progress{0};
    std::atomic<float> compressorThresholdDb{-21.4f}, compressorRatio{2.65f};
    std::atomic<Stage> stage{Stage::idle};
    std::atomic<CalibrationIssue> calibrationIssue{CalibrationIssue::none};
    std::atomic<std::uint64_t> blocks{0};
    std::atomic<std::uint64_t> clippedBlocks{0};
};

// Fixed-capacity, radix-2 STFT. 50% overlap, sqrt-Hann analysis/synthesis.
// Input sample x[t] emerges at t+N when the spectral stage is unity.
class Spectral {
    static constexpr int Max=2048;
    using Complex=std::complex<float>;
    std::array<float,Max> input{}, overlap{}, window{};
    std::array<float,Max/2+1> noise{}, smoothGain{}, roomNoise{};
    std::array<Complex,Max> spectrum{}, twiddle{};
    std::array<int,Max> reverse{};
    int n=512, hop=256, pos=0, count=0;
    float reduction=0, lastFloor=-58;
    bool profile=false; int roomFrames=0;
    void fft(bool inverse) noexcept {
        for(int i=0;i<n;++i) if(i<reverse[i]) std::swap(spectrum[i],spectrum[reverse[i]]);
        for(int len=2;len<=n;len*=2) {
            const int half=len/2, step=n/len;
            for(int a=0;a<n;a+=len) for(int j=0;j<half;++j) {
                const auto w=inverse?std::conj(twiddle[j*step]):twiddle[j*step];
                const auto u=spectrum[a+j], v=spectrum[a+j+half]*w;
                spectrum[a+j]=u+v;
                spectrum[a+j+half]=u-v;
            }
        }
        if(inverse) for(int i=0;i<n;++i) spectrum[i]*=1.f/static_cast<float>(n);
    }
    void frame(float amount, bool learnRoom, bool allowAdapt, float floorDb) noexcept {
        if(amount==0.f && !learnRoom){
            // At unity, FFT and inverse FFT cancel. Keep overlap-add and its
            // exact delay so re-enabling suppression needs no buffer restart.
            for(int i=0;i<n;++i){
                const int index=(pos+i)&(n-1);
                overlap[index]+=input[index]*window[i]*window[i];
            }
            reduction=0;
            return;
        }

        float energy=0;
        for(int i=0;i<n;++i) {
            const float x=input[(pos+i)&(n-1)]; energy+=x*x;
            spectrum[i]={x*window[i],0};
        }
        fft(false);
        const float level=db(std::sqrt(energy/static_cast<float>(n)));
        // Quiet-frame learning avoids indiscriminately learning speech as noise.
        // An initial conservative white-noise estimate is replaced by measured bins.
        if(!profile || std::abs(floorDb-lastFloor)>3.f) {
            const float initial=amp(floorDb)*amp(floorDb)*0.5f*n;
            for(int k=0;k<=n/2;++k) noise[k]=std::max(1.e-10f,initial);
            profile=true; lastFloor=floorDb;
        }
        const bool adapt=allowAdapt && level<floorDb+3.f;
        // Ease subtraction when a frame stands above the measured noise floor.
        // Marginal and noise-only frames retain the selected suppression.
        const float activity=clamp((level-floorDb-7.f)/12.f,0.f,1.f);
        const float strength=amount*(1.f-0.35f*activity);
        const float subtraction=1.8f*strength;
        const float minGain=1.f-0.89f*strength;
        const float roomWeight=learnRoom?1.f/static_cast<float>(roomFrames+1):0.f;
        float total=0, kept=0;
        for(int k=0;k<=n/2;++k) {
            const float p=std::norm(spectrum[k]);
            if(learnRoom) roomNoise[k]+=(p-roomNoise[k])*roomWeight;
            else if(adapt) noise[k]=std::max(1.e-10f,noise[k]+0.012f*(p-noise[k]));
            // Soft spectral subtraction (not speaker separation).
            const float g=std::sqrt(clamp(1.f-subtraction*noise[k]/(p+1.e-10f),minGain*minGain,1.f));
            smoothGain[k]+= (g<smoothGain[k]?0.42f:0.76f)*(g-smoothGain[k]);
            const float applied=amount<=0.f?1.f:smoothGain[k];
            spectrum[k]*=applied;
            if(k>0 && k<n/2) spectrum[n-k]*=applied;
            total+=p; kept+=p*applied*applied;
        }
        if(learnRoom) ++roomFrames;
        reduction=total>1.e-8f?clamp(10.f*std::log10((total+1.e-10f)/(kept+1.e-10f)),0.f,60.f):0.f;
        fft(true);
        for(int i=0;i<n;++i) overlap[(pos+i)&(n-1)]+=spectrum[i].real()*window[i];
    }
public:
    void prepare(double sr) noexcept {
        n=sr>144000?2048:(sr>64000?1024:512); hop=n/2;
        input.fill(0);overlap.fill(0);noise.fill(0);smoothGain.fill(1);
        pos=count=roomFrames=0;profile=false;reduction=0;lastFloor=-58;roomNoise.fill(0);
        int bits=0; for(int t=n;t>1;t/=2)++bits;
        for(int i=0;i<n;++i) {
            window[i]=std::sqrt(std::max(0.f,0.5f-0.5f*std::cos(2.f*pi*i/n)));
            twiddle[i]={std::cos(-2.f*pi*i/n),std::sin(-2.f*pi*i/n)};
            int r=0; for(int k=0;k<bits;++k) r=(r<<1)|((i>>k)&1); reverse[i]=r;
        }
    }
    float process(float x,float amount,bool learnRoom,bool allowAdapt,float floorDb) noexcept {
        const float y=overlap[pos]; overlap[pos]=0; input[pos]=x;
        pos=(pos+1)&(n-1);
        if(++count==hop){count=0;frame(amount,learnRoom,allowAdapt,floorDb);}
        return y;
    }
    void resetNoiseProfile() noexcept {profile=false;smoothGain.fill(1);}
    void beginRoom() noexcept {roomFrames=0;roomNoise.fill(0);}
    void commitRoom(float floorDb) noexcept {
        if(roomFrames>0){for(int k=0;k<=n/2;++k)noise[k]=std::max(1.e-10f,roomNoise[k]);profile=true;lastFloor=floorDb;}
    }
    int latency() const noexcept {return n;}
    float reductionDb() const noexcept {return reduction;}
};
class Engine {
    std::array<Spectral,2> spectra{};
    VoiceEQ equalizer;
    CompressorCurve compressorCurve;
    std::array<std::array<float,2048>,2> dry{};
    std::array<float,2> hpX{},hpY{},presenceLP{},essLP{};
    double sr=48000; int channels=1, delay=512, pos=0;
    float gateEnvelope=0, gateGain=1, compGain=1, autoGain=1, deessGain=1, wet=1, limitGain=1, hold=0;
    float hpA=0,presenceA=0,essA=0,detectA=0,detectR=0,gateA=0,gateR=0,compA=0,compR=0,agcA=0,essAcoef=0,essRcoef=0,wetA=0,limitR=0;
    float gateThreshold=amp(-58)*2.25f, voiceAmp=amp(-24), compThreshold=voiceAmp*1.35f;
    float autoRatioRange=3.f, autoThresholdDb=db(compThreshold);
    float holdSamples=5520.f;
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
            gateThreshold=std::max(floorAmp*1.50f,std::min(quietAmp*0.65f,floorAmp*2.25f));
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
    void acceptCalibration(Calibration c) noexcept {
        auto expected=pack(actual);
        if(calibrationCommand.load(std::memory_order_relaxed)==CalibrationCommand::none
           &&calibrationState.compare_exchange_strong(expected,pack(c),std::memory_order_relaxed)){
            applyCalibration(c);
            for(auto& spectrum:spectra){
                if(capture.canUseRoomSpectrum())spectrum.commitRoom(c.floorDb);
                else spectrum.resetNoiseProfile();
            }
            setStage(Stage::complete);
        } else {
            // A state restore requested while processing takes precedence.
            setStage(Stage::idle);
        }
    }
    void setStage(Stage s) noexcept {stage=s;meter.stage.store(s,std::memory_order_release);}
    void calTick(const std::array<float,2>& raw,float peak) noexcept {
        if(!capture.observe(raw,peak))return;

        if(capture.stage==Stage::complete) {
            meter.progress.store(1.f,std::memory_order_relaxed);
            acceptCalibration(capture.result);
        } else if(capture.stage==Stage::rejected){
            meter.calibrationIssue.store(capture.issue,std::memory_order_relaxed);
            setStage(Stage::rejected);
        } else {
            meter.progress.store(capture.progress(),std::memory_order_relaxed);
            if(capture.stage!=stage)setStage(capture.stage);
        }
    }
public:
    Meter meter{};
    void prepare(double sampleRate,int channelCount) noexcept {
        sr=std::isfinite(sampleRate)?std::clamp(sampleRate,8000.,192000.):48000.;channels=std::clamp(channelCount,1,2);
        for(auto& s:spectra)s.prepare(sr);
        equalizer.prepare(sr);
        for(auto& d:dry)d.fill(0);
        delay=spectra[0].latency();pos=0;hpX.fill(0);hpY.fill(0);presenceLP.fill(0);essLP.fill(0);
        gateEnvelope=hold=0;gateGain=compGain=autoGain=deessGain=wet=limitGain=1;firstBlock=true;
        toneMix=tonePresence=0.f;
        toneSmoothing=1.f-coeff(12.f,sr);
        hpA=std::exp(-2.f*pi*75.f/static_cast<float>(sr));presenceA=std::exp(-2.f*pi*1600.f/static_cast<float>(sr));essA=std::exp(-2.f*pi*5500.f/static_cast<float>(sr));
        detectA=1.f-coeff(1.5f,sr);detectR=1.f-coeff(9,sr);
        gateA=1.f-coeff(1.4f,sr);gateR=1.f-coeff(105,sr);
        holdSamples=static_cast<float>(0.115*sr);
        compA=coeff(5,sr);compR=coeff(95,sr);agcA=coeff(1200,sr);
        essAcoef=coeff(1,sr);essRcoef=coeff(55,sr);wetA=coeff(8,sr);limitR=coeff(60,sr);
        meter.calibrationIssue.store(CalibrationIssue::none);
        setStage(Stage::idle);meter.progress.store(0);
        applyCalibration(calibration());
    }
    int latency() const noexcept {return delay;}
    void startCalibration() noexcept {calibrationCommand.store(CalibrationCommand::start,std::memory_order_relaxed);}
    void cancelCalibration() noexcept {calibrationCommand.store(CalibrationCommand::cancel,std::memory_order_relaxed);}
    Stage calibrationStage() const noexcept {
        const auto command=calibrationCommand.load(std::memory_order_relaxed);
        if(command==CalibrationCommand::start)return Stage::room;
        if(command==CalibrationCommand::cancel)return Stage::idle;
        return meter.stage.load(std::memory_order_acquire);
    }
    Calibration calibration() const noexcept {
        return unpack(calibrationState.load(std::memory_order_relaxed));
    }
    void restore(Calibration c) noexcept {
        c.floorDb=std::isfinite(c.floorDb)?clamp(c.floorDb,-90,-30):-58.f;
        c.voiceDb=std::isfinite(c.voiceDb)?clamp(c.voiceDb,-47,-8):-24.f;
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
            for(auto& spectrum:spectra)spectrum.resetNoiseProfile();
            setStage(Stage::idle);
            meter.progress.store(0,std::memory_order_relaxed);
        }
        const auto command=calibrationCommand.exchange(CalibrationCommand::none,std::memory_order_relaxed);
        if(command==CalibrationCommand::start){
            capture.start(sr);
            for(auto& sp:spectra)sp.beginRoom();
            meter.calibrationIssue.store(CalibrationIssue::none,std::memory_order_relaxed);
            meter.progress.store(0,std::memory_order_relaxed);
            setStage(Stage::room);
        }
        if(command==CalibrationCommand::cancel){setStage(Stage::idle);meter.progress.store(0);}
        const bool processing=p.enabled||wet>0.001f;
        const float noiseAmount=p.denoise&&processing?clamp(p.noiseAmount,0,1):0;
        const float gateAmount=p.gate?clamp(p.gateAmount,0,1):0;
        const float compAmount=p.compressor?clamp(p.compression,0,1):0;
        const float minGate=amp(-28.f*gateAmount);
        const float openThreshold=gateThreshold;
        const float closeThreshold=openThreshold*0.80f;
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
            const bool learnRoom=capturing&&capture.roomReady();
            float inputPeak=0,signalPeak=0,essPeak=0;
            if(smoothEQ)equalizer.advance();
            if(smoothTone){
                toneMix+=toneSmoothing*(toneTarget-toneMix);
                tonePresence+=toneSmoothing*(presence-tonePresence);
            }
            for(std::size_t ch=0;ch<nc;++ch) {
                raw[ch]=finite(audio[ch][i]);inputPeak=std::max(inputPeak,std::abs(raw[ch]));
                delayed[ch]=dry[ch][pos];dry[ch][pos]=raw[ch];
                const float x=raw[ch];
                // Noise suppression and dry path share the same delay.
                clean[ch]=spectra[ch].process(x,noiseAmount,learnRoom,!capturing,actual.floorDb);
                const float hp=hpA*(hpY[ch]+clean[ch]-hpX[ch]);hpX[ch]=clean[ch];hpY[ch]=std::abs(hp)<1.e-20f?0:hp;
                presenceLP[ch]=presenceA*presenceLP[ch]+(1-presenceA)*hp;
                clean[ch]+=toneMix*(hp+tonePresence*(hp-presenceLP[ch])-clean[ch]);
                if(eqActive)clean[ch]=equalizer.process(clean[ch],ch);
                essLP[ch]=essA*essLP[ch]+(1-essA)*clean[ch];
                signalPeak=std::max(signalPeak,std::abs(clean[ch]));
                essPeak=std::max(essPeak,std::abs(clean[ch]-essLP[ch]));
            }
            pos=(pos+1)&(delay-1);
            if(capturing)calTick(raw,inputPeak);
            inPeak=std::max(inPeak,inputPeak);
            // Use the latency already present in the signal path to open the
            // expander ahead of speech. Hysteresis and hold protect word endings.
            gateEnvelope+=(inputPeak>gateEnvelope?detectA:detectR)*(inputPeak-gateEnvelope);
            if(gateEnvelope>=openThreshold||(hold>0&&gateEnvelope>=closeThreshold))hold=holdSamples;
            else hold=std::max(0.f,hold-1);
            const float gateTarget=hold>0?1.f:minGate;
            gateGain+=(gateTarget>gateGain?gateA:gateR)*(gateTarget-gateGain);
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
            wet+=(1-wetA)*((p.enabled?1.f:0.f)-wet);
            if(!p.enabled && wet<0.001f)wet=0;
            const float makeup=compGain*autoGain;
            const float peak=preCompressorPeak*makeup;
            const float limitTarget=peak>ceiling?ceiling/peak:1.f;
            limitGain=limitTarget<limitGain?limitTarget:limitGain+(1-limitR)*(limitTarget-limitGain);
            for(std::size_t ch=0;ch<nc;++ch) {
                const float processed=clean[ch]*makeup*limitGain;
                const float y=finite(delayed[ch]+wet*(processed-delayed[ch]));
                audio[ch][i]=y;outPeak=std::max(outPeak,std::abs(y));
            }
            gr=std::max(gr,1-gateGain);cr=std::max(cr,1-compGain);
        }
        meter.input.store(db(inPeak),std::memory_order_relaxed);meter.output.store(db(outPeak),std::memory_order_relaxed);
        meter.gateReduction.store(-db(1-gr),std::memory_order_relaxed);meter.compressionReduction.store(-db(1-cr),std::memory_order_relaxed);
        meter.compressorThresholdDb.store(p.autoCompressor?autoThresholdDb:manualDb,std::memory_order_relaxed);
        meter.compressorRatio.store(ratio,std::memory_order_relaxed);
        float noiseReduction=0;
        if(noiseAmount>0){
            for(std::size_t ch=0;ch<nc;++ch)noiseReduction=std::max(noiseReduction,spectra[ch].reductionDb());
        }
        meter.noiseReduction.store(noiseReduction,std::memory_order_relaxed);
        meter.autoGain.store(db(autoGain),std::memory_order_relaxed);
        if(inPeak>=0.999f)meter.clippedBlocks.fetch_add(1,std::memory_order_relaxed);
        meter.blocks.fetch_add(1,std::memory_order_relaxed);
    }
};
}
