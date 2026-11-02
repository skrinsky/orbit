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
}
