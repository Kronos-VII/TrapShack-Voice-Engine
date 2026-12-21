// Loads the built VST3 the way a host does and checks what a host can see.
//   tve_host_tests <bundle.vst3> [--compare <older bundle.vst3>] [--render in.f32 out.f32] [--bench seconds]
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <numeric>
#include <random>
#if JUCE_WINDOWS
#include <windows.h>
#endif

namespace {
int failures=0;
void check(bool ok,const juce::String& what){
    std::cout<<(ok?"PASS ":"FAIL ")<<what<<std::endl;
    if(!ok)++failures;
}
using Plugin=std::unique_ptr<juce::AudioPluginInstance>;
struct Host {
    juce::VST3PluginFormat format;
    Plugin load(const juce::String& path){
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile(found,path);
        if(found.isEmpty())return {};
        juce::String error;
        auto p=format.createInstanceFromDescription(*found[0],48000,512,error);
        if(!p)std::cout<<error<<std::endl;
        return p;
    }
};
bool prepare(juce::AudioPluginInstance& p,int channels,double rate,int block){
    p.releaseResources();
    juce::AudioProcessor::BusesLayout l;
    const auto set=channels==1?juce::AudioChannelSet::mono():juce::AudioChannelSet::stereo();
    l.inputBuses.add(set);l.outputBuses.add(set);
    if(!p.setBusesLayout(l))return false;
    p.setRateAndBufferSizeDetails(rate,block);
    p.prepareToPlay(rate,block);
    return true;
}
juce::AudioProcessorParameter* find(juce::AudioPluginInstance& p,const juce::String& name){
    for(auto* q:p.getParameters())if(q->getName(64)==name)return q;
    return nullptr;
}
void render(juce::AudioPluginInstance& p,juce::AudioBuffer<float>& a,int block){
    juce::MidiBuffer midi;
    for(int at=0;at<a.getNumSamples();at+=block){
        const int n=(std::min)(block,a.getNumSamples()-at);
        juce::AudioBuffer<float> part(a.getArrayOfWritePointers(),a.getNumChannels(),at,n);
        p.processBlock(part,midi);
    }
}
juce::AudioBuffer<float> typing(int channels,double rate,double seconds){
    juce::AudioBuffer<float> a(channels,static_cast<int>(rate*seconds));a.clear();
    std::mt19937 r(9);std::normal_distribution<float> n;std::uniform_real_distribution<double> u(0,1);
    for(double t=.05;t<seconds-.1;t+=.11*(.5+u(r))){
        const double f=1500+3000*u(r);
        for(int i=0;i<static_cast<int>(.03*rate);++i){
            const double s=i/rate;
            const auto v=static_cast<float>(.12*(.5*n(r)*std::exp(-s/.0015)+.5*std::sin(6.2831853*f*s)*std::exp(-s/.006)));
            for(int c=0;c<channels;++c)a.addSample(c,static_cast<int>(t*rate)+i,v);
        }
    }
    return a;
}
bool same(const juce::AudioBuffer<float>& a,const juce::AudioBuffer<float>& b){
    for(int c=0;c<a.getNumChannels();++c)
        if(!std::equal(a.getReadPointer(c),a.getReadPointer(c)+a.getNumSamples(),b.getReadPointer(c)))return false;
    return true;
}
// A hosted toggle reports two steps. Sliders snap to their own step, at most 1/42 of the range here.
bool toggle(juce::AudioProcessorParameter* p){return p->isBoolean()||p->getNumSteps()==2;}
constexpr float halfStep=.0125f;
void scramble(juce::AudioPluginInstance& p,float base){
    int index=0;
    for(auto* q:p.getParameters()){
        if(q->getName(64)!="Bypass")q->setValueNotifyingHost(toggle(q)?float(index%2):base+.03f*float(index%20));
        ++index;
    }
}
bool recalls(juce::AudioPluginInstance& from,juce::AudioPluginInstance& to){
    bool ok=true;
    for(auto* p:from.getParameters()){
        auto* q=find(to,p->getName(64));
        const float d=q==nullptr?1.f:std::abs(q->getValue()-p->getValue());
        if(d>(toggle(p)?0.f:halfStep)){ok=false;std::cout<<"  "<<p->getName(64)<<": saved "<<p->getValue()<<", restored "<<(q?q->getValue():-1.f)<<std::endl;}
    }
    return ok;
}
juce::String idOf(juce::AudioProcessorParameter* p){
    if(auto* h=dynamic_cast<juce::HostedAudioProcessorParameter*>(p))return h->getParameterID();
    return {};
}
}

int main(int argc,char** argv){
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray args(argv+1,argc-1);
    if(args.isEmpty())return 2;
    Host host;
    auto plugin=host.load(args[0]);
    check(plugin!=nullptr,"the VST3 bundle loads in a host");
    if(!plugin)return 1;

    const int renderAt=args.indexOf("--render");
    if(renderAt>=0){
        juce::MemoryBlock data;juce::File(args[renderAt+1]).loadFileAsData(data);
        const int n=static_cast<int>(data.getSize()/sizeof(float));
        juce::AudioBuffer<float> a(1,n);a.copyFrom(0,0,static_cast<const float*>(data.getData()),n);
        prepare(*plugin,1,48000,128);render(*plugin,a,128);
        juce::File(args[renderAt+2]).replaceWithData(a.getReadPointer(0),static_cast<size_t>(n)*sizeof(float));
        return 0;
    }
    const int benchAt=args.indexOf("--bench");
    if(benchAt>=0){
#if JUCE_WINDOWS
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
#endif
        const double seconds=args[benchAt+1].getDoubleValue();
        for(double rate:{48000.,96000.})for(int channels:{1,2})for(int block:{128,480,512}){
            prepare(*plugin,channels,rate,block);
            auto a=typing(channels,rate,seconds);
            std::mt19937 r(2);std::normal_distribution<float> hiss(0.f,.001f);
            for(int c=0;c<channels;++c)for(int i=0;i<a.getNumSamples();++i)a.addSample(c,i,hiss(r)); // independent channels: both models run
            std::vector<double> us;juce::MidiBuffer midi;
            for(int at=0;at+block<=a.getNumSamples();at+=block){
                juce::AudioBuffer<float> part(a.getArrayOfWritePointers(),channels,at,block);
                const auto t=std::chrono::steady_clock::now();
                plugin->processBlock(part,midi);
                us.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count());
            }
            const double mean=std::accumulate(us.begin(),us.end(),0.)/us.size(),budget=1e6*block/rate;
            std::sort(us.begin(),us.end());
            std::cout<<juce::String::formatted("BENCH %6.0f Hz %d ch %4d: mean %6.1f us (%.2f%% of real time)  p50 %6.1f  p99 %6.1f  p99.9 %6.1f  max %6.1f us (%.1f%% of the %.0f us budget)",
                rate,channels,block,mean,100*mean/budget,us[us.size()/2],us[us.size()*99/100],us[us.size()*999/1000],us.back(),100*us.back()/budget,budget)<<std::endl;
        }
        return 0;
    }

    for(double rate:{44100.,48000.,96000.})for(int channels:{1,2}){
        const auto label=juce::String(rate/1000,1)+" kHz "+(channels==1?"mono":"stereo");
        if(!prepare(*plugin,channels,rate,512)){check(false,label+" layout is accepted");continue;}
        const int latency=plugin->getLatencySamples();
        check(latency>0&&latency<rate*.034,label+" reports "+juce::String(latency)+" samples ("+juce::String(1000*latency/rate,2)+" ms)");
        const auto in=typing(channels,rate,4);
        auto out=in;render(*plugin,out,128);
        check(out.getMagnitude(0,out.getNumSamples())==0.f,label+" typing alone is digital silence");
        auto* bypass=plugin->getBypassParameter();
        bypass->setValueNotifyingHost(1.f);
        prepare(*plugin,channels,rate,512);
        auto dry=in;render(*plugin,dry,333);
        bool aligned=true;
        for(int c=0;c<channels;++c)for(int i=latency;i<dry.getNumSamples();++i)aligned&=dry.getSample(c,i)==in.getSample(c,i-latency);
        check(aligned,label+" Original is bit-exact at the reported latency");
        bypass->setValueNotifyingHost(0.f);
    }

    // Preset recall: every control, then identical audio from the restored copy.
    scramble(*plugin,.2f);
    find(*plugin,"Noise Removal")->setValueNotifyingHost(1.f);
    juce::MemoryBlock state;plugin->getStateInformation(state);
    auto copy=host.load(args[0]);copy->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    check(copy->getParameters().size()==plugin->getParameters().size()&&recalls(*plugin,*copy),"a saved preset restores every control");
    juce::MemoryBlock again;copy->getStateInformation(again);
    check(again==state,"saving the restored preset gives the same preset");
    prepare(*plugin,1,48000,512);prepare(*copy,1,48000,512);
    auto a=typing(1,48000,2),b=a;
    for(auto* p:{plugin.get(),copy.get()})find(*p,"Smart Gate")->setValueNotifyingHost(0.f);
    render(*plugin,a,256);render(*copy,b,256);
    check(a.getMagnitude(0,a.getNumSamples())>0&&same(a,b),"the restored preset sounds identical");

    const int compareAt=args.indexOf("--compare");
    if(compareAt>=0){
        auto older=host.load(args[compareAt+1]);
        check(older!=nullptr,"the older plugin loads");
        if(older){
            bool ids=true;
            for(auto* p:older->getParameters()){
                auto* now=find(*plugin,p->getName(64));
                ids&=now!=nullptr&&idOf(now)==idOf(p)&&juce::approximatelyEqual(now->getDefaultValue(),p->getDefaultValue());
            }
            check(ids&&older->getParameters().size()==plugin->getParameters().size(),"all "+juce::String(older->getParameters().size())+" parameters keep their IDs and defaults");
            scramble(*older,.31f);
            older->getStateInformation(state);
            auto fresh=host.load(args[0]);fresh->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
            check(recalls(*older,*fresh),"a preset saved by the older version restores every control");
        }
    }
    std::cout<<(failures==0?"ALL HOST TESTS PASSED":"HOST TESTS FAILED")<<std::endl;
    return failures==0?0:1;
}
