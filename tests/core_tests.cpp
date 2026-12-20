#include "VoiceDSP.h"
#include <cassert>
#include <chrono>
#include <iostream>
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

int main(){
    std::cout<<std::fixed<<std::setprecision(3);
    for(int rate:{44100,48000,96000,192000}){
        Engine e;e.prepare(rate,1);std::vector<float> x(rate/2);
        for(size_t i=0;i<x.size();++i)x[i]=0.14f*std::sin(2*pi*440*i/rate)+0.04f*std::sin(2*pi*2310*i/rate);
        auto original=x;run(e,x,neutral(),137);
        float err=0;for(size_t i=e.latency();i<x.size();++i)err=std::max(err,std::abs(x[i]-original[i-e.latency()]));
        require(err<0.0001f,"STFT unity latency / reconstruction");std::cout<<"PASS reconstruction "<<rate<<" Hz, delay "<<e.latency()<<" samples, error "<<err<<"\n";
    }
    {
        Engine e;e.prepare(48000,1);e.startCalibration();Settings s=neutral();s.denoise=true;s.noiseAmount=.85f;s.gate=false;
        std::mt19937 rng(11);std::uniform_real_distribution<float> rand(-1,1);
        std::vector<float> room(48000*3);for(auto& a:room)a=.003f*rand(rng);run(e,room,s);
        require(e.meter.stage.load()==Stage::normal,"room completes");
        auto normal=tone(48000,4,.10f);
        auto quiet=tone(48000,3,.026f);
        auto loud=tone(48000,3,.30f);
        run(e,normal,s,67);
        require(e.meter.stage.load()==Stage::quiet,"normal speech advances to quiet capture");
        run(e,quiet,s,257);
        require(e.meter.stage.load()==Stage::loud,"quiet speech advances to loud capture");
        run(e,loud,s,191);
        require(e.meter.stage.load()==Stage::complete,"valid guided calibration");
        const auto c=e.calibration();
        require(c.guided()&&c.floorDb<-49&&c.quietDb<c.voiceDb&&c.voiceDb<c.loudDb,"calibrated levels");
        std::cout<<"PASS guided calibration, room "<<c.floorDb<<" dBFS, quiet "<<c.quietDb
                 <<" dBFS, normal "<<c.voiceDb<<" dBFS, loud "<<c.loudDb<<" dBFS\n";
        e.prepare(96000,1);
        require(e.calibration().quietDb==c.quietDb&&e.calibration().loudDb==c.loudDb,"guided levels survive host sample rate changes");
        e.prepare(48000,1);
        // Relearn the transient spectral profile at the active sample rate.
        e.startCalibration();
        std::vector<float> newRoom(48000*3);
        for(auto& a:newRoom)a=.003f*rand(rng);
        run(e,newRoom,s);
        normal=tone(48000,4,.10f);run(e,normal,s);
        quiet=tone(48000,3,.026f);run(e,quiet,s);
        loud=tone(48000,3,.30f);run(e,loud,s);
        require(e.meter.stage.load()==Stage::complete,"guided calibration can be repeated");
        std::vector<float> noise(48000*4);for(auto& a:noise)a=.003f*rand(rng);auto raw=noise;run(e,noise,s);
        float suppression=db(rms(raw,48000*2)/rms(noise,48000*2));require(suppression>3,"spectral noise suppression");std::cout<<"PASS stationary noise attenuation "<<suppression<<" dB (synthetic white noise, gate off)\n";
        e.startCalibration();std::vector<float> silent(48000*7,0);run(e,silent,s);
        require(e.meter.stage.load()==Stage::rejected,"reject silent enrollment");
        require(e.meter.calibrationIssue.load()==CalibrationIssue::tooShort,"show an actionable no-speech result");
        require(std::abs(e.calibration().floorDb-c.floorDb)<.01f&&e.calibration().quietDb==c.quietDb,
                "failed calibration preserves the previous guided profile");
        std::cout<<"PASS reject invalid calibration\n";
        e.startCalibration();std::vector<float> block(512,0);run(e,block,s);e.cancelCalibration();run(e,block,s);require(e.meter.stage.load()==Stage::idle,"cancel calibration");std::cout<<"PASS cancel calibration\n";
    }
    {
        Engine e;e.prepare(48000,1);Settings s=neutral();s.gate=true;std::vector<float> noise(48000*2,.0001f);run(e,noise,s);
        require(rms(noise,48000)<.00002f,"gate attenuation");
        std::vector<float> talk(48000);for(size_t i=0;i<talk.size();++i)talk[i]=.08f*std::sin(2*pi*300*i/48000);auto raw=talk;run(e,talk,s);
        require(rms(talk,24000)>.95f*rms(raw,24000),"gate speech preservation");std::cout<<"PASS gate attenuates low signal, passes strong speech surrogate\n";
    }
    {
        Engine e;e.prepare(48000,2);Settings s;std::mt19937 r(123);std::uniform_real_distribution<float> d(-2,2);
        std::array<float,1024> a{},b{};float* ptr[]={a.data(),b.data()};
        auto start=std::chrono::steady_clock::now();
        constexpr int blocks=3000;
        for(int k=0;k<blocks;++k){int n=1+(k*37)%1024;for(int i=0;i<n;++i){a[i]=d(r);b[i]=d(r);}if(k==4)a[0]=std::numeric_limits<float>::quiet_NaN();e.process(ptr,2,n,s);for(int i=0;i<n;++i){require(std::isfinite(a[i])&&std::isfinite(b[i]),"finite outputs");require(std::abs(a[i])<=amp(-1)+.0001f&&std::abs(b[i])<=amp(-1)+.0001f,"limiter ceiling");}}
        double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();std::cout<<"PASS stereo random blocks, limiter and NaN protection; "<<elapsed<<" seconds wall time for ~32 seconds audio\n";
    }
    {
        Engine e;e.prepare(48000,1);Settings s;s.enabled=false;std::vector<float> x(48000);for(size_t i=0;i<x.size();++i)x[i]=.1f*std::sin(2*pi*500*i/48000);auto raw=x;run(e,x,s);
        float err=0;for(size_t i=24000;i<x.size();++i)err=std::max(err,std::abs(x[i]-raw[i-e.latency()]));require(err<.00001f,"bypass delayed dry");std::cout<<"PASS latency-aligned internal bypass\n";
    }
    {
        Engine e;e.prepare(48000,1);e.restore({-43,-19});std::vector<float>x(512,0);run(e,x,neutral());require(e.calibration().floorDb==-43&&e.calibration().voiceDb==-19,"restore");e.prepare(96000,1);require(e.calibration().voiceDb==-19,"prepare preserves calibration");std::cout<<"PASS calibration restore across sample rates\n";
    }
    {
        auto wave=[](float freq,float amplitude){std::vector<float>x(48000*3);for(size_t i=0;i<x.size();++i)x[i]=amplitude*std::sin(2*pi*freq*i/48000);return x;};
        Engine e;Settings s=neutral();
        e.prepare(48000,1);auto x=wave(220,.4f);auto raw=x;s.compressor=true;s.compression=1;run(e,x,s);require(rms(x,96000)<.7f*rms(raw,96000),"compressor reduces loud signal");
        e.prepare(48000,1);s=neutral();s.tone=true;x=wave(30,.1f);raw=x;run(e,x,s);require(rms(x,96000)<.5f*rms(raw,96000),"high-pass removes rumble");
        e.prepare(48000,1);s=neutral();s.deesser=true;x=wave(8000,.2f);raw=x;run(e,x,s);require(rms(x,96000)<.9f*rms(raw,96000),"de-esser reduces high frequency");
        e.prepare(48000,1);s=neutral();s.gain=true;e.restore({-58,-32});x=wave(220,.05f);raw=x;run(e,x,s);require(rms(x,96000)>2.f*rms(raw,96000),"calibrated gain increases quiet speech reference");
        std::cout<<"PASS independent compressor, rumble filter, de-esser and gain behavior (synthetic signals)\n";
    }
    {
        Engine e;e.prepare(96000,2);Settings s=neutral();std::array<float,512> a{},b{};float* p[]={a.data(),b.data()};
        a[0]=.25f;b[0]=-.5f;e.process(p,2,512,s);
        for(auto x:a)require(std::abs(x)<.0001f,"first delay half");
        a.fill(0);b.fill(0);e.process(p,2,512,s);
        a.fill(0);b.fill(0);e.process(p,2,512,s);
        require(std::abs(a[0]-.25f)<.0001f&&std::abs(b[0]+.5f)<.0001f,"stereo channel independence and reported latency");
        std::cout<<"PASS stereo impulse preserves distinct channels and exact reported delay\n";
    }
    {
        Engine e;
        e.prepare(8000,1);
        e.cancelCalibration();
        e.startCalibration();
        std::vector<float> room(8000*3,.001f);
        run(e,room,neutral());
        require(e.meter.stage.load()==Stage::normal,"latest calibration command wins");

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
        Engine e;
        e.prepare(48000,2);
        Settings s=neutral();
        s.denoise=true;
        s.noiseAmount=1;
        std::array<float,512> left{},right{};
        float* audio[]={left.data(),right.data()};
        for(int block=0;block<12;++block){
            for(size_t i=0;i<right.size();++i)right[i]=.0005f*std::sin(2*pi*500*(block*right.size()+i)/48000);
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
        Engine e;
        e.prepare(44100,1);
        constexpr Calibration old{-62,-23,-38,-14};
        e.restore(old);
        e.startCalibration();
        std::vector<float> mixedRoom(44100*3,.001f);
        for(std::size_t i=44100;i<44100+66150;++i)
            mixedRoom[i]=.08f*std::sin(2*pi*220.f*static_cast<float>(i)/44100.f);
        run(e,mixedRoom,neutral(),153);
        require(e.meter.calibrationIssue.load()==CalibrationIssue::roomNoise,"reject sustained interruptions in room capture");
        require(e.calibration().quietDb==old.quietDb,"room rejection preserves old calibration");

        e.startCalibration();
        auto room=tone(44100,3,.001f);
        run(e,room,neutral());
        auto normal=tone(44100,4,.065f);
        run(e,normal,neutral());
        auto quiet=tone(44100,3,.012f);
        run(e,quiet,neutral());
        auto loud=tone(44100,3,.25f);
        loud[4400]=1.f;
        run(e,loud,neutral());
        require(e.meter.stage.load()==Stage::rejected&&e.meter.calibrationIssue.load()==CalibrationIssue::clipping,
                "detect a clipped loud callout with a specific reason");
        require(e.calibration().loudDb==old.loudDb,"clipped calibration preserves the old profile");
        std::cout<<"PASS contaminated room and clipped loud speech preserve the active profile\n";
    }
    {
        CalibrationCapture capture;
        capture.start(48000);
        for(int sample=0;sample<48000*3;++sample){
            const bool interruption=sample>=48000&&sample<72000;
            const float x=interruption?.10f*std::sin(2*pi*270.f*sample/48000.f):.001f;
            capture.observe({x,0.f},std::abs(x));
        }
        require(capture.stage==Stage::normal,"a brief sound can leave enough steady room audio");
        require(capture.result.floorDb==-60.f,"brief sound doesn't set the room floor");
        require(!capture.canUseRoomSpectrum(),"skip spectral enrollment after a room interruption");
        std::cout<<"PASS brief room interruption tolerated without learning its spectrum\n";
    }
    {
        Engine e;
        e.prepare(48000,1);
        e.restore({-52,-25,-45,-12});
        Settings s=neutral();
        s.gate=true;
        std::mt19937 random(24);
        std::normal_distribution<float> fan(0.f,amp(-52.f));
        std::vector<float> input(48000*3);
        for(auto& x:input)x=fan(random);
        constexpr std::size_t start=48000, end=start+4800;
        const auto quietSpeech=tone(48000,1,.008f);
        for(std::size_t i=start;i<end;++i)input[i]+=quietSpeech[i-start];
        const auto original=input;
        run(e,input,s,193);
        auto level=[](const auto& signal,std::size_t from,std::size_t to){
            double power=0.;
            for(std::size_t i=from;i<to;++i)power+=signal[i]*signal[i];
            return std::sqrt(power/static_cast<double>(to-from));
        };
        const auto delay=static_cast<std::size_t>(e.latency());
        const auto ratio=[&](std::size_t from,std::size_t to){
            return level(input,from+delay,to+delay)/level(original,from,to);
        };
        const float noiseReduction=db(static_cast<float>(ratio(28800,45600)));
        const float onsetChange=db(static_cast<float>(ratio(start,start+480)));
        const float tailChange=db(static_cast<float>(ratio(end-480,end)));
        require(noiseReduction < -12.f,"gate stays closed on stationary noise with random peaks");
        require(onsetChange > -2.f&&tailChange > -1.f,"quiet speech onset and ending preserved");
        std::cout<<"PASS quiet speech with a fan surrogate, idle "<<noiseReduction
                 <<" dB, onset "<<onsetChange<<" dB, ending "<<tailChange<<" dB\n";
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
                const float level=i<rate*3?0.f:(i<rate*7?1.f:(i<rate*10?.25f:2.5f));
                const float x=room+level*speech;
                // A silent right/left counterpart must not change the EQ decision.
                capture.observe({0.f,x},std::abs(x));
            }
            require(capture.stage==Stage::complete,"complete room and voice capture for EQ");
            require(capture.result.eqMeasured,"measure speech balance without requiring broadband room noise");
            return capture.result;
        };
        const auto muddy=calibrateTone(.12f,.032f,.006f);
        const auto bright=calibrateTone(.021f,.067f,.11f);
        require(muddy.eqDb[0]<-1.f,"automatic EQ reduces excessive bass");
        require(bright.eqDb[2]<-1.f,"automatic EQ reduces excessive brightness");
        Engine e;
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
            Engine e;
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
        Engine e;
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
        Engine e;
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
            Engine e;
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
    std::cout<<"ALL CORE TESTS PASSED\n";
}
