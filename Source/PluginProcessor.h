#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "core/Yin.h"
#include "core/PitchAnalyzer.h"
#include "core/NoteSegmenter.h"
#include <atomic>
#include <memory>
#include <thread>

struct AnalysisResult
{
    std::vector<PitchFrame> frames;
    std::vector<Note> notes;
};

class MeluadyneProcessor : public juce::AudioProcessor
{
public:
    MeluadyneProcessor();
    ~MeluadyneProcessor() override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Meluadyne"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    // --- Realtime (v0.1) ---
    std::atomic<float> detectedHz { 0.0f };
    std::atomic<float> confidence { 0.0f };

    // --- Thu + phân tích offline (v0.2) ---
    void setRecording (bool on);
    bool isRecording() const { return recording.load(); }
    void clearCapture();
    void analyzeCapture();                       // chạy nền, không chặn UI
    bool isAnalyzing() const { return analyzing.load(); }
    float getCaptureSeconds() const { return sr > 0 ? (float) captureLen.load() / (float) sr : 0.0f; }
    std::shared_ptr<const AnalysisResult> getResult() const
    { const juce::ScopedLock sl (resultLock); return result; }

private:
    std::unique_ptr<Yin> yin;
    std::vector<float> ring, window;
    int writePos = 0, hopCounter = 0, hop = 512;
    double sr = 0;

    static constexpr int maxCaptureSeconds = 60;
    std::vector<float> captureBuf;
    std::atomic<int> captureLen { 0 };
    std::atomic<bool> recording { false }, analyzing { false };

    std::thread worker;
    mutable juce::CriticalSection resultLock;
    std::shared_ptr<const AnalysisResult> result;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeluadyneProcessor)
};
