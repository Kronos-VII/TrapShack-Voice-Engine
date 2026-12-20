#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
class VoiceEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit VoiceEditor(VoiceProcessor&);
    ~VoiceEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    struct Style final : juce::LookAndFeel_V4 {
        Style();
        void drawButtonBackground(juce::Graphics&,juce::Button&,const juce::Colour&,bool,bool) override;
        void drawToggleButton(juce::Graphics&,juce::ToggleButton&,bool,bool) override;
        void drawLinearSlider(juce::Graphics&,int,int,int,int,float,float,float,const juce::Slider::SliderStyle,juce::Slider&) override;
    } style;
    VoiceProcessor& processor;
    juce::TooltipWindow tooltip{this, 550};
    std::array<juce::TextButton,5> tabs;
    juce::TextButton calibrate{"Start calibration"},cancel{"Cancel"},defaults{"Reset settings"};
    juce::ToggleButton bypass{"Bypass"};
    std::array<juce::ToggleButton,6> modules;
    std::array<juce::Slider,6> sliders;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>,7> buttons;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>,6> knobs;
    std::array<juce::ToggleButton,2> autoTuning;
    std::array<juce::Slider,5> manualTuning;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>,2> autoAttachments;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>,5> manualAttachments;
    int page=0,idleTicks=20;
    std::uint64_t lastBlock=0,lastClippedBlock=0;
    int clipTicks=0;
    float input=-100,output=-100,noise=0,gate=0,comp=0,cpu=0;
    std::array<float,96> history{};
    void timerCallback() override;
    void selectPage(int);
    void updateTuningControls();
    void drawTuning(juce::Graphics&);
    void drawMeter(juce::Graphics&,juce::Rectangle<float>,juce::String,float);
    void drawPanel(juce::Graphics&,juce::Rectangle<float>);
    void text(juce::Graphics&,juce::String,juce::Rectangle<float>,float,juce::Colour,juce::Justification=juce::Justification::centredLeft,bool=false);
    juce::Rectangle<int> rect(int x,int y,int w,int h) const;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VoiceEditor)
};
