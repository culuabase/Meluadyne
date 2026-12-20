#include "../Source/core/PitchAnalyzer.h"
#include <cstdio>
#include <cmath>
int main()
{
    const double sr = 48000;
    std::vector<float> x;
    double phase = 0;
    auto synth = [&] (double seconds, auto hzAt) {
        const int n = (int) (seconds * sr);
        for (int i = 0; i < n; ++i)
        {
            const double f = hzAt (i / sr);
            phase += 2 * M_PI * f / sr;
            x.push_back ((float) (0.5 * std::sin (phase) + 0.25 * std::sin (2 * phase) + 0.12 * std::sin (3 * phase)));
        }
    };
    auto silence = [&] (double s) { for (int i = 0; i < (int) (s * sr); ++i) x.push_back (0.0f); };

    silence (0.5);                                                     // 0.0 - 0.5
    synth (1.0, [] (double t) { return 220.0 * std::pow (2.0, 0.3 / 12 * std::sin (2 * M_PI * 5.5 * t)); }); // 0.5 - 1.5 (vibrato ±30 cent)
    synth (0.5, [] (double t) { return 220.0 * std::pow (2.0, 7.0 / 12 * t / 0.5); });                      // 1.5 - 2.0 (trượt lên 7 nửa cung)
    silence (0.5);                                                     // 2.0 - 2.5

    auto frames = PitchAnalyzer::analyze (x, sr);
    int fails = 0, voicedInVib = 0, badVib = 0, voicedInSil = 0;
    for (auto& f : frames)
    {
        if (f.timeSec > 0.7f && f.timeSec < 1.3f)
        { if (f.voiced()) { ++voicedInVib; if (std::abs (f.midi - 57.0f) > 0.5f) ++badVib; } }
        if (f.timeSec < 0.4f || f.timeSec > 2.2f) { if (f.voiced()) ++voicedInSil; }
    }
    std::printf ("frames: %zu\nvibrato region: %d voiced, %d outside ±50 cent of A3\nvoiced frames in silence: %d\n",
                 frames.size(), voicedInVib, badVib, voicedInSil);
    fails += (voicedInVib < 40) + (badVib > 0) + (voicedInSil > 0);

    // đoạn trượt: midi phải tăng đơn điệu xấp xỉ từ 57 đến 64
    float first = 0, last = 0;
    for (auto& f : frames) if (f.voiced() && f.timeSec > 1.55f && f.timeSec < 1.6f) { first = f.midi; break; }
    for (auto& f : frames) if (f.voiced() && f.timeSec > 1.9f && f.timeSec < 1.95f) last = f.midi;
    std::printf ("glide: %.2f -> %.2f (kỳ vọng ~57.7 -> ~63.5)\n", first, last);
    fails += (first < 57.0f || first > 58.5f || last < 62.5f || last > 64.5f);
    std::printf (fails ? "FAIL\n" : "OK\n");
    return fails;
}
