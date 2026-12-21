#include "PluginEditor.h"

namespace {
const auto bg = juce::Colour(0xff0c0d0f);
const auto panel = juce::Colour(0xff16181b);
const auto edge = juce::Colour(0xff3a3e45);
const auto track = juce::Colour(0xff525861);
const auto red = juce::Colour(0xffe5092e);
const auto white = juce::Colour(0xfff3f4f6);
const auto muted = juce::Colour(0xffadb2ba);
const auto green = juce::Colour(0xff78d99b);
const auto amber = juce::Colour(0xffffcf57);

constexpr int W = 900, H = 640;
constexpr int leftCard = 26, rightCard = 457, cardWidth = 417;
constexpr int leftContent = 46, rightContent = 477, contentWidth = 377;
constexpr float noSignalDb = -90.f;

enum ModuleIndex { noiseRemoval, smartGate, vocalTone, compressor, autoGain, deEsser };
enum SliderIndex { cleanup, gateStrength, presence, leveling, speechTarget, peakCeiling, gateThresholdTrim };

const std::array<const char*, 6> moduleIds = {"denoise", "gate", "tone", "compressor", "gain", "deesser"};
const std::array<const char*, 6> moduleNames = {"Noise removal", "Smart gate", "Vocal tone", "Compressor", "Auto gain", "De-esser"};
const std::array<const char*, 7> sliderIds = {"noiseAmount", "gateAmount", "warmth", "compression", "target", "ceiling", "gateThresholdTrim"};
const std::array<const char*, 7> sliderLabels = {"Noise cleanup", "Gate strength", "Presence", "Voice leveling", "Speech target", "Peak ceiling", "Block other voices"};
const std::array<const char*, 7> sliderHelp = {
    "Move right to remove more room noise, typing and desk sounds while you speak.",
    "Mutes the mic completely between phrases. Move right to ignore more sounds and mute sooner. Move left if whispers get cut off.",
    "Move left for a warmer sound or right for a brighter sound.",
    "Move right to keep quiet and loud speech closer in volume.",
    "Sets the speech level Auto gain aims for.",
    "Sets the highest sample peak allowed in Processed mode.",
    "Raise it if other voices or a phone get through. Lower it if your soft words get cut off."
};
const std::array<const char*, 5> tuningIds = {"eqLow", "eqMid", "eqHigh", "compressorThreshold", "compressorRatio"};
const std::array<const char*, 5> tuningLabels = {"Body", "Definition", "Brightness", "Threshold", "Ratio"};
const std::array<const char*, 5> tuningHints = {"Fullness", "Clarity", "Top end", "When it kicks in", "How hard it acts"};
const std::array<const char*, 5> tuningHelp = {
    "Move right to add fullness or left to thin a boomy voice.",
    "Move right to bring your voice forward or left to soften the mids.",
    "Move right for more brightness or left to soften sharp sounds.",
    "Move left to compress more often or right to catch only louder speech.",
    "Move right to turn loud sounds down more or left for gentler compression."
};

void resetParameter(juce::AudioProcessorParameter& parameter) {
    const auto value = parameter.getDefaultValue();
    if (juce::approximatelyEqual(parameter.getValue(), value))
        return;
    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost(value);
    parameter.endChangeGesture();
}

void showAsPercent(juce::Slider& slider) {
    // Only the editor formatting changes. Hosts keep the original parameter units.
    slider.textFromValueFunction = [](double value) { return juce::String(juce::roundToInt(value * 100.0)) + "%"; };
    slider.valueFromTextFunction = [](const juce::String& value) { return value.trim().getDoubleValue() / 100.0; };
    slider.updateText();
}

const char* calibrationHelp(tve::CalibrationIssue issue) {
    switch (issue) {
        case tve::CalibrationIssue::clipping: return "Lower your microphone's input gain, then try again.";
        case tve::CalibrationIssue::tooQuiet: return "Move closer to the microphone or raise its input gain, then try again.";
        case tve::CalibrationIssue::tooShort: return "Setup heard very little speech. Check that this is the right mic, then talk for a few seconds.";
        case tve::CalibrationIssue::none: break;
    }
    return "Check your microphone and try again.";
}
}

VoiceEditor::Style::Style() {
    setColour(juce::TextButton::buttonColourId, panel);
    setColour(juce::TextButton::buttonOnColourId, red);
    setColour(juce::TextButton::textColourOffId, white);
    setColour(juce::TextButton::textColourOnId, white);
    setColour(juce::Slider::textBoxTextColourId, white);
    setColour(juce::Slider::textBoxBackgroundColourId, bg);
    setColour(juce::Slider::textBoxOutlineColourId, edge);
    setColour(juce::Label::textColourId, white);
}

juce::Font VoiceEditor::Style::getTextButtonFont(juce::TextButton&, int height) {
    return juce::Font(juce::FontOptions(juce::jlimit(12.f, 21.f, height * .42f), juce::Font::bold));
}

void VoiceEditor::Style::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                             const juce::Colour& colour, bool hover, bool down) {
    auto bounds = button.getLocalBounds().toFloat().reduced(1.f);
    const auto base = button.getToggleState() ? red : colour;
    const auto fill = down ? base.darker(.2f) : hover ? base.brighter(.12f) : base;
    g.setColour(button.isEnabled() ? fill : fill.withMultipliedAlpha(.45f));
    g.fillRoundedRectangle(bounds, 7.f);
    g.setColour(button.hasKeyboardFocus(false) ? white : edge);
    g.drawRoundedRectangle(bounds, 7.f, 1.f);
}

void VoiceEditor::Style::drawButtonText(juce::Graphics& g, juce::TextButton& button, bool hover, bool down) {
    if (button.getComponentID() != "advanced-link") {
        juce::LookAndFeel_V4::drawButtonText(g, button, hover, down);
        return;
    }
    auto bounds = button.getLocalBounds().reduced(20, 0);
    const auto font = getTextButtonFont(button, button.getHeight());
    g.setColour(white);
    g.setFont(font);
    const auto chevronBounds = bounds.removeFromRight(25).toFloat();
    const auto centre = chevronBounds.getCentre();
    juce::Path chevron;
    chevron.startNewSubPath(centre.x - 2.f, centre.y - 5.f);
    chevron.lineTo(centre.x + 3.f, centre.y);
    chevron.lineTo(centre.x - 2.f, centre.y + 5.f);
    g.strokePath(chevron, juce::PathStrokeType(1.6f));
    g.drawText(button.getButtonText(), bounds.removeFromLeft(button.getWidth() / 6), juce::Justification::centredLeft);
    g.setColour(muted);
    g.setFont(juce::Font(juce::FontOptions(font.getHeight() * .72f)));
    g.drawFittedText("EQ, compressor, meters and settings", bounds, juce::Justification::centredLeft, 1);
}

void VoiceEditor::Style::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool, bool) {
    auto bounds = button.getLocalBounds().toFloat();
    const float height = std::min(17.f, bounds.getHeight() - 4.f);
    auto toggle = bounds.removeFromRight(34.f).withSizeKeepingCentre(30.f, height);
    g.setColour(button.getToggleState() ? red : track);
    g.fillRoundedRectangle(toggle, height * .5f);
    auto dot = toggle.reduced(3.f);
    dot.setWidth(dot.getHeight());
    if (button.getToggleState())
        dot.setX(toggle.getRight() - 3.f - dot.getWidth());
    g.setColour(white);
    g.fillEllipse(dot);
    if (button.hasKeyboardFocus(false))
        g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(1.f), 5.f, 1.f);
    g.setFont(juce::Font(juce::FontOptions(juce::jlimit(11.f, 15.f, bounds.getHeight() * .56f), juce::Font::bold)));
    g.drawFittedText(button.getButtonText(), bounds.reduced(1.f).toNearestInt(), juce::Justification::centredLeft, 1);
}

void VoiceEditor::Style::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float position,
                                         float, float, juce::Slider::SliderStyle, juce::Slider& slider) {
    const auto bar = juce::Rectangle<float>(static_cast<float>(x), y + h * .5f - 3.f, static_cast<float>(w), 6.f);
    g.setColour(track);
    g.fillRoundedRectangle(bar, 3.f);
    const float thumb = juce::jlimit(bar.getX(), bar.getRight(), position);
    g.setColour(slider.isEnabled() ? white : muted);
    g.fillRoundedRectangle(bar.withRight(thumb), 3.f);
    g.fillEllipse(thumb - 6.f, bar.getCentreY() - 6.f, 12.f, 12.f);
}

void VoiceEditor::Choice::connect(juce::Component& owner, juce::RangedAudioParameter& parameter,
                                  int group, std::function<void()> changed) {
    for (auto* button : {&first, &second}) {
        button->setRadioGroupId(group, juce::dontSendNotification);
        owner.addChildComponent(*button);
    }
    attachment = std::make_unique<juce::ParameterAttachment>(
        parameter, [this, changed = std::move(changed)](float value) {
            const bool useFirst = value >= .5f;
            first.setToggleState(useFirst, juce::dontSendNotification);
            second.setToggleState(!useFirst, juce::dontSendNotification);
            changed();
        });
    first.onClick = [this] { attachment->setValueAsCompleteGesture(1.f); };
    second.onClick = [this] { attachment->setValueAsCompleteGesture(0.f); };
    attachment->sendInitialUpdate();
}

void VoiceEditor::Choice::setBounds(juce::Rectangle<int> bounds) {
    const auto firstBounds = bounds.removeFromLeft(bounds.getWidth() / 2);
    first.setBounds(firstBounds.withTrimmedRight(1));
    second.setBounds(bounds.withTrimmedLeft(1));
}

void VoiceEditor::Choice::setVisible(bool visible) {
    first.setVisible(visible);
    second.setVisible(visible);
}

VoiceEditor::VoiceEditor(VoiceProcessor& p) : AudioProcessorEditor(&p), processor(p) {
    setLookAndFeel(&style);
    setResizable(true, true);
    setResizeLimits(760, 540, 1260, 896);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(W) / H);

    audition.first.setButtonText("Original");
    audition.first.setTooltip("Hear your mic before TrapShack's effects. The delay stays the same.");
    audition.second.setButtonText("Processed");
    audition.second.setTooltip("Hear your mic with TrapShack's effects.");
    audition.connect(*this, *processor.params.getParameter("bypass"), 801, [this] { repaint(); });
    audition.setVisible(true);

    for (std::size_t i = 0; i < modules.size(); ++i) {
        modules[i].setButtonText(moduleNames[i]);
        modules[i].setTitle(juce::String(moduleNames[i]) + " enabled");
        addChildComponent(modules[i]);
        buttons[i] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor.params, moduleIds[i], modules[i]);
        modules[i].onClick = [this] { updateControls(); repaint(); };

    }
    for (std::size_t i = 0; i < sliders.size(); ++i) {
        auto& slider = sliders[i];
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 80, 25);
        slider.setTitle(sliderLabels[i]);
        slider.setTooltip(sliderHelp[i]);
        addChildComponent(slider);
        knobs[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.params, sliderIds[i], slider);
        if (i < speechTarget)
            showAsPercent(slider);
        else
            slider.setTextValueSuffix(i == gateThresholdTrim ? " dB" : " dBFS");
    }
    modules[vocalTone].setButtonText("Enabled");
    modules[compressor].setButtonText("Enabled");

    const std::array<const char*, 2> autoIds = {"autoEQ", "autoCompressor"};
    for (std::size_t i = 0; i < tuningMode.size(); ++i) {
        auto& mode = tuningMode[i];
        mode.first.setButtonText("Automatic");
        mode.first.setTitle(i == 0 ? "Automatic EQ" : "Automatic compressor");
        mode.first.setTooltip(i == 0 ? "Use the tone measured during mic setup." : "Use the levels measured during mic setup.");
        mode.second.setButtonText("Manual");
        mode.second.setTitle(i == 0 ? "Manual EQ" : "Manual compressor");
        mode.second.setTooltip("Adjust this effect using your saved manual settings.");
        mode.connect(*this, *processor.params.getParameter(autoIds[i]), 802 + static_cast<int>(i),
                     [this] { updateControls(); repaint(); });
    }

    for (std::size_t i = 0; i < manualTuning.size(); ++i) {
        auto& slider = manualTuning[i];
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 76, 25);
        slider.setTitle(tuningLabels[i]);
        slider.setTooltip(tuningHelp[i]);
        addChildComponent(slider);
        manualAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            processor.params, tuningIds[i], slider);
        slider.setTextValueSuffix(i == 4 ? ":1" : i == 3 ? " dBFS" : " dB");
    }

    resetEQ.setTitle("Reset manual EQ sliders");
    resetEQ.setTooltip("Restore only the three manual EQ values.");
    resetEQ.onClick = [this] {
        for (std::size_t i = 0; i < 3; ++i)
            resetParameter(*processor.params.getParameter(tuningIds[i]));
    };
    resetCompressor.setTitle("Reset manual compressor sliders");
    resetCompressor.setTooltip("Restore only the manual threshold and ratio.");
    resetCompressor.onClick = [this] {
        for (std::size_t i = 3; i < tuningIds.size(); ++i)
            resetParameter(*processor.params.getParameter(tuningIds[i]));
    };

    back.onClick = [this] { selectPage(page == Page::settings ? Page::advanced : Page::home); };
    advanced.setComponentID("advanced-link");
    advanced.setTooltip("Open EQ, compressor, noise control and output settings.");
    advanced.onClick = [this] { selectPage(Page::advanced); };
    settings.onClick = [this] { selectPage(Page::settings); };
    calibrate.setColour(juce::TextButton::buttonColourId, red);
    calibrate.setTooltip("Tune the effects using your room and your normal voice.");
    calibrate.onClick = [this] {
        if (page != Page::setup) {
            selectPage(Page::setup);
            return;
        }
        processor.engine.startCalibration();
        updateControls();
        repaint();
    };
    cancel.setTooltip("Stop setup and keep your previous profile.");
    cancel.onClick = [this] {
        processor.engine.cancelCalibration();
        updateControls();
        repaint();
    };
    enableNoise.onClick = [this] { modules[noiseRemoval].setToggleState(true, juce::sendNotificationSync); };
    levelingAction.onClick = [this] {
        if (!modules[compressor].getToggleState())
            modules[compressor].setToggleState(true, juce::sendNotificationSync);
        else
            selectPage(Page::advanced);
    };
    defaults.setTooltip("Restore all default controls and clear the current mic setup.");
    defaults.onClick = [this] {
        for (auto* parameter : processor.getParameters())
            resetParameter(*parameter);
        processor.engine.cancelCalibration();
        processor.engine.restore({});
        processor.engine.restoreVoice({});
        repaint();
    };
    for (auto* button : {&back, &advanced, &settings, &calibrate, &cancel, &defaults,
                         &enableNoise, &levelingAction, &resetEQ, &resetCompressor})
        addChildComponent(*button);

    setSize(W, H);
    selectPage(Page::home);
    startTimerHz(20);
}

VoiceEditor::~VoiceEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

juce::Rectangle<int> VoiceEditor::rect(int x, int y, int w, int h) const {
    const float sx = getWidth() / static_cast<float>(W);
    const float sy = getHeight() / static_cast<float>(H);
    return juce::Rectangle<float>(x * sx, y * sy, w * sx, h * sy).toNearestInt();
}

void VoiceEditor::selectPage(Page next) {
    page = next;
    back.setButtonText(page == Page::settings ? "Back to Advanced" : "Back to Home");
    calibrate.setButtonText(page == Page::setup ? "Start setup" : "Set up my mic");
    updateControls();
    resized();
    repaint();
}

void VoiceEditor::updateControls() {
    const bool isHome = page == Page::home;
    const bool isAdvanced = page == Page::advanced;
    const bool isSetup = page == Page::setup;
    const bool isSettings = page == Page::settings;
    const bool capturing = tve::isCapturing(processor.engine.calibrationStage());
    const bool autoEQ = tuningMode[0].firstSelected();
    const bool autoComp = tuningMode[1].firstSelected();
    const bool noiseOn = modules[noiseRemoval].getToggleState();
    const bool compOn = modules[compressor].getToggleState();

    back.setVisible(!isHome);
    back.setEnabled(!isSetup || !capturing);
    advanced.setVisible(isHome);
    settings.setVisible(isAdvanced);
    calibrate.setVisible(isHome || isSetup);
    calibrate.setEnabled(!capturing);
    cancel.setVisible(isSetup && capturing);
    defaults.setVisible(isSettings);

    enableNoise.setVisible(isHome && !noiseOn);
    levelingAction.setVisible(isHome && (!compOn || !autoComp));
    levelingAction.setButtonText(compOn ? "Adjust compressor" : "Turn on leveling");
    for (std::size_t i = 0; i < modules.size(); ++i)
        modules[i].setVisible(i == deEsser ? isSettings : isAdvanced);

    sliders[cleanup].setVisible(isAdvanced || (isHome && noiseOn));
    sliders[gateStrength].setVisible(isAdvanced);
    sliders[gateThresholdTrim].setVisible(isAdvanced);
    sliders[presence].setVisible(isSettings);
    sliders[leveling].setVisible(autoComp && (isAdvanced || (isHome && compOn)));
    sliders[speechTarget].setVisible(isAdvanced);
    sliders[peakCeiling].setVisible(isAdvanced);
    for (auto& mode : tuningMode)
        mode.setVisible(isAdvanced);
    for (std::size_t i = 0; i < manualTuning.size(); ++i)
        manualTuning[i].setVisible(isAdvanced && !(i < 3 ? autoEQ : autoComp));
    resetEQ.setVisible(isAdvanced && !autoEQ);
    resetCompressor.setVisible(isAdvanced && !autoComp);
}

void VoiceEditor::resized() {
    audition.setBounds(rect(645, 24, 229, 42));
    back.setBounds(rect(27, 92, 129, 33));
    settings.setBounds(rect(775, 92, 98, 33));
    cancel.setBounds(rect(252, 524, 116, 44));
    defaults.setBounds(rect(46, 556, 155, 37));

    if (page == Page::home) {
        calibrate.setBounds(rect(642, 142, 205, 53));
        sliders[cleanup].setBounds(rect(leftContent, 365, contentWidth, 35));
        sliders[leveling].setBounds(rect(rightContent, 365, contentWidth, 35));
        enableNoise.setBounds(rect(leftContent, 365, 153, 37));
        levelingAction.setBounds(rect(rightContent, 365, 164, 37));
        advanced.setBounds(rect(26, 475, 848, 62));
        return;
    }

    calibrate.setBounds(rect(46, 524, 190, 44));
    tuningMode[0].setBounds(rect(leftContent, 202, 218, 33));
    tuningMode[1].setBounds(rect(rightContent, 202, 218, 33));
    modules[vocalTone].setBounds(rect(328, 162, 95, 26));
    modules[compressor].setBounds(rect(759, 162, 95, 26));
    modules[noiseRemoval].setBounds(rect(leftContent, 500, 135, 27));
    modules[smartGate].setBounds(rect(leftContent, 532, 135, 27));
    modules[autoGain].setBounds(rect(751, 472, 104, 26));
    modules[deEsser].setBounds(rect(rightContent, 174, 150, 30));

    for (int i = 0; i < 3; ++i)
        manualTuning[static_cast<std::size_t>(i)].setBounds(rect(180, 252 + i * 47, 243, 31));
    for (int i = 0; i < 2; ++i)
        manualTuning[static_cast<std::size_t>(i + 3)].setBounds(rect(611, 252 + i * 47, 243, 31));

    resetEQ.setBounds(rect(leftContent, 406, 116, 29));
    resetCompressor.setBounds(rect(rightContent, 406, 116, 29));
    sliders[leveling].setBounds(rect(611, 305, 243, 30));
    sliders[cleanup].setBounds(rect(196, 499, 227, 29));
    sliders[gateStrength].setBounds(rect(196, 531, 227, 29));
    sliders[gateThresholdTrim].setBounds(rect(196, 563, 227, 29));
    sliders[speechTarget].setBounds(rect(611, 509, 243, 30));
    sliders[peakCeiling].setBounds(rect(611, 551, 243, 30));
    sliders[presence].setBounds(rect(587, 229, 267, 32));
}

void VoiceEditor::text(juce::Graphics& g, const juce::String& label, juce::Rectangle<float> bounds,
                       float size, juce::Colour colour, juce::Justification justification, bool bold) {
    g.setColour(colour);
    g.setFont(juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain)));
    g.drawFittedText(label, bounds.toNearestInt(), justification, 1);
}

void VoiceEditor::drawPanel(juce::Graphics& g, juce::Rectangle<float> bounds) {
    g.setColour(panel);
    g.fillRoundedRectangle(bounds, 10.f);
    g.setColour(edge);
    g.drawRoundedRectangle(bounds, 10.f, 1.f);
}

void VoiceEditor::drawSegments(juce::Graphics& g, juce::Rectangle<float> bounds, float fraction, juce::Colour fill) {
    constexpr int segments = 25;
    const float step = bounds.getWidth() / segments;
    const int active = juce::jlimit(0, segments, static_cast<int>(std::ceil(fraction * segments)));
    for (int i = 0; i < segments; ++i) {
        g.setColour(i < active ? fill : edge);
        g.fillRoundedRectangle(bounds.withX(bounds.getX() + i * step).withWidth(step - 2.f), 1.5f);
    }
}

void VoiceEditor::drawMeter(juce::Graphics& g, juce::Rectangle<float> bounds,
                            const juce::String& label, float value) {
    text(g, label, bounds.removeFromLeft(92), 14, muted);
    const auto width = bounds.removeFromRight(104);
    const auto reading = value <= -99.f ? juce::String("- dBFS") : juce::String(value, 1) + " dBFS";
    text(g, reading, width, 14, white, juce::Justification::centredRight);
    drawSegments(g, bounds.reduced(7, 8), juce::jlimit(0.f, 1.f, (value + 60.f) / 60.f), value >= -.5f ? amber : white);
}

void VoiceEditor::paint(juce::Graphics& g) {
    g.fillAll(bg);
    g.addTransform(juce::AffineTransform::scale(getWidth() / static_cast<float>(W), getHeight() / static_cast<float>(H)));

    // TrapShack's angular T.
    juce::Path mark;
    mark.startNewSubPath(29, 27);
    mark.lineTo(67, 27);
    mark.lineTo(62, 35);
    mark.lineTo(52, 35);
    mark.lineTo(45, 59);
    mark.lineTo(35, 59);
    mark.lineTo(42, 35);
    mark.lineTo(27, 35);
    mark.closeSubPath();
    g.setColour(red);
    g.fillPath(mark);
    text(g, "TrapShack Voice Engine", {82, 21, 525, 45}, 29, white, juce::Justification::centredLeft, true);
    g.setColour(edge);
    g.drawHorizontalLine(82, 26, 874);

    if (page != Page::home) {
        const char* title = page == Page::advanced ? "Advanced" : page == Page::setup ? "Mic setup" : "Settings";
        text(g, title, {173, 91, 390, 35}, 24, white, juce::Justification::centredLeft, true);
        g.setColour(edge);
        g.drawHorizontalLine(135, 26, 874);
    }

    switch (page) {
        case Page::home: drawHome(g); break;
        case Page::setup: drawSetup(g); break;
        case Page::advanced: drawAdvanced(g); break;
        case Page::settings: drawSettings(g); break;
    }
    text(g, JucePlugin_VersionString, {805, 608, 68, 18}, 11, muted, juce::Justification::centredRight);
}

void VoiceEditor::drawHome(juce::Graphics& g) {
    drawPanel(g, {26, 110, 848, 148});
    text(g, "Microphone", {46, 127, 160, 35}, 25, white, juce::Justification::centredLeft, true);
    const char* status = idleTicks > 10 ? "No audio from host" : clipTicks > 0 ? "Clipping" : signalTicks > 0 ? "Ready" : "No signal";
    const auto colour = idleTicks > 10 ? muted : clipTicks > 0 ? amber : signalTicks > 0 ? green : muted;
    g.setColour(colour);
    g.fillEllipse(210, 140, 9, 9);
    text(g, status, {228, 129, 210, 29}, 16, colour);
    drawMeter(g, {46, 185, 536, 30}, "Input level", input);
    g.setColour(edge);
    g.drawVerticalLine(613, 135, 232);
    const bool saved = processor.engine.calibration().guided();
    text(g, saved ? "Mic setup saved" : "Just talk for 5 seconds", {642, 203, 205, 27}, 14, muted,
         juce::Justification::centred);

    drawPanel(g, {leftCard, 278, cardWidth, 171});
    drawPanel(g, {rightCard, 278, cardWidth, 171});
    text(g, "Noise cleanup", {leftContent, 292, contentWidth, 31}, 24, white, juce::Justification::centredLeft, true);
    text(g, "Voice leveling", {rightContent, 292, contentWidth, 31}, 24, white, juce::Justification::centredLeft, true);
    const bool noiseOn = modules[noiseRemoval].getToggleState();
    const bool compOn = modules[compressor].getToggleState();
    const bool autoComp = tuningMode[1].firstSelected();
    text(g, noiseOn ? "Reduce room noise and soften sharp sounds." : "Noise removal is off.",
         {leftContent, 332, contentWidth, 23}, 15, muted);
    text(g, !compOn ? "Compression is off." : autoComp ? "Keep quiet and loud speech closer in volume." : "Manual compressor settings are active.",
         {rightContent, 332, contentWidth, 23}, 15, muted);
    if (noiseOn) {
        text(g, "Less", {leftContent, 404, 123, 23}, 14, muted);
        text(g, "More", {leftContent + 200, 404, 95, 23}, 14, muted, juce::Justification::centredRight);
    }
    if (compOn && autoComp) {
        text(g, "Gentle", {rightContent, 404, 123, 23}, 14, muted);
        text(g, "Firm", {rightContent + 200, 404, 95, 23}, 14, muted, juce::Justification::centredRight);
    }
}

void VoiceEditor::drawSetup(juce::Graphics& g) {
    drawPanel(g, {26, 153, 848, 440});
    const auto stage = processor.engine.calibrationStage();
    const auto& meter = processor.engine.meter;
    const bool capturing = tve::isCapturing(stage);
    juce::String heading = "Ready to set up";
    juce::String detail = "Keep the mic where you normally use it. Nobody else needs to be quiet, but be the closest voice.";
    switch (stage) {
        case tve::Stage::listening:
            heading = "Talk normally";
            detail = "Say anything in your everyday voice. Pauses are fine. The bar fills only while you talk.";
            break;
        case tve::Stage::complete:
            heading = "Mic setup complete";
            detail = "The gate now knows your voice level and ignores voices well below it.";
            break;
        case tve::Stage::rejected:
            heading = "Previous settings kept";
            detail = calibrationHelp(meter.calibrationIssue.load(std::memory_order_relaxed));
            break;
        case tve::Stage::idle: break;
    }
    if (idleTicks > 10 && capturing) {
        heading = "Waiting for audio";
        detail = "Start audio in your host or check the device selected in Standalone.";
    }
    text(g, heading, {46, 201, 808, 49}, 32, white, juce::Justification::centredLeft, true);
    text(g, detail, {46, 257, 808, 32}, 17, muted);

    if (capturing) {
        const float progress = juce::jlimit(0.f, 1.f, meter.progress.load(std::memory_order_relaxed));
        text(g, progress < 0.02f ? "Waiting for your voice" : "Hearing you", {46, 322, 220, 26}, 16, white);
        drawSegments(g, {46, 358, 808, 9}, progress, red);
    } else if (stage == tve::Stage::idle) {
        text(g, "Press Start setup and talk for about five seconds.", {46, 322, 808, 26}, 16, white);
    }
    drawMeter(g, {46, 424, 808, 30}, clipTicks > 0 ? "Clipping" : "Input level", input);
}

void VoiceEditor::drawAdvanced(juce::Graphics& g) {
    drawPanel(g, {leftCard, 151, cardWidth, 294});
    drawPanel(g, {rightCard, 151, cardWidth, 294});
    drawPanel(g, {leftCard, 461, cardWidth, 137});
    drawPanel(g, {rightCard, 461, cardWidth, 137});
    text(g, "Vocal EQ", {leftContent, 160, 247, 30}, 23, white, juce::Justification::centredLeft, true);
    text(g, "Compressor", {rightContent, 160, 247, 30}, 23, white, juce::Justification::centredLeft, true);
    text(g, "Noise control", {leftContent, 471, 265, 28}, 21, white, juce::Justification::centredLeft, true);
    if (!audition.firstSelected() && modules[smartGate].getToggleState() && idleTicks <= 10)
        text(g, "Gate  " + gateReading(), {235, 472, 188, 26}, 13, muted,
             juce::Justification::centredRight);
    text(g, "Block other voices", {leftContent, 563, 145, 29}, 14, white);
    text(g, "Output", {rightContent, 471, 265, 28}, 21, white, juce::Justification::centredLeft, true);

    const auto profile = processor.engine.calibration();
    if (tuningMode[0].firstSelected()) {
        text(g, profile.eqMeasured ? "Measured from your normal speech." : "Using default tone until mic setup.",
             {leftContent, 251, contentWidth, 26}, 15, muted);
        for (std::size_t i = 0; i < 3; ++i) {
            const float y = 289 + i * 36.f;
            text(g, tuningLabels[i], {leftContent, y, 221, 27}, 15, white);
            text(g, profile.eqMeasured ? juce::String(profile.eqDb[i], 1) + " dB" : "-",
                 {leftContent + 240, y, 137, 27}, 15, white, juce::Justification::centredRight);
        }
    } else {
        for (std::size_t i = 0; i < 3; ++i) {
            const float y = 248 + i * 47.f;
            text(g, tuningLabels[i], {leftContent, y, 128, 24}, 15, white, juce::Justification::centredLeft, true);
            text(g, tuningHints[i], {leftContent, y + 21, 128, 18}, 12, muted);
        }
    }

    const bool compOn = modules[compressor].getToggleState();
    if (tuningMode[1].firstSelected()) {
        const auto& meter = processor.engine.meter;
        const auto threshold = juce::String(meter.compressorThresholdDb.load(std::memory_order_relaxed), 1) + " dBFS";
        const auto ratio = juce::String(meter.compressorRatio.load(std::memory_order_relaxed), 1) + ":1";
        const bool hasLevels = compOn && idleTicks <= 10;
        text(g, profile.guided() ? "Tuned from your normal speech." : "Using default levels until mic setup.",
             {rightContent, 247, contentWidth, 26}, 15, muted);
        text(g, "Threshold  " + (hasLevels ? threshold : juce::String("-")), {rightContent, 274, 220, 25}, 14, white);
        text(g, "Ratio  " + (hasLevels ? ratio : juce::String("-")), {702, 274, 152, 25}, 14, white,
             juce::Justification::centredRight);
        text(g, "Voice leveling", {rightContent, 305, 132, 30}, 15, white);
    } else {
        for (std::size_t i = 0; i < 2; ++i) {
            const float y = 248 + i * 47.f;
            text(g, tuningLabels[i + 3], {rightContent, y, 128, 24}, 15, white, juce::Justification::centredLeft, true);
            text(g, tuningHints[i + 3], {rightContent, y + 21, 245, 18}, 12, muted);
        }
    }
    const bool measuring = compOn && !audition.firstSelected();
    text(g, "Gain reduction", {rightContent, 354, 125, 27}, 14, white);
    drawSegments(g, {611, 362, 169, 11}, measuring ? juce::jlimit(0.f, 1.f, comp / 18.f) : 0.f, amber);
    text(g, measuring ? juce::String(comp, 1) + " dB" : "-", {784, 354, 70, 27}, 14, white, juce::Justification::centredRight);
    text(g, "Speech target", {rightContent, 509, 126, 30}, 14, white);
    text(g, "Peak ceiling", {rightContent, 551, 126, 30}, 14, white);
}

void VoiceEditor::drawSettings(juce::Graphics& g) {
    drawPanel(g, {26, 151, 415, 442});
    drawPanel(g, {457, 151, 417, 442});
    text(g, "Engine diagnostics", {46, 163, 370, 35}, 22, white, juce::Justification::centredLeft, true);
    const double rate = processor.hostRate.load();
    const auto latency = rate > 0 ? processor.getLatencySamples() * 1000.0 / rate : 0;
    const std::array<const char*, 5> keys = {"Sample rate", "Host buffer hint", "Channel count", "Added latency", "Callback time / audio budget"};
    const std::array<juce::String, 5> values = {
        juce::String(rate / 1000, 1) + " kHz", juce::String(processor.hostBlock.load()) + " samples",
        juce::String(processor.hostChannels.load()), juce::String(latency, 2) + " ms", juce::String(cpu, 2) + "%"
    };
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const float y = 213 + i * 42.f;
        text(g, keys[i], {46, y, 257, 30}, 15, muted);
        text(g, values[i], {309, y, 111, 30}, 15, white, juce::Justification::centredRight);
        g.setColour(edge);
        g.drawHorizontalLine(juce::roundToInt(y + 34), 46, 421);
    }
    text(g, "Share of each audio block spent processing.", {46, 429, 375, 28}, 14, muted);
    text(g, "Restore defaults and clear your mic setup.", {46, 518, 375, 28}, 14, muted);

    text(g, "Softens sharp S and SH sounds.", {477, 201, 377, 25}, 13, muted);
    text(g, "Presence", {477, 229, 102, 32}, 15, white, juce::Justification::centredLeft, true);
    text(g, "Warmer", {587, 259, 90, 20}, 12, muted);
    text(g, "Brighter", {694, 259, 79, 20}, 12, muted, juce::Justification::centredRight);

    g.setColour(edge);
    g.drawHorizontalLine(302, 477, 854);
    text(g, "Signal meters", {477, 310, 377, 30}, 19, white, juce::Justification::centredLeft, true);
    drawMeter(g, {477, 344, 377, 28}, "Input", input);
    drawMeter(g, {477, 381, 377, 28}, "Output", output);
    const bool original = audition.firstSelected();
    text(g, "Noise reduction", {477, 431, 212, 24}, 14, muted);
    text(g, original ? "-" : juce::String(noise, 1) + " dB", {734, 431, 120, 24}, 14, white, juce::Justification::centredRight);
    text(g, "Gate reduction", {477, 461, 212, 24}, 14, muted);
    text(g, original ? "-" : gateReading(), {734, 461, 120, 24}, 14, white, juce::Justification::centredRight);
    text(g, "Compression", {477, 491, 212, 24}, 14, muted);
    text(g, original ? "-" : juce::String(comp, 1) + " dB", {734, 491, 120, 24}, 14, white, juce::Justification::centredRight);
}

juce::String VoiceEditor::gateReading() const {
    return gate >= 99.f ? juce::String("muted") : gate < .1f ? juce::String("open") : juce::String(gate, 1) + " dB";
}

void VoiceEditor::timerCallback() {
    if (!isShowing())
        return;
    auto& meter = processor.engine.meter;
    const auto blocks = meter.blocks.load(std::memory_order_relaxed);
    const auto previousIdle = idleTicks;
    idleTicks = blocks == lastBlock ? std::min(100, idleTicks + 1) : 0;
    lastBlock = blocks;
    const auto clipped = meter.clippedBlocks.load(std::memory_order_relaxed);
    clipTicks = clipped != lastClippedBlock ? 20 : std::max(0, clipTicks - 1);
    lastClippedBlock = clipped;
    const float rawInput = idleTicks > 2 ? -100.f : meter.input.load(std::memory_order_relaxed);
    signalTicks = rawInput > noSignalDb ? 30 : std::max(0, signalTicks - 1);
    input = std::max(rawInput, input - 3.f);
    output = std::max(idleTicks > 2 ? -100.f : meter.output.load(std::memory_order_relaxed), output - 3.f);
    const bool idle = idleTicks > 10;
    noise = idle ? 0.f : meter.noiseReduction.load(std::memory_order_relaxed);
    gate = idle ? 0.f : meter.gateReduction.load(std::memory_order_relaxed);
    comp = idle ? 0.f : meter.compressionReduction.load(std::memory_order_relaxed);
    cpu = idle ? 0.f : meter.cpu.load(std::memory_order_relaxed);

    if (page == Page::setup) {
        const bool capturing = tve::isCapturing(processor.engine.calibrationStage());
        calibrate.setEnabled(!capturing);
        back.setEnabled(!capturing);
        cancel.setVisible(capturing);
    }
    if (idleTicks == 100 && previousIdle == 100)
        return;

    switch (page) {
        case Page::home: repaint(rect(26, 110, 848, 148)); break;
        case Page::setup: repaint(rect(46, 197, 808, 267)); break;
        case Page::advanced:
            repaint(rect(46, 245, 808, 143));
            repaint(rect(235, 472, 188, 26));
            break;
        case Page::settings: repaint(rect(46, 211, 808, 306)); break;
    }
}
