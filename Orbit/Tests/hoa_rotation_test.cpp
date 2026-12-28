// Unit test for orbit::SHRotation (pure maths, no JUCE).
//
//   clang++ -std=c++17 -O2 -I ../Source hoa_rotation_test.cpp -o /tmp/hoa_rotation_test && /tmp/hoa_rotation_test
//
// Checks, up to 7th order:
//   1. the reference encoder matches closed-form AmbiX formulas at orders 1 and 2
//   2. rotating an encoded direction == encoding the rotated direction
//   3. every block is orthogonal (R * R^T = I)
//   4. a pure yaw matches the known closed form (cos/sin of m * angle)
//   5. blending matrices: worst level change during the fastest possible steering
//      sweep, with the same segment rule the plugin uses (orbit::numRotationSegments)

#include "OrbitMath.h"
#include <cstdio>
#include <cmath>
#include <random>
#include <vector>
#include <algorithm>

using namespace orbit;

static int failures = 0;
static void check (bool ok, const char* what, double value)
{
    std::printf ("  [%s] %-58s %.3g\n", ok ? " ok " : "FAIL", what, value);
    if (! ok) ++failures;
}

// ---- Reference encoder: AmbiX = ACN order, SN3D, no Condon-Shortley phase --------
// Direction in internal axes (x = left, y = front, z = up). Azimuth is counter-
// clockwise from the front (towards the left), elevation up from the horizon.
static double factorial (int n) { double f = 1; for (int i = 2; i <= n; ++i) f *= i; return f; }

static double legendreNoCS (int l, int m, double x)   // P_l^m(x) without (-1)^m
{
    double pmm = 1.0;
    const double s = std::sqrt (std::max (0.0, 1.0 - x * x));
    for (int i = 1; i <= m; ++i) pmm *= (2 * i - 1) * s;
    if (l == m) return pmm;
    double pmm1 = x * (2 * m + 1) * pmm;
    if (l == m + 1) return pmm1;
    double pll = 0;
    for (int ll = m + 2; ll <= l; ++ll)
    {
        pll  = ((2 * ll - 1) * x * pmm1 - (ll + m - 1) * pmm) / (ll - m);
        pmm  = pmm1;
        pmm1 = pll;
    }
    return pll;
}

static std::vector<double> encode (double x, double y, double z, int order)
{
    const double az = std::atan2 (x, y), el = std::asin (std::max (-1.0, std::min (1.0, z)));
    std::vector<double> out ((size_t) numChannelsForOrder (order));
    for (int l = 0; l <= order; ++l)
        for (int m = -l; m <= l; ++m)
        {
            const int am = std::abs (m);
            const double norm = std::sqrt ((am == 0 ? 1.0 : 2.0) * factorial (l - am) / factorial (l + am));
            const double p = legendreNoCS (l, am, std::sin (el));
            out[(size_t) (l * l + l + m)] = norm * p * (m >= 0 ? std::cos (am * az) : std::sin (am * az));
        }
    return out;
}

static Vec3 randomDir (std::mt19937& rng)
{
    std::normal_distribution<float> g;
    Vec3 v { g (rng), g (rng), g (rng) };
    return v.scaled (1.0f / v.norm());
}

int main()
{
    std::mt19937 rng (1234);
    std::uniform_real_distribution<float> uni (0.0f, 1.0f);

    // ---- 1. Reference encoder sanity ---------------------------------------------
    std::printf ("1. reference encoder vs closed-form AmbiX\n");
    {
        double worst = 0;
        for (int t = 0; t < 1000; ++t)
        {
            const Vec3 d = randomDir (rng);
            const double az = std::atan2 (d.x, d.y), el = std::asin (d.z);
            const auto e = encode (d.x, d.y, d.z, 2);
            const double ce = std::cos (el), se = std::sin (el), r3 = std::sqrt (3.0) / 2;
            const double ref[9] = { 1, std::sin (az) * ce, se, std::cos (az) * ce,
                                    r3 * ce * ce * std::sin (2 * az), r3 * std::sin (2 * el) * std::sin (az),
                                    0.5 * (3 * se * se - 1),
                                    r3 * std::sin (2 * el) * std::cos (az), r3 * ce * ce * std::cos (2 * az) };
            for (int i = 0; i < 9; ++i) worst = std::max (worst, std::fabs (e[(size_t) i] - ref[i]));
            // ACN 1, 2, 3 = Y (left), Z (up), X (front) = internal x, z, y
            worst = std::max ({ worst, std::fabs (e[1] - d.x), std::fabs (e[2] - d.z), std::fabs (e[3] - d.y) });
        }
        check (worst < 1e-6, "orders 0-2 match closed forms (max abs error)", worst);
    }

    // ---- 2. + 3. Rotation correctness and orthogonality --------------------------
    std::printf ("2./3. rotation vs re-encoding, orthogonality (2000 random cases)\n");
    for (int order = 1; order <= kMaxOrder; ++order)
    {
        double worstErr = 0, worstOrth = 0;
        SHRotation rot;
        for (int t = 0; t < 2000; ++t)
        {
            const Vec3 axis = randomDir (rng);
            const float angle = uni (rng) * 2.0f * kPi;
            const Mat3 R = Mat3::fromRotationVector (axis.scaled (angle));
            rot.set (R, order);

            const Vec3 d  = randomDir (rng);
            const Vec3 rd = R.apply (d);
            const auto e  = encode (d.x, d.y, d.z, order);
            const auto er = encode (rd.x, rd.y, rd.z, order);

            float in[kMaxChannels], out[kMaxChannels];
            for (int c = 0; c < numChannelsForOrder (order); ++c) in[c] = (float) e[(size_t) c];
            rot.apply (in, out);
            for (int c = 0; c < numChannelsForOrder (order); ++c)
                worstErr = std::max (worstErr, std::fabs (out[c] - er[(size_t) c]));

            if (t < 200)
                for (int l = 0; l <= order; ++l)
                    for (int a = -l; a <= l; ++a)
                        for (int b = -l; b <= l; ++b)
                        {
                            double s = 0;
                            for (int k = -l; k <= l; ++k) s += (double) rot.at (l, a, k) * rot.at (l, b, k);
                            worstOrth = std::max (worstOrth, std::fabs (s - (a == b ? 1.0 : 0.0)));
                        }
        }
        char buf[128];
        std::snprintf (buf, sizeof buf, "order %d: rotate(encode(d)) == encode(R d)", order);
        check (worstErr < 1e-4, buf, worstErr);
        std::snprintf (buf, sizeof buf, "order %d: R R^T = I", order);
        check (worstOrth < 1e-4, buf, worstOrth);
    }

    // ---- 4. Pure yaw closed form --------------------------------------------------
    std::printf ("4. pure yaw (rotation about up) closed form\n");
    {
        double worst = 0;
        SHRotation rot;
        for (int t = 0; t < 100; ++t)
        {
            const float a = (uni (rng) * 2.0f - 1.0f) * kPi;
            rot.set (Mat3::fromRotationVector ({ 0, 0, a }), kMaxOrder);
            // In internal axes, +angle about up turns front (y) towards... check sign
            // via the order-1 block, then require every order to follow cos/sin(m a').
            const Vec3 f = Mat3::fromRotationVector ({ 0, 0, a }).apply (Vec3 { 0, 1, 0 });
            const double turn = std::atan2 (f.x, f.y);   // azimuth change, CCW = towards left
            for (int l = 1; l <= kMaxOrder; ++l)
                for (int m = 1; m <= l; ++m)
                {
                    // cos(m az) channel (+m) and sin(m az) channel (-m) of a source at az:
                    // after turning by `turn`: [c'; s'] = [cos -sin; sin cos](m turn) [c; s]
                    const double c = std::cos (m * turn), s = std::sin (m * turn);
                    worst = std::max ({ worst,
                        std::fabs (rot.at (l,  m,  m) - c), std::fabs (rot.at (l,  m, -m) + s),
                        std::fabs (rot.at (l, -m, -m) - c), std::fabs (rot.at (l, -m,  m) - s) });
                }
        }
        check (worst < 1e-4, "yaw blocks are cos/sin(m * angle)", worst);
    }

    // ---- 5. Blending between matrix updates ----------------------------------------
    // Worst case: a 180 deg move with the shortest angle attack (1 ms), at 44.1 kHz.
    // The steering is an exponential approach, like the plugin's smoothing.
    std::printf ("5. matrix blending during the fastest steering sweep (1 ms attack, 180 deg)\n");
    for (int order : { 1, 3, 5, 7 })
    {
        const double sr = 44100.0;
        const float coeff = 1.0f - (float) std::exp (-1.0 / (0.001 * sr));
        Vec3 axis = Vec3 { 0.3f, 0.5f, 0.8f }; axis = axis.scaled (1.0f / axis.norm());
        const Vec3 goal = axis.scaled (kPi * 0.999f);

        const Vec3 src = Vec3 { 0.2f, 0.9f, 0.4f }.scaled (1.0f / Vec3 { 0.2f, 0.9f, 0.4f }.norm());
        const auto e = encode (src.x, src.y, src.z, order);
        float in[kMaxChannels];
        for (int c = 0; c < numChannelsForOrder (order); ++c) in[c] = (float) e[(size_t) c];
        double inPow[kMaxOrder + 1] {};
        for (int l = 0; l <= order; ++l)
            for (int c = l * l; c < (l + 1) * (l + 1); ++c) inPow[l] += (double) in[c] * in[c];

        Vec3 steer {}, prevEnd {};
        SHRotation A, B, M;
        A.set (Mat3 {}, order);
        double worstDb = 0, worstDir = 0;
        int maxSegs = 0;
        for (int blk = 0; blk < 200; ++blk)
        {
            Vec3 traj[kRotationBlock];
            for (int n = 0; n < kRotationBlock; ++n)
            {
                steer = steer + (goal - steer).scaled (coeff);
                traj[n] = steer;
            }
            const int segs = numRotationSegments (prevEnd, traj[kRotationBlock - 1], order);
            maxSegs = std::max (maxSegs, segs);
            int n0 = 0;
            for (int s = 0; s < segs; ++s)
            {
                const int n1 = (kRotationBlock * (s + 1)) / segs;
                B.set (Mat3::fromRotationVector (traj[n1 - 1]), order);
                for (int n = n0; n < n1; ++n)
                {
                    const float t = (float) (n - n0 + 1) / (float) (n1 - n0);
                    M.setBlend (A, B, t);
                    float out[kMaxChannels];
                    M.apply (in, out);
                    for (int l = 1; l <= order; ++l)
                    {
                        double p = 0;
                        for (int c = l * l; c < (l + 1) * (l + 1); ++c) p += (double) out[c] * out[c];
                        worstDb = std::max (worstDb, std::fabs (10.0 * std::log10 (p / inPow[l])));
                    }
                    // direction error vs the exact rotation at this sample
                    const Vec3 exact = Mat3::fromRotationVector (traj[n]).apply (src);
                    const Vec3 got { out[1], out[3], out[2] };
                    const double cosang = dot (exact, got) / got.norm();
                    worstDir = std::max (worstDir, std::acos (std::min (1.0, cosang)) * 180.0 / kPi);
                }
                A = B;
                n0 = n1;
            }
            prevEnd = traj[kRotationBlock - 1];
        }
        char buf[128];
        std::snprintf (buf, sizeof buf, "order %d: worst level change, dB (max %d segments)", order, maxSegs);
        check (worstDb < 0.1, buf, worstDb);
        std::snprintf (buf, sizeof buf, "order %d: worst direction lag vs per-sample, deg", order);
        check (worstDir < 2.0, buf, worstDir);
    }

    std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
