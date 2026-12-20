#pragma once
#include "PluginProcessor.h"

class MeluadyneEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MeluadyneEditor (MeluadyneProcessor&);
    ~MeluadyneEditor() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    void drawRoll (juce::Graphics&, juce::Rectangle<int> area);
    static juce::String noteName (int midi);

    MeluadyneProcessor& proc;
    juce::TextButton recButton { "Record" }, analyzeButton { "Analyze" }, clearButton { "Clear" };
    juce::Label status;
};
