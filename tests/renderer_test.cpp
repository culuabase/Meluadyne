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
            const float v = (float) (0.4 * std::sin (phase) + 0.2 * std::sin (2 * phase) + 0.1 * std::sin (3 * phase) + 0.05 * std::sin (4 * phase));
            a.ch[0].push_back (v); a.ch[1].push_back (v * 0.8f);
        }
    };
    auto sil = [&] (double s) { for (int i = 0; i < (int) (s * sr); ++i) { a.ch[0].push_back (0); a.ch[1].push_back (0); } };
    sil (0.3);
    tone (0.7, [] (double t) { return 57.0 + 0.3 * std::sin (2 * M_PI * 5.5 * t); });  // A3 vibrato
    tone (0.08, [] (double t) { return 57.0 + 3.0 * t / 0.08; });
    tone (0.7, [] (double) { return 60.0; });                                           // C4
    tone (0.08, [] (double t) { return 60.0 - 5.0 * t / 0.08; });
    tone (0.7, [] (double) { return 55.2; });                                           // G3 +20c
    sil (0.3);
    tone (0.5, [] (double) { return 62.0; });                                           // D4 cô lập, không sửa
    sil (0.2);

    auto an = Renderer::analyze (a);
    std::printf ("note gốc: %zu\n", an.notes.size());
    for (auto& n : an.notes) std::printf ("  %.2f-%.2f midi %.2f\n", n.startSec, n.endSec, n.medianMidi);
    int fails = an.notes.size() != 4;
    if (fails) { std::printf ("FAIL phân tích\n"); return 1; }

    // sửa: note0 +2 nửa cung, note1 giữ, note2 kéo về đúng nốt 55 (-0.2)
    std::vector<float> off = { 2.0f, 0.0f, 55.0f - an.notes[2].medianMidi, 0.0f };
    std::vector<float> vib (an.notes.size(), 1.0f);
    auto out = Renderer::render (a, an, off, vib);
    fails += out.numSamples() != a.numSamples();

    // phân tích lại kết quả
    auto an2 = Renderer::analyze (out);
    std::printf ("note sau sửa: %zu\n", an2.notes.size());
    const int expect[] = { 59, 60, 55, 62 };
    if (an2.notes.size() == 4)
        for (int i = 0; i < 4; ++i)
        {
            std::printf ("  note %d: midi %d (%+.0f cent) kỳ vọng %d\n", i, an2.notes[(size_t) i].midiRounded, an2.notes[(size_t) i].cents, expect[i]);
            if (an2.notes[(size_t) i].midiRounded != expect[i]) ++fails;
        }
    else ++fails;
    if (an2.notes.size() == 4 && std::abs (an2.notes[2].cents) > 12.0f) { std::printf ("  note 2 chưa về đúng pitch\n"); ++fails; }

    // note cô lập không sửa phải giữ nguyên từng mẫu
    const int mid = (int) ((an.notes[3].startSec + an.notes[3].endSec) * 0.5 * sr);
    float maxDiff = 0; for (int i = mid - 2000; i < mid + 2000; ++i) maxDiff = std::max (maxDiff, std::abs (out.ch[0][(size_t) i] - a.ch[0][(size_t) i]));
    std::printf ("lệch mẫu ở note không sửa: %.6f\n", maxDiff);
    fails += maxDiff > 1e-6f;

    // mức năng lượng note 0 trước/sau
    auto rms = [] (const AudioData& d, double t0, double t1, double sr_) { double s = 0; int c = 0; for (int i = (int) (t0 * sr_); i < (int) (t1 * sr_); ++i) { s += d.ch[0][(size_t) i] * d.ch[0][(size_t) i]; ++c; } return std::sqrt (s / c); };
    const double r0 = rms (a, 0.5, 0.9, sr), r1 = rms (out, 0.5, 0.9, sr);
    std::printf ("RMS note 0: %.3f -> %.3f (%.1f dB)\n", r0, r1, 20 * std::log10 (r1 / r0));
    fails += std::abs (20 * std::log10 (r1 / r0)) > 3.0;


    // vibrato = 0: đường pitch của note 0 phải phẳng hơn rõ rệt (gốc dao động ±0.3 nửa cung)
    auto stddev = [] (const Analysis& x, double t0, double t1) {
        double s = 0, s2 = 0; int c = 0;
        for (auto& f : x.frames) if (f.voiced() && f.timeSec > t0 && f.timeSec < t1) { s += f.midi; s2 += f.midi * f.midi; ++c; }
        const double m = s / c; return std::sqrt (std::max (0.0, s2 / c - m * m)); };
    std::vector<float> zero (an.notes.size(), 0.0f), vib0 (an.notes.size(), 1.0f), vib2 = vib0;
    vib0[0] = 0.0f; vib2[0] = 2.0f;
    auto flat = Renderer::analyze (Renderer::render (a, an, zero, vib0));
    auto wide = Renderer::analyze (Renderer::render (a, an, zero, vib2));
    const double sd0 = stddev (an, 0.5, 0.9), sdF = stddev (flat, 0.5, 0.9), sdW = stddev (wide, 0.5, 0.9);
    std::printf ("độ lệch chuẩn pitch note 0: gốc %.3f | vib 0: %.3f | vib 2: %.3f\n", sd0, sdF, sdW);
    fails += (sdF > 0.35 * sd0) + (sdW < 1.4 * sd0);

    // drift = 0: làm phẳng độ trôi chậm (0.8 Hz, ±0.5 nửa cung) mà không làm mất cao độ trung tâm
    {
        AudioData d; d.sr = sr; d.ch.assign (1, {}); double ph = 0;
        for (int i = 0; i < (int) (0.3 * sr); ++i) d.ch[0].push_back (0);
        for (int i = 0; i < (int) (1.6 * sr); ++i) {
            const double t = i / sr, m = 60.0 + 0.5 * std::sin (2 * M_PI * 0.8 * t);
            ph += 2 * M_PI * 440.0 * std::pow (2.0, (m - 69.0) / 12.0) / sr;
            d.ch[0].push_back ((float) (0.4 * std::sin (ph) + 0.2 * std::sin (2 * ph) + 0.1 * std::sin (3 * ph))); }
        for (int i = 0; i < (int) (0.3 * sr); ++i) d.ch[0].push_back (0);
        auto da = Renderer::analyze (d);
        fails += da.notes.size() != 1;
        if (da.notes.size() == 1)
        {
            auto flat = Renderer::analyze (Renderer::render (d, da, { 0.0f }, { 1.0f }, { 0.0f }));
            const double sdO = stddev (da, 0.5, 1.7), sdD = stddev (flat, 0.5, 1.7);
            double s = 0; int c = 0; for (auto& f : flat.frames) if (f.voiced() && f.timeSec > 0.5f && f.timeSec < 1.7f) { s += f.midi; ++c; }
            std::printf ("drift 0: độ lệch chuẩn %.3f -> %.3f, trung tâm %.2f (kỳ vọng ~60)\n", sdO, sdD, s / c);
            fails += (sdD > 0.4 * sdO) + (std::abs (s / c - 60.0) > 0.25);
        }
    }

    // formant +4 nửa cung: cao độ giữ nguyên (200 Hz), trọng tâm phổ phải dịch lên
    {
        AudioData v; v.sr = sr; v.ch.assign (1, {});
        const double f0 = 200.0, fmtHz = 900.0;
        auto vowel = [&] (double t) { double y = 0; for (int h = 1; h <= 30; ++h) { const double fh = h * f0, g = std::exp (-0.5 * std::pow ((fh - fmtHz) / 250.0, 2.0));
                                                  y += g * std::sin (2 * M_PI * fh * t); } return (float) (0.12 * y); };
        for (int i = 0; i < (int) (0.3 * sr); ++i) v.ch[0].push_back (0);
        for (int i = 0; i < (int) (1.2 * sr); ++i) v.ch[0].push_back (vowel (i / sr));
        for (int i = 0; i < (int) (0.3 * sr); ++i) v.ch[0].push_back (0);
        auto va = Renderer::analyze (v);
        fails += va.notes.size() != 1;
        if (va.notes.size() == 1)
        {
            auto shifted = Renderer::render (v, va, { 0.0f }, { 1.0f }, { 1.0f }, { 4.0f });
            auto centroid = [&] (const AudioData& d) {       // trọng tâm phổ qua biên độ các hài
                double num = 0, den = 0; const int a0 = (int) (0.6 * sr), len = (int) (0.4 * sr);
                for (int h = 1; h <= 30; ++h) { double re = 0, im = 0; const double w = 2 * M_PI * h * f0 / sr;
                    for (int i = 0; i < len; ++i) { re += d.ch[0][(size_t) (a0 + i)] * std::cos (w * i); im += d.ch[0][(size_t) (a0 + i)] * std::sin (w * i); }
                    const double amp = std::sqrt (re * re + im * im); num += amp * h * f0; den += amp; }
                return num / den; };
            const double c0 = centroid (v), c1 = centroid (shifted);
            auto pa = Renderer::analyze (shifted);
            double ms = 0; int mc = 0; for (auto& f : pa.frames) if (f.voiced() && f.timeSec > 0.6f && f.timeSec < 1.4f) { ms += 440.0 * std::pow (2.0, (f.midi - 69.0) / 12.0); ++mc; }
            std::printf ("formant +4: trọng tâm phổ %.0f -> %.0f Hz (x%.2f), f0 %.1f Hz (kỳ vọng 200)\n", c0, c1, c1 / c0, ms / mc);
            fails += (c1 / c0 < 1.12 || c1 / c0 > 1.45) + (std::abs (ms / mc - f0) > 3.0);
        }
    }

    std::printf (fails ? "FAIL\n" : "OK\n");
    return fails;
}
