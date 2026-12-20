#pragma once
// Tách đường cong pitch thành các note (blob). Không phụ thuộc JUCE.
#include "PitchAnalyzer.h"
#include <vector>
#include <cmath>
#include <algorithm>

struct Note
{
    int   startFrame = 0, endFrame = 0;   // [start, end) trên mảng PitchFrame
    float startSec = 0, endSec = 0;
    float medianMidi = 0;                 // cao độ trung vị của cả note (số lẻ)
    int   midiRounded = 0;                // nốt bán cung gần nhất
    float cents = 0;                      // độ lệch so với nốt gần nhất, -50..+50
};

class NoteSegmenter
{
public:
    // splitSemis: lệch bao nhiêu nửa cung (so với tâm note hiện tại) thì coi là note mới
    //             (0.7 > biên độ vibrato thông thường nên vibrato không bị cắt)
    // confirmFrames: số khung liên tiếp ổn định ở cao độ mới để xác nhận note mới
    // minNoteFrames: note ngắn hơn số khung này bị bỏ
    static std::vector<Note> segment (const std::vector<PitchFrame>& f,
                                      float splitSemis = 0.7f, int confirmFrames = 4, int minNoteFrames = 5)
    {
        std::vector<Note> notes;
        const float hopSec = f.size() > 1 ? f[1].timeSec - f[0].timeSec : 0.01f;

        auto push = [&] (size_t a, size_t b)
        {
            if ((int) (b - a) < minNoteFrames) return;
            // cắt các khung chuyển tiếp (trượt/scoop) ở hai đầu: lệch xa cao độ trung vị của note
            for (int pass = 0; pass < 2; ++pass)
            {
                std::vector<float> t;
                for (size_t k = a; k < b; ++k) t.push_back (f[k].midi);
                std::nth_element (t.begin(), t.begin() + (long) t.size() / 2, t.end());
                const float med = t[t.size() / 2];
                while (b - a > (size_t) minNoteFrames && std::abs (f[a].midi - med) > splitSemis) ++a;
                while (b - a > (size_t) minNoteFrames && std::abs (f[b - 1].midi - med) > splitSemis) --b;
            }
            if ((int) (b - a) < minNoteFrames) return;
            notes.push_back (makeNote (f, a, b, hopSec));
        };

        size_t i = 0;
        while (i < f.size())
        {
            if (! f[i].voiced()) { ++i; continue; }
            size_t runEnd = i;
            while (runEnd < f.size() && f[runEnd].voiced()) ++runEnd;

            size_t noteStart = i, k = i + 1;
            double sum = f[i].midi; int cnt = 1;
            while (k < runEnd)
            {
                const float center = (float) (sum / cnt);
                if (std::abs (f[k].midi - center) > splitSemis)
                {
                    size_t j = k;
                    while (j < runEnd && std::abs (f[j].midi - f[k].midi) < splitSemis) ++j;
                    if ((int) (j - k) >= confirmFrames)      // cao độ mới đã ổn định -> note mới
                    {
                        push (noteStart, k);
                        noteStart = k; sum = f[k].midi; cnt = 1; ++k;
                        continue;
                    }
                    ++k;                                      // khung chuyển tiếp/ngoại lai: giữ lại, không kéo tâm
                    continue;
                }
                sum += f[k].midi; ++cnt; ++k;
            }
            push (noteStart, runEnd);
            i = runEnd;
        }
        return notes;
    }
    // ---- tiện ích dùng chung ----
    static Note makeNote (const std::vector<PitchFrame>& f, size_t a, size_t b, float hopSec)
    {
        std::vector<float> m;
        for (size_t k = a; k < b; ++k) if (f[k].voiced()) m.push_back (f[k].midi);
        if (m.empty()) m.push_back (0.0f);
        std::nth_element (m.begin(), m.begin() + (long) m.size() / 2, m.end());
        Note n;
        n.startFrame = (int) a; n.endFrame = (int) b;
        n.startSec = f[a].timeSec - hopSec * 0.5f;
        n.endSec   = f[b - 1].timeSec + hopSec * 0.5f;
        n.medianMidi = m[m.size() / 2];
        n.midiRounded = (int) std::lround (n.medianMidi);
        n.cents = (n.medianMidi - (float) n.midiRounded) * 100.0f;
        return n;
    }

    // Độ lệch chậm ("trôi") của từng khung trong note so với trung vị: trung bình trượt ±halfWindowSec.
    // Phần còn lại (độ lệch - độ trôi) là dao động nhanh (vibrato).
    static std::vector<float> slowDeviation (const std::vector<PitchFrame>& f, const Note& n, float hopSec,
                                             float halfWindowSec = 0.12f)
    {
        const int len = n.endFrame - n.startFrame;
        std::vector<float> out ((size_t) std::max (0, len));
        if (len <= 0) return out;
        std::vector<double> pre ((size_t) len + 1, 0.0);
        for (int i = 0; i < len; ++i) pre[(size_t) i + 1] = pre[(size_t) i] + (f[(size_t) (n.startFrame + i)].midi - n.medianMidi);
        const int h = std::max (1, (int) std::lround (halfWindowSec / hopSec));
        for (int i = 0; i < len; ++i)
        {
            const int a = std::max (0, i - h), b = std::min (len - 1, i + h);
            out[(size_t) i] = (float) ((pre[(size_t) b + 1] - pre[(size_t) a]) / (double) (b - a + 1));
        }
        return out;
    }

    static bool contiguous (const std::vector<PitchFrame>& f, const Note& a, const Note& b)
    {
        if (b.startFrame - a.endFrame > 20) return false;
        for (int k = a.endFrame; k < b.startFrame; ++k) if (! f[(size_t) k].voiced()) return false;
        return true;
    }

    // Áp dụng thao tác tách/gộp thủ công lên danh sách note tự động.
    // merges: thời điểm (giây) ở ranh giới hai note liền nhau cần gộp; splits: thời điểm cần cắt đôi một note.
    static std::vector<Note> applyManual (const std::vector<PitchFrame>& f, std::vector<Note> notes,
                                          const std::vector<double>& merges, const std::vector<double>& splits)
    {
        if (f.size() < 2) return notes;
        const float hopSec = f[1].timeSec - f[0].timeSec;
        for (double t : merges)
            for (size_t i = 0; i + 1 < notes.size(); ++i)
                if (t >= notes[i].endSec - 0.06 && t <= notes[i + 1].startSec + 0.06 && contiguous (f, notes[i], notes[i + 1]))
                {
                    notes[i] = makeNote (f, (size_t) notes[i].startFrame, (size_t) notes[i + 1].endFrame, hopSec);
                    notes.erase (notes.begin() + (long) i + 1);
                    break;
                }
        for (double t : splits)
            for (size_t i = 0; i < notes.size(); ++i)
            {
                const auto n = notes[i];
                if (t <= n.startSec || t >= n.endSec) continue;
                const int fs = std::clamp ((int) std::lround ((t - f[0].timeSec) / hopSec), n.startFrame, n.endFrame);
                if (fs - n.startFrame < 3 || n.endFrame - fs < 3) break;
                notes[i] = makeNote (f, (size_t) n.startFrame, (size_t) fs, hopSec);
                notes.insert (notes.begin() + (long) i + 1, makeNote (f, (size_t) fs, (size_t) n.endFrame, hopSec));
                break;
            }
        return notes;
    }

    // Chuyển giá trị theo note từ danh sách cũ sang danh sách mới: lấy theo note cũ trùng nhiều nhất về thời gian
    static std::vector<float> remap (const std::vector<Note>& oldN, const std::vector<Note>& newN,
                                     const std::vector<float>& oldVals, float def)
    {
        std::vector<float> r (newN.size(), def);
        for (size_t i = 0; i < newN.size(); ++i)
        {
            float best = 0;
            for (size_t j = 0; j < oldN.size() && j < oldVals.size(); ++j)
            {
                const float ov = std::min (newN[i].endSec, oldN[j].endSec) - std::max (newN[i].startSec, oldN[j].startSec);
                if (ov > best) { best = ov; r[i] = oldVals[j]; }
            }
        }
        return r;
    }
};
