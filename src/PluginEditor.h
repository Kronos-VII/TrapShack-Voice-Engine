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
        juce::Font getTextButtonFont(juce::TextButton&, int) override;
        void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
        void drawButtonText(juce::Graphics&, juce::TextButton&, bool, bool) override;
        void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
        void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float,
                              juce::Slider::SliderStyle, juce::Slider&) override;
    } style;

    struct Choice {
        juce::TextButton first, second;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        void connect(juce::Component&, juce::RangedAudioParameter&, int, std::function<void()>);
        void setBounds(juce::Rectangle<int>);
        void setVisible(bool);
        bool firstSelected() const { return first.getToggleState(); }
    };

    enum class Page { home, setup, advanced, settings };
    VoiceProcessor& processor;
    juce::TooltipWindow tooltip{this, 550};
    juce::TextButton back, advanced{"Advanced"}, settings{"Settings"};
    juce::TextButton calibrate{"Set up my mic"}, cancel{"Cancel"}, defaults{"Reset settings"};
    juce::TextButton enableNoise{"Turn on cleanup"}, levelingAction{"Adjust compressor"};
    Choice audition;
    std::array<juce::ToggleButton, 6> modules;
    std::array<juce::Slider, 7> sliders;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, 6> buttons;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 7> knobs;
    std::array<Choice, 2> tuningMode;
    juce::TextButton resetEQ{"Reset sliders"}, resetCompressor{"Reset sliders"};
    std::array<juce::Slider, 5> manualTuning;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 5> manualAttachments;
    Page page = Page::home;
    int idleTicks = 20, signalTicks = 0, clipTicks = 0;
    std::uint64_t lastBlock = 0, lastClippedBlock = 0;
    float input = -100, output = -100, noise = 0, gate = 0, comp = 0, cpu = 0;

    void timerCallback() override;
    void selectPage(Page);
    void updateControls();
    juce::String gateReading() const;
    void drawHome(juce::Graphics&);
    void drawSetup(juce::Graphics&);
    void drawAdvanced(juce::Graphics&);
    void drawSettings(juce::Graphics&);
    void drawMeter(juce::Graphics&, juce::Rectangle<float>, const juce::String&, float);
    void drawSegments(juce::Graphics&, juce::Rectangle<float>, float, juce::Colour);
    void drawPanel(juce::Graphics&, juce::Rectangle<float>);
    void text(juce::Graphics&, const juce::String&, juce::Rectangle<float>, float, juce::Colour,
              juce::Justification = juce::Justification::centredLeft, bool bold = false);
    juce::Rectangle<int> rect(int x, int y, int w, int h) const;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VoiceEditor)
};
