#pragma once
// Bộ dò cao độ YIN (de Cheveigné & Kawahara, 2002) - header-only, không phụ thuộc JUCE.
#include <vector>
#include <cmath>
#include <algorithm>

class Yin
{
public:
    Yin (double sampleRate, int windowSize = 2048, float threshold = 0.15f,
         float minHz = 70.0f, float maxHz = 1000.0f)
        : sr (sampleRate), n (windowSize), half (windowSize / 2), thr (threshold),
          tauMin (std::max (2, (int) (sampleRate / maxHz))),
          tauMax (std::min (windowSize / 2 - 1, (int) (sampleRate / minHz))),
          cmnd ((size_t) windowSize / 2, 1.0f) {}

    int windowSize() const { return n; }

    // x: mảng n mẫu. Trả về tần số (Hz), 0 nếu không có cao độ (im lặng / vô thanh).
    // confidence (0..1) nếu truyền vào.
    float detect (const float* x, float* confidence = nullptr)
    {
        // Cổng năng lượng: bỏ qua đoạn quá nhỏ
        double energy = 0;
        for (int i = 0; i < n; ++i) energy += (double) x[i] * x[i];
        if (energy / n < 1e-6) { if (confidence) *confidence = 0; return 0.0f; }

        // Bước 1-2: hàm sai khác + chuẩn hoá trung bình tích luỹ (CMND)
        cmnd[0] = 1.0f;
        double running = 0.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            double d = 0.0;
            for (int j = 0; j < half; ++j)
            {
                const double diff = (double) x[j] - x[j + tau];
                d += diff * diff;
            }
            running += d;
            cmnd[(size_t) tau] = running > 0 ? (float) (d * tau / running) : 1.0f;
        }

        // Bước 3: tìm tau đầu tiên dưới ngưỡng, rồi đi xuống cực tiểu cục bộ
        int tau = -1;
        for (int t = tauMin; t <= tauMax; ++t)
        {
            if (cmnd[(size_t) t] < thr)
            {
                while (t + 1 <= tauMax && cmnd[(size_t) t + 1] < cmnd[(size_t) t]) ++t;
                tau = t;
                break;
            }
        }
        if (tau < 0) { if (confidence) *confidence = 0; return 0.0f; }

        // Bước 4: nội suy parabol cho độ chính xác dưới mẫu
        float better = (float) tau;
        if (tau > 1 && tau < tauMax)
        {
            const float s0 = cmnd[(size_t) tau - 1], s1 = cmnd[(size_t) tau], s2 = cmnd[(size_t) tau + 1];
            const float denom = 2.0f * (2.0f * s1 - s2 - s0);
            if (std::abs (denom) > 1e-9f) better = (float) tau + (s2 - s0) / denom;
        }
        if (confidence) *confidence = std::clamp (1.0f - cmnd[(size_t) tau], 0.0f, 1.0f);
        return (float) (sr / better);
    }

    // Tiện ích: Hz -> số nốt MIDI (thực) và tên nốt
    static float hzToMidi (float hz) { return 69.0f + 12.0f * std::log2 (hz / 440.0f); }

private:
    double sr; int n, half; float thr; int tauMin, tauMax;
    std::vector<float> cmnd;
};
