// Unit test / measurement for orbit::SceneDetector (pure maths, no JUCE).
//
//   clang++ -std=c++17 -O2 -I ../Source detect_test.cpp -o <scratch>/detect_test && <scratch>/detect_test
//
// Simulates noise sources encoded at order N (AmbiX SN3D), runs the detector at 48 kHz
// with the plugin's 20 ms RMS smoothing, and measures direction errors.

#include "OrbitDetect.h"
#include <cstdio>
#include <random>
#include <vector>
#include <algorithm>

using namespace orbit;

static int failures = 0;
static void check (bool ok, const char* what, double value)
{
    std::printf ("  [%s] %-66s %.3g\n", ok ? " ok " : "FAIL", what, value);
    if (! ok) ++failures;
}

static double angDeg (const Vec3& a, const Vec3& b)
{
    const double c = dot (a, b) / (a.norm() * b.norm() + 1e-30);
    return std::acos (std::max (-1.0, std::min (1.0, c))) * 180.0 / kPi;
}

static Vec3 randomDir (std::mt19937& rng)
{
    std::normal_distribution<float> g;
    Vec3 v { g (rng), g (rng), g (rng) };
    return v.scaled (1.0f / v.norm());
}

struct Source { Vec3 dir; float gain; };

// Runs `seconds` of uncorrelated noise sources; returns the detector's last direction.
static Vec3 run (SceneDetector& det, int order, const std::vector<Source>& srcs, SceneDetector::Mode mode,
                 std::mt19937& rng, double seconds = 0.3, int* flips = nullptr, bool fresh = true)
{
    det.setMode (mode);
    const double sr = 48000.0;
    det.setRmsCoeff ((float) (1.0 - std::exp (-1.0 / (0.020 * sr))));
    if (fresh) det.reset();
    std::normal_distribution<float> g (0.0f, 0.1f);
    std::vector<std::array<float, kMaxChannels>> enc (srcs.size());
    for (size_t k = 0; k < srcs.size(); ++k) shEncodeSN3D (srcs[k].dir, order, enc[k].data());

    float x[kMaxChannels];
    Vec3 d, prev;
    const int total = (int) (seconds * sr);
    for (int n = 0; n < total; ++n)
    {
        std::fill (x, x + kMaxChannels, 0.0f);
        for (size_t k = 0; k < srcs.size(); ++k)
        {
            const float s = g (rng) * srcs[k].gain;
            for (int c = 0; c < numChannelsForOrder (order); ++c) x[c] += s * enc[k][(size_t) c];
        }
        det.push (x);
        d = det.direction();
        if (flips && n > (int) (0.1 * sr) && prev.norm() > 0.5f && angDeg (d, prev) > 20.0) ++*flips;
        prev = d;
    }
    return d;
}

int main()
{
    std::mt19937 rng (42);
    std::array<Vec3, kMaxPoints> pts {};
    using M = SceneDetector::Mode;

    // ---- 1. shEncodeSN3D vs closed forms (orders 0-2) -----------------------------------
    std::printf ("1. shEncodeSN3D vs closed-form AmbiX\n");
    {
        double worst = 0;
        for (int t = 0; t < 500; ++t)
        {
            const Vec3 d = randomDir (rng);
            float y[kMaxChannels];
            shEncodeSN3D (d, 2, y);
            const double az = std::atan2 (d.x, d.y), el = std::asin (d.z), ce = std::cos (el), se = std::sin (el), r3 = std::sqrt (3.0) / 2;
            const double ref[9] = { 1, std::sin (az) * ce, se, std::cos (az) * ce, r3 * ce * ce * std::sin (2 * az),
                                    r3 * std::sin (2 * el) * std::sin (az), 0.5 * (3 * se * se - 1),
                                    r3 * std::sin (2 * el) * std::cos (az), r3 * ce * ce * std::cos (2 * az) };
            for (int i = 0; i < 9; ++i) worst = std::max (worst, std::fabs (y[i] - ref[i]));
        }
        check (worst < 1e-5, "orders 0-2 match closed forms", worst);
        // addition theorem: sum_m Y_lm(a) Y_lm(b) = P_l(cos angle) in SN3D, checks orders up to 7
        double worstAdd = 0;
        for (int t = 0; t < 500; ++t)
        {
            const Vec3 a = randomDir (rng), b = randomDir (rng);
            float ya[kMaxChannels], yb[kMaxChannels];
            shEncodeSN3D (a, kMaxOrder, ya); shEncodeSN3D (b, kMaxOrder, yb);
            const double x = dot (a, b);
            double p0 = 1, p1 = x;
            for (int l = 0; l <= kMaxOrder; ++l)
            {
                double s = 0;
                for (int c = l * l; c < (l + 1) * (l + 1); ++c) s += (double) ya[c] * yb[c];
                const double pl = (l == 0) ? 1.0 : p1;
                worstAdd = std::max (worstAdd, std::fabs (s - pl));
                if (l >= 1) { const double p2 = ((2 * l + 1) * x * p1 - l * p0) / (l + 1); p0 = p1; p1 = p2; }
            }
        }
        check (worstAdd < 1e-4, "orders 0-7: addition theorem (sum_m Y Y = P_l(cos))", worstAdd);
    }

    // ---- 2. One source: direction error by order, points and mode -------------------------
    std::printf ("2. one source, error in deg (mean / max over 40 random directions)\n");
    std::printf ("   order  pts | Average mean/max | Loudest mean/max\n");
    for (int order : { 1, 2, 3, 5, 7 })
        for (int np : { 32, 64, 128 })
        {
            const int n = makeVirtualPoints (np, pts.data());
            SceneDetector det;
            det.configure (pts.data(), n, order);
            double sumA = 0, maxA = 0, sumL = 0, maxL = 0;
            const int trials = 40;
            for (int t = 0; t < trials; ++t)
            {
                const Vec3 d = randomDir (rng);
                const double eA = angDeg (run (det, order, { { d, 1 } }, M::average, rng, 0.15), d);
                const double eL = angDeg (run (det, order, { { d, 1 } }, M::loudest, rng, 0.15), d);
                sumA += eA; maxA = std::max (maxA, eA); sumL += eL; maxL = std::max (maxL, eL);
            }
            std::printf ("   %5d %4d | %6.2f / %6.2f  | %6.2f / %6.2f\n", order, n, sumA / trials, maxA, sumL / trials, maxL);
        }

    // ---- 3. Two sources, B 6 dB below A, 90 deg apart --------------------------------------
    std::printf ("3. two sources (B 6 dB below A, 90 deg apart): error to A, deg (mean of 20)\n");
    std::printf ("   order  pts | Average | Loudest\n");
    for (int order : { 1, 2, 3, 5, 7 })
      for (int np : { 32, 64, 128 })
    {
        const int n = makeVirtualPoints (np, pts.data());
        SceneDetector det;
        det.configure (pts.data(), n, order);
        double sA = 0, sL = 0;
        for (int t = 0; t < 20; ++t)
        {
            const Vec3 a = randomDir (rng);
            Vec3 b = cross (a, randomDir (rng)); b = b.scaled (1.0f / b.norm());   // 90 deg from a
            sA += angDeg (run (det, order, { { a, 1 }, { b, 0.5f } }, M::average, rng), a);
            sL += angDeg (run (det, order, { { a, 1 }, { b, 0.5f } }, M::loudest, rng), a);
        }
        std::printf ("   %5d %4d | %6.2f  | %6.2f\n", order, n, sA / 20, sL / 20);
        if (order >= 3 && np >= 64)
        {
            char buf[96]; std::snprintf (buf, sizeof buf, "order %d: Loudest finds A within 5 deg", order);
            check (sL / 20 < 5.0, buf, sL / 20);
        }
    }

    // ---- 4. Hysteresis: two equally loud sources -> few flips -------------------------------
    std::printf ("4. two equal sources 120 deg apart, 2 s: lock flips\n");
    for (int order : { 1, 3, 7 })
    {
        const int n = makeVirtualPoints (order >= 5 ? 128 : 64, pts.data());
        SceneDetector det;
        det.configure (pts.data(), n, order);
        const Vec3 a { 0, 1, 0 }, b { 0.866f, -0.5f, 0 };
        int flips = 0;
        run (det, order, { { a, 1 }, { b, 1 } }, M::loudest, rng, 2.0, &flips);
        char buf[96]; std::snprintf (buf, sizeof buf, "order %d: flips in 2 s (want few)", order);
        check (flips <= 4, buf, flips);
    }

    // ---- 5. Switching: only when the other source is clearly (> 2 dB) louder ---------------
    std::printf ("5. hysteresis: A locked, then B becomes louder\n");
    for (int order : { 3, 7 })
    {
        const int n = makeVirtualPoints (order >= 5 ? 128 : 64, pts.data());
        SceneDetector det;
        det.configure (pts.data(), n, order);
        const Vec3 a { 0, 1, 0 }, b { -0.5f, 0, 0.866f };
        run (det, order, { { a, 1 }, { b, 0.5f } }, M::loudest, rng, 0.3);                    // lock on A
        const Vec3 d1 = run (det, order, { { a, 1 }, { b, 1.12f } }, M::loudest, rng, 0.5, nullptr, false);  // B +1 dB
        const Vec3 d2 = run (det, order, { { a, 1 }, { b, 1.6f } }, M::loudest, rng, 0.5, nullptr, false);   // B +4 dB
        char buf[96];
        std::snprintf (buf, sizeof buf, "order %d: B +1 dB louder: stays on A (deg to A)", order);
        check (angDeg (d1, a) < 5.0, buf, angDeg (d1, a));
        std::snprintf (buf, sizeof buf, "order %d: B +4 dB louder: switches to B (deg to B)", order);
        check (angDeg (d2, b) < 5.0, buf, angDeg (d2, b));
    }

    // ---- 6. A moving source is followed (not lost to a quieter fixed one) ------------------
    std::printf ("6. moving source (90 deg/s), fixed source 3 dB quieter\n");
    for (int order : { 3, 7 })
    {
        const int n = makeVirtualPoints (order >= 5 ? 128 : 64, pts.data());
        SceneDetector det;
        det.configure (pts.data(), n, order);
        const Vec3 fixed { 0, -1, 0 };   // behind
        double worst = 0;
        for (int step = 0; step < 40; ++step)   // 2 s in 50 ms steps, sweeping across the front
        {
            const double az = (90.0 - 4.5 * step) * kPi / 180.0;
            const Vec3 mv { (float) std::sin (az), (float) std::cos (az), 0.2f };
            const Vec3 mvU = mv.scaled (1.0f / mv.norm());
            const Vec3 d = run (det, order, { { mvU, 1 }, { fixed, 0.7f } }, M::loudest, rng, 0.05, nullptr, step == 0);
            if (step > 4) worst = std::max (worst, angDeg (d, mvU));
        }
        char buf[96]; std::snprintf (buf, sizeof buf, "order %d: worst error to the moving source, deg", order);
        check (worst < 10.0, buf, worst);
    }

    std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
