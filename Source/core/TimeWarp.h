#pragma once
// Ánh xạ thời gian nguồn <-> đích khi người dùng kéo ranh giới giữa hai note liền nhau.
// Các neo (src, dst) tuyến tính từng đoạn; ngoài vùng neo là ánh xạ đồng nhất.
#include "NoteSegmenter.h"
#include <vector>
#include <utility>
#include <algorithm>

struct TimeWarp
{
    std::vector<std::pair<double, double>> a;   // (src, dst), tăng dần

    bool empty() const { return a.empty(); }
    double toDst (double t) const { return map (t, true); }
    double toSrc (double t) const { return map (t, false); }

    // shifts[k]: dời ranh giới giữa note k và k+1 (giây, dương = sang phải). Chỉ có tác dụng với cặp liền nhau.
    static TimeWarp build (const std::vector<Note>& notes, const std::vector<PitchFrame>& frames, const std::vector<float>& shifts)
    {
        TimeWarp w;
        const size_t N = std::min (notes.size(), shifts.size());
        size_t i = 0;
        while (i < N)
        {
            size_t j = i;
            while (j + 1 < N && NoteSegmenter::contiguous (frames, notes[j], notes[j + 1])) ++j;
            bool any = false;
            for (size_t k = i; k < j; ++k) any = any || std::abs (shifts[k]) > 1e-4f;
            if (any)
            {
                w.add (notes[i].startSec, notes[i].startSec);
                for (size_t k = i; k < j; ++k)
                {
                    const double c = 0.5 * ((double) notes[k].endSec + (double) notes[k + 1].startSec);
                    w.add (c, c + (double) shifts[k]);
                }
                w.add (notes[j].endSec, notes[j].endSec);
            }
            i = j + 1;
        }
        return w;
    }

    // Khoảng dời cho phép của ranh giới i (giữ mỗi đoạn dài ít nhất minLen giây)
    static void shiftRange (const std::vector<Note>& notes, const std::vector<PitchFrame>& frames,
                            const std::vector<float>& shifts, size_t i, float& lo, float& hi, double minLen = 0.06)
    {
        lo = hi = 0.0f;
        if (i + 1 >= notes.size() || i >= shifts.size()) return;
        const double c = 0.5 * ((double) notes[i].endSec + (double) notes[i + 1].startSec);
        double left = notes[i].startSec, right = notes[i + 1].endSec;
        if (i > 0 && NoteSegmenter::contiguous (frames, notes[i - 1], notes[i]))
            left = 0.5 * ((double) notes[i - 1].endSec + (double) notes[i].startSec) + (double) shifts[i - 1];
        if (i + 2 < notes.size() && i + 1 < shifts.size() && NoteSegmenter::contiguous (frames, notes[i + 1], notes[i + 2]))
            right = 0.5 * ((double) notes[i + 1].endSec + (double) notes[i + 2].startSec) + (double) shifts[i + 1];
        lo = std::min (0.0f, (float) (left + minLen - c));
        hi = std::max (0.0f, (float) (right - minLen - c));
    }

private:
    void add (double src, double dst)
    {
        if (! a.empty())
        {
            src = std::max (src, a.back().first + 1e-4);          // giữ tăng chặt
            dst = std::max (dst, a.back().second + 1e-4);
        }
        a.emplace_back (src, dst);
    }

    double map (double x, bool fromSrc) const
    {
        if (a.size() < 2) return x;
        auto key = [&] (size_t k) { return fromSrc ? a[k].first : a[k].second; };
        auto val = [&] (size_t k) { return fromSrc ? a[k].second : a[k].first; };
        if (x <= key (0) || x >= key (a.size() - 1)) return x;
        size_t lo = 0, hi = a.size() - 1;
        while (hi - lo > 1) { const size_t m = (lo + hi) / 2; (key (m) <= x ? lo : hi) = m; }
        const double u = (x - key (lo)) / (key (hi) - key (lo));
        return val (lo) + u * (val (hi) - val (lo));
    }
};
