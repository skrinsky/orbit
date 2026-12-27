// Unit test for orbit::TimingAnalyzer / timingsFromStats (pure maths, no JUCE).
//
//   clang++ -std=c++17 -O2 -I ../Source timing_test.cpp -o <scratch>/timing_test && <scratch>/timing_test
//
// Synthetic material at 48 kHz: noise shaped by simple envelopes.

#include "OrbitTiming.h"
#include <cstdio>
#include <random>
#include <functional>

using namespace orbit;

static int failures = 0;
static void check (bool ok, const char* what, double value)
{
    std::printf ("  [%s] %-62s %.4g\n", ok ? " ok " : "FAIL", what, value);
    if (! ok) ++failures;
}

// env(t seconds) -> amplitude
using Env = std::function<float (double)>;

// A repeating hit: linear rise over riseS, exponential decay with time constant tauS, every periodS.
static Env hits (double riseS, double tauS, double periodS, float gain = 0.5f)
{
    return [=] (double t)
    {
        const double p = std::fmod (t, periodS);
        if (p < riseS) return (float) (gain * p / riseS);
        return (float) (gain * std::exp (-(p - riseS) / tauS));
    };
}
static Env steady (float gain) { return [=] (double) { return gain; }; }

static EnvelopeStats analyse (Env side, Env main, double seconds, bool learn, TimingAnalyzer& a)
{
    const double sr = 48000.0;
    a.prepare (sr);
    if (learn) a.startLearn();
    std::mt19937 rng (5);
    std::normal_distribution<float> g (0.0f, 1.0f);
    for (long n = 0; n < (long) (seconds * sr); ++n)
    {
        const double t = n / sr;
        a.push (g (rng) * side (t), g (rng) * main (t), -40.0f);
    }
    if (learn) a.stopLearn();
    return learn ? a.learned() : a.running();
}

static void print (const char* name, const EnvelopeStats& s, const Timings& t)
{
    std::printf ("%s\n   heard: %d hits, rise %.1f ms, decay %.0f ms, gap %.0f ms, main sustain %.2f\n"
                 "   -> Gain Atk %.0f, Gain Rel %.0f, Hold %.0f, Angle Atk %.0f, Angle Rel %.0f ms\n",
                 name, s.hits, s.riseMs, s.decayMs, s.gapMs, s.sustain, t.gAtk, t.gRel, t.hold, t.aAtk, t.aRel);
}

int main()
{
    TimingAnalyzer a;

    // 1. Kick (2 ms rise, decays 40 dB in ~230 ms) every 500 ms, over a steady pad
    const auto kickStats = analyse (hits (0.002, 0.050, 0.5), steady (0.3f), 6.0, true, a);
    const auto kick = timingsFromStats (kickStats);
    print ("1. kick over a pad", kickStats, kick);
    check (kickStats.hits >= 10, "kick: hits counted", kickStats.hits);
    check (kickStats.riseMs < 10, "kick: rise is short (ms)", kickStats.riseMs);
    check (kickStats.decayMs > 200 && kickStats.decayMs < 260, "kick: full decay (-40 dB) ~230 ms", kickStats.decayMs);
    check (std::fabs (kick.hold - kickStats.decayMs) < 1.0f, "kick: holds for the whole decay", kick.hold);
    check (kickStats.decayMs + 3.0f * kick.aRel <= 500.0f + 1.0f, "kick: hold + swing back fits before the next hit", kickStats.decayMs + 3.0f * kick.aRel);
    check (std::fabs (kickStats.gapMs - 500) < 10, "kick: gap 500 ms", kickStats.gapMs);
    check (kickStats.sustain > 0.9f, "pad main: sustained", kickStats.sustain);
    check (kick.gAtk <= 5, "kick: fast gain attack", kick.gAtk);

    // 2. Slow pad swell in the sidechain (300 ms rise, long decay) every 2 s, over a percussive main
    const auto padStats = analyse (hits (0.3, 0.4, 2.0), hits (0.002, 0.03, 0.25), 12.0, true, a);
    const auto pad = timingsFromStats (padStats);
    print ("2. pad swells over drums", padStats, pad);
    check (padStats.riseMs > 200, "pad: rise is long (ms)", padStats.riseMs);
    check (padStats.sustain < 0.5f, "drum main: not sustained", padStats.sustain);
    check (pad.gAtk > 5 * kick.gAtk, "pad gain attack much slower than kick's", pad.gAtk);
    check (pad.aAtk < pad.gAtk * 4.0f, "percussive main: angle attack stays close to gain attack", pad.aAtk / pad.gAtk);

    // 3. Fast hi-hat 16ths (125 ms apart), short decay: release must be back before the next hit
    const auto hatStats = analyse (hits (0.001, 0.015, 0.125), steady (0.3f), 4.0, true, a);
    const auto hat = timingsFromStats (hatStats);
    print ("3. hi-hat 16ths over a pad", hatStats, hat);
    check (std::fabs (hatStats.gapMs - 125) < 5, "hats: gap 125 ms", hatStats.gapMs);
    check (hat.hold >= 125.0f, "hats: too fast to swing back -> stays out until the next hit", hat.hold);

    // 4. Long-decay hits every 250 ms: the gap, not the decay, limits the release
    const auto busyStats = analyse (hits (0.002, 0.3, 0.25), steady (0.3f), 6.0, true, a);
    const auto busy = timingsFromStats (busyStats);
    print ("4. long hits every 250 ms", busyStats, busy);
    check (busy.hold >= 250.0f, "busy: still ringing at the next hit -> stays out", busy.hold);

    // 4b. Short kick (decay ~70 ms) every 1 s: hold through the decay, swing back well before the next
    const auto slowStats = analyse (hits (0.002, 0.015, 1.0), steady (0.3f), 8.0, true, a);
    const auto slow = timingsFromStats (slowStats);
    print ("4b. short kick every second", slowStats, slow);
    check (slow.hold < 200.0f, "slow tempo: hold = the decay, not the whole gap", slow.hold);

    // 5. Quiet hits below the threshold don't count
    const auto quietStats = analyse (hits (0.002, 0.05, 0.5, 0.003f), steady (0.3f), 4.0, true, a);
    std::printf ("5. hits below the threshold: %d counted\n", quietStats.hits);
    check (quietStats.hits == 0, "below-threshold hits ignored", quietStats.hits);

    // 6. Running stats follow a change of material; auto scaling goes the right way
    {
        TimingAnalyzer b;
        b.prepare (48000.0);
        std::mt19937 rng (9);
        std::normal_distribution<float> g (0.0f, 1.0f);
        auto feed = [&] (Env side, Env main, double secs, double t0)
        {
            for (long n = 0; n < (long) (secs * 48000.0); ++n)
            {
                const double tt = t0 + n / 48000.0;
                b.push (g (rng) * side (tt), g (rng) * main (tt), -40.0f);
            }
        };
        b.startLearn();
        feed (hits (0.002, 0.15, 0.5), steady (0.3f), 6.0, 0.0);   // learn: longer kicks
        b.stopLearn();
        const Timings ref = timingsFromStats (b.learned());
        feed (hits (0.002, 0.03, 0.5), steady (0.3f), 8.0, 6.0);   // now: tighter kicks
        const Timings now = timingsFromStats (b.running());
        const Timings sliders { 10, 80, 40, 350 };
        const Timings eff = autoScale (sliders, now, ref);
        std::printf ("6. auto: learned Gain Rel %.0f, now %.0f -> slider 80 becomes %.0f ms\n", ref.gRel, now.gRel, eff.gRel);
        check (eff.gRel < 80.0f, "tighter material -> shorter release than the slider", eff.gRel);
        check (eff.gRel >= 20.0f, "scaling limited to 1/4", eff.gRel);
    }

    std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
