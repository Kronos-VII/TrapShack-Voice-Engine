#include "KeyboardCleanup.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include "rnnoise.h"

namespace tve {
namespace {
constexpr double pi=3.14159265358979323846;
constexpr int ringMask=2047;
float powerDb(float power) noexcept {return 10.f*std::log10(power+1.e-12f);}
double besselI0(double x) noexcept {
    double sum=1,term=1;
    for(int k=1;k<30;++k){term*=(x/(2*k))*(x/(2*k));sum+=term;}
    return sum;
}
}

void SpeechGate::reset() noexcept {const float v=voice,b=body;const int n=learned;*this={};voice=v;body=b;learned=n;}

// Follow the user, not whoever else is talking. Only speech that got through
// counts, so a quiet phone call never pulls the level down to itself.
void SpeechGate::learn(float p) noexcept {
    if(p<0.8f||syllable<=unknown)return;
    if(voice<=unknown){voice=syllable;learned=0;return;}
    const float now=10.f*std::log10((bodyPower+1.e-14f)/(voicePower+1.e-14f));
    if(bodyFrames>=15)body=body<=unknown?now:body+(learned<settled?0.02f:0.002f)*(now-body);
    const float d=syllable-voice;
    if(learned<settled){++learned;voice+=d>0?0.10f:-0.03f;return;}
    // A clearly louder voice means an early guess was somebody else. Rising
    // stops 9 dB short, so one shout cannot lock out normal speech.
    if(d>9.f)voice+=0.02f;
    else voice+=d>0?0.001f:-0.0004f;
}

bool SpeechGate::update(const Frame& f,const Config& c) noexcept {
    constexpr int conversation=150;     // 1.5 s
    constexpr int established=15;       // 150 ms of confirmed speech
    constexpr int probationHold=6;
    const float p=std::clamp(f.probability,0.f,1.f);
    if(hold>0){
        spoken=p>0.4f?spoken+1:spoken;
        // Until speech is established, let go quickly: a key that fooled the
        // detector for a moment must not hold the mic open.
        if(p>0.4f)hold=spoken>=established?c.holdFrames:std::min(c.holdFrames,probationHold);
        else --hold;
        idle=0;
        if(hold==0){evidence=0.f;audible=0;spoken=0;}
    } else {
        idle=std::min(idle+1,conversation);
        evidence=std::max(0.f,evidence+std::clamp(std::log((p+1.e-4f)/(1.0001f-p)),-3.f,4.5f));
        if(evidence>=(idle<conversation?c.evidence:c.idleEvidence)){
            hold=std::min(c.holdFrames,probationHold);
            spoken=0;
        }
    }
    // Syllables swing by 10 dB or more. Compare their peaks, not single frames.
    syllable=std::max(syllable-0.6f,p>0.5f?f.voiceDb:unknown);
    if(syllable<-150.f)syllable=unknown;
    if(p>0.5f){
        const float mix=std::max(0.035f,1.f/static_cast<float>(++bodyFrames));
        bodyPower+=mix*(std::pow(10.f,0.1f*f.bodyDb)-bodyPower);
        voicePower+=mix*(std::pow(10.f,0.1f*f.voiceDb)-voicePower);
    }
    if(hold==0){near=0;bodyFrames=0;return false;}
    const float level=c.levelDb-(audible>0?8.f:0.f);
    // A desk thump leaves mostly bass. Be strict about that when opening, and
    // lenient once talking so close, deep voices keep their full words.
    const bool clear=f.voiceDb>level&&f.bassDb<f.voiceDb+(audible>0?12.f:2.f);
    // Word endings may fall below the limit for a moment, but another voice
    // cannot keep the mic open once the user has stopped.
    constexpr int trailing=35;
    const bool focus=c.rangeDb>0.f&&voice>unknown&&learned>=50;
    const bool thin=body>unknown&&bodyFrames>=15&&10.f*std::log10((bodyPower+1.e-14f)/(voicePower+1.e-14f))<body-c.bodyDropDb;
    // Raising the pitch thins a voice too, so a thin one is not shut out. It has
    // to be nearly as loud as the user, which a phone in the room is not.
    const float range=thin?std::min(c.rangeDb,c.thinRangeDb):c.rangeDb;
    const bool like=focus&&syllable>voice-range;
    if(!focus||like)near=trailing;
    else if(near>0)--near;
    // The denoiser takes a lot out of an echoey voice. Allow that at the user's
    // level, and be strict with anything else.
    const bool kept=f.voiceDb>f.rawVoiceDb-(audible>0?14.f:9.f)-(like?c.echoDb:0.f);
    if(clear&&kept&&near>0)audible=c.holdFrames;
    else if(audible>0)--audible;
    if(near==0)audible=std::min(audible,3);
    if(audible>0)learn(p);
    return audible>0;
}

void KeyboardCleanup::Deleter::operator()(DenoiseState* s) const noexcept {rnnoise_destroy(s);}
KeyboardCleanup::KeyboardCleanup()=default;
KeyboardCleanup::~KeyboardCleanup()=default;

void KeyboardCleanup::design(Bank& bank,int phases,int length,double cutoff,double scale){
    bank.phases=phases;bank.length=length;
    bank.taps.assign(static_cast<std::size_t>(phases)*static_cast<std::size_t>(length),0.f);
    constexpr double beta=7.0;
    const double half=length/2.0;
    for(int phase=0;phase<phases;++phase){
        // Row value j weights the sample at offset j-(length/2-1) from floor(position).
        double sum=0;
        std::vector<double> row(static_cast<std::size_t>(length));
        for(int j=0;j<length;++j){
            const double t=j-(length/2-1)-static_cast<double>(phase)/phases;
            const double x=2*pi*cutoff*t;
            const double sinc=std::abs(x)<1.e-9?1:std::sin(x)/x;
            const double r=t/half;
            const double w=std::abs(r)>=1?0:besselI0(beta*std::sqrt(1-r*r))/besselI0(beta);
            row[static_cast<std::size_t>(j)]=sinc*w;sum+=row[static_cast<std::size_t>(j)];
        }
        for(int j=0;j<length;++j)
            bank.taps[static_cast<std::size_t>(phase*length+j)]=static_cast<float>(scale*row[static_cast<std::size_t>(j)]/sum);
    }
}

void KeyboardCleanup::prepare(double sampleRate,int channelCount){
    const int rate=static_cast<int>(std::lround(sampleRate));
    channels=std::clamp(channelCount,1,2);
    direct=rate==48000;
    if(!pristine)pristine.reset(rnnoise_create(nullptr));
    for(auto& c:channel)if(!c.state)c.state.reset(rnnoise_create(nullptr));
    scratch.assign(frameSize,0.f);
    const auto alpha=[](double hz){return static_cast<float>(1-std::exp(-2*pi*hz/48000));};
    hpAlpha=alpha(250);lpAlpha=alpha(4000);bassAlpha=alpha(180);
    if(direct){
        delay=modelDelay+fadeLead;
        historySize=0;
        for(auto& c:channel)c.history.clear();
    } else {
        const int g=std::gcd(rate,48000);
        stepNum=rate/g;stepDen=48000/g;
        const double ratio=static_cast<double>(rate)/48000;
        const double low=std::min(1.0,ratio);
        const int downHalf=static_cast<int>(std::ceil(halfTaps*std::max(1.0,ratio)));
        const int upHalf=static_cast<int>(std::ceil(halfTaps/low));
        design(down,stepDen,2*downHalf,0.46*low/ratio,1.0);
        design(up,stepNum,2*upHalf,0.46*low,1.0);
        delay=static_cast<int>(std::ceil(ratio*(modelDelay+fadeLead+upHalf+1)))+downHalf+2;
        historySize=2*downHalf;
        for(auto& c:channel)c.history.assign(static_cast<std::size_t>(2*historySize),0.f);
    }
    reset();
}

void KeyboardCleanup::copyState(Channel& to,const Channel& from) noexcept {
    std::memcpy(to.state.get(),from.state.get(),static_cast<std::size_t>(rnnoise_get_size()));
}

void KeyboardCleanup::reset() noexcept {
    for(auto& c:channel){
        // Same as rnnoise_init, without repeating its weight table lookup.
        if(c.state)std::memcpy(c.state.get(),pristine.get(),static_cast<std::size_t>(rnnoise_get_size()));
        c.in.fill(0);c.out.fill(0);c.band={};c.pendingEnergy={};c.pendingVoice={};
        std::fill(c.history.begin(),c.history.end(),0.f);
    }
    gate.reset();
    probability=reduction=0.f;open=false;linked=true;identicalFrames=0;
    fill=0;historyPos=0;
    if(direct){
        writeRing=0;readRing=(writeRing-frameSize-fadeLead)&ringMask;
        return;
    }
    // Denoised ring index k holds the signal from 48 kHz time k-2*frameSize.
    // Host sample n reads 48 kHz time (n-delay)*stepDen/stepNum.
    writeRing=0;downPhase=0;
    downCountdown=historySize/2+1;
    const long long numerator=-static_cast<long long>(delay)*stepDen;
    long long whole=numerator/stepNum, rest=numerator%stepNum;
    if(rest<0){rest+=stepNum;--whole;}
    upPhase=static_cast<int>(rest);
    readRing=static_cast<int>((whole+2*frameSize)&ringMask);
}

void KeyboardCleanup::frame() noexcept {
    float speech=0.f,voice=-120.f,bass=-120.f,low=-120.f,rawVoice=-120.f,before=0.f,after=0.f;
    // Many hosts carry one mic on both channels. Run the model once for those.
    const bool same=channels==1||channel[0].in==channel[1].in;
    if(channels==2){
        if(!same){
            if(linked)copyState(channel[1],channel[0]);
            linked=false;identicalFrames=0;
        } else if(!linked&&!open&&++identicalFrames>=100)linked=true;
    }

    for(int ch=0;ch<channels;++ch){
        auto& c=channel[static_cast<std::size_t>(ch)];
        if(ch==1&&linked){
            for(int i=0;i<frameSize;++i){
                const auto at=static_cast<std::size_t>((writeRing+i)&ringMask);
                c.out[at]=channel[0].out[at];
            }
            c.band=channel[0].band;c.pendingEnergy=channel[0].pendingEnergy;c.pendingVoice=channel[0].pendingVoice;
            break;
        }
        float energy=0.f,rawPower=0.f;
        for(int i=0;i<frameSize;++i){
            const float x=c.in[static_cast<std::size_t>(i)];
            energy+=x*x;
            c.band.rawHp+=hpAlpha*(x-c.band.rawHp);
            c.band.rawLp+=lpAlpha*((x-c.band.rawHp)-c.band.rawLp);
            rawPower+=c.band.rawLp*c.band.rawLp;
            scratch[static_cast<std::size_t>(i)]=x*32768.f;
        }
        speech=std::max(speech,rnnoise_process_frame(c.state.get(),scratch.data(),scratch.data()));
        float voicePower=0.f,bassPower=0.f,outPower=0.f,bodyPower=0.f;
        for(int i=0;i<frameSize;++i){
            float y=scratch[static_cast<std::size_t>(i)]/32768.f;
            if(!std::isfinite(y))y=0.f;
            c.out[static_cast<std::size_t>((writeRing+i)&ringMask)]=y;
            c.band.hp+=hpAlpha*(y-c.band.hp);
            c.band.lp+=lpAlpha*((y-c.band.hp)-c.band.lp);
            c.band.bass+=bassAlpha*(y-c.band.bass);
            voicePower+=c.band.lp*c.band.lp;
            bassPower+=c.band.bass*c.band.bass;
            // Fourth-order Butterworth low-pass at 200 Hz, 48 kHz.
            auto& z=c.band.body;
            float b=y;
            for(int k=0;k<2;++k){
                constexpr float gain[]={1.6729167e-4f,1.6963816e-4f},a1[]={-1.95210428f,-1.97948519f},a2[]={0.95277345f,0.98016374f};
                const float in=gain[k]*b;b=in+z[static_cast<std::size_t>(2*k)];
                z[static_cast<std::size_t>(2*k)]=2.f*in-a1[k]*b+z[static_cast<std::size_t>(2*k+1)];
                z[static_cast<std::size_t>(2*k+1)]=in-a2[k]*b;
            }
            bodyPower+=b*b;
            outPower+=y*y;
        }
        voice=std::max(voice,powerDb(voicePower/frameSize));
        bass=std::max(bass,powerDb(bassPower/frameSize));
        low=std::max(low,powerDb(bodyPower/frameSize));
        // The model returns the frame from two calls ago, so compare with that input.
        rawVoice=std::max(rawVoice,powerDb(c.pendingVoice[1]/frameSize));
        c.pendingVoice[1]=c.pendingVoice[0];c.pendingVoice[0]=rawPower;
        before+=c.pendingEnergy[1];after+=outPower;
        c.pendingEnergy[1]=c.pendingEnergy[0];c.pendingEnergy[0]=energy;
    }
    writeRing=(writeRing+frameSize)&ringMask;
    probability=speech;
    reduction=before>1.e-7f?std::clamp(10.f*std::log10((before+1.e-10f)/(after+1.e-10f)),0.f,60.f):0.f;
    open=gate.update({speech,voice,bass,rawVoice,low},gateConfig);
}

void KeyboardCleanup::push48(const std::array<float,2>& x) noexcept {
    for(int ch=0;ch<channels;++ch)
        channel[static_cast<std::size_t>(ch)].in[static_cast<std::size_t>(fill)]=x[static_cast<std::size_t>(ch)];
    if(++fill==frameSize){fill=0;frame();}
}

void KeyboardCleanup::process(const std::array<float,2>& in,std::array<float,2>& out) noexcept {
    if(direct){
        for(int ch=0;ch<channels;++ch)
            out[static_cast<std::size_t>(ch)]=channel[static_cast<std::size_t>(ch)].out[static_cast<std::size_t>(readRing)];
        readRing=(readRing+1)&ringMask;
        push48(in);
        return;
    }

    for(int ch=0;ch<channels;++ch){
        auto& h=channel[static_cast<std::size_t>(ch)].history;
        h[static_cast<std::size_t>(historyPos)]=h[static_cast<std::size_t>(historyPos+historySize)]=in[static_cast<std::size_t>(ch)];
    }
    historyPos=historyPos+1==historySize?0:historyPos+1;
    // Emit every 48 kHz sample whose filter support has now fully arrived.
    --downCountdown;
    while(downCountdown<=0){
        std::array<float,2> x{};
        const float* taps=down.taps.data()+static_cast<std::size_t>(downPhase)*static_cast<std::size_t>(down.length);
        for(int ch=0;ch<channels;++ch){
            const float* h=channel[static_cast<std::size_t>(ch)].history.data()+historyPos;
            float sum=0.f;
            for(int j=0;j<down.length;++j)sum+=taps[j]*h[j];
            x[static_cast<std::size_t>(ch)]=sum;
        }
        push48(x);
        downPhase+=stepNum;
        downCountdown+=downPhase/stepDen;
        downPhase%=stepDen;
    }
    const float* taps=up.taps.data()+static_cast<std::size_t>(upPhase)*static_cast<std::size_t>(up.length);
    const int first=readRing-(up.length/2-1);
    for(int ch=0;ch<channels;++ch){
        const auto& ring=channel[static_cast<std::size_t>(ch)].out;
        float sum=0.f;
        for(int j=0;j<up.length;++j)sum+=taps[j]*ring[static_cast<std::size_t>((first+j)&ringMask)];
        out[static_cast<std::size_t>(ch)]=sum;
    }
    upPhase+=stepDen;
    readRing=(readRing+upPhase/stepNum)&ringMask;
    upPhase%=stepNum;
}
}
