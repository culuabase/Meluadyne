#pragma once
// Thang âm: tông (0 = C ... 11 = B) + loại thang. Dùng để "hút" cao độ về các nốt thuộc thang.
#include <vector>
#include <cmath>
#include <algorithm>

struct Scale
{
    int key = 0;    // 0..11
    int type = 0;   // chỉ số trong types(); 0 = Chromatic (mọi nốt đều hợp lệ)

    struct Type { const char* name; std::vector<int> degrees; };
    static const std::vector<Type>& types()
    {
        static const std::vector<Type> t = {
            { "Chromatic",         { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
            { "Major",             { 0, 2, 4, 5, 7, 9, 11 } },
            { "Natural Minor",     { 0, 2, 3, 5, 7, 8, 10 } },
            { "Harmonic Minor",    { 0, 2, 3, 5, 7, 8, 11 } },
            { "Dorian",            { 0, 2, 3, 5, 7, 9, 10 } },
            { "Mixolydian",        { 0, 2, 4, 5, 7, 9, 10 } },
            { "Pentatonic Major",  { 0, 2, 4, 7, 9 } },
            { "Pentatonic Minor",  { 0, 3, 5, 7, 10 } },
            { "Blues",             { 0, 3, 5, 6, 7, 10 } },
        };
        return t;
    }
    static const char* keyName (int k)
    { static const char* n[] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" }; return n[((k % 12) + 12) % 12]; }

    bool isChromatic() const { return type <= 0 || type >= (int) types().size(); }

    bool contains (int midi) const
    {
        if (isChromatic()) return true;
        const int d = (((midi - key) % 12) + 12) % 12;
        const auto& deg = types()[(size_t) type].degrees;
        return std::find (deg.begin(), deg.end(), d) != deg.end();
    }

    // Nốt (số nguyên) thuộc thang gần nhất với cao độ x. Hoà thì chọn nốt thấp hơn.
    int snap (float x) const
    {
        const int r = (int) std::lround (x);
        if (isChromatic()) return r;
        int best = r; float bd = 1e9f;
        for (int m = r - 7; m <= r + 7; ++m)
            if (contains (m)) { const float d = std::abs ((float) m - x); if (d < bd - 1e-6f) { bd = d; best = m; } }
        return best;
    }

    // Nốt thuộc thang kế tiếp (dir = +1) hoặc liền trước (dir = -1) so với midi
    int step (int midi, int dir) const
    {
        if (isChromatic()) return midi + dir;
        int m = midi;
        for (int i = 0; i < 13; ++i) { m += dir; if (contains (m)) return m; }
        return midi + dir;
    }

};
