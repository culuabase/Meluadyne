#include "PluginEditor.h"

MeluadyneEditor::MeluadyneEditor (MeluadyneProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setSize (780, 440);
    setResizable (true, true);
    setResizeLimits (520, 300, 1800, 1000);

    recButton.setClickingTogglesState (true);
    recButton.setColour (juce::TextButton::buttonOnColourId, juce::Colours::red);
    recButton.onClick = [this] { proc.setRecording (recButton.getToggleState()); };
    analyzeButton.onClick = [this] { recButton.setToggleState (false, juce::dontSendNotification);
                                     proc.setRecording (false); proc.analyzeCapture(); };
    clearButton.onClick = [this] { recButton.setToggleState (false, juce::dontSendNotification); proc.clearCapture(); };
    status.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    status.setJustificationType (juce::Justification::centredRight);

    for (auto* c : std::initializer_list<juce::Component*> { &recButton, &analyzeButton, &clearButton, &status })
        addAndMakeVisible (c);
    startTimerHz (30);
}

void MeluadyneEditor::resized()
{
    auto top = getLocalBounds().removeFromTop (36).reduced (6, 4);
    recButton.setBounds (top.removeFromLeft (90));     top.removeFromLeft (6);
    analyzeButton.setBounds (top.removeFromLeft (90)); top.removeFromLeft (6);
    clearButton.setBounds (top.removeFromLeft (70));
    status.setBounds (top);
}

void MeluadyneEditor::timerCallback()
{
    juce::String s;
    if (proc.isRecording())      s = "Đang thu... " + juce::String (proc.getCaptureSeconds(), 1) + " s  (bấm Play trong Cubase)";
    else if (proc.isAnalyzing()) s = "Đang phân tích...";
    else if (auto r = proc.getResult()) s = juce::String (proc.getCaptureSeconds(), 1) + " s, " + juce::String ((int) r->notes.size()) + " note";
    else if (proc.getCaptureSeconds() > 0) s = "Đã thu " + juce::String (proc.getCaptureSeconds(), 1) + " s — bấm Analyze";
    else                         s = "Bấm Record rồi Play trong Cubase";

    const float hz = proc.detectedHz.load();
    if (hz > 0) s += "   |   live: " + noteName ((int) std::round (Yin::hzToMidi (hz)));
    status.setText (s, juce::dontSendNotification);
    repaint();
}

juce::String MeluadyneEditor::noteName (int midi)
{
    static const char* names[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
    return juce::String (names[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
}

void MeluadyneEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff15171c));
    drawRoll (g, getLocalBounds().withTrimmedTop (40).reduced (6));
}

void MeluadyneEditor::drawRoll (juce::Graphics& g, juce::Rectangle<int> area)
{
    const int keyW = 44;
    auto keys = area.removeFromLeft (keyW);
    auto res = proc.getResult();
    const std::vector<PitchFrame>* frames = res ? &res->frames : nullptr;

    // Khoảng nốt hiển thị: bao quanh dữ liệu, tối thiểu 2 quãng tám
    int lo = 48, hi = 72;
    float duration = 1.0f;
    if (frames && ! frames->empty())
    {
        float mn = 1000, mx = 0;
        for (auto& f : *frames) if (f.voiced()) { mn = std::min (mn, f.midi); mx = std::max (mx, f.midi); }
        if (mx > mn) { lo = (int) std::floor (mn) - 3; hi = (int) std::ceil (mx) + 3; }
        if (hi - lo < 24) { const int c = (hi + lo) / 2; lo = c - 12; hi = c + 12; }
        duration = frames->back().timeSec;
    }
    const float rows = (float) (hi - lo + 1);
    const float rowH = (float) area.getHeight() / rows;
    auto yOf = [&] (float midi) { return (float) area.getBottom() - (midi - (float) lo + 0.5f) * rowH; };

    for (int m = lo; m <= hi; ++m)
    {
        const bool black = juce::String ("010100101010")[((m % 12) + 12) % 12] == '1';
        auto row = juce::Rectangle<float> ((float) area.getX(), (float) area.getBottom() - (float) (m - lo + 1) * rowH,
                                           (float) area.getWidth(), rowH);
        g.setColour (black ? juce::Colour (0xff1b1e25) : juce::Colour (0xff20242c));
        g.fillRect (row);
        g.setColour (juce::Colour (0xff2c313b));
        g.drawHorizontalLine ((int) row.getBottom(), row.getX(), row.getRight());

        auto k = juce::Rectangle<float> ((float) keys.getX(), row.getY(), (float) keyW, rowH);
        g.setColour (black ? juce::Colours::black : juce::Colours::white.withAlpha (0.92f));
        g.fillRect (k.reduced (0, 0.5f));
        if (m % 12 == 0 && rowH > 6)
        {
            g.setColour (juce::Colours::black);
            g.setFont (juce::FontOptions (std::min (12.0f, rowH)));
            g.drawText (noteName (m), k.toNearestInt().reduced (3, 0), juce::Justification::centredRight);
        }
    }

    if (! frames || frames->empty())
    {
        g.setColour (juce::Colours::grey);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText ("Chưa có dữ liệu — Record, Play trong Cubase, rồi Analyze", area, juce::Justification::centred);
        return;
    }

    auto xOf = [&] (float t) { return (float) area.getX() + t / duration * (float) area.getWidth(); };

    // Các note (blob) đã tách, đặt ở nốt bán cung gần nhất
    for (auto& n : res->notes)
    {
        auto r = juce::Rectangle<float> (xOf (n.startSec), (float) area.getBottom() - (float) (n.midiRounded - lo + 1) * rowH,
                                         xOf (n.endSec) - xOf (n.startSec), rowH).reduced (0.0f, 1.0f);
        const float off = std::min (1.0f, std::abs (n.cents) / 50.0f);      // càng lệch càng ngả cam
        g.setColour (juce::Colour (0xff3b82c4).interpolatedWith (juce::Colour (0xffe0883a), off).withAlpha (0.75f));
        g.fillRoundedRectangle (r, 3.0f);
        if (r.getWidth() > 54 && rowH > 11)
        {
            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (std::min (12.0f, rowH - 2.0f)));
            g.drawText (noteName (n.midiRounded) + " " + (n.cents >= 0 ? "+" : "") + juce::String ((int) std::round (n.cents)) + "c",
                        r.toNearestInt().reduced (4, 0), juce::Justification::centredLeft);
        }
    }

    // Đường cong pitch (ngắt ở đoạn vô thanh)
    juce::Path path; bool pen = false;
    for (auto& f : *frames)
    {
        if (! f.voiced()) { pen = false; continue; }
        const float x = xOf (f.timeSec), y = yOf (f.midi);
        if (! pen) { path.startNewSubPath (x, y); pen = true; } else path.lineTo (x, y);
    }
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.strokePath (path, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved));

    // Mốc thời gian mỗi giây
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.setFont (juce::FontOptions (11.0f));
    for (int s = 0; s <= (int) duration; ++s)
        g.drawText (juce::String (s) + "s", (int) xOf ((float) s) + 2, area.getBottom() - 14, 30, 12, juce::Justification::left);
}
