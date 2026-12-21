#pragma once
// Dịch cao độ kiểu PSOLA (time-domain): giữ nguyên độ dài, giữ formant (hợp với giọng hát đơn âm).
// Kế hoạch (plan) tính từ tín hiệu mono + đường chu kỳ, rồi áp dụng cho từng kênh.
#include <vector>
#include <functional>
#include <cmath>
#include <algorithm>

class Psola
{
public:
    struct Grain { double ts; int center; int half; float gain; float fr; };   // fr: hệ số dịch formant (1 = giữ nguyên)

    // x: mono (n mẫu). periodAt(i): chu kỳ cơ bản (mẫu) tại mẫu i. ratioAt(i) > 1: lên cao (có thể đổi theo thời gian).
    static std::vector<Grain> plan (const float* x, int n, const std::function<float (int)>& periodAt,
                                    const std::function<float (int)>& ratioAt,
                                    const std::function<float (int)>& formantAt = nullptr,
                                    const std::function<double (double)>& warpAt = nullptr)   // vị trí đích (mẫu) -> vị trí nguồn (mẫu)
    {
        std::vector<Grain> grains;
        auto idx = [&] (double u) { return (int) std::clamp (u, 0.0, (double) n - 1); };
        auto S   = [&] (double t) { return warpAt ? warpAt (t) : t; };                       // đích -> nguồn
        auto per = [&] (double u) { return std::max (20.0f, periodAt (idx (u))); };           // u: vị trí nguồn
        auto rat = [&] (double t) { return std::max (0.25f, ratioAt (idx (S (t)))); };       // t: vị trí đích
        auto step = [&] (double t) { return per (S (t)) / rat (t); };

        // 1) Dấu cao độ (pitch marks) phía phân tích: bám đỉnh dương của sóng
        std::vector<int> marks;
        {
            const int T0 = (int) per (0);
            const int hi0 = std::min (n, std::max (T0, 8));
            int p = (int) (std::max_element (x, x + hi0) - x);
            marks.push_back (p);
            for (;;)
            {
                const float T = per (p);
                const int e = p + (int) std::lround (T);
                if (e >= n) break;
                const int lo = std::max (p + 1, e - (int) (T * 0.25f)), hi = std::min (n - 1, e + (int) (T * 0.25f));
                if (lo > hi) break;
                p = (int) (std::max_element (x + lo, x + hi + 1) - x);
                marks.push_back (p);
            }
        }
        if (marks.size() < 3) return grains;

        // 2) Các mốc tổng hợp, cách nhau chu kỳ / ratio
        std::vector<double> ts;
        double t = marks.front();
        for (double b = t - step (t); b > -per (0); b -= step (b)) ts.push_back (b);
        std::reverse (ts.begin(), ts.end());
        for (t = marks.front(); t < n + per (n - 1); t += step (t)) ts.push_back (t);

        // 3) Mỗi mốc tổng hợp lấy "grain" quanh dấu phân tích gần nhất
        for (double s : ts)
        {
            const double u = S (s);   // vị trí nguồn tương ứng với mốc tổng hợp này
            auto it = std::lower_bound (marks.begin(), marks.end(), (int) std::lround (u));
            size_t j = (size_t) (it - marks.begin());
            if (j >= marks.size()) j = marks.size() - 1;
            if (j > 0 && std::abs (marks[j - 1] - u) < std::abs (marks[j] - u)) --j;

            double Ta;
            if (j > 0 && j + 1 < marks.size()) Ta = (marks[j + 1] - marks[j - 1]) * 0.5;
            else if (j + 1 < marks.size())     Ta = marks[j + 1] - marks[j];
            else                               Ta = marks[j] - marks[j - 1];
            Ta = std::max (8.0, Ta);

            Grain g;
            g.ts = s; g.center = marks[j]; g.half = (int) std::lround (Ta);
            g.gain = (float) (step (s) / Ta);
            g.fr = formantAt ? std::clamp (formantAt (idx (u)), 0.5f, 2.0f) : 1.0f;   // bù mật độ chồng lấp (≈ 1/ratio)
            grains.push_back (g);
        }
        return grains;
    }

    // Cộng chồng (overlap-add) các grain từ in -> out (out phải được khởi tạo 0, dài n)
    static void apply (const std::vector<Grain>& grains, const float* in, int n, float* out)
    {
        for (auto& g : grains)
        {
            const int dst0 = (int) std::lround (g.ts);
            for (int k = -g.half; k <= g.half; ++k)
            {
                const int d = dst0 + k;
                if (d < 0 || d >= n) continue;
                const float w = 0.5f * (1.0f + std::cos (3.14159265358979f * (float) k / (float) g.half));
                float v;
                if (g.fr == 1.0f)
                {
                    const int sidx = g.center + k;
                    if (sidx < 0 || sidx >= n) continue;
                    v = in[sidx];
                }
                else   // đọc grain nhanh/chậm hơn: dịch đường bao phổ (formant) mà không đổi khoảng cách grain (cao độ)
                {
                    const double sp = (double) g.center + (double) k * (double) g.fr;
                    const int s0 = (int) std::floor (sp);
                    if (s0 < 0 || s0 + 1 >= n) continue;
                    const float fr = (float) (sp - (double) s0);
                    v = in[s0] * (1 - fr) + in[s0 + 1] * fr;
                }
                out[d] += v * w * g.gain;
            }
        }
    }
};
