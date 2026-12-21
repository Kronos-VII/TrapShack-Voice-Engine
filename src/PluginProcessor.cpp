#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <chrono>
namespace {
enum Parameter : std::size_t {
    bypass, denoise, gate, tone, compressor, gain, deesser, noiseAmount, gateAmount,
    warmth, compression, target, ceiling, automaticEQ, automaticCompressor,
    eqLow, eqMid, eqHigh, manualThreshold, manualRatio, gateThresholdTrim
};
constexpr std::array<const char*,21> ids={
    "bypass","denoise","gate","tone","compressor","gain","deesser","noiseAmount","gateAmount",
    "warmth","compression","target","ceiling","autoEQ","autoCompressor",
    "eqLow","eqMid","eqHigh","compressorThreshold","compressorRatio","gateThresholdTrim"
};
}
VoiceProcessor::VoiceProcessor():AudioProcessor(BusesProperties().withInput("Input",juce::AudioChannelSet::mono(),true).withOutput("Output",juce::AudioChannelSet::mono(),true)),params(*this,nullptr,"TVE_STATE",layout()){
    static_assert(std::tuple_size_v<decltype(values)> == ids.size());
    for(size_t i=0;i<ids.size();++i)values[i]=params.getRawParameterValue(ids[i]);
}
juce::AudioProcessorValueTreeState::ParameterLayout VoiceProcessor::layout(){
    juce::AudioProcessorValueTreeState::ParameterLayout p;
    auto b=[&](const char* id,const char* name,bool yes){p.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id,1},name,yes));};
    auto f=[&](const char* id,const char* name,float lo,float hi,float step,float def){p.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id,1},name,juce::NormalisableRange<float>(lo,hi,step),def));};
    b("bypass","Bypass",false);b("denoise","Noise Removal",true);b("gate","Smart Gate",true);b("tone","Tone",true);b("compressor","Compressor",true);b("gain","Auto Gain",true);b("deesser","De-esser",true);
    f("noiseAmount","Noise Strength",0,1,.01f,.72f);f("gateAmount","Gate Strength",0,1,.01f,.75f);
    f("warmth","Presence",-1,1,.01f,0);f("compression","Compression",0,1,.01f,.55f);
    f("target","Speech Target",-28,-14,.5f,-20);f("ceiling","Output Ceiling",-12,-.1f,.1f,-1);
    b(ids[automaticEQ],"Auto EQ",true);
    b(ids[automaticCompressor],"Auto Compressor",true);
    f(ids[eqLow],"Low EQ",-6,6,.1f,0);
    f(ids[eqMid],"Mid EQ",-6,6,.1f,0);
    f(ids[eqHigh],"High EQ",-6,6,.1f,0);
    f(ids[manualThreshold],"Compressor Threshold",-45,-6,.5f,-20);
    f(ids[manualRatio],"Compressor Ratio",1,6,.1f,2.5f);
    f(ids[gateThresholdTrim],"Gate Threshold Trim",-9,12,.5f,0);
    return p;
}
bool VoiceProcessor::isBusesLayoutSupported(const BusesLayout& l) const{
    auto i=l.getMainInputChannelSet(),o=l.getMainOutputChannelSet();
    return i==o&&(i==juce::AudioChannelSet::mono()||i==juce::AudioChannelSet::stereo());
}
void VoiceProcessor::prepareToPlay(double sr,int maxBlock){
    engine.prepare(sr,getTotalNumInputChannels());setLatencySamples(engine.latency());
    hostRate.store(sr);hostBlock.store(maxBlock);hostChannels.store(getTotalNumInputChannels());
}
void VoiceProcessor::processBlock(juce::AudioBuffer<float>& b,juce::MidiBuffer& m){m.clear();process(b,false);}
void VoiceProcessor::processBlockBypassed(juce::AudioBuffer<float>& b,juce::MidiBuffer& m){m.clear();process(b,true);}
void VoiceProcessor::process(juce::AudioBuffer<float>& b,bool forceBypass){
    juce::ScopedNoDenormals noDenormals;
    const auto start=std::chrono::steady_clock::now();
    auto read=[&](size_t i){return values[i]->load(std::memory_order_relaxed);};
    tve::Settings s;
    s.enabled=!forceBypass&&read(bypass)<.5f;
    s.denoise=read(denoise)>.5f;
    s.gate=read(gate)>.5f;
    s.tone=read(tone)>.5f;
    s.compressor=read(compressor)>.5f;
    s.gain=read(gain)>.5f;
    s.deesser=read(deesser)>.5f;
    s.noiseAmount=read(noiseAmount);
    s.gateAmount=read(gateAmount);
    s.gateThresholdTrimDb=read(gateThresholdTrim);
    s.warmth=read(warmth);
    s.compression=read(compression);
    s.targetDb=read(target);
    s.ceilingDb=read(ceiling);
    s.autoEQ=read(automaticEQ)>.5f;
    s.autoCompressor=read(automaticCompressor)>.5f;
    s.eqDb={read(eqLow),read(eqMid),read(eqHigh)};
    s.compressorThresholdDb=read(manualThreshold);
    s.compressorRatio=read(manualRatio);
    const int nc=std::min(getTotalNumInputChannels(),b.getNumChannels());
    for(int ch=nc;ch<b.getNumChannels();++ch)b.clear(ch,0,b.getNumSamples());
    engine.process(b.getArrayOfWritePointers(),nc,b.getNumSamples(),s);
    const double rate=hostRate.load(std::memory_order_relaxed);
    if(rate>0&&b.getNumSamples()>0){
        const float load=static_cast<float>(100.0*std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()*rate/b.getNumSamples());
        auto& cpu=engine.meter.cpu;cpu.store(.92f*cpu.load(std::memory_order_relaxed)+.08f*load,std::memory_order_relaxed);
    }
}
juce::AudioProcessorParameter* VoiceProcessor::getBypassParameter() const {return params.getParameter("bypass");}
void VoiceProcessor::getStateInformation(juce::MemoryBlock& dest){
    auto state=params.copyState();
    const auto calibration=engine.calibration();
    state.setProperty("calFloor",calibration.floorDb,nullptr);
    state.setProperty("calVoice",calibration.voiceDb,nullptr);
    state.setProperty("calQuiet",calibration.quietDb,nullptr);
    state.setProperty("calLoud",calibration.loudDb,nullptr);
    state.setProperty("calEQLow",calibration.eqDb[0],nullptr);
    state.setProperty("calEQMid",calibration.eqDb[1],nullptr);
    state.setProperty("calEQHigh",calibration.eqDb[2],nullptr);
    state.setProperty("calEQMeasured",calibration.eqMeasured,nullptr);
    const auto voice=engine.learnedVoice();
    state.setProperty("gateVoice",voice.levelDb,nullptr);
    state.setProperty("gateVoiceLowEnd",voice.lowEndDb,nullptr);
    if(auto xml=state.createXml())copyXmlToBinary(*xml,dest);
}
void VoiceProcessor::setStateInformation(const void* data,int size){
    if(auto xml=getXmlFromBinary(data,size)){
        if(xml->hasTagName(params.state.getType())){
            auto state=juce::ValueTree::fromXml(*xml);
            engine.restore({
                static_cast<float>(state.getProperty("calFloor",-58.f)),
                static_cast<float>(state.getProperty("calVoice",-24.f)),
                static_cast<float>(state.getProperty("calQuiet",0.f)),
                static_cast<float>(state.getProperty("calLoud",0.f)),
                {static_cast<float>(state.getProperty("calEQLow",0.f)),
                 static_cast<float>(state.getProperty("calEQMid",0.f)),
                 static_cast<float>(state.getProperty("calEQHigh",0.f))},
                static_cast<bool>(state.getProperty("calEQMeasured",false))
            });
            engine.restoreVoice({static_cast<float>(state.getProperty("gateVoice",tve::SpeechGate::unknown)),
                                 static_cast<float>(state.getProperty("gateVoiceLowEnd",tve::SpeechGate::unknown))});
            // An older preset must load new controls at their defaults even
            // when replacing a session with different manual settings.
            for(std::size_t i=automaticEQ;i<ids.size();++i){
                if(state.getChildWithProperty("id",juce::var(ids[i])).isValid())continue;
                auto* parameter=params.getParameter(ids[i]);
                juce::ValueTree entry("PARAM");
                entry.setProperty("id",ids[i],nullptr);
                entry.setProperty("value",parameter->convertFrom0to1(parameter->getDefaultValue()),nullptr);
                state.appendChild(entry,nullptr);
            }
            params.replaceState(state);
        }
    }
}
juce::AudioProcessorEditor* VoiceProcessor::createEditor(){return new VoiceEditor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new VoiceProcessor();}
