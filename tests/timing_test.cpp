#include "../Source/core/Renderer.h"
#include <cstdio>
#include <cmath>
int main()
{
    const double sr = 48000;
    AudioData a; a.sr = sr; a.ch.assign (2, {});
    double phase = 0;
    auto tone = [&] (double sec, auto midiAt) {
        for (int i = 0; i < (int) (sec * sr); ++i) {
            const double f = 440.0 * std::pow (2.0, (midiAt (i / sr) - 69.0) / 12.0);
            phase += 2 * M_PI * f / sr;
            const float v = (float) (0.4 * std::sin (phase) + 0.2 * std::sin (2 * phase) + 0.1 * std::sin (3 * phase));
            a.ch[0].push_back (v); a.ch[1].push_back (v * 0.7f);
        }
    };
    auto sil = [&] (double s) { for (int i = 0; i < (int) (s * sr); ++i) { a.ch[0].push_back (0); a.ch[1].push_back (0); } };
    sil (0.3);
    tone (0.9, [] (double) { return 60.0; });                                   // 0.3 - 1.2
    tone (0.06, [] (double t) { return 60.0 + 2.0 * t / 0.06; });              // chuyển tiếp 1.2 - 1.26
    tone (0.9, [] (double) { return 62.0; });                                   // 1.26 - 2.16
    sil (0.3);

    auto an = Renderer::analyze (a);
    std::printf ("note gốc: %zu\n", an.notes.size());
    if (an.notes.size() != 2) { std::printf ("FAIL phân tích\n"); return 1; }
    const double c = 0.5 * (an.notes[0].endSec + an.notes[1].startSec);
    std::printf ("ranh giới gốc ~ %.3f s\n", c);

    auto crossing = [] (const Analysis& x) {   // thời điểm cao độ vượt 61.0 (giữa hai nốt)
        for (auto& f : x.frames) if (f.voiced() && f.midi > 61.0f) return (double) f.timeSec; return -1.0; };
    const double c0 = crossing (an);

    int fails = 0;
    for (float shift : { 0.20f, -0.20f })
    {
        std::vector<float> zero (2, 0.0f), one (2, 1.0f), shifts = { shift, 0.0f };
        float lo, hi; TimeWarp::shiftRange (an.notes, an.frames, shifts, 0, lo, hi);
        auto out = Renderer::render (a, an, zero, one, one, zero, shifts);
        fails += out.numSamples() != a.numSamples();
        auto an2 = Renderer::analyze (out);
        const double c1 = crossing (an2);
        std::printf ("dời %+.2f s: giao điểm %.3f -> %.3f (dời %+.3f), phạm vi cho phép [%.2f, %.2f]\n", shift, c0, c1, c1 - c0, lo, hi);
        fails += std::abs ((c1 - c0) - shift) > 0.05;
        fails += an2.notes.size() != 2;
        if (an2.notes.size() == 2)
        {
            std::printf ("   note: %d và %d (kỳ vọng 60 và 62), ranh giới %.3f\n", an2.notes[0].midiRounded, an2.notes[1].midiRounded,
                         0.5 * (an2.notes[0].endSec + an2.notes[1].startSec));
            fails += an2.notes[0].midiRounded != 60 || an2.notes[1].midiRounded != 62;
        }
        // phần im lặng hai đầu phải giữ nguyên
        float maxHead = 0, maxTail = 0;
        for (int i = 0; i < (int) (0.25 * sr); ++i) maxHead = std::max (maxHead, std::abs (out.ch[0][(size_t) i]));
        for (int i = out.numSamples() - (int) (0.25 * sr); i < out.numSamples(); ++i) maxTail = std::max (maxTail, std::abs (out.ch[0][(size_t) i]));
        fails += maxHead > 1e-6f || maxTail > 1e-6f;
        // năng lượng note 0 giữ gần nguyên (không bị tắt/nhân đôi)
        auto rms = [] (const AudioData& d, double t0, double t1, double sr_) { double s = 0; int n = 0; for (int i = (int) (t0 * sr_); i < (int) (t1 * sr_); ++i) { s += d.ch[0][(size_t) i] * d.ch[0][(size_t) i]; ++n; } return std::sqrt (s / n); };
        const double db = 20 * std::log10 (rms (out, 0.5, 1.0, sr) / rms (a, 0.5, 1.0, sr));
        std::printf ("   RMS 0.5-1.0 s: %+.2f dB\n", db);
        fails += std::abs (db) > 2.0;
    }
    std::printf (fails ? "FAIL\n" : "OK\n");
    return fails;
}
