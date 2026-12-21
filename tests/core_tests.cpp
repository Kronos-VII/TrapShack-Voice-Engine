#include "VoiceDSP.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#include <random>
#include <vector>
#include <iomanip>
#include <string>
using namespace tve;
static void require(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<"\n";std::exit(1);}}
static float rms(const std::vector<float>& a,size_t start){double q=0;for(size_t i=start;i<a.size();++i)q+=a[i]*a[i];return std::sqrt(q/(a.size()-start));}
static Settings neutral(){Settings s;s.denoise=s.gate=s.tone=s.compressor=s.gain=s.deesser=false;return s;}
static void run(Engine& e,std::vector<float>& x,const Settings& s,int chunk=512){
    for(size_t p=0;p<x.size();){int n=std::min<int>(chunk,x.size()-p);float* ptr[]={x.data()+p};e.process(ptr,1,n,s);p+=n;}
}
static std::vector<float> tone(int sampleRate,int seconds,float amplitude){
    std::vector<float> audio(static_cast<std::size_t>(sampleRate*seconds));
    for(std::size_t i=0;i<audio.size();++i)
        audio[i]=amplitude*std::sin(2*pi*190.f*static_cast<float>(i)/static_cast<float>(sampleRate));
    return audio;
}

// A voice surrogate: glottal pulses through three vowel formants, with gliding
// pitch and syllables. The cleanup stage judges speech, so a sine is not enough.
static std::vector<float> voice(int rate,double seconds,float level,double basePitch=125){
    std::vector<float> x(static_cast<std::size_t>(rate*seconds));
    std::array<std::array<double,2>,3> memory{};
    double phase=0,low=0;
    for(std::size_t i=0;i<x.size();++i){
        const double t=static_cast<double>(i)/rate,syllable=std::fmod(t,.28)/.28,mix=.5+.5*std::sin(2*pi*1.7*t);
        phase+=basePitch*(1+.12*std::sin(2*pi*.9*t)+.01*std::sin(2*pi*5.3*t))/rate;
        double pulse=0;
        if(phase>=1){phase-=1;pulse=rate/8000.0;}
        low+=(1-std::exp(-2*pi*700/rate))*(pulse-low);
        double y=low;
        const double formant[]={350+400*mix,1100+900*(1-mix),2500+200*mix},width[]={70,100,150};
        for(std::size_t f=0;f<3;++f){
            const double r=std::exp(-pi*width[f]/rate),c=2*r*std::cos(2*pi*formant[f]/rate);
            const double z=(1-c+r*r)*y+c*memory[f][0]-r*r*memory[f][1];
            memory[f][1]=memory[f][0];memory[f][0]=z;y=.35*y+z;
        }
        x[i]=static_cast<float>(y*std::min(1.0,8*std::min(syllable,1.05-syllable)));
    }
    double power=0;for(float v:x)power+=v*v;
    const float gain=level/static_cast<float>(std::sqrt(power/x.size()));
    for(float& v:x)v*=gain;
    return x;
}
// Keystrokes: a broadband contact click, a plastic resonance and a softer release.
static void addKeys(std::vector<float>& x,int rate,std::size_t from,std::size_t to,float peak,double perSecond,unsigned seed){
    std::mt19937 random(seed);std::uniform_real_distribution<double> u(0,1);std::normal_distribution<double> n;
    for(double at=static_cast<double>(from)+rate*.03;at<static_cast<double>(to);at+=rate/perSecond*(.5+u(random))){
        for(const double part:{0.0,.075}){
            const double ring=1500+3500*u(random),size=peak*(part>0?.4:.6+.4*u(random));
            for(int i=0;i<rate*3/100;++i){
                const auto k=static_cast<std::size_t>(at+part*rate)+static_cast<std::size_t>(i);
                if(k>=to)break;
                const double t=static_cast<double>(i)/rate;
                x[k]+=static_cast<float>(size*(.5*n(random)*std::exp(-t/.0015)+.5*std::sin(2*pi*ring*t)*std::exp(-t/.006)));
            }
        }
    }
}
static double changeDb(const std::vector<float>& in,const std::vector<float>& out,std::size_t from,std::size_t to,int delay){
    double before=1e-20,after=1e-20;
    for(auto i=from;i<to;++i){const double a=in[i],b=out[i+static_cast<std::size_t>(delay)];before+=a*a;after+=b*b;}
    return 10*std::log10(after/before);
}
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t size){++allocations;if(void* p=std::malloc(size?size:1))return p;throw std::bad_alloc();}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}

// Keep engine buffers off the stack. Some toolchains reserve separate stack
// space for every scoped fixture in main, even when their lifetimes do not overlap.
int main(){
    std::cout<<std::fixed<<std::setprecision(3);
    for(int rate:{44100,48000,96000,192000}){
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(rate,1);std::vector<float> x(rate/2);
        for(size_t i=0;i<x.size();++i)x[i]=0.14f*std::sin(2*pi*440*i/rate)+0.04f*std::sin(2*pi*2310*i/rate);
        auto original=x;run(e,x,neutral(),137);
        float err=0;for(size_t i=e.latency();i<x.size();++i)err=std::max(err,std::abs(x[i]-original[i-e.latency()]));
        require(err<0.0001f,"STFT unity latency / reconstruction");std::cout<<"PASS reconstruction "<<rate<<" Hz, delay "<<e.latency()<<" samples, error "<<err<<"\n";
    }
    {
        // Setup needs nothing but talking: pauses, typing and a quiet call in the background are fine.
        constexpr int rate=48000;
        const auto e=std::make_unique<Engine>();e->prepare(rate,1);Settings s;
        std::mt19937 rng(11);std::normal_distribution<float> hiss(0.f,.0005f);
        auto session=[&](float level){
            std::vector<float> x(rate*2);addKeys(x,rate,0,x.size(),.1f,8,3);
            for(int k=0;k<6;++k){auto v=voice(rate,1.2,level);x.insert(x.end(),v.begin(),v.end());x.insert(x.end(),rate/2,0.f);}
            for(float& v:x)v+=hiss(rng);
            return x;
        };
        e->startCalibration();auto x=session(.05f);run(*e,x,s);
        require(e->meter.stage.load()==Stage::complete,"talking with pauses and typing completes setup");
        const auto c=e->calibration();const auto known=e->learnedVoice();
        require(c.guided()&&c.eqMeasured&&c.floorDb<-55&&c.voiceDb>-32&&c.voiceDb<-20,"levels come from the voice and the gaps");
        require(known.levelDb>-45&&known.levelDb<-15,"setup tells the gate how loud the user is");
        std::cout<<"PASS one-step setup, room "<<c.floorDb<<" dBFS, voice "<<c.voiceDb<<" dBFS, gate voice "<<known.levelDb<<" dB\n";
        e->startCalibration();std::vector<float> keysOnly(rate*31);addKeys(keysOnly,rate,0,keysOnly.size(),.1f,8,5);run(*e,keysOnly,s);
        require(e->meter.stage.load()==Stage::rejected&&e->meter.calibrationIssue.load()==CalibrationIssue::tooShort,"typing alone is not a voice");
        require(e->calibration().voiceDb==c.voiceDb&&std::abs(e->learnedVoice().levelDb-known.levelDb)<.01f,"a failed setup keeps the previous voice");
        e->startCalibration();std::vector<float> block(rate/2);run(*e,block,s);e->cancelCalibration();run(*e,block,s);
        require(e->meter.stage.load()==Stage::idle&&std::abs(e->learnedVoice().levelDb-known.levelDb)<.01f,"cancel keeps the previous voice");
        e->startCalibration();x=session(.0025f);run(*e,x,s);
        require(e->meter.stage.load()==Stage::complete,"a very quiet mic can be set up");
        auto off=neutral();e->startCalibration();x=session(.05f);run(*e,x,off);
        require(e->meter.stage.load()==Stage::complete,"setup works with noise removal and the gate off");
        std::cout<<"PASS setup rejects typing, survives cancel, and handles a quiet mic\n";
        const auto f=std::make_unique<Engine>();f->restoreVoice(known);
        require(f->learnedVoice().levelDb==known.levelDb,"a restored voice can be saved again before audio runs");
        f->prepare(rate,1);run(*f,block,s);require(std::abs(f->learnedVoice().levelDb-known.levelDb)<.01f,"the learned voice is recalled");
        f->restoreVoice({std::nanf(""),5.f});run(*f,block,s);require(f->learnedVoice().levelDb==SpeechGate::unknown,"a damaged voice level is ignored");
        std::cout<<"PASS learned voice recall\n";
        std::vector<float> noise(rate*4);for(auto& a:noise)a=.003f*hiss(rng)/.0005f;auto raw=noise;Settings d=neutral();d.denoise=true;d.noiseAmount=.85f;run(*e,noise,d);
        const float suppression=db(rms(raw,rate*2)/rms(noise,rate*2));require(suppression>3,"noise suppression");std::cout<<"PASS stationary noise attenuation "<<suppression<<" dB (synthetic white noise, gate off)\n";
    }
    {
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(48000,2);Settings s;std::mt19937 r(123);std::uniform_real_distribution<float> d(-2,2);
        std::array<float,1024> a{},b{};float* ptr[]={a.data(),b.data()};
        auto start=std::chrono::steady_clock::now();
        constexpr int blocks=3000;
        for(int k=0;k<blocks;++k){int n=1+(k*37)%1024;for(int i=0;i<n;++i){a[i]=d(r);b[i]=d(r);}if(k==4)a[0]=std::numeric_limits<float>::quiet_NaN();e.process(ptr,2,n,s);for(int i=0;i<n;++i){require(std::isfinite(a[i])&&std::isfinite(b[i]),"finite outputs");require(std::abs(a[i])<=amp(-1)+.0001f&&std::abs(b[i])<=amp(-1)+.0001f,"limiter ceiling");}}
        double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();std::cout<<"PASS stereo random blocks, limiter and NaN protection; "<<elapsed<<" seconds wall time for ~32 seconds audio\n";
    }
    {
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(48000,1);Settings s;s.enabled=false;std::vector<float> x(48000);for(size_t i=0;i<x.size();++i)x[i]=.1f*std::sin(2*pi*500*i/48000);auto raw=x;run(e,x,s);
        float err=0;for(size_t i=24000;i<x.size();++i)err=std::max(err,std::abs(x[i]-raw[i-e.latency()]));require(err<.00001f,"bypass delayed dry");std::cout<<"PASS latency-aligned internal bypass\n";
    }
    {
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(48000,1);e.restore({-43,-19});std::vector<float>x(512,0);run(e,x,neutral());require(e.calibration().floorDb==-43&&e.calibration().voiceDb==-19,"restore");e.prepare(96000,1);require(e.calibration().voiceDb==-19,"prepare preserves calibration");std::cout<<"PASS calibration restore across sample rates\n";
    }
    {
        auto wave=[](float freq,float amplitude){std::vector<float>x(48000*3);for(size_t i=0;i<x.size();++i)x[i]=amplitude*std::sin(2*pi*freq*i/48000);return x;};
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        Settings s=neutral();
        e.prepare(48000,1);auto x=wave(220,.4f);auto raw=x;s.compressor=true;s.compression=1;run(e,x,s);require(rms(x,96000)<.7f*rms(raw,96000),"compressor reduces loud signal");
        e.prepare(48000,1);s=neutral();s.tone=true;x=wave(30,.1f);raw=x;run(e,x,s);require(rms(x,96000)<.5f*rms(raw,96000),"high-pass removes rumble");
        e.prepare(48000,1);s=neutral();s.deesser=true;x=wave(8000,.2f);raw=x;run(e,x,s);require(rms(x,96000)<.9f*rms(raw,96000),"de-esser reduces high frequency");
        e.prepare(48000,1);s=neutral();s.gain=true;e.restore({-58,-32});x=wave(220,.05f);raw=x;run(e,x,s);require(rms(x,96000)>2.f*rms(raw,96000),"calibrated gain increases quiet speech reference");
        std::cout<<"PASS independent compressor, rumble filter, de-esser and gain behavior (synthetic signals)\n";
    }
    {
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(96000,2);Settings s=neutral();std::array<float,512> a{},b{};float* p[]={a.data(),b.data()};
        a[0]=.25f;b[0]=-.5f;e.process(p,2,512,s);
        int at=0;
        while(at+512<=e.latency()){
            for(auto x:a)require(std::abs(x)<.0001f,"nothing arrives before the reported latency");
            a.fill(0);b.fill(0);e.process(p,2,512,s);at+=512;
        }
        const auto offset=static_cast<std::size_t>(e.latency()-at);
        require(std::abs(a[offset]-.25f)<.0001f&&std::abs(b[offset]+.5f)<.0001f,"stereo channel independence and reported latency");
        std::cout<<"PASS stereo impulse preserves distinct channels and exact reported delay\n";
    }
    {
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(8000,1);
        e.cancelCalibration();
        e.startCalibration();
        std::vector<float> room(8000*3,.001f);
        run(e,room,neutral());
        require(e.meter.stage.load()==Stage::listening,"latest calibration command wins");

        e.restore({-48,-22});
        std::vector<float> speech(8000*6);
        for(size_t i=0;i<speech.size();++i)speech[i]=.12f*std::sin(2*pi*180*i/8000);
        run(e,speech,neutral());
        const auto restored=e.calibration();
        require(e.meter.stage.load()==Stage::idle,"restore ends an unfinished calibration");
        require(restored.floorDb==-48&&restored.voiceDb==-22,"unfinished calibration cannot overwrite restored levels");
        std::cout<<"PASS calibration command order and restore during capture\n";
    }
    {
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(48000,2);
        Settings s=neutral();
        s.denoise=true;
        s.noiseAmount=1;
        std::array<float,512> left{},right{};
        float* audio[]={left.data(),right.data()};
        std::mt19937 hiss(3);std::normal_distribution<float> noise(0.f,.0005f);
        for(int block=0;block<60;++block){
            for(auto& x:right)x=noise(hiss);
            e.process(audio,2,static_cast<int>(right.size()),s);
        }
        require(e.meter.noiseReduction.load()>1.f,"noise reduction meter includes the right channel");
        require(e.meter.clippedBlocks.load()==0,"quiet input does not register a clip");
        right[113]=1.05f;
        e.process(audio,2,static_cast<int>(right.size()),s);
        require(e.meter.clippedBlocks.load()==1,"single clipped sample is retained for UI polling");
        std::cout<<"PASS stereo noise metering and short clip detection\n";
    }
    {
        auto calibrateTone=[](float body,float mid,float high){
            constexpr int rate=48000;
            CalibrationCapture capture;
            capture.start(rate);
            for(int i=0;i<rate*13;++i){
                const float t=static_cast<float>(i)/rate;
                const float room=.0004f*std::sin(2.f*pi*3100.f*t)+.0005f*std::sin(2.f*pi*280.f*t);
                const float speech=body*std::sin(2.f*pi*110.f*t)
                                  +mid*std::sin(2.f*pi*930.f*t)
                                  +high*std::sin(2.f*pi*3700.f*t);
                const float level=i<rate?0.f:1.f;
                const float x=room+level*speech;
                // A silent right/left counterpart must not change the EQ decision.
                capture.observe({0.f,x},std::abs(x),{i<rate?0.f:.95f,-25.f});
            }
            require(capture.stage==Stage::complete,"complete room and voice capture for EQ");
            require(capture.result.eqMeasured,"measure speech balance without requiring broadband room noise");
            return capture.result;
        };
        const auto muddy=calibrateTone(.12f,.032f,.006f);
        const auto bright=calibrateTone(.021f,.067f,.11f);
        require(muddy.eqDb[0]<-1.f,"automatic EQ reduces excessive bass");
        require(bright.eqDb[2]<-1.f,"automatic EQ reduces excessive brightness");
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        e.prepare(48000,1);
        e.restore(muddy);
        require(e.calibration().eqMeasured&&std::abs(e.calibration().eqDb[0]-muddy.eqDb[0])<=.051f,
                "restore and recall automatic EQ profile");
        e.restore({-56,-22});
        require(!e.calibration().eqMeasured&&e.calibration().eqDb==std::array<float,3>{},
                "legacy calibration uses neutral guided EQ");
        std::cout<<"PASS Auto EQ differentiates voice spectra and restores its settings\n";
    }
    {
        constexpr int rate=48000;
        auto characterize=[](float frequency,Settings s,Calibration profile){
            const auto engine = std::make_unique<Engine>();
            auto& e = *engine;
            e.prepare(rate,1);
            e.restore(profile);
            std::vector<float> x(rate);
            for(int i=0;i<rate;++i)x[i]=.08f*std::sin(2.f*pi*frequency*static_cast<float>(i)/rate);
            run(e,x,s,173);
            return rms(x,rate/2);
        };
        Settings s=neutral();
        s.tone=true;
        s.autoEQ=false;
        const float flatLow=characterize(120.f,s,{});
        const float flatMid=characterize(900.f,s,{});
        const float flatHigh=characterize(5500.f,s,{});
        s.eqDb={-6.f,0.f,0.f};
        require(characterize(120.f,s,{})<flatLow*.70f,"manual low EQ attenuates body");
        s.eqDb={0.f,6.f,0.f};
        require(characterize(900.f,s,{})>flatMid*1.5f,"manual mid EQ boosts definition");
        s.eqDb={0.f,0.f,6.f};
        require(characterize(5500.f,s,{})>flatHigh*1.7f,"manual high EQ boosts clarity");
        s.autoEQ=true;
        const Calibration measured{-56.f,-22.f,-39.f,-11.f,{-3.f,0.f,-2.f},true};
        require(characterize(120.f,s,measured)<flatLow*.84f,"auto mode applies stored EQ");
        require(characterize(5500.f,s,{})==flatHigh,"auto mode ignores stored manual knobs");
        s.autoEQ=false;
        require(characterize(5500.f,s,measured)>flatHigh*1.7f,"manual mode preserves its controls independently");
        std::cout<<"PASS three manual EQ bands and independent Auto/Manual modes\n";
    }
    {
        const CompressorCurve curve(.1f,4.f);
        require(curve.gain(.06f)==1.f,"soft knee leaves signals below it alone");
        require(curve.gain(.09f)<1.f&&curve.gain(.09f)>curve.gain(.11f),"soft knee enters compression gradually");
        for(float edge:{.07079458f,.14125375f}){
            require(std::abs(curve.gain(edge-.000001f)-curve.gain(edge+.000001f))<.0001f,
                    "soft knee boundaries are continuous");
        }

        for(float ratio:{1.f,2.f,4.f,6.f}){
            const CompressorCurve check(.1f,ratio);
            for(int i=0;i<=60;++i){
                const float dbAboveThreshold=-3.f+static_cast<float>(i)*.1f;
                const float kneePosition=dbAboveThreshold+3.f;
                const float reference=(1.f/ratio-1.f)*kneePosition*kneePosition/12.f;
                const float measured=db(check.gain(.1f*amp(dbAboveThreshold)));
                require(std::abs(measured-reference)<.15f,"efficient knee matches its dB reference");
            }
        }
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        Settings s=neutral();
        s.compressor=true;
        s.autoCompressor=false;
        s.compressorThresholdDb=-20.f;
        s.compressorRatio=4.f;
        e.prepare(48000,1);
        std::vector<float> x(48000,.3f);
        run(e,x,s);
        require(std::abs(rms(x,24000)-.1f*std::pow(3.f,.25f))<.0002f,
                "manual compressor follows the selected threshold and ratio");
        s.autoCompressor=true;
        e.restore({-58,-25,-43,-22});
        std::vector<float> block(128);
        run(e,block,s);
        const float gentle=e.meter.compressorRatio.load();
        e.restore({-58,-25,-43,-7});
        run(e,block,s);
        require(e.meter.compressorRatio.load()>gentle+.5f,"auto compression adapts to wider speech dynamics");
        require(e.meter.compressorThresholdDb.load()>-20.f,"auto threshold leaves loud-voice headroom");
        std::cout<<"PASS soft knee, manual transfer curve, and automatic threshold and ratio\n";
    }
    {
        const auto engine = std::make_unique<Engine>();
        auto& e = *engine;
        Settings s=neutral();
        s.compressor=true;
        s.autoCompressor=false;
        s.compressorThresholdDb=-24.f;
        s.compressorRatio=4.f;
        std::vector<float> bright(48000);
        for(int i=0;i<48000;++i)bright[static_cast<std::size_t>(i)]=.25f*std::sin(2*pi*8000.f*i/48000.f);
        auto processed=bright;
        e.prepare(48000,1);
        run(e,processed,s);
        const auto before=e.meter.compressionReduction.load();
        e.prepare(48000,1);
        s.deesser=true;
        run(e,bright,s);
        require(e.meter.compressionReduction.load()<before-.7f,"de-esser feeds the compressor");

        e.prepare(48000,1);
        s=neutral();
        s.tone=true;s.autoEQ=false;s.eqDb={0.f,0.f,6.f};
        s.gain=true;s.targetDb=-14.f;s.ceilingDb=-6.f;
        e.restore({-58,-40});
        auto loud=tone(48000,1,.85f);
        run(e,loud,s);
        require(*std::max_element(loud.begin(),loud.end())<=amp(-6.f)+.0001f,
                "limiter follows EQ and makeup gain");
        std::cout<<"PASS de-esser before compressor and limiter after gain\n";
    }
    {
        for(int rate:{44100,96000}){
            const auto engine = std::make_unique<Engine>();
            auto& e = *engine;
            e.prepare(rate,2);
            e.restore({-55.f,-24.f,-41.f,-9.f,{-2.2f,-.9f,1.8f},true});
            Settings s;
            s.ceilingDb=-6.f;
            s.targetDb=-14.f;
            std::array<float,512> left{},right{};
            float* channels[]={left.data(),right.data()};
            int position=0;
            for(int block=0;block<360;++block){
                const int length=1+(block*113)%512;
                const float extreme=block%2==0?6.f:-6.f;
                s.eqDb={extreme,-extreme,extreme};
                s.autoEQ=block%3!=0;
                s.autoCompressor=block%5!=0;
                s.compressorThresholdDb=block%2==0?-45.f:-6.f;
                s.compressorRatio=block%2==0?6.f:1.f;
                s.compression=block%3==0?0.f:1.f;
                s.enabled=block%7!=0;
                s.tone=block%11!=0;
                for(int i=0;i<length;++i){
                    const float time=static_cast<float>(position+i)/static_cast<float>(rate);
                    left[static_cast<std::size_t>(i)]=.27f*std::sin(2.f*pi*200.f*time)
                                                     +.06f*std::sin(2.f*pi*4400.f*time);
                    right[static_cast<std::size_t>(i)]=0.f;
                }
                e.process(channels,2,length,s);
                position+=length;
                for(int i=0;i<length;++i){
                    const auto index=static_cast<std::size_t>(i);
                    require(std::isfinite(left[index])&&std::abs(left[index])<=amp(-6.f)+.0001f,
                            "automated tuning stays finite and below the ceiling");
                    require(std::abs(right[index])<1.e-7f,"tuning does not leak into the silent stereo channel");
                }
            }
        }
        std::cout<<"PASS rapid tuning automation, bypass transitions and stereo isolation at 44.1 and 96 kHz\n";
    }
    {
        // Switching noise removal off while talking crossfades to the original mic.
        for(int rate:{48000,96000}){
            const auto phrase=voice(rate,2.5,.06f);
            const auto render=[&](bool turnOff,std::size_t at){
                const auto e=std::make_unique<Engine>();e->prepare(rate,1);
                auto x=phrase;Settings s=neutral();s.denoise=true;s.noiseAmount=1.f;
                for(std::size_t p=0;p<x.size();){
                    if(turnOff&&p>=at)s.denoise=false;
                    const int n=static_cast<int>(std::min<std::size_t>(128,x.size()-p));float* ptr[]={x.data()+p};
                    e->process(ptr,1,n,s);p+=static_cast<std::size_t>(n);
                }
                return x;
            };
            const auto steady=render(false,0);
            for(std::size_t block:{600,637,681,713}){
                const auto at=block*128*static_cast<std::size_t>(rate/48000);
                const auto off=render(true,at);
                float jump=0;for(std::size_t i=at;i<at+8;++i)jump=std::max(jump,std::abs(off[i]-steady[i]));
                require(jump<.004f,"noise removal switches off without a jump");
            }
        }
        std::cout<<"PASS noise removal switches off without a dropout\n";
    }
    {
        // Setup without a pause keeps the last room level. The result must still load from a preset.
        for(float level:{.0018f,.003f,.006f,.05f}){
            const auto e=std::make_unique<Engine>();e->prepare(48000,1);
            auto x=voice(48000,12,level);e->startCalibration();run(*e,x,Settings{});
            if(e->meter.stage.load()!=Stage::complete)continue;
            const auto c=e->calibration();e->restore(c);const auto r=e->calibration();
            require(c.guided()&&r.guided()&&r.quietDb==c.quietDb&&r.loudDb==c.loudDb&&r.floorDb==c.floorDb&&r.eqMeasured==c.eqMeasured,
                "a finished setup survives saving and loading");
        }
        std::cout<<"PASS a finished setup survives saving and loading\n";
    }
    {
        // The reported failure: silent typing must be digital silence, not just quiet.
        for(float strength:{.75f,1.f})for(float peak:{.015f,.06f,.25f}){
            constexpr int rate=48000;
            const auto e=std::make_unique<Engine>();
            e->prepare(rate,1);e->restore({-60,-26,-40,-15});
            std::vector<float> x(rate*12);
            std::mt19937 r(5);std::normal_distribution<float> floor(0.f,.0004f);for(float& v:x)v=floor(r);
            addKeys(x,rate,0,x.size(),peak,9,41);
            Settings s;s.gateAmount=strength;run(*e,x,s,128);
            require(std::all_of(x.begin(),x.end(),[](float v){return v==0.f;}),"typing without speech is exactly silent");
        }
        std::cout<<"PASS 12 s of typing at three levels is exact digital silence at default and maximum strength\n";
    }
    {
        for(int rate:{44100,48000,96000}){
            const auto e=std::make_unique<Engine>();
            e->prepare(rate,1);e->restore({-60,-26,-40,-15});
            const auto second=static_cast<std::size_t>(rate);
            std::vector<float> x(second*7);
            for(const auto [start,level]:{std::pair{std::size_t{1},.05f},std::pair{std::size_t{4},.012f}}){
                const auto phrase=voice(rate,1.4,level);
                std::copy(phrase.begin(),phrase.end(),x.begin()+static_cast<std::ptrdiff_t>(start*second));
            }
            auto noisy=x;addKeys(noisy,rate,0,noisy.size(),.04f,8,17);
            auto out=noisy;Settings s=neutral();s.denoise=s.gate=true;run(*e,out,s,128);
            const int d=e->latency();
            const auto end=second+second*14/10;
            const double loud=changeDb(x,out,second+second/20,end,d),soft=changeDb(x,out,4*second+second/20,4*second+second*14/10,d);
            require(loud>-3&&loud<3,"a phrase survives typing");
            require(soft>-4&&soft<4,"a soft phrase survives typing");
            std::size_t last=0;float step=0;
            for(auto i=end+static_cast<std::size_t>(d);i<4*second;++i)if(out[i]!=0.f)last=i;
            require(last>0,"the gate releases after speech, not before");
            const double release=1000.0*static_cast<double>(last-end-static_cast<std::size_t>(d))/rate;
            require(release<350,"typing after a phrase reaches digital silence");
            for(auto i=last-static_cast<std::size_t>(rate/1000);i<=last;++i)step=std::max(step,std::abs(out[i+1]-out[i]));
            require(step<.0005f,"the gate closes without a click");
            std::cout<<"PASS speech over typing at "<<rate<<" Hz: normal "<<loud<<" dB, soft "<<soft<<" dB, digital silence "<<release<<" ms after the last word\n";
        }
    }
    {
        // Denoised audio must sit exactly at the reported latency at every rate.
        for(int rate:{16000,44100,48000,88200,96000,192000}){
            const auto e=std::make_unique<Engine>();
            e->prepare(rate,1);
            auto x=voice(rate,3,.06f);const auto in=x;
            Settings s=neutral();s.denoise=true;s.noiseAmount=1;run(*e,x,s,131);
            double best=-1;int lag=0;
            for(int k=-rate/500;k<=rate/500;++k){
                double c=0;
                for(auto i=static_cast<std::size_t>(rate);i<static_cast<std::size_t>(2*rate);i+=3)
                    c+=static_cast<double>(in[i])*x[static_cast<std::size_t>(static_cast<int>(i)+e->latency()+k)];
                if(c>best){best=c;lag=k;}
            }
            // RNNoise's own rumble filter leads by a few microseconds at any rate.
            require(std::abs(lag)<=static_cast<int>(std::ceil(rate*20e-6)),"denoised voice is aligned with the original");
            std::cout<<"PASS denoised voice aligned at "<<rate<<" Hz, latency "<<e->latency()<<" samples ("<<1000.0*e->latency()/rate<<" ms)\n";
        }
    }
    {
        constexpr int rate=48000;
        auto talk=voice(rate,4,.05f);const auto other=voice(rate,4,.05f,210);
        addKeys(talk,rate,0,talk.size(),.05f,8,3);
        auto render=[&](std::vector<float> a,std::vector<float> b,int channels){
            const auto e=std::make_unique<Engine>();e->prepare(rate,channels);
            for(std::size_t p=0;p<a.size();p+=160){float* c[]={a.data()+p,b.data()+p};e->process(c,channels,160,Settings{});}
            return std::pair{a,b};
        };
        const auto mono=render(talk,talk,1).first;const auto same=render(talk,talk,2);
        require(same.first==mono&&same.second==mono,"one mic on both channels sounds the same as mono");
        // Channels that start identical and then differ must separate cleanly.
        auto split=talk;std::copy(other.begin()+2*rate,other.end(),split.begin()+2*rate);
        const auto both=render(talk,split,2);
        double cross=0,power=0;
        for(std::size_t i=3*rate;i<4*rate;++i){cross+=both.first[i]*both.second[i];power+=both.first[i]*both.first[i];}
        require(power>0&&std::abs(cross/power)<.5,"different stereo channels stay separate");
        std::cout<<"PASS dual mono matches mono, and stereo channels separate when they differ\n";
    }
    {
        // Processed must not keep a trace of the mic after an Original comparison.
        constexpr int rate=48000;
        const auto e=std::make_unique<Engine>();e->prepare(rate,1);
        std::vector<float> x(rate*4);addKeys(x,rate,0,x.size(),.1f,9,8);
        Settings s;s.enabled=false;std::vector<float> first(x.begin(),x.begin()+rate),rest(x.begin()+rate,x.end());
        const auto in=first;run(*e,first,s);
        for(std::size_t i=rate/2;i<rate;++i)require(first[i]==in[i-static_cast<std::size_t>(e->latency())],"Original is the untouched, delayed mic");
        s.enabled=true;run(*e,rest,s,128);
        require(std::all_of(rest.begin()+rate/2,rest.end(),[](float v){return v==0.f;}),"Processed returns to exact silence");
        std::cout<<"PASS Original is bit-exact and Processed returns to digital silence within 500 ms\n";
    }
    {
        for(int rate:{44100,48000,96000}){
            const auto e=std::make_unique<Engine>();e->prepare(rate,2);
            auto x=voice(rate,2,.05f);auto y=x;y[static_cast<std::size_t>(rate)]+=.01f;
            Settings s;const auto before=allocations.load();
            for(std::size_t p=0,k=0;p+512<x.size();p+=512,++k){
                s.enabled=k%40<30;s.denoise=k%23<18;s.gate=k%17<14;
                if(k==50)e->startCalibration();if(k==90)e->restore({-60,-26,-40,-15});
                float* c[]={x.data()+p,y.data()+p};e->process(c,2,512,s);
            }
            require(allocations.load()==before,"processing never allocates");
        }
        std::cout<<"PASS no C++ heap allocation while processing, switching modules, calibrating or restoring\n";
    }
    {
        SpeechGate gate;const SpeechGate::Config c;
        for(int i=0;i<500;++i)require(!gate.update({i%10==0?.95f:.02f,-30.f,-60.f,-30.f},c),"isolated detector blips stay closed");
        for(int i=0;i<200;++i)require(!gate.update({.99f,-75.f,-80.f,-75.f},c),"an inaudible residue stays closed");
        gate.reset();
        for(int i=0;i<200;++i)require(!gate.update({.99f,-40.f,-30.f,-40.f},c),"a bass-dominated thump stays closed");
        gate.reset();
        for(int i=0;i<200;++i)require(!gate.update({.95f,-50.f,-70.f,-25.f},c),"keys that fool the detector but not the denoiser stay closed");
        gate.reset();int opened=0;
        while(!gate.update({.98f,-40.f,-50.f,-40.f},c))require(++opened<4,"clear speech opens within 30 ms");
        for(int i=0;i<30;++i)gate.update({.98f,-40.f,-50.f,-40.f},c);
        for(int i=0;i<10;++i)require(gate.update({.05f,-40.f,-50.f,-40.f},c),"short gaps between words stay open");
        int closing=10;while(gate.update({.05f,-40.f,-50.f,-40.f},c))++closing;
        require(closing<=c.holdFrames,"the hold ends");
        // Another voice: same speech evidence, but well below the user or missing the low end.
        SpeechGate::Config near=c;near.rangeDb=9.f;near.levelDb=-70.f;gate.reset();gate.setVoice(-30.f,-5.f);
        for(int i=0;i<3000;++i)require(!gate.update({.98f,-43.f,-55.f,-43.f,-48.f},near),"a voice across the room stays out however long it talks");
        require(gate.voiceDb()==-30.f,"a rejected voice teaches the gate nothing");
        int leaked=0;for(int i=0;i<3000;++i)leaked+=gate.update({.98f,-32.f,-55.f,-32.f,-52.f},near);
        require(leaked<65,"a nearby phone speaker is recognised by its missing low end");
        for(int i=0;i<60;++i)gate.update({.02f,-80.f,-80.f,-80.f},near);
        opened=0;while(!gate.update({.98f,-31.f,-45.f,-31.f,-36.f},near))require(++opened<8,"the user still opens straight away");
        int tail=0;while(gate.update({.98f,-45.f,-55.f,-45.f,-50.f},near))require(++tail<80,"another voice cannot hold the gate open after the user");
        for(int i=0;i<60;++i)gate.update({.02f,-80.f,-80.f,-80.f},near);
        opened=0;while(!gate.update({.98f,-29.f,-55.f,-29.f,-52.f},near))require(++opened<8,"a raised, thin voice at the user's level opens");
        for(int i=0;i<300;++i)require(gate.update({.98f,-29.f,-55.f,-29.f,-52.f},near),"and stays open");
        std::cout<<"PASS gate keeps distant voices and phone speakers out\n";
        std::cout<<"PASS gate needs sustained, audible, voice-band speech and holds through short gaps\n";
    }
    std::cout<<"ALL CORE TESTS PASSED\n";
}
