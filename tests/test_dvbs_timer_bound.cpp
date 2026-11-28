// DVB-S/S2 symbol timing loop pulled hard (full-scale impulsive noise, symbols much faster than nominal): the step between symbols falls to
// almost one sample, so one call can make more symbols than the 1.5 samples a symbol the output used to be sized for, and wrote past its
// end. Checks that this case is reached and that every symbol fits. Adapted from OnAir (tests/dvbs/test_dvbs_timer_bound.cpp).
#include "../core/src/dvbs_dsp.h"
#include <algorithm>
#include <cstdio>
#include <random>
using namespace dect2;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL: line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    std::mt19937 g(7);
    std::normal_distribution<float> nd(0.f, 1.f);
    double worst = 0;   // most symbols one call made, per input sample
    for (int run = 0; run < 8; run++) {
        dvbs::SymbolTimer st;
        st.configure(0.35);
        st.setLoop(1e-5 * (run + 1), 0.707);          // a narrow loop, so the offset stays while the block runs
        st.shiftIntegrator(-(0.30 + 0.02 * run));     // a rate offset the loop holds: symbols 15 - 25 % fast
        const double period = 1.15 + 0.05 * run;      // samples per symbol of the input
        std::vector<cf32> out;
        double ph = 0;
        float sym = 1;
        for (int blk = 0; blk < 300; blk++) {
            dvbs::SplitBuf in;
            const size_t n = 256 + g() % 4096;
            in.resize(n);
            for (size_t i = 0; i < n; i++) {
                ph += 1.0;
                if (ph >= period) { ph -= period; sym = g() % 2 ? 0.7f : -0.7f; }
                const bool impulse = g() % 50 == 0;
                in.re[i] = impulse ? 1.f : sym + 0.01f * nd(g);
                in.im[i] = impulse ? -1.f : 0.01f * nd(g);
            }
            out.clear();
            st.process(in, out);
            worst = std::max(worst, (double)out.size() / (double)n);
            CHECK(out.size() <= n + 64);
        }
    }
    std::printf("most symbols per input sample in one call: %.3f (the old output sizing held %.3f)\n", worst, 1 / 1.5);
    CHECK(worst > 1 / 1.5);                           // the case that used to overflow is reached
    std::puts("PASS: symbol timer output bound");
    return 0;
}
