#pragma once
// Phân tích offline: audio mono -> chuỗi khung cao độ (pitch curve). Không phụ thuộc JUCE.
#include "Yin.h"
#include <vector>
#include <algorithm>

struct PitchFrame
{
    float timeSec = 0;   // thời điểm tâm khung
    float hz = 0;        // 0 = vô thanh / im lặng
    float conf = 0;      // độ tin cậy 0..1
    float midi = 0;      // số nốt MIDI (thực, có phần lẻ); 0 nếu vô thanh
    bool voiced() const { return hz > 0.0f; }
};

class PitchAnalyzer
{
public:
    static std::vector<PitchFrame> analyze (const std::vector<float>& x, double sr,
                                            int hop = 512, int window = 2048,
                                            float minConf = 0.6f)
    {
        std::vector<PitchFrame> out;
        if ((int) x.size() < window) return out;

        Yin yin (sr, window);
        const int numFrames = ((int) x.size() - window) / hop + 1;
        out.resize ((size_t) numFrames);

        for (int f = 0; f < numFrames; ++f)
        {
            float conf = 0;
            float hz = yin.detect (x.data() + (size_t) f * hop, &conf);
            auto& fr = out[(size_t) f];
            fr.timeSec = (float) ((double) f * hop + window / 2) / (float) sr;
            fr.conf = conf;
            if (hz > 0 && conf >= minConf) { fr.hz = hz; fr.midi = Yin::hzToMidi (hz); }
        }
        removeShortRuns (out, 4);   // bỏ đoạn có cao độ quá ngắn (nhiễu)
        medianSmooth (out, 2);      // làm mượt, loại điểm nhảy lẻ
        return out;
    }

private:
    static void removeShortRuns (std::vector<PitchFrame>& v, int minLen)
    {
        size_t i = 0;
        while (i < v.size())
        {
            if (! v[i].voiced()) { ++i; continue; }
            size_t j = i;
            while (j < v.size() && v[j].voiced()) ++j;
            if ((int) (j - i) < minLen)
                for (size_t k = i; k < j; ++k) v[k].hz = v[k].midi = 0;
            i = j;
        }
    }

    // Median trên midi của các khung có cao độ trong cửa sổ ±radius (không trộn qua đoạn vô thanh)
    static void medianSmooth (std::vector<PitchFrame>& v, int radius)
    {
        auto src = v;
        for (size_t i = 0; i < v.size(); ++i)
        {
            if (! src[i].voiced()) continue;
            std::vector<float> w;
            for (int d = -radius; d <= radius; ++d)
            {
                const long k = (long) i + d;
                if (k >= 0 && k < (long) src.size() && src[(size_t) k].voiced()) w.push_back (src[(size_t) k].midi);
            }
            std::nth_element (w.begin(), w.begin() + (long) w.size() / 2, w.end());
            v[i].midi = w[w.size() / 2];
            v[i].hz = 440.0f * std::pow (2.0f, (v[i].midi - 69.0f) / 12.0f);
        }
    }
};
