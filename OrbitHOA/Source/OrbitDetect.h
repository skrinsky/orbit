/*
  ==============================================================================

    OrbitDetect: where is a scene's sound coming from? Header-only, JUCE-free,
    allocation-free after construction (real-time safe), unit-testable.

    Each scene is decoded to virtual points (beams). Per point, a smoothed RMS.
    From those:
      - Average: the RMS-weighted mean of the point directions (energy vector).
        Smooth, but with two sources it points between them. Always uses the FOA
        Orbit's broad 1st-order beams (W * sqrt(1/2) + X vx + Y vy + Z vz) on the
        first 4 channels, at any input order: measured, narrow HOA beams make the
        average *worse* (grid bias for one source, more "between" for two). So
        Average behaves exactly like the FOA Orbit.
      - Loudest: the strongest beam, refined to sub-point precision, with
        hysteresis so two similar sources don't make it flip back and forth.
        Uses axisymmetric max-rE beams at the scene's full order (2nd+): that's
        where HOA helps. At 1st order the beams are too wide to separate sources
        (the lock jitters), so a 1st-order scene falls back to Average.

    Internal axes: x = left, y = front, z = up. Input is AmbiX (ACN, SN3D).

  ==============================================================================
*/
#pragma once

#include "OrbitMath.h"
#include <array>
#include <utility>

namespace orbit
{
    constexpr int kMaxPoints = 128;   // must match the "pts" parameter max

    /** Real spherical harmonics, AmbiX convention (ACN order, SN3D, no Condon-Shortley
        phase), for direction d (unit, internal axes), up to `order`. Writes
        numChannelsForOrder(order) values. Azimuth is counter-clockwise from the front. */
    inline void shEncodeSN3D (const Vec3& d, int order, float* out)
    {
        const double az = std::atan2 ((double) d.x, (double) d.y);
        const double x  = std::fmax (-1.0, std::fmin (1.0, (double) d.z));   // sin(elevation)
        const double s  = std::sqrt (std::fmax (0.0, 1.0 - x * x));          // cos(elevation)

        double fact[2 * kMaxOrder + 2];
        fact[0] = 1.0;
        for (int i = 1; i < 2 * kMaxOrder + 2; ++i) fact[i] = fact[i - 1] * i;

        for (int m = 0; m <= order; ++m)
        {
            // associated Legendre P_l^m(x), l = m .. order, without (-1)^m
            double pmm = 1.0;
            for (int i = 1; i <= m; ++i) pmm *= (2 * i - 1) * s;
            double pPrev = 0.0, p = pmm;
            const double cm = std::cos (m * az), sm = std::sin (m * az);
            for (int l = m; l <= order; ++l)
            {
                if (l == m + 1)      { pPrev = p; p = x * (2 * m + 1) * pmm; }
                else if (l > m + 1)  { const double pn = ((2 * l - 1) * x * p - (l + m - 1) * pPrev) / (l - m); pPrev = p; p = pn; }

                const double norm = std::sqrt ((m == 0 ? 1.0 : 2.0) * fact[l - m] / fact[l + m]);
                out[l * l + l + m] = (float) (norm * p * cm);
                if (m > 0) out[l * l + l - m] = (float) (norm * p * sm);
            }
        }
    }

    /** Virtual points: 8 = a fixed cube at +/-35 deg elevation, more = a Fibonacci
        sphere. Same float arithmetic as the FOA Orbit (so FOA output is identical). */
    inline int makeVirtualPoints (int requested, Vec3* out)
    {
        const int N = requested < 8 ? 8 : (requested > kMaxPoints ? kMaxPoints : requested);
        if (N <= 8)
        {
            const float el = 35.0f * (kPi / 180.0f);
            const float azVals[4] = { -135.0f * (kPi / 180.0f), -45.0f * (kPi / 180.0f),
                                        45.0f * (kPi / 180.0f), 135.0f * (kPi / 180.0f) };
            int k = 0;
            for (int s = 0; s < 2; ++s)
            {
                const float e  = (s == 0 ? el : -el);
                const float ce = std::cos (e);
                const float se = std::sin (e);
                for (float az : azVals)
                    out[k++] = { ce * std::sin (az), ce * std::cos (az), se };
            }
        }
        else
        {
            const float golden = (1.0f + std::sqrt (5.0f)) * 0.5f;
            for (int i = 0; i < N; ++i)
            {
                const float t   = (i + 0.5f) / (float) N;
                const float z   = 1.0f - 2.0f * t;
                const float r   = std::sqrt (std::fmax (0.0f, 1.0f - z*z));
                const float phi = 2.0f * kPi * (float) i / golden;
                out[i] = { r * std::sin (phi), r * std::cos (phi), z };
            }
        }
        return N;
    }

    /** max-rE weight for order l in a scene of order N (Zotter & Frank). */
    inline double maxReWeight (int l, int N)
    {
        const double x = std::cos ((137.9 / (N + 1.51)) * kPi / 180.0);
        double p0 = 1.0, p1 = x;                           // Legendre P_l(x)
        if (l == 0) return p0;
        for (int k = 2; k <= l; ++k) { const double p2 = ((2 * k - 1) * x * p1 - (k - 1) * p0) / k; p0 = p1; p1 = p2; }
        return p1;
    }

    /** Detection for one scene. */
    struct SceneDetector
    {
        enum class Mode { average = 0, loudest = 1 };

        /** Set the virtual points and the scene's order; rebuilds the beams in place. */
        void configure (const Vec3* points, int n, int newOrder)
        {
            numPts = n < 1 ? 1 : (n > kMaxPoints ? kMaxPoints : n);
            order  = newOrder < 1 ? 1 : (newOrder > kMaxOrder ? kMaxOrder : newOrder);
            numCh  = numChannelsForOrder (order);
            for (int i = 0; i < numPts; ++i) pts[(size_t) i] = points[i];

            if (order > 1)
            {
                double w[kMaxOrder + 1], sum = 0.0;
                for (int l = 0; l <= order; ++l) { w[l] = (2 * l + 1) * maxReWeight (l, order); sum += w[l]; }
                float y[kMaxChannels];
                for (int i = 0; i < numPts; ++i)
                {
                    shEncodeSN3D (pts[(size_t) i], order, y);
                    float* row = dec.data() + (size_t) i * kMaxChannels;
                    for (int l = 0; l <= order; ++l)
                        for (int c = l * l; c < (l + 1) * (l + 1); ++c)
                            row[c] = (float) (w[l] / sum) * y[c];   // peak 1 for a source at the point
                }
            }

            // Loudest: a "neighbourhood" is about one beam wide, and never so narrow
            // that it holds fewer than ~6 points.
            const double beamDeg = 1.5 * 137.9 / (order + 1.51);
            const double ptsCos  = 1.0 - 12.0 / numPts;
            neighbourCos = (float) std::fmin (std::cos (beamDeg * kPi / 180.0), ptsCos);

            reset();
        }

        void setRmsCoeff (float c) { rmsCoeff = c; }

        /** Changing the mode changes the beams, so the per-point energies restart. */
        void setMode (Mode m)
        {
            if (m != mode) { mode = m; reset(); }
        }

        /** True when this scene is analysed with HOA beams (Loudest, order 2+). */
        bool usesHoaBeams() const { return mode == Mode::loudest && order > 1; }

        void reset()
        {
            ms.fill (0.0f);
            rms.fill (0.0f);
            energy = {};
            locked = -1;
        }

        /** One sample: x holds the scene's ACN channels (at least numChannels()). */
        void push (const float* x)
        {
            float sumRms = 1e-12f;
            if (! usesHoaBeams())
            {
                // Exactly the FOA Orbit's decoder and arithmetic
                constexpr float sqrtHalf = 0.70710678f;
                const float W  = x[0];
                const float Xi = x[1];   // AmbiX Y -> internal x (left)
                const float Zi = x[2];   // AmbiX Z -> internal z (up)
                const float Yi = x[3];   // AmbiX X -> internal y (front)
                for (int i = 0; i < numPts; ++i)
                {
                    const auto& v = pts[(size_t) i];
                    const float si = (W * sqrtHalf) + (Xi * v.x) + (Yi * v.y) + (Zi * v.z);
                    ms[(size_t) i] = ms[(size_t) i] + rmsCoeff * (si*si - ms[(size_t) i]);
                    const float r = std::sqrt (ms[(size_t) i] < 0.0f ? 0.0f : ms[(size_t) i]);
                    rms[(size_t) i] = r;
                    sumRms += r;
                }
            }
            else
            {
                for (int i = 0; i < numPts; ++i)
                {
                    const float* row = dec.data() + (size_t) i * kMaxChannels;
                    float si = 0.0f;
                    for (int c = 0; c < numCh; ++c) si += row[c] * x[c];
                    ms[(size_t) i] = ms[(size_t) i] + rmsCoeff * (si*si - ms[(size_t) i]);
                    const float r = std::sqrt (ms[(size_t) i] < 0.0f ? 0.0f : ms[(size_t) i]);
                    rms[(size_t) i] = r;
                    sumRms += r;
                }
            }

            Vec3 V { 0, 0, 0 };
            for (int i = 0; i < numPts; ++i)
                V = V + pts[(size_t) i].scaled (rms[(size_t) i] / sumRms);
            energy = V;
        }

        /** Energy vector: direction = Average estimate, length 0 (diffuse/silent) .. 1 (focused). */
        Vec3 energyVector() const { return energy; }

        /** Unit direction for the current mode (zero vector if there is none). Loudest
            mode updates its lock, so call it once per sample. */
        Vec3 direction()
        {
            if (! usesHoaBeams())
                return normalised (energy);

            // 1. The loudest point overall, and the loudest near the current lock
            int pMax = 0;
            for (int i = 1; i < numPts; ++i)
                if (rms[(size_t) i] > rms[(size_t) pMax]) pMax = i;
            if (rms[(size_t) pMax] <= 0.0f) { locked = -1; return {}; }

            if (locked < 0 || locked >= numPts)
                locked = pMax;
            else
            {
                int pNear = locked;   // lets the lock follow a moving source
                for (int i = 0; i < numPts; ++i)
                    if (dot (pts[(size_t) i], pts[(size_t) locked]) >= neighbourCos && rms[(size_t) i] > rms[(size_t) pNear])
                        pNear = i;
                // switch only if the other source is clearly louder (hysteresis)
                locked = (rms[(size_t) pMax] > rms[(size_t) pNear] * kHysteresis) ? pMax : pNear;
            }

            // 2. Refine to sub-point precision. Near its peak a beam's energy is close to
            //    a Gaussian bump, so log(energy) is a quadratic with its top at the source.
            //    Fit  log e = c + alpha a + beta b - k (a^2 + b^2)  over the points around
            //    the estimate (a, b = coordinates in the plane touching the sphere there),
            //    weighted by energy, and move to the top: (alpha, beta) / 2k. Twice, the
            //    second time centred on the first result.
            Vec3 est = pts[(size_t) locked];
            const float peakE = rms[(size_t) pMax] * rms[(size_t) pMax];
            for (int iter = 0; iter < 2; ++iter)
            {
                // tangent basis at est
                const Vec3 ref = std::fabs (est.z) < 0.9f ? Vec3 { 0, 0, 1 } : Vec3 { 1, 0, 0 };
                Vec3 e1 = cross (est, ref);  e1 = e1.scaled (1.0f / e1.norm());
                const Vec3 e2 = cross (est, e1);

                double A[4][4] {}, B[4] {};
                int used = 0;
                for (int i = 0; i < numPts; ++i)
                {
                    const float c = dot (pts[(size_t) i], est);
                    if (c <= neighbourCos) continue;
                    const double e = (double) rms[(size_t) i] * rms[(size_t) i];
                    if (e < 1e-6 * peakE || e <= 0.0) continue;
                    const double a = dot (pts[(size_t) i], e1), b = dot (pts[(size_t) i], e2);
                    const double row[4] = { 1.0, a, b, -(a * a + b * b) };
                    const double y = std::log (e);
                    for (int r = 0; r < 4; ++r)
                    {
                        for (int q = 0; q < 4; ++q) A[r][q] += e * row[r] * row[q];
                        B[r] += e * row[r] * y;
                    }
                    ++used;
                }
                double sol[4];
                if (used < 5 || ! solve4 (A, B, sol) || sol[3] <= 1e-9) break;   // keep the estimate so far

                const double a0 = sol[1] / (2.0 * sol[3]), b0 = sol[2] / (2.0 * sol[3]);
                if (a0 * a0 + b0 * b0 > (double) (span2 ())) break;               // fit left the neighbourhood: distrust it
                const Vec3 moved = est + e1.scaled ((float) a0) + e2.scaled ((float) b0);
                est = moved.scaled (1.0f / moved.norm());
            }
            return est;
        }

        int numChannels() const { return numCh; }
        int getOrder() const    { return order; }
        int numPoints() const   { return numPts; }
        float pointRms (int i) const { return rms[(size_t) i]; }
        const Vec3& point (int i) const { return pts[(size_t) i]; }

        static constexpr float kHysteresis = 1.2589f;   // +2 dB (RMS ratio) to switch sources

    private:
        // squared tangent-plane radius of the neighbourhood
        float span2() const { return 1.0f - neighbourCos * neighbourCos; }

        // Solve the 4x4 system A x = b (Gaussian elimination, partial pivoting). A and b are overwritten.
        static bool solve4 (double A[4][4], double b[4], double x[4])
        {
            for (int col = 0; col < 4; ++col)
            {
                int piv = col;
                for (int r = col + 1; r < 4; ++r) if (std::fabs (A[r][col]) > std::fabs (A[piv][col])) piv = r;
                if (std::fabs (A[piv][col]) < 1e-14) return false;
                if (piv != col) { for (int q = 0; q < 4; ++q) std::swap (A[col][q], A[piv][q]); std::swap (b[col], b[piv]); }
                for (int r = col + 1; r < 4; ++r)
                {
                    const double f = A[r][col] / A[col][col];
                    for (int q = col; q < 4; ++q) A[r][q] -= f * A[col][q];
                    b[r] -= f * b[col];
                }
            }
            for (int r = 3; r >= 0; --r)
            {
                double acc = b[r];
                for (int q = r + 1; q < 4; ++q) acc -= A[r][q] * x[q];
                x[r] = acc / A[r][r];
            }
            return true;
        }

        static Vec3 normalised (const Vec3& v)
        {
            const float m = v.norm();
            return (m > 1e-12f) ? v.scaled (1.0f / m) : Vec3 { 0, 0, 0 };
        }

        Mode  mode = Mode::average;
        int   order = 1, numPts = 8, numCh = 4, locked = -1;
        float rmsCoeff = 0.0f, neighbourCos = 0.0f;
        Vec3  energy;
        std::array<Vec3,  kMaxPoints> pts {};
        std::array<float, kMaxPoints> ms {}, rms {};
        std::array<float, (size_t) kMaxPoints * kMaxChannels> dec {};   // beams for order 2+, row stride kMaxChannels
    };
}
