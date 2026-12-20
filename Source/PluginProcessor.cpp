#include "PluginProcessor.h"
#include "PluginEditor.h"

MeluadyneProcessor::MeluadyneProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)) {}

MeluadyneProcessor::~MeluadyneProcessor()
{
    if (worker.joinable()) worker.join();
}

bool MeluadyneProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == l.getMainOutputChannelSet()
        && (l.getMainOutputChannelSet() == juce::AudioChannelSet::mono()
         || l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo());
}

void MeluadyneProcessor::prepareToPlay (double newSr, int)
{
    sr = newSr;
    yin = std::make_unique<Yin> (sr, 2048);
    ring.assign (2048, 0.0f);
    window.assign (2048, 0.0f);
    writePos = hopCounter = 0;

    if (! recording.load())
    {
        captureBuf.assign ((size_t) (maxCaptureSeconds * sr), 0.0f);  // cấp phát trước, audio thread không cấp phát
        captureLen.store (0);
    }
}

void MeluadyneProcessor::setRecording (bool on)
{
    if (on) captureLen.store (0);   // bắt đầu thu mới thì xoá bản cũ
    recording.store (on);
}

void MeluadyneProcessor::clearCapture()
{
    recording.store (false);
    captureLen.store (0);
    const juce::ScopedLock sl (resultLock);
    result.reset();
}

void MeluadyneProcessor::analyzeCapture()
{
    if (recording.load() || analyzing.load() || captureLen.load() < 4096) return;
    if (worker.joinable()) worker.join();

    std::vector<float> copy (captureBuf.begin(), captureBuf.begin() + captureLen.load());
    const double rate = sr;
    analyzing.store (true);
    worker = std::thread ([this, copy = std::move (copy), rate]
    {
        auto res = std::make_shared<AnalysisResult>();
        res->frames = PitchAnalyzer::analyze (copy, rate);
        res->notes  = NoteSegmenter::segment (res->frames);
        std::shared_ptr<const AnalysisResult> done = res;
        { const juce::ScopedLock sl (resultLock); result = done; }
        analyzing.store (false);
    });
}

void MeluadyneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), chans = buffer.getNumChannels();
    const int N = (int) ring.size();
    const bool rec = recording.load();
    int len = captureLen.load();
    const int cap = (int) captureBuf.size();

    // Âm thanh đi thẳng qua (chỉ phân tích, chưa sửa gì)
    for (int i = 0; i < n; ++i)
    {
        float mono = 0;
        for (int c = 0; c < chans; ++c) mono += buffer.getReadPointer (c)[i];
        mono /= (float) chans;

        if (rec && len < cap) captureBuf[(size_t) len++] = mono;

        ring[(size_t) writePos] = mono;
        writePos = (writePos + 1) % N;

        if (++hopCounter >= hop)
        {
            hopCounter = 0;
            for (int k = 0; k < N; ++k) window[(size_t) k] = ring[(size_t) ((writePos + k) % N)];
            float conf = 0;
            const float hz = yin->detect (window.data(), &conf);
            detectedHz.store (hz);
            confidence.store (conf);
        }
    }
    if (rec) captureLen.store (len);
}

juce::AudioProcessorEditor* MeluadyneProcessor::createEditor() { return new MeluadyneEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MeluadyneProcessor(); }
