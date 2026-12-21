#pragma once
// Áp dụng chỉnh sửa cao độ từng note lên audio gốc -> audio đã xử lý. Không phụ thuộc JUCE.
#include "PitchAnalyzer.h"
#include "NoteSegmenter.h"
#include "PsolaShifter.h"
#include "TimeWarp.h"
#include <memory>

struct AudioData
{
    std::vector<std::vector<float>> ch;
    double sr = 0;
    int numSamples() const { return ch.empty() ? 0 : (int) ch[0].size(); }
};

struct Analysis
{
    std::vector<PitchFrame> frames;
    std::vector<Note> notes;
    int hop = 512, window = 2048;
    float peak = 1.0f;     // biên độ lớn nhất của audio (để vẽ dạng sóng)
    int id = 0;            // định danh lần phân tích (đổi khi phân tích lại, không đổi khi tách/gộp note)
};

class Renderer
{
public:
    static Analysis analyze (const AudioData& a)
    {
        Analysis an;
        std::vector<float> mono (a.ch.empty() ? 0 : a.ch[0].size(), 0.0f);
        for (auto& c : a.ch) for (size_t i = 0; i < mono.size(); ++i) mono[i] += c[i] / (float) a.ch.size();
        an.frames = PitchAnalyzer::analyze (mono, a.sr, an.hop, an.window);
        an.notes  = NoteSegmenter::segment (an.frames);
        float pk = 1e-6f;
        for (auto& c : a.ch) for (float v : c) pk = std::max (pk, std::abs (v));
        an.peak = pk;
        return an;
    }

    // offsets[i]: dịch note i bao nhiêu nửa cung (có thể lẻ).
    // vibs[i]: hệ số biên độ vibrato/dao động của note i (1 = giữ nguyên, 0 = phẳng hoàn toàn, 2 = gấp đôi).
    // Các note liền nhau (nối bằng đoạn chuyển tiếp có cao độ) được xử lý cùng một lượt;
    // mức dịch trượt mượt qua đoạn chuyển tiếp giữa hai note.
    // drifts[i]: hệ số cho phần "trôi" chậm của note i (1 = giữ nguyên, 0 = làm phẳng). vibs[i] chỉ tác động lên phần dao động nhanh.
    static bool isEdited (const std::vector<float>& offsets, const std::vector<float>& vibs, const std::vector<float>& drifts)
    { return isEdited (offsets, vibs, drifts, std::vector<float> (offsets.size(), 0.0f)); }

    // formants[i]: dịch formant (nửa cung) của note i, không đổi cao độ
    static bool isEdited (const std::vector<float>& offsets, const std::vector<float>& vibs,
                          const std::vector<float>& drifts, const std::vector<float>& formants)
    { return isEdited (offsets, vibs, drifts, formants, std::vector<float> (offsets.size(), 0.0f)); }

    // shifts[k]: dời ranh giới giữa note k và k+1 (giây)
    static bool isEdited (const std::vector<float>& offsets, const std::vector<float>& vibs,
                          const std::vector<float>& drifts, const std::vector<float>& formants, const std::vector<float>& shifts)
    {
        for (float x : shifts) if (std::abs (x) > 1e-4f) return true;
        for (float f : formants) if (std::abs (f) > 1e-3f) return true;
        for (float o : offsets) if (std::abs (o) > 1e-3f) return true;
        for (float v : vibs)    if (std::abs (v - 1.0f) > 1e-3f) return true;
        for (float d : drifts)  if (std::abs (d - 1.0f) > 1e-3f) return true;
        return false;
    }

    static AudioData render (const AudioData& orig, const Analysis& an,
                             const std::vector<float>& offsets, const std::vector<float>& vibs)
    { return render (orig, an, offsets, vibs, std::vector<float> (offsets.size(), 1.0f)); }

    static AudioData render (const AudioData& orig, const Analysis& an,
                             const std::vector<float>& offsets, const std::vector<float>& vibs, const std::vector<float>& drifts)
    { return render (orig, an, offsets, vibs, drifts, std::vector<float> (offsets.size(), 0.0f)); }

    static AudioData render (const AudioData& orig, const Analysis& an,
                             const std::vector<float>& offsets, const std::vector<float>& vibs,
                             const std::vector<float>& drifts, const std::vector<float>& formants)
    { return render (orig, an, offsets, vibs, drifts, formants, std::vector<float> (offsets.size(), 0.0f)); }

    static AudioData render (const AudioData& orig, const Analysis& an,
                             const std::vector<float>& offsets, const std::vector<float>& vibs,
                             const std::vector<float>& drifts, const std::vector<float>& formants,
                             const std::vector<float>& shifts)
    {
        AudioData out = orig;
        const size_t N = std::min ({ an.notes.size(), offsets.size(), vibs.size(), drifts.size(), formants.size(), shifts.size() });
        const TimeWarp warp = TimeWarp::build (an.notes, an.frames, shifts);
        size_t i = 0;
        while (i < N)
        {
            size_t j = i;
            while (j + 1 < N && contiguous (an, an.notes[j], an.notes[j + 1])) ++j;
            bool any = false;
            for (size_t k = i; k <= j; ++k) any = any || std::abs (offsets[k]) > 1e-3f || std::abs (vibs[k] - 1.0f) > 1e-3f || std::abs (drifts[k] - 1.0f) > 1e-3f || std::abs (formants[k]) > 1e-3f;
            for (size_t k = i; k < j; ++k) any = any || std::abs (shifts[k]) > 1e-4f;
            if (any) shiftCluster (orig, an, i, j, offsets, vibs, drifts, formants, warp, out);
            i = j + 1;
        }
        return out;
    }

private:
    static bool contiguous (const Analysis& an, const Note& a, const Note& b) { return NoteSegmenter::contiguous (an.frames, a, b); }

    static void shiftCluster (const AudioData& orig, const Analysis& an, size_t first, size_t last,
                              const std::vector<float>& off, const std::vector<float>& vib, const std::vector<float>& drift, const std::vector<float>& fmt, const TimeWarp& warp, AudioData& out)
    {
        const double sr = orig.sr;
        const int N = orig.numSamples();
        const int margin = (int) (0.02 * sr);   // 20 ms crossfade hai đầu
        const int s0 = std::max (0, (int) (an.notes[first].startSec * sr) - margin);
        const int s1 = std::min (N, (int) (an.notes[last].endSec * sr) + margin);
        const int n = s1 - s0;
        if (n < 512) return;
        const int fLo = an.notes[first].startFrame, fHi = an.notes[last].endFrame - 1;

        auto framePos = [&] (int i) { return std::clamp (((double) (s0 + i) - an.window / 2) / an.hop, (double) fLo, (double) fHi); };

        auto origMidiAt = [&] (int i) -> double
        {
            const double f = framePos (i);
            const int a = (int) std::floor (f), b = std::min (fHi, a + 1);
            const double u = f - a;
            return an.frames[(size_t) a].midi * (1 - u) + an.frames[(size_t) b].midi * u;
        };

        auto periodAt = [&] (int i) -> float
        {
            return (float) (sr / (440.0 * std::pow (2.0, (origMidiAt (i) - 69.0) / 12.0)));
        };

        const float hopSec = an.frames.size() > 1 ? an.frames[1].timeSec - an.frames[0].timeSec : 0.01f;
        std::vector<std::vector<float>> slow;
        for (size_t k = first; k <= last; ++k) slow.push_back (NoteSegmenter::slowDeviation (an.frames, an.notes[k], hopSec));

        // mức dịch (nửa cung) tại mẫu i: dịch tâm + co/giãn dao động quanh tâm của note
        auto semisAt = [&] (int i) -> float
        {
            const double f = framePos (i);
            for (size_t k = first; k <= last; ++k)
            {
                const auto& nk = an.notes[k];
                if (f >= nk.startFrame && f <= nk.endFrame - 1)
                {
                    const auto& sv = slow[k - first];
                    const double rel = f - nk.startFrame;
                    const int a0 = std::clamp ((int) std::floor (rel), 0, (int) sv.size() - 1), a1 = std::min ((int) sv.size() - 1, a0 + 1);
                    const double u = rel - a0;
                    const double ds = sv[(size_t) a0] * (1 - u) + sv[(size_t) a1] * u;       // phần trôi chậm
                    const double dev = origMidiAt (i) - nk.medianMidi;                        // độ lệch tổng
                    return (float) (off[k] + (drift[k] - 1.0f) * ds + (vib[k] - 1.0f) * (dev - ds));
                }
                if (k < last && f > nk.endFrame - 1 && f < an.notes[k + 1].startFrame)
                {
                    const double a = nk.endFrame - 1, b = an.notes[k + 1].startFrame;
                    double u = (f - a) / (b - a); u = u * u * (3 - 2 * u);      // smoothstep
                    return (float) (off[k] * (1 - u) + off[k + 1] * u);
                }
            }
            return off[first];
        };
        auto ratioAt = [&] (int i) { return std::pow (2.0f, semisAt (i) / 12.0f); };

        // dịch formant (nửa cung) tại mẫu i: hằng số trong note, chuyển mượt qua đoạn chuyển tiếp
        auto formantAt = [&] (int i) -> float
        {
            const double f = framePos (i);
            double semis = fmt[first];
            for (size_t k = first; k <= last; ++k)
            {
                const auto& nk = an.notes[k];
                if (f >= nk.startFrame && f <= nk.endFrame - 1) { semis = fmt[k]; break; }
                if (k < last && f > nk.endFrame - 1 && f < an.notes[k + 1].startFrame)
                {
                    const double a = nk.endFrame - 1, b = an.notes[k + 1].startFrame;
                    double u = (f - a) / (b - a); u = u * u * (3 - 2 * u);
                    semis = fmt[k] * (1 - u) + fmt[k + 1] * u; break;
                }
            }
            return std::pow (2.0f, (float) semis / 12.0f);
        };

        std::vector<float> mono ((size_t) n, 0.0f);
        for (auto& c : orig.ch) for (int i = 0; i < n; ++i) mono[(size_t) i] += c[(size_t) (s0 + i)] / (float) orig.ch.size();

        std::function<double (double)> warpAt;
        if (! warp.empty())
            warpAt = [&] (double t) { return warp.toSrc ((t + (double) s0) / sr) * sr - (double) s0; };   // mẫu đích -> mẫu nguồn
        auto grains = Psola::plan (mono.data(), n, periodAt, ratioAt, formantAt, warpAt);
        if (grains.empty()) return;

        std::vector<float> y ((size_t) n);
        for (size_t c = 0; c < orig.ch.size(); ++c)
        {
            std::fill (y.begin(), y.end(), 0.0f);
            Psola::apply (grains, orig.ch[c].data() + s0, n, y.data());
            for (int i = 0; i < n; ++i)
            {
                const float w = std::min ({ 1.0f, (float) i / (float) margin, (float) (n - 1 - i) / (float) margin });
                out.ch[c][(size_t) (s0 + i)] = orig.ch[c][(size_t) (s0 + i)] * (1 - w) + y[(size_t) i] * w;
            }
        }
    }
};
