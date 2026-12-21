#pragma once
#include "AraUI.h"

class MeluadyneAraProcessor final : public juce::AudioProcessor, public juce::AudioProcessorARAExtension
{
public:
    MeluadyneAraProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                           .withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}

    void prepareToPlay (double sr, int block) override { prepareToPlayForARA (sr, block, getMainBusNumOutputChannels(), getProcessingPrecision()); }
    void releaseResources() override { releaseResourcesForARA(); }
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    { return l.getMainOutputChannelSet() == juce::AudioChannelSet::mono() || l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals nd;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                playhead.playing = pos->getIsPlaying();
                playhead.timeSec = pos->getTimeInSeconds().orFallback (0.0);
            }
        if (! processBlockForARA (buffer, isRealtime(), getPlayHead()))
            processBlockBypassed (buffer, midi);
    }
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Meluadyne ARA"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { double t; return getTailLengthSecondsForARA (t) ? t : 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::MemoryOutputStream out (dest, false);
        out.writeInt (scale.key.load()); out.writeInt (scale.type.load());
    }
    void setStateInformation (const void* data, int size) override
    {
        if (size < 8) return;
        juce::MemoryInputStream in (data, (size_t) size, false);
        const int k = in.readInt(), t = in.readInt();
        scale.key = juce::jlimit (0, 11, k);
        scale.type = juce::jlimit (0, (int) Scale::types().size() - 1, t);
    }

    PlayheadInfo playhead;
    ScaleSettings scale;
};

class MeluadyneAraEditor final : public juce::AudioProcessorEditor, public juce::AudioProcessorEditorARAExtension
{
public:
    explicit MeluadyneAraEditor (MeluadyneAraProcessor& p)
        : juce::AudioProcessorEditor (&p), juce::AudioProcessorEditorARAExtension (&p)
    {
        if (auto* v = getARAEditorView())
        {
            roll = std::make_unique<RollView> (*v, &p.playhead, &p.scale);
            scaleRef = &p.scale;
            addAndMakeVisible (*roll);

            auto add = [this] (juce::Component& c) { addAndMakeVisible (c); };
            for (auto* b : { &undoB, &redoB, &correctSel, &correctAllB, &resetSel, &resetAllB, &reanalyzeB, &pitchTool, &vibTool, &driftTool, &formantTool, &timeTool, &splitTool, &handTool })
                add (*b);
            undoB.onClick       = [this] { roll->undo(); };
            redoB.onClick       = [this] { roll->redo(); };
            correctSel.onClick  = [this] { roll->correctSelected ((float) strength.getValue() / 100.0f); };
            correctAllB.onClick = [this] { roll->correctAll ((float) strength.getValue() / 100.0f); };
            resetSel.onClick    = [this] { roll->resetSelected(); };
            resetAllB.onClick   = [this] { roll->resetAll(); };
            reanalyzeB.onClick  = [this] { roll->reanalyze(); };

            for (auto* b : { &pitchTool, &vibTool, &driftTool, &formantTool, &timeTool, &splitTool, &handTool }) { b->setRadioGroupId (7); b->setClickingTogglesState (true); b->setColour (juce::TextButton::buttonOnColourId, pl::accent); }
            pitchTool.setToggleState (true, juce::dontSendNotification);
            pitchTool.onClick = [this] { roll->setTool (Tool::Pitch); };
            vibTool.onClick   = [this] { roll->setTool (Tool::Vibrato); };
            driftTool.onClick = [this] { roll->setTool (Tool::Drift); };
            formantTool.onClick = [this] { roll->setTool (Tool::Formant); };
            timeTool.onClick  = [this] { roll->setTool (Tool::Time); };
            splitTool.onClick = [this] { roll->setTool (Tool::Split); };
            handTool.onClick  = [this] { roll->setTool (Tool::Hand); };
            roll->onToolChanged = [this] (Tool t)
            { (t == Tool::Pitch ? pitchTool : t == Tool::Vibrato ? vibTool : t == Tool::Drift ? driftTool : t == Tool::Formant ? formantTool : t == Tool::Time ? timeTool : t == Tool::Split ? splitTool : handTool).setToggleState (true, juce::dontSendNotification); };

            strength.setSliderStyle (juce::Slider::LinearHorizontal);
            strength.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
            strength.setRange (0, 100, 1); strength.setValue (100); strength.setTextValueSuffix ("%");
            strengthLabel.setText ("Mức chỉnh", juce::dontSendNotification);
            strengthLabel.setColour (juce::Label::textColourId, pl::rulerText);
            status.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
            status.setJustificationType (juce::Justification::centredRight);
            add (strength); add (strengthLabel); add (status);

            // thang âm
            scaleLabel.setText ("Thang âm", juce::dontSendNotification);
            scaleLabel.setColour (juce::Label::textColourId, pl::rulerText);
            for (int k = 0; k < 12; ++k) keyBox.addItem (Scale::keyName (k), k + 1);
            for (size_t t = 0; t < Scale::types().size(); ++t) scaleBox.addItem (Scale::types()[t].name, (int) t + 1);
            keyBox.setSelectedId (p.scale.key.load() + 1, juce::dontSendNotification);
            scaleBox.setSelectedId (p.scale.type.load() + 1, juce::dontSendNotification);
            keyBox.onChange   = [this] { scaleRef->key = keyBox.getSelectedId() - 1; roll->repaint(); };
            scaleBox.onChange = [this] { scaleRef->type = scaleBox.getSelectedId() - 1; roll->repaint(); };
            add (scaleLabel); add (keyBox); add (scaleBox);

            uiTimer.f = [this]
            {
                status.setText (roll->statusText(), juce::dontSendNotification);
                undoB.setEnabled (roll->canUndo()); redoB.setEnabled (roll->canRedo());
            };
            uiTimer.startTimerHz (8);
        }
        setResizable (true, false);   // ARA yêu cầu editor co giãn được
        setSize (1280, 580);
    }
    ~MeluadyneAraEditor() override { uiTimer.stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (pl::bg);
        g.setColour (pl::ruler); g.fillRect (getLocalBounds().removeFromTop (barH * 2));
        if (! isARAEditorView())
        { g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (15.0f));
          g.drawFittedText ("Không phát hiện host ARA. Plugin này chỉ chạy ở chế độ ARA (Cubase: Audio Extension).", getLocalBounds(), juce::Justification::centred, 2); }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (barH).reduced (6, 6);
        auto put = [&] (juce::Component& c, int w, int gap = 6) { c.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (gap); };
        put (undoB, 54, 2); put (redoB, 54, 14);
        put (pitchTool, 56, 2); put (vibTool, 66, 2); put (driftTool, 52, 2); put (formantTool, 66, 2); put (timeTool, 62, 2); put (splitTool, 80, 2); put (handTool, 52, 12);
        status.setBounds (bar);

        bar = r.removeFromTop (barH).reduced (6, 6);
        put (scaleLabel, 68, 0); put (keyBox, 62, 4); put (scaleBox, 150, 14);
        put (strengthLabel, 70, 0); put (strength, 170, 8);
        put (correctSel, 92); put (correctAllB, 100, 14);
        put (resetSel, 84); put (resetAllB, 96); put (reanalyzeB, 104);
        if (roll) roll->setBounds (r);
    }

private:
    struct T : juce::Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } };
    static constexpr int barH = 38;

    std::unique_ptr<RollView> roll;
    juce::TextButton undoB { "Undo" }, redoB { "Redo" }, pitchTool { "Pitch" }, vibTool { "Vibrato" }, driftTool { "Drift" }, formantTool { "Formant" }, timeTool { "Timing" }, splitTool { "Cắt/Gộp" }, handTool { "Tay" },
                     correctSel { "Chỉnh note" }, correctAllB { "Chỉnh tất cả" },
                     resetSel { "Reset note" }, resetAllB { "Reset tất cả" }, reanalyzeB { "Phân tích lại" };
    juce::Slider strength; juce::Label strengthLabel, scaleLabel, status;
    juce::ComboBox keyBox, scaleBox;
    ScaleSettings* scaleRef = nullptr;
    T uiTimer;
};

inline juce::AudioProcessorEditor* MeluadyneAraProcessor::createEditor() { return new MeluadyneAraEditor (*this); }
