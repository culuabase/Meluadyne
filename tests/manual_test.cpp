#include "../Source/core/Renderer.h"
#include <cstdio>
#include <cmath>
int main()
{
    const double sr = 48000;
    AudioData a; a.sr = sr; a.ch.assign (1, {});
    double phase = 0;
    auto tone = [&] (double sec, auto midiAt) {
        for (int i = 0; i < (int) (sec * sr); ++i) {
            const double f = 440.0 * std::pow (2.0, (midiAt (i / sr) - 69.0) / 12.0);
            phase += 2 * M_PI * f / sr;
            a.ch[0].push_back ((float) (0.4 * std::sin (phase) + 0.2 * std::sin (2 * phase) + 0.1 * std::sin (3 * phase)));
        }
    };
    auto sil = [&] (double s) { for (int i = 0; i < (int) (s * sr); ++i) a.ch[0].push_back (0); };
    sil (0.3);
    tone (1.2, [] (double) { return 60.0; });                                  // một note dài 1.2 s (0.3-1.5)
    tone (0.08, [] (double t) { return 60.0 + 2.0 * t / 0.08; });
    tone (0.7, [] (double) { return 62.0; });                                  // note thứ hai liền kề qua đoạn trượt
    sil (0.3);

    auto an = Renderer::analyze (a);
    std::printf ("tự động: %zu note\n", an.notes.size());
    int fails = an.notes.size() != 2;
    if (fails) return 1;

    // 1) cắt đôi note dài ở 0.9 s
    auto split = NoteSegmenter::applyManual (an.frames, an.notes, {}, { 0.9 });
    std::printf ("sau khi cắt: %zu note\n", split.size());
    fails += split.size() != 3;
    if (split.size() == 3) fails += std::abs (split[0].endSec - split[1].startSec) > 1e-4f || std::abs (split[0].endSec - 0.9f) > 0.02f;

    // 2) gộp hai note ban đầu (ranh giới ~ 1.5 s)
    const double bd = 0.5 * (an.notes[0].endSec + an.notes[1].startSec);
    auto merged = NoteSegmenter::applyManual (an.frames, an.notes, { bd }, {});
    std::printf ("sau khi gộp: %zu note (%.2f-%.2f s)\n", merged.size(), merged.empty() ? 0 : merged[0].startSec, merged.empty() ? 0 : merged[0].endSec);
    fails += merged.size() != 1;

    // 3) remap giá trị theo note
    auto r = NoteSegmenter::remap (an.notes, split, { 3.0f, -1.0f }, 0.0f);
    std::printf ("remap: %.1f %.1f %.1f (kỳ vọng 3 3 -1)\n", r[0], r[1], r[2]);
    fails += std::abs (r[0] - 3) + std::abs (r[1] - 3) + std::abs (r[2] + 1) > 1e-4f;

    // 4) render: nửa sau của note bị cắt dịch +2 -> phải thành 62
    Analysis an2 = an; an2.notes = split;
    std::vector<float> off = { 0.0f, 2.0f, 0.0f }, vib (3, 1.0f);
    auto out = Renderer::render (a, an2, off, vib);
    auto chk = Renderer::analyze (out);
    float m1 = 0, m2 = 0; int c1 = 0, c2 = 0;
    for (auto& f : chk.frames) if (f.voiced()) {
        if (f.timeSec > 0.45f && f.timeSec < 0.8f) { m1 += f.midi; ++c1; }
        if (f.timeSec > 1.0f && f.timeSec < 1.4f) { m2 += f.midi; ++c2; } }
    m1 /= c1; m2 /= c2;
    std::printf ("nửa đầu %.2f (kỳ vọng 60), nửa sau %.2f (kỳ vọng 62)\n", m1, m2);
    fails += std::abs (m1 - 60) > 0.2f || std::abs (m2 - 62) > 0.2f;

    std::printf (fails ? "FAIL\n" : "OK\n");
    return fails;
}
