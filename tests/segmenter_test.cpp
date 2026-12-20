#include "../Source/core/NoteSegmenter.h"
#include <cstdio>
#include <cmath>
int main()
{
    const double sr = 48000;
    std::vector<float> x; double phase = 0;
    auto tone = [&] (double sec, auto midiAt) {
        for (int i = 0; i < (int) (sec * sr); ++i) {
            const double f = 440.0 * std::pow (2.0, (midiAt (i / sr) - 69.0) / 12.0);
            phase += 2 * M_PI * f / sr;
            x.push_back ((float) (0.5 * std::sin (phase) + 0.25 * std::sin (2 * phase) + 0.12 * std::sin (3 * phase)));
        }
    };
    auto sil = [&] (double s) { for (int i = 0; i < (int) (s * sr); ++i) x.push_back (0.0f); };

    sil (0.3);
    tone (0.7, [] (double t) { return 57.0 + 0.4 * std::sin (2 * M_PI * 5.5 * t); });        // A3 có vibrato ±40 cent
    tone (0.08, [] (double t) { return 57.0 + 3.0 * t / 0.08; });                            // trượt nhanh lên
    tone (0.7, [] (double) { return 60.0; });                                                 // C4
    tone (0.10, [] (double t) { return 60.0 - 5.0 * t / 0.10; });                            // trượt xuống
    tone (0.7, [] (double) { return 55.0 + 0.2; });                                           // G3 hơi sharp (+20 cent)
    sil (0.3);
    tone (0.5, [] (double) { return 62.0; });                                                 // D4
    sil (0.2);

    auto frames = PitchAnalyzer::analyze (x, sr);
    auto notes = NoteSegmenter::segment (frames);
    const int expect[] = { 57, 60, 55, 62 };
    std::printf ("số note: %zu (kỳ vọng 4)\n", notes.size());
    int fails = notes.size() != 4;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        std::printf ("  note %zu: %.2f-%.2fs midi %d (%+.0f cent)\n", i, notes[i].startSec, notes[i].endSec, notes[i].midiRounded, notes[i].cents);
        if (i < 4 && notes[i].midiRounded != expect[i]) ++fails;
    }
    if (notes.size() == 4 && std::abs (notes[2].cents - 20.0f) > 8.0f) { std::printf ("cents note 3 sai\n"); ++fails; }
    std::printf (fails ? "FAIL\n" : "OK\n");
    return fails;
}
