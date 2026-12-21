#include "../Source/core/Scale.h"
#include <cstdio>
int main()
{
    int fails = 0;
    auto check = [&] (const char* what, int got, int want) { const bool ok = got == want; fails += ! ok; std::printf ("%-40s %d (kỳ vọng %d) %s\n", what, got, want, ok ? "OK" : "FAIL"); };
    Scale cmaj { 0, 1 };
    check ("C major: snap 60.3", cmaj.snap (60.3f), 60);
    check ("C major: snap 65.6 (gần F)", cmaj.snap (65.6f), 65);
    check ("C major: snap 66.4 (F# -> G)", cmaj.snap (66.4f), 67);
    check ("C major: step 60 lên", cmaj.step (60, +1), 62);
    check ("C major: step 60 xuống", cmaj.step (60, -1), 59);
    check ("C major: step 64 lên (E -> F)", cmaj.step (64, +1), 65);
    Scale amp { 9, 7 };   // A pentatonic minor: A C D E G
    check ("A pent. minor: snap 60.9 (gần C)", amp.snap (60.9f), 60);
    check ("A pent. minor: snap 61.1 (gần D)", amp.snap (61.1f), 62);
    check ("A pent. minor: contains 57 (A3)", amp.contains (57), 1);
    check ("A pent. minor: contains 58", amp.contains (58), 0);
    check ("A pent. minor: step 57 lên", amp.step (57, +1), 60);
    Scale chrom { 3, 0 };
    check ("Chromatic: snap 60.6", chrom.snap (60.6f), 61);
    check ("Chromatic: step 60 xuống", chrom.step (60, -1), 59);
    std::printf (fails ? "FAIL\n" : "OK\n");
    return fails;
}
