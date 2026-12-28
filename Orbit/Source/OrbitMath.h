/*
  ==============================================================================

    OrbitMath: small vector maths + the steering rotation used by Orbit.
    Header-only and JUCE-free so it can be unit-tested on its own.

    Internal axes: x = left, y = front, z = up.

  ==============================================================================
*/
#pragma once

#include <cmath>

namespace orbit
{
    struct Vec3
    {
        float x { 0.f }, y { 0.f }, z { 0.f };
        Vec3() = default;
        Vec3 (float X, float Y, float Z) : x (X), y (Y), z (Z) {}
        float norm() const                    { return std::sqrt (x*x + y*y + z*z); }
        Vec3  scaled (float s) const          { return { x*s, y*s, z*s }; }
        Vec3  operator+ (const Vec3& o) const { return { x+o.x, y+o.y, z+o.z }; }
        Vec3  operator- (const Vec3& o) const { return { x-o.x, y-o.y, z-o.z }; }
        Vec3  operator-() const               { return { -x, -y, -z }; }
    };

    inline float dot   (const Vec3& a, const Vec3& b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
    inline Vec3  cross (const Vec3& a, const Vec3& b) { return { a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x }; }

    inline float smoothstep (float e0, float e1, float v)
    {
        const float t = std::fmin (1.0f, std::fmax (0.0f, (v - e0) / (e1 - e0)));
        return t * t * (3.0f - 2.0f * t);
    }

    constexpr float kPi = 3.14159265358979f;

    /** Rotation vector (unit axis * angle, radians) that moves direction M toward
        direction T by `amount` (0..1). M and T are unit vectors; pass a zero vector
        for "no clear direction" and you get no rotation.

        Path: the shortest great-circle path from M to T, so the direction of the move
        comes only from the actual difference between the two (no left/right part
        unless they differ left/right). No azimuth is involved, so straight up/down
        are not special.

        Tie: when T is (almost) directly opposite M, every way round is equally short
        (in push mode this happens when the sidechain sits right on top of the main
        scene). Then:
          - stay in the main scene's own up/down plane (the front/back plane if the
            main scene is straight up or down),
          - if already moving, keep going the same way (only within ~9 deg of the
            tie, so nudging the sidechain further than that still picks the way),
          - otherwise, within ~5 deg of the tie (below the estimate noise), go up;
            if both ways are equally high, go through the front.

        Every axis used is perpendicular to (T - M), so with amount = 1 the result
        always lands exactly on T.
    */
    inline Vec3 steerVector (const Vec3& M, const Vec3& T, float amount, const Vec3& prev)
    {
        if (M.norm() < 0.5f || T.norm() < 0.5f)
            return {};

        const float d     = std::fmin (1.0f, std::fmax (-1.0f, dot (M, T)));
        const Vec3  c     = cross (M, T);
        const float s     = c.norm();
        const float theta = std::atan2 (s, d);
        if (theta < 1e-4f)
            return {};

        // Valid axes (ones that land on T): unit vectors perpendicular to u = T - M
        const Vec3 diff = T - M;
        const Vec3 u    = diff.scaled (1.0f / diff.norm());

        // Tie axis: tilts within the main scene's own vertical plane. Near straight
        // up/down the main azimuth is noise, so that plane fades to the front/back one.
        Vec3 tieAxis;
        {
            const Vec3  front { 0, 1, 0 };
            const float hLen = std::sqrt (M.x * M.x + M.y * M.y);
            const float a    = smoothstep (0.05f, 0.35f, hLen);             // ~87 deg .. ~70 deg elevation
            Vec3 hdir = (hLen > 1e-6f ? Vec3 { M.x / hLen, M.y / hLen, 0 } : front).scaled (a) + front.scaled (1.0f - a);
            hdir = hdir.norm() > 1e-4f ? hdir.scaled (1.0f / hdir.norm()) : front;

            tieAxis = cross (Vec3 { 0, 0, 1 }, hdir);                      // horizontal, across the plane
            tieAxis = tieAxis - u.scaled (dot (tieAxis, u));                // make it land on T
            if (tieAxis.norm() < 1e-4f) tieAxis = cross (u, Vec3 { 1, 0, 0 });
            tieAxis = tieAxis.scaled (1.0f / tieAxis.norm());
        }

        // Shortest-path axis; hand over to the tie axis only where it is unreliable
        // (a narrow band ~4..6 deg from directly opposite; fully the tie axis inside 4 deg).
        Vec3 k;
        if (s > 1e-6f)
        {
            Vec3 kS = c.scaled (1.0f / s);
            if (dot (kS, tieAxis) < 0.0f) kS = -kS;                         // same hemisphere: blend can't cancel
            const float w = smoothstep (174.0f * kPi / 180.0f, 176.0f * kPi / 180.0f, theta);
            k = kS.scaled (1.0f - w) + tieAxis.scaled (w);
            k = k.scaled (1.0f / k.norm());
        }
        else
            k = tieAxis;

        // Signed angle about k that carries M onto T (the shorter way round)
        const Vec3 Mp = M - k.scaled (dot (M, k));
        const Vec3 Tp = T - k.scaled (dot (T, k));
        float phi = std::atan2 (dot (cross (Mp, Tp), k), dot (Mp, Tp));

        // Near-tie: choose which way round
        if (std::fabs (phi) > (171.0f * kPi / 180.0f))
        {
            const float alt = phi - (phi > 0.0f ? 2.0f : -2.0f) * kPi;     // the other way round
            const float prevAlong = dot (prev, k);
            bool useAlt = false;

            if (std::fabs (prevAlong) > 1e-3f)
                useAlt = prevAlong * phi < 0.0f;                            // keep going the same way
            else if (std::fabs (phi) > (175.0f * kPi / 180.0f))
            {
                // Not moving yet and a true tie: go up if one way is clearly higher
                // (e.g. main on the horizon: over the top vs underneath), otherwise
                // through the front (e.g. main straight down: both ways rise equally).
                auto halfway = [&] (float ang)
                {
                    const float h = 0.5f * ang, cs = std::cos (h), sn = std::sin (h);
                    const Vec3 kxM = cross (k, M);
                    return Vec3 { M.x * cs + kxM.x * sn + k.x * dot (k, M) * (1.0f - cs),
                                  M.y * cs + kxM.y * sn + k.y * dot (k, M) * (1.0f - cs),
                                  M.z * cs + kxM.z * sn + k.z * dot (k, M) * (1.0f - cs) };
                };
                const Vec3 hp = halfway (phi), ha = halfway (alt);
                if      (ha.z > hp.z + 0.25f) useAlt = true;
                else if (hp.z > ha.z + 0.25f) useAlt = false;
                else                          useAlt = ha.y > hp.y;
            }
            if (useAlt) phi = alt;
        }

        return k.scaled (phi * amount);
    }

    /** 3x3 rotation matrix for rotation vector w (Rodrigues). */
    struct Mat3
    {
        float m[3][3] { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };

        static Mat3 fromRotationVector (const Vec3& w)
        {
            Mat3 r;
            const float th = w.norm();
            if (th < 1e-7f) return r;
            const float kx = w.x / th, ky = w.y / th, kz = w.z / th;
            const float c = std::cos (th), s = std::sin (th), C = 1.0f - c;
            r.m[0][0] = c + kx*kx*C;     r.m[0][1] = kx*ky*C - kz*s;  r.m[0][2] = kx*kz*C + ky*s;
            r.m[1][0] = ky*kx*C + kz*s;  r.m[1][1] = c + ky*ky*C;     r.m[1][2] = ky*kz*C - kx*s;
            r.m[2][0] = kz*kx*C - ky*s;  r.m[2][1] = kz*ky*C + kx*s;  r.m[2][2] = c + kz*kz*C;
            return r;
        }

        Vec3 apply (float X, float Y, float Z) const
        {
            return { m[0][0]*X + m[0][1]*Y + m[0][2]*Z,
                     m[1][0]*X + m[1][1]*Y + m[1][2]*Z,
                     m[2][0]*X + m[2][1]*Y + m[2][2]*Z };
        }
        Vec3 apply (const Vec3& v) const { return apply (v.x, v.y, v.z); }
    };

    //==============================================================================
    // Higher-order ambisonics: AmbiX (ACN channel order, SN3D, no Condon-Shortley phase)

    constexpr int kMaxOrder    = 7;
    constexpr int kMaxChannels = (kMaxOrder + 1) * (kMaxOrder + 1);   // 64

    constexpr int numChannelsForOrder (int order) { return (order + 1) * (order + 1); }

    /** Where order l's (2l+1)x(2l+1) block starts in a packed array of all blocks. */
    constexpr int shBlockOffset (int l)
    {
        int off = 0;
        for (int k = 0; k < l; ++k) off += (2 * k + 1) * (2 * k + 1);
        return off;
    }
    constexpr int kShRotSize = shBlockOffset (kMaxOrder + 1);           // 680

    /** Rotation of an ambisonic scene up to kMaxOrder. Channels of order l only mix
        among themselves, through a (2l+1)x(2l+1) block built from the order-1 block
        with the Ivanic & Ruedenberg recursion (1996, with the 1998 correction).
        SN3D and N3D only differ by a factor per order, so the blocks are the same
        for both.

        Fixed-size storage: set() and apply() never allocate (real-time safe).

        set() takes the 3x3 rotation in Orbit's internal axes (x = left, y = front,
        z = up). The order-1 AmbiX channels are ACN 1, 2, 3 = Y (left), Z (up),
        X (front), i.e. internal x, z, y. That mapping is done here and nowhere else. */
    struct SHRotation
    {
        float m[kShRotSize] {};   // packed blocks, order 0 .. order, row-major
        int   order = 0;

        float&       at (int l, int row, int col)       { return m[shBlockOffset (l) + (row + l) * (2 * l + 1) + (col + l)]; }
        const float& at (int l, int row, int col) const { return m[shBlockOffset (l) + (row + l) * (2 * l + 1) + (col + l)]; }

        void set (const Mat3& Rint, int newOrder)
        {
            order = newOrder < 0 ? 0 : (newOrder > kMaxOrder ? kMaxOrder : newOrder);

            // Computed in double: the recursion stacks up 7 levels of products.
            double cur[2 * kMaxOrder + 1][2 * kMaxOrder + 1];
            double prev[2 * kMaxOrder + 1][2 * kMaxOrder + 1];
            double r1[3][3];   // order-1 block, indices m+1 for m = -1, 0, 1 (ACN Y, Z, X)

            static constexpr int perm[3] = { 0, 2, 1 };   // ACN 1,2,3 -> internal x, z, y
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    r1[i][j] = (double) Rint.m[perm[i]][perm[j]];

            at (0, 0, 0) = 1.0f;
            if (order < 1) return;

            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                {
                    prev[i][j] = r1[i][j];
                    at (1, i - 1, j - 1) = (float) r1[i][j];
                }

            for (int l = 2; l <= order; ++l)
            {
                const int lp = l - 1;   // previous order; prev[a + lp][b + lp]

                auto R1 = [&] (int i, int j) { return r1[i + 1][j + 1]; };
                auto Mp = [&] (int a, int b) { return prev[a + lp][b + lp]; };

                auto P = [&] (int i, int a, int b) -> double
                {
                    if (b ==  l) return R1 (i, 1) * Mp (a,  lp) - R1 (i, -1) * Mp (a, -lp);
                    if (b == -l) return R1 (i, 1) * Mp (a, -lp) + R1 (i, -1) * Mp (a,  lp);
                    return R1 (i, 0) * Mp (a, b);
                };

                for (int mm = -l; mm <= l; ++mm)
                    for (int n = -l; n <= l; ++n)
                    {
                        const int    am    = mm < 0 ? -mm : mm;
                        const double d     = (mm == 0) ? 1.0 : 0.0;
                        const double denom = (n == l || n == -l) ? (double) (2 * l) * (2 * l - 1)
                                                                 : (double) (l + n) * (l - n);
                        const double u = std::sqrt ((double) (l + mm) * (l - mm) / denom);
                        const double v = 0.5 * std::sqrt ((1.0 + d) * (l + am - 1) * (l + am) / denom) * (1.0 - 2.0 * d);
                        const double w = -0.5 * std::sqrt ((double) (l - am - 1) * (l - am) / denom) * (1.0 - d);

                        double val = 0.0;
                        if (u != 0.0)
                            val += u * P (0, mm, n);
                        if (v != 0.0)
                        {
                            double V;
                            if (mm == 0)     V = P (1, 1, n) + P (-1, -1, n);
                            else if (mm > 0) { const double d1 = (mm == 1) ? 1.0 : 0.0;
                                               V = P (1, mm - 1, n) * std::sqrt (1.0 + d1) - P (-1, -mm + 1, n) * (1.0 - d1); }
                            else             { const double d1 = (mm == -1) ? 1.0 : 0.0;
                                               V = P (1, mm + 1, n) * (1.0 - d1) + P (-1, -mm - 1, n) * std::sqrt (1.0 + d1); }
                            val += v * V;
                        }
                        if (w != 0.0)
                        {
                            double W;
                            if (mm > 0) W = P (1, mm + 1, n) + P (-1, -mm - 1, n);
                            else        W = P (1, mm - 1, n) - P (-1, -mm + 1, n);   // mm == 0 has w == 0
                            val += w * W;
                        }
                        cur[mm + l][n + l] = val;
                        at (l, mm, n) = (float) val;
                    }

                for (int i = 0; i < 2 * l + 1; ++i)
                    for (int j = 0; j < 2 * l + 1; ++j)
                        prev[i][j] = cur[i][j];
            }
        }

        /** this = a + t * (b - a), element-wise (for blending between updates). */
        void setBlend (const SHRotation& a, const SHRotation& b, float t)
        {
            order = b.order;
            const int n = shBlockOffset (order + 1);
            for (int i = 0; i < n; ++i) m[i] = a.m[i] + t * (b.m[i] - a.m[i]);
        }

        /** out = R * in for the first numChannelsForOrder(order) channels (ACN order).
            in and out must not overlap. */
        void apply (const float* in, float* out) const
        {
            out[0] = in[0];
            for (int l = 1; l <= order; ++l)
            {
                const int    size = 2 * l + 1, base = l * l;   // ACN of (l, m = -l)
                const float* blk  = m + shBlockOffset (l);
                for (int r = 0; r < size; ++r)
                {
                    float acc = 0.0f;
                    const float* row = blk + r * size;
                    for (int c = 0; c < size; ++c) acc += row[c] * in[base + c];
                    out[base + r] = acc;
                }
            }
        }
    };

    /** HOA matrices are recomputed at most every kRotationBlock samples and blended
        linearly in between (a 1st-order main scene doesn't use this: it computes its
        3x3 rotation every sample, as the FOA Orbit does). */
    constexpr int kRotationBlock = 32;

    /** How many matrix updates to spread over one kRotationBlock, given the rotation
        vectors at its start and end. A linear blend of two rotations isn't quite a
        rotation; the dip grows with (order * step)^2, so the step is kept at or below
        14 deg / order (about 0.07 dB at worst). Slow moves use 1 update per block. */
    inline int numRotationSegments (const Vec3& from, const Vec3& to, int order)
    {
        if (order < 1) return 1;
        const float maxStep = (14.0f * kPi / 180.0f) / (float) order;
        const float change  = (to - from).norm();   // rotation-vector distance ~ angle moved
        const int   segs    = (int) std::ceil (change / maxStep);
        return segs < 1 ? 1 : (segs > kRotationBlock ? kRotationBlock : segs);
    }
}
