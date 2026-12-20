#include "PluginEditor.h"
namespace {
const auto bg=juce::Colour(0xff090909), panel=juce::Colour(0xff151515), edge=juce::Colour(0xff2b2b2b), red=juce::Colour(0xffe50914), white=juce::Colour(0xfff5f5f5), muted=juce::Colour(0xffa0a0a0), green=juce::Colour(0xff63ce91);
constexpr int W=900,H=640;
const std::array<const char*,6> moduleIds={"denoise","gate","tone","compressor","gain","deesser"};
const std::array<const char*,6> moduleNames={"Noise removal","Smart gate","Vocal tone","Compressor","Auto gain","De-esser"};
const std::array<const char*,6> labels={"NOISE STRENGTH","GATE STRENGTH","PRESENCE","AUTO STRENGTH","VOICE TARGET  /  dBFS","PEAK CEILING  /  dBFS"};
const std::array<const char*,6> sliderHelp={
    "Amount of stationary noise reduction.",
    "Amount of attenuation below the voice threshold.",
    "Adjust the brightness and clarity of your voice.",
    "Set the amount of compression in Automatic mode.",
    "Set the output target used by calibrated gain.",
    "Limit sample peaks to this level while processing."
};
const std::array<const char*,6> sliderIds={"noiseAmount","gateAmount","warmth","compression","target","ceiling"};
const std::array<const char*,5> tuningIds={"eqLow","eqMid","eqHigh","compressorThreshold","compressorRatio"};
const std::array<const char*,5> tuningLabels={"Low / body","Mid / definition","High / clarity","Threshold","Ratio"};
const std::array<const char*,5> tuningHelp={
    "Adjust bass and fullness below roughly 240 Hz.",
    "Adjust the middle of the voice between roughly 240 Hz and 2.4 kHz.",
    "Adjust brightness and consonants above roughly 2.4 kHz.",
    "Set the level where compression starts.",
    "Set how strongly the compressor reduces sounds above threshold."
};

const char* calibrationHelp(tve::CalibrationIssue issue){
    switch(issue){
        case tve::CalibrationIssue::clipping: return "Lower your microphone's input gain, then try again.";
        case tve::CalibrationIssue::roomNoise: return "Try during a quieter stretch and stay silent during the room check.";
        case tve::CalibrationIssue::tooQuiet: return "Move closer to the microphone or raise its input gain, then try again.";
        case tve::CalibrationIssue::tooShort: return "Check your microphone and keep talking until each speech step ends.";
        case tve::CalibrationIssue::speakSofter: return "Use a softer voice during the Quiet speech step.";
        default: return "Check your microphone and try again.";
    }
}
}
VoiceEditor::Style::Style(){
    setColour(juce::TextButton::buttonColourId,panel);setColour(juce::TextButton::buttonOnColourId,red);
    setColour(juce::TextButton::textColourOffId,white);setColour(juce::TextButton::textColourOnId,white);
    setColour(juce::Slider::textBoxTextColourId,white);setColour(juce::Slider::textBoxBackgroundColourId,bg);setColour(juce::Slider::textBoxOutlineColourId,edge);
    setColour(juce::Label::textColourId,white);
}
void VoiceEditor::Style::drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour& c,bool hover,bool down){
    auto r=b.getLocalBounds().toFloat().reduced(1);
    auto col=b.getToggleState()?red:c;
    g.setColour(down?col.darker(.2f):hover?col.brighter(.12f):col);g.fillRoundedRectangle(r,7);
    g.setColour(b.hasKeyboardFocus(false)?white:(b.getToggleState()?red:edge));
    g.drawRoundedRectangle(r,7,1);
}
void VoiceEditor::Style::drawToggleButton(juce::Graphics& g,juce::ToggleButton& b,bool,bool){
    auto r=b.getLocalBounds().toFloat();auto sw=r.removeFromRight(42).withSizeKeepingCentre(36,19);
    g.setColour(b.getToggleState()?red:juce::Colour(0xff3b3b3b));g.fillRoundedRectangle(sw,9.5f);
    auto dot=sw.reduced(3);dot.setWidth(dot.getHeight());if(b.getToggleState())dot.setX(sw.getRight()-3-dot.getWidth());
    g.setColour(white);g.fillEllipse(dot);
    if(b.hasKeyboardFocus(false))g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(1),5,1);
    g.setFont(juce::Font(juce::FontOptions(14.f,juce::Font::bold)));g.drawFittedText(b.getButtonText(),r.reduced(2).toNearestInt(),juce::Justification::centredLeft,1);
}
void VoiceEditor::Style::drawLinearSlider(juce::Graphics& g,int x,int y,int w,int h,float p,float,float,juce::Slider::SliderStyle,juce::Slider&){
    auto track=juce::Rectangle<float>(static_cast<float>(x),y+h*.5f-3.f,static_cast<float>(w),6);
    g.setColour(edge);g.fillRoundedRectangle(track,3);
    const float xx=juce::jlimit(track.getX(),track.getRight(),p);
    g.setColour(red);g.fillRoundedRectangle(track.withRight(xx),3);
    g.setColour(white);g.fillEllipse(xx-6,track.getCentreY()-6,12,12);
}
VoiceEditor::VoiceEditor(VoiceProcessor& p):AudioProcessorEditor(&p),processor(p){
    setLookAndFeel(&style);
    setResizable(true,true);setResizeLimits(760,540,1260,896);getConstrainer()->setFixedAspectRatio(static_cast<double>(W)/H);setSize(W,H);
    const std::array<const char*,5> names={"Overview","Calibration","Processing","Tuning","Settings"};
    for(int i=0;i<5;++i){tabs[i].setButtonText(names[i]);tabs[i].onClick=[this,i]{selectPage(i);};addAndMakeVisible(tabs[i]);}
    bypass.setTooltip("Compare against the original signal at the same latency.");
    calibrate.setTooltip("Measure the room and your normal, quiet and loud speech.");
    cancel.setTooltip("Keep your previous calibration.");
    defaults.setTooltip("Restore default controls and clear the current calibration.");
    addAndMakeVisible(bypass);buttons[0]=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.params,"bypass",bypass);
    for(size_t i=0;i<6;++i){
        modules[i].setButtonText(moduleNames[i]);addChildComponent(modules[i]);
        buttons[i+1]=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.params,moduleIds[i],modules[i]);
        sliders[i].setSliderStyle(juce::Slider::LinearHorizontal);sliders[i].setTextBoxStyle(juce::Slider::TextBoxRight,false,66,25);
        sliders[i].setTitle(labels[i]);
        sliders[i].setTooltip(sliderHelp[i]);
        if(i>=4)sliders[i].setTextValueSuffix(" dB");
        addChildComponent(sliders[i]);
        knobs[i]=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.params,sliderIds[i],sliders[i]);
    }
    const std::array<const char*,2> autoIds={"autoEQ","autoCompressor"};
    for(std::size_t i=0;i<autoTuning.size();++i){
        autoTuning[i].setButtonText("Automatic");
        autoTuning[i].setTitle(i==0?"Automatic EQ":"Automatic compressor");
        autoTuning[i].setTooltip(i==0?"Use the EQ measured during calibration.":"Use the speech levels measured during calibration.");
        addChildComponent(autoTuning[i]);
        autoAttachments[i]=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.params,autoIds[i],autoTuning[i]);
        autoTuning[i].onStateChange=[this]{updateTuningControls();repaint();};
    }
    for(std::size_t i=0;i<manualTuning.size();++i){
        auto& slider=manualTuning[i];
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight,false,76,25);
        slider.setTextValueSuffix(i==4?":1":" dB");
        slider.setTitle(tuningLabels[i]);
        slider.setTooltip(tuningHelp[i]);
        addChildComponent(slider);
        manualAttachments[i]=std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.params,tuningIds[i],slider);
    }
    calibrate.setColour(juce::TextButton::buttonColourId,red);
    calibrate.onClick=[this]{processor.engine.startCalibration();selectPage(1);};
    cancel.onClick=[this]{processor.engine.cancelCalibration();repaint();};
    defaults.onClick=[this]{
        for(auto* parameter:processor.getParameters()){parameter->beginChangeGesture();parameter->setValueNotifyingHost(parameter->getDefaultValue());parameter->endChangeGesture();}
        processor.engine.cancelCalibration();processor.engine.restore({});
    };
    addChildComponent(calibrate);addChildComponent(cancel);addChildComponent(defaults);
    history.fill(-100);selectPage(0);startTimerHz(20);
}
VoiceEditor::~VoiceEditor(){stopTimer();setLookAndFeel(nullptr);}
juce::Rectangle<int> VoiceEditor::rect(int x,int y,int w,int h)const{
    const float sx=getWidth()/static_cast<float>(W),sy=getHeight()/static_cast<float>(H);
    return {juce::roundToInt(x*sx),juce::roundToInt(y*sy),juce::roundToInt(w*sx),juce::roundToInt(h*sy)};
}
void VoiceEditor::selectPage(int next){
    page=next;
    for(int i=0;i<5;++i)tabs[i].setToggleState(i==page,juce::dontSendNotification);
    for(std::size_t i=0;i<modules.size();++i)modules[i].setVisible(page==2||(page==3&&(i==2||i==3)));
    for(auto& slider:sliders)slider.setVisible(page==2);
    calibrate.setVisible(page==0||page==1||page==3);
    cancel.setVisible(page==1);
    defaults.setVisible(page==4);
    updateTuningControls();
    resized();repaint();
}
void VoiceEditor::updateTuningControls(){
    const bool tuning=page==3;
    for(auto& mode:autoTuning)mode.setVisible(tuning);
    for(std::size_t i=0;i<manualTuning.size();++i)
        manualTuning[i].setVisible(tuning&&!autoTuning[i<3?0:1].getToggleState());
    sliders[3].setVisible((page==2||tuning)&&autoTuning[1].getToggleState());
}
void VoiceEditor::resized(){
    for(int i=0;i<5;++i)tabs[i].setBounds(rect(24+i*147,78,137,35));
    bypass.setBounds(rect(760,22,116,32));
    if(page==0||page==3)calibrate.setBounds(rect(644,518,210,42));
    else calibrate.setBounds(rect(45,502,230,44));
    cancel.setBounds(rect(289,502,120,44));defaults.setBounds(rect(46,502,230,44));
    for(int i=0;i<6;++i){
        int x=44+(i%2)*432,y=161+(i/2)*132;
        modules[i].setBounds(rect(x,y,380,29));
        if(i<5)sliders[i].setBounds(rect(x,y+63,380,33));
    }
    sliders[5].setBounds(rect(468,539,386,28));
    for(int i=0;i<2;++i)autoTuning[i].setBounds(rect(293+i*432,155,131,32));
    for(int i=0;i<5;++i){
        const int x=i<3?45:477;
        const int y=i<3?257+i*65:257+(i-3)*65;
        manualTuning[i].setBounds(rect(x,y,380,29));
    }
    if(page==3){
        modules[2].setBounds(rect(45,451,380,31));
        modules[3].setBounds(rect(477,451,380,31));
        sliders[3].setBounds(rect(477,340,380,29));
    }
}
void VoiceEditor::text(juce::Graphics& g,juce::String t,juce::Rectangle<float> r,float sz,juce::Colour c,juce::Justification j,bool bold){
    g.setColour(c);g.setFont(juce::Font(juce::FontOptions(sz,bold?juce::Font::bold:juce::Font::plain)));g.drawFittedText(t,r.toNearestInt(),j,1);
}
void VoiceEditor::drawPanel(juce::Graphics& g,juce::Rectangle<float> r){g.setColour(panel);g.fillRoundedRectangle(r,10);g.setColour(edge);g.drawRoundedRectangle(r,10,1);}
void VoiceEditor::drawMeter(juce::Graphics& g,juce::Rectangle<float> r,juce::String name,float value){
    text(g,name,r.removeFromLeft(64),13,name=="CLIP"?juce::Colours::orange:muted);auto num=r.removeFromRight(82);
    text(g,juce::String(value,1)+" dBFS",num,13,white,juce::Justification::centredRight);
    auto t=r.reduced(9,8);g.setColour(edge);g.fillRoundedRectangle(t,3);g.setColour(value>=-.5f?juce::Colours::orange:red);
    const float frac=juce::jlimit(0.f,1.f,(value+60)/60);g.fillRoundedRectangle(t.withWidth(t.getWidth()*frac),3);
}
void VoiceEditor::paint(juce::Graphics& g){
    g.fillAll(bg);g.addTransform(juce::AffineTransform::scale(getWidth()/static_cast<float>(W),getHeight()/static_cast<float>(H)));
    // Original angular T mark, matching the black / red product identity.
    g.setColour(red);juce::Path mark;mark.startNewSubPath(25,22);mark.lineTo(67,22);mark.lineTo(61,30);mark.lineTo(51,30);mark.lineTo(51,53);mark.lineTo(42,53);mark.lineTo(42,30);mark.lineTo(25,30);mark.closeSubPath();g.fillPath(mark);
    text(g,"VOICE ENGINE",{82,16,330,30},25,white,juce::Justification::centredLeft,true);
    text(g,"TRAPSHACK AUDIO",{83,46,260,16},11,muted);
    text(g,processor.wrapperType==juce::AudioProcessor::wrapperType_Standalone?"STANDALONE":"VST3",{595,25,150,24},12,muted,juce::Justification::centredRight);
    g.setColour(edge);g.drawHorizontalLine(68,24,876);g.drawHorizontalLine(124,24,876);g.drawHorizontalLine(590,24,876);
    const auto stage=processor.engine.calibrationStage();
    if(page==0){
        drawPanel(g,{24,139,852,246});text(g,"LIVE MICROPHONE",{45,151,280,25},15,white,juce::Justification::centredLeft,true);
        text(g,idleTicks>10?"WAITING FOR AUDIO":(bypass.getToggleState()?"BYPASSED":"PROCESSING"),{631,151,223,25},12,(idleTicks>10||bypass.getToggleState())?muted:green,juce::Justification::centredRight,true);
        juce::Rectangle<float> plot{46,188,806,105};
        for(int i=0;i<4;++i){g.setColour(edge);g.drawHorizontalLine(juce::roundToInt(plot.getY()+i*35),plot.getX(),plot.getRight());}
        juce::Path trace;
        for(size_t i=0;i<history.size();++i){float x=plot.getX()+plot.getWidth()*i/(history.size()-1),y=plot.getBottom()-plot.getHeight()*juce::jlimit(0.f,1.f,(history[i]+60)/60);if(i==0)trace.startNewSubPath(x,y);else trace.lineTo(x,y);}
        g.setColour(red);g.strokePath(trace,juce::PathStrokeType(2.f));text(g,"OUTPUT LEVEL HISTORY",{46,296,250,14},10,muted);
        drawMeter(g,{46,318,806,26},clipTicks>0?"CLIP":"INPUT",input);drawMeter(g,{46,348,806,26},"OUTPUT",output);
        const std::array<const char*,3> cards={"NOISE REMOVAL","GATE REDUCTION","COMPRESSION"};const std::array<float,3> v={noise,gate,comp};
        for(int i=0;i<3;++i){float x=24+i*287.f;drawPanel(g,{x,399,278,92});text(g,cards[i],{x+18,410,244,20},12,muted);text(g,juce::String(v[i],1)+" dB",{x+18,434,244,41},26,white,juce::Justification::centredLeft,true);}
        drawPanel(g,{24,503,852,72});
        text(g,"Automatic calibration",{45,510,550,26},17,white,juce::Justification::centredLeft,true);
        text(g,"Set up your microphone in about 13 seconds.",{45,540,570,21},13,muted);
    }else if(page==1){
        drawPanel(g,{24,139,852,436});
        text(g,"CALIBRATE YOUR MICROPHONE",{45,156,810,26},18,white,juce::Justification::centredLeft,true);
        text(g,"Keep your microphone in its normal position throughout the test.",{45,190,810,25},14,muted);

        juce::String heading="Ready to calibrate";
        juce::String detail="Follow the four prompts. Your current settings stay active until calibration succeeds.";
        switch(stage){
            case tve::Stage::room:
                heading="Stay quiet";
                detail="Let the microphone hear the room for 3 seconds.";
                break;
            case tve::Stage::normal:
                heading="Speak normally";
                detail="Keep talking at your usual volume for 4 seconds.";
                break;
            case tve::Stage::quiet:
                heading="Speak softly";
                detail="Use a quiet, clear voice for 3 seconds. Keep your distance from the microphone.";
                break;
            case tve::Stage::loud:
                heading="Make a loud callout";
                detail="Use your loud gaming voice for 3 seconds. Stop if the input meter shows CLIP.";
                break;
            case tve::Stage::complete:
                heading="Calibration complete";
                detail="Your room and speech levels are now active.";
                break;
            case tve::Stage::rejected:
                heading="Previous settings kept";
                detail=calibrationHelp(processor.engine.meter.calibrationIssue.load(std::memory_order_relaxed));
                break;
            default:
                break;
        }
        if(idleTicks>10&&tve::isCapturing(stage)){
            heading="Waiting for audio";
            detail="Start audio in your host or check the device selected in Standalone.";
        }
        text(g,heading,{45,229,810,40},29,white,juce::Justification::centredLeft,true);
        text(g,detail,{45,274,810,27},14,muted);

        const int active=tve::isCapturing(stage)?static_cast<int>(stage)-static_cast<int>(tve::Stage::room):-1;
        const float progress=juce::jlimit(0.f,1.f,processor.engine.meter.progress.load(std::memory_order_relaxed));
        const std::array<const char*,4> names={"ROOM","NORMAL SPEECH","QUIET SPEECH","LOUD SPEECH"};
        const auto c=processor.engine.calibration();
        const std::array<float,4> levels={c.floorDb,c.voiceDb,c.quietDb,c.loudDb};
        for(int i=0;i<4;++i){
            const float x=45.f+205.f*static_cast<float>(i);
            auto track=juce::Rectangle<float>(x,322,195,7);
            const float filled=stage==tve::Stage::complete||(active>=0&&i<active)?1.f:i==active?progress:0.f;
            g.setColour(edge);g.fillRoundedRectangle(track,3.5f);
            if(filled>0){g.setColour(red);g.fillRoundedRectangle(track.withWidth(track.getWidth()*filled),3.5f);}
            text(g,names[i],{x,338,195,20},12,i==active?white:muted);
            const auto level=levels[i]<0.f?juce::String(levels[i],1)+" dBFS":juce::String("-");
            text(g,level,{x,377,195,37},24,white);
        }
        text(g,c.guided()?"ACTIVE PROFILE":"CURRENT REFERENCE LEVELS",{45,363,810,17},10,muted);
        drawMeter(g,{45,449,810,28},clipTicks>0?"CLIP":"INPUT",input);
    }else if(page==2){
        for(int i=0;i<6;++i){
            const float x=24+(i%2)*432.f,y=139+(i/2)*132.f;
            drawPanel(g,{x,y,420,122});
            if(i==3&&!autoTuning[1].getToggleState()){
                text(g,"Manual threshold and ratio are in Tuning.",{x+20,y+63,372,29},13,muted);
            }else if(i<5)text(g,labels[i],{x+20,y+58,372,23},11,muted);
        }
        text(g,"Reduces sharp S and SH sounds.",{476,461,372,23},13,muted);
        drawPanel(g,{24,529,852,48});
        text(g,"Peak ceiling", {45,537,390,16},14,white,juce::Justification::centredLeft,true);
        text(g,"Active whenever processing is on.",{45,554,390,15},11,muted);
    }else if(page==3){
        drawTuning(g);
    }else{
        drawPanel(g,{24,139,852,436});text(g,"ENGINE DIAGNOSTICS",{45,156,810,26},18,white,juce::Justification::centredLeft,true);
        const auto rate=processor.hostRate.load();const auto latency=rate>0?processor.getLatencySamples()*1000.0/rate:0;
        const std::array<juce::String,5> key={"Sample rate","Host buffer hint","Channel count","Added algorithmic latency","Callback time / audio budget"};
        const std::array<juce::String,5> val={juce::String(rate/1000,1)+" kHz",juce::String(processor.hostBlock.load())+" samples",juce::String(processor.hostChannels.load()),juce::String(latency,2)+" ms",juce::String(cpu,2)+"%"};
        for(int i=0;i<5;++i){float y=203+i*44.f;text(g,key[i],{45,y,445,32},15,muted);text(g,val[i],{490,y,364,32},15,white,juce::Justification::centredRight,true);g.setColour(edge);g.drawHorizontalLine(juce::roundToInt(y+37),45,855);}
        text(g,"Callback budget shows the share of each audio block spent processing.",{45,434,810,26},13,muted);
        text(g,"Noise removal  /  EQ  /  Gate  /  De-esser  /  Compressor  /  Gain  /  Limiter",{45,466,810,25},13,muted);
    }
    text(g,"TRAPSHACK VOICE ENGINE  " JucePlugin_VersionString,{24,602,420,23},11,muted);
    text(g,"LOCAL AUDIO ENGINE",{520,602,356,23},11,muted,juce::Justification::centredRight);
}
void VoiceEditor::drawTuning(juce::Graphics& g){
    drawPanel(g,{24,139,420,350});
    drawPanel(g,{456,139,420,350});
    text(g,"Vocal EQ",{45,153,215,33},19,white,juce::Justification::centredLeft,true);
    text(g,"Compressor",{477,153,210,33},19,white,juce::Justification::centredLeft,true);

    const auto profile=processor.engine.calibration();
    const bool autoEQ=autoTuning[0].getToggleState();
    const bool autoComp=autoTuning[1].getToggleState();
    text(g,autoEQ?(profile.eqMeasured?"Tuned from your normal speech.":"Calibrate to measure your voice and mic.")
                 :"Adjust the three broad voice bands.",{45,198,380,23},14,muted);
    text(g,autoComp?(profile.guided()?"Tuned from your normal and loud speech.":"Using the default speech range.")
                   :"Set when compression starts and how hard it works.",{477,198,380,23},14,muted);

    for(int i=0;i<3;++i){
        const float y=232.f+65.f*static_cast<float>(i);
        text(g,tuningLabels[static_cast<std::size_t>(i)],{45,y,380,23},13,muted);
        if(autoEQ){
            const auto value=profile.eqMeasured?juce::String(profile.eqDb[static_cast<std::size_t>(i)],1)+" dB":"-";
            text(g,value,{45,y+22,380,32},23,white);
        }
    }

    if(autoComp){
        const auto& meter=processor.engine.meter;
        const auto threshold=juce::String(meter.compressorThresholdDb.load(std::memory_order_relaxed),1)+" dBFS";
        const auto ratio=juce::String(meter.compressorRatio.load(std::memory_order_relaxed),1)+" : 1";
        text(g,"Threshold",{477,232,182,23},13,muted);
        text(g,"Ratio",{682,232,175,23},13,muted);
        text(g,modules[3].getToggleState()?threshold:"-",{477,254,182,34},23,white);
        text(g,modules[3].getToggleState()?ratio:"-",{682,254,175,34},23,white);
        text(g,"Auto strength",{477,315,380,23},13,muted);
    }else{
        text(g,"Threshold",{477,232,380,23},13,muted);
        text(g,"Ratio",{477,297,380,23},13,muted);
    }
    const auto reduction=juce::String(comp,1)+" dB";
    text(g,"Gain reduction",{477,395,190,27},14,muted);
    text(g,reduction,{677,395,180,27},17,white,juce::Justification::centredRight);
    drawPanel(g,{24,503,852,72});
    text(g,"Measure your mic once for both effects.",{45,521,575,33},16,white);
}
void VoiceEditor::timerCallback(){
    if(!isShowing())return;
    auto& m=processor.engine.meter;
    const auto block=m.blocks.load(std::memory_order_relaxed);
    if(block==lastBlock)idleTicks=std::min(100,idleTicks+1);else idleTicks=0;
    lastBlock=block;
    const auto clipped=m.clippedBlocks.load(std::memory_order_relaxed);
    clipTicks=clipped!=lastClippedBlock?20:std::max(0,clipTicks-1);
    lastClippedBlock=clipped;
    input=std::max(idleTicks>2?-100.f:m.input.load(),input-3.f);output=std::max(idleTicks>2?-100.f:m.output.load(),output-3.f);
    noise=idleTicks>10?0:m.noiseReduction.load();gate=idleTicks>10?0:m.gateReduction.load();comp=idleTicks>10?0:m.compressionReduction.load();cpu=idleTicks>10?0:m.cpu.load();
    std::move(history.begin()+1,history.end(),history.begin());history.back()=output;
    const bool busy=tve::isCapturing(processor.engine.calibrationStage());
    calibrate.setEnabled(!busy);cancel.setEnabled(busy);
    if(idleTicks==100)return;

    // The Processing controls redraw themselves during interaction.
    if(page==0)repaint(rect(24,139,852,353).expanded(2));
    else if(page==1)repaint(rect(45,229,810,249).expanded(2));
    else if(page==3)repaint(rect(24,191,852,240).expanded(2));
    else if(page==4)repaint(rect(45,203,810,220).expanded(2));
}
