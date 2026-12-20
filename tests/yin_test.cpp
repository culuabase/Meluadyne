#include "../Source/core/Yin.h"
#include <cstdio>
#include <cmath>
int main()
{
    const double sr = 48000; const int N = 2048; int fails = 0;
    Yin yin (sr, N);
    const float freqs[] = { 82.41f, 110.0f, 220.0f, 261.63f, 440.0f, 880.0f };
    for (float f : freqs)
    {
        float buf[N];
        for (int i = 0; i < N; ++i) // sóng có hài (giống giọng hát hơn sin thuần)
            buf[i] = 0.5f * std::sin (2 * M_PI * f * i / sr) + 0.25f * std::sin (4 * M_PI * f * i / sr)
                   + 0.12f * std::sin (6 * M_PI * f * i / sr);
        float conf; float got = yin.detect (buf, &conf);
        float cents = 1200.0f * std::log2 (got / f);
        bool ok = got > 0 && std::abs (cents) < 5.0f;
        std::printf ("%7.2f Hz -> %8.2f Hz  (%+.2f cents, conf %.2f) %s\n", f, got, cents, conf, ok ? "OK" : "FAIL");
        fails += !ok;
    }
    float silence[N] = {}; 
    bool ok = yin.detect (silence) == 0.0f; std::printf ("silence -> %s\n", ok ? "OK" : "FAIL"); fails += !ok;
    return fails;
}
