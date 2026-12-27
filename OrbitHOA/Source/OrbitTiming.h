/*
  ==============================================================================

    OrbitTiming: suggests Gain / Angle attack and release from the material.
    Header-only, JUCE-free, allocation-free (real-time safe), unit-testable.

    What it listens to (omni W of each scene):
      - Sidechain hits: an onset detector on a fast (2 ms) level. Per hit it
        measures the rise time (onset to peak), the full decay time (peak until
        the level is 40 dB down or back at the level before the hit, or until the
        next hit if it is still ringing), and the time since the previous hit.
        Only hits that reach the threshold count: quieter ones never steer anything.
      - How sustained the main scene is (0 = short hits with gaps, 1 = steady):
        the share of time its level stays within 10 dB of its recent peak.

    How that becomes timing (attack/release are EMA time constants, ms):
      Gain Atk   = rise / 2.3        (an EMA reaches 90% after 2.3 time constants)
      Angle Atk  = Gain Atk * (2 + 6 * sustain)
                   moving a sustained scene fast is audible (a swoosh); moves in
                   the gaps of a percussive scene are not
      Hold / release: the steering stays out while the sidechain decays, then
      swings back -- if there's room before the next hit:
        room left = gap - decay
        enough room (>= 80 ms and >= 1/4 of the gap):
          Hold = decay, Angle Rel = room / 3 * (0.6 + 0.4 * sustain)  (back by the
          next hit; a percussive main scene a bit sooner), Gain Rel = Angle Rel / 2
        not enough (fast tempo / long decays): don't swing back and forth;
          Hold = 1.25 x gap (stay out until the next hit), releases from the decay
          (used when the hits stop): Gain Rel = decay / 2.3,
          Angle Rel = Gain Rel * (1.5 + 2.5 * sustain)
        gap unknown: Hold = decay, releases from the decay as above

    Two uses (see PluginProcessor):
      Learn: collect for a while, then set the sliders from what was heard and
             keep it as the reference.
      Auto:  effective time = slider * (suggestion now / suggestion for the
             reference), limited to 1/4 .. 4x.

  ==============================================================================
*/
#pragma once

#include <cmath>
#include <array>
#include <algorithm>

namespace orbit
{
    struct Timings { float gAtk = 10, gRel = 80, aAtk = 40, aRel = 350, hold = 0; };

    /** What was heard: medians over recent hits, and the main scene's sustain. */
    struct EnvelopeStats
    {
        float riseMs = 0, decayMs = 0, gapMs = 0;   // gapMs 0 = unknown (fewer than 2 hits)
        float sustain = 0.5f;                       // main scene, 0..1
        int   hits = 0;
        bool  valid() const { return hits >= 2; }
    };

    inline float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

    /** The suggestion for some material (parameter ranges as in the plugin). */
    inline Timings timingsFromStats (const EnvelopeStats& s)
    {
        Timings t;
        const float sus = clampf (s.sustain, 0.0f, 1.0f);
        t.gAtk = clampf (s.riseMs / 2.3f, 1.0f, 200.0f);
        t.aAtk = clampf (t.gAtk * (2.0f + 6.0f * sus), 1.0f, 500.0f);

        const float room = s.gapMs - s.decayMs;
        if (s.gapMs > 0.0f && room >= 80.0f && room >= 0.25f * s.gapMs)
        {
            // hold through the decay, then be back by the next hit
            t.hold = s.decayMs;
            t.aRel = room / 3.0f * (0.6f + 0.4f * sus);
            t.gRel = t.aRel * 0.5f;
        }
        else
        {
            // no room to swing back in between (or no rhythm): stay out until the next hit
            t.hold = s.gapMs > 0.0f ? 1.25f * s.gapMs : s.decayMs;   // a bit past the next hit, which restarts it
            t.gRel = s.decayMs / 2.3f;
            t.aRel = t.gRel * (1.5f + 2.5f * sus);
        }
        t.gRel = clampf (t.gRel, 1.0f, 500.0f);
        t.aRel = clampf (t.aRel, 5.0f, 1500.0f);
        t.hold = clampf (t.hold, 0.0f, 2000.0f);
        t.gAtk = std::round (t.gAtk); t.gRel = std::round (t.gRel);   // the sliders use whole ms
        t.aAtk = std::round (t.aAtk); t.aRel = std::round (t.aRel);
        t.hold = std::round (t.hold);
        return t;
    }

    /** Auto: scale the slider values by how the material differs from the reference. */
    inline Timings autoScale (const Timings& sliders, const Timings& now, const Timings& ref)
    {
        auto f = [] (float n, float r) { return clampf (n / std::fmax (r, 1e-3f), 0.25f, 4.0f); };
        Timings t { sliders.gAtk * f (now.gAtk, ref.gAtk), sliders.gRel * f (now.gRel, ref.gRel),
                    sliders.aAtk * f (now.aAtk, ref.aAtk), sliders.aRel * f (now.aRel, ref.aRel),
                    sliders.hold * f (now.hold, ref.hold) };
        t.hold = clampf (t.hold, 0.0f, 2000.0f);
        return t;
    }

    /** Fixed-size ring of the last N values, with a median. */
    template <int N>
    struct Ring
    {
        std::array<float, N> v {};
        int count = 0, next = 0;
        void clear() { count = next = 0; }
        void add (float x) { v[(size_t) next] = x; next = (next + 1) % N; if (count < N) ++count; }
        float median() const
        {
            if (count == 0) return 0.0f;
            std::array<float, N> tmp = v;
            std::sort (tmp.begin(), tmp.begin() + count);
            return (count % 2) ? tmp[(size_t) (count / 2)] : 0.5f * (tmp[(size_t) (count / 2 - 1)] + tmp[(size_t) (count / 2)]);
        }
    };

    /** Hit and sustain statistics: one "running" set (the last 12 hits, ~3 s
        sustain average) and one "learn" set (everything since startLearn). */
    class TimingAnalyzer
    {
    public:
        void prepare (double sampleRate)
        {
            sr = sampleRate;
            fastCoeff   = (float) (1.0 - std::exp (-1.0 / (0.002 * sr)));   // 2 ms level
            sustainCoeff = (float) (1.0 - std::exp (-1.0 / (3.0 * sr)));   // 3 s average
            floorRise   = (float) (10.0 / sr);                              // floor creeps up 10 dB/s
            peakFall    = (float) (30.0 / sr);                              // main peak falls 30 dB/s
            reset();
        }

        void reset()
        {
            sideMs = mainMs = 0.0f;
            floorDb = -120.0f; mainPeakDb = -120.0f;
            state = State::idle;
            t = 0; lastHitOnset = -1;
            riseRun.clear(); decayRun.clear(); gapRun.clear();
            sustainRun = 0.5f;
            sustainN = 0;
            learning = false;
            clearLearn();
        }

        void startLearn() { clearLearn(); learning = true; }
        void stopLearn()  { learning = false; }
        bool isLearning() const { return learning; }
        int  learnHitCount() const { return learnHits; }

        /** One sample: the omni W of the sidechain and of the main scene, and the
            current threshold (only hits that reach it count). */
        void push (float sideW, float mainW, float threshDb)
        {
            ++t;
            sideMs += fastCoeff * (sideW * sideW - sideMs);
            mainMs += fastCoeff * (mainW * mainW - mainMs);
            const float sDb = 10.0f * std::log10 (sideMs + 1e-12f);
            const float mDb = 10.0f * std::log10 (mainMs + 1e-12f);

            // --- main scene sustain ---
            mainPeakDb = (mDb > mainPeakDb) ? mDb : mainPeakDb - peakFall;
            if (mainPeakDb > -70.0f)
            {
                const float steady = (mDb > mainPeakDb - 10.0f) ? 1.0f : 0.0f;
                // a plain mean at first (no bias from the start value), then a ~3 s average
                ++sustainN;
                const float k = std::fmax (sustainCoeff, 1.0f / (float) sustainN);
                sustainRun += k * (steady - sustainRun);
                if (learning) { learnSustainSum += steady; ++learnSustainN; }
            }

            // --- sidechain hits ---
            floorDb = (sDb < floorDb) ? sDb : floorDb + floorRise;
            switch (state)
            {
                case State::idle:
                    if (sDb > floorDb + kOnsetDb) beginHit (sDb);
                    break;

                case State::rising:
                    if (sDb > peakDb) { peakDb = sDb; peakT = t; }
                    else if (sDb < peakDb - 3.0f) { state = State::decaying; minSincePeak = sDb; }
                    if (t - onsetT > (long) (2.0 * sr)) { state = State::decaying; minSincePeak = sDb; }   // very slow swell
                    break;

                case State::decaying:
                {
                    if (sDb < minSincePeak) minSincePeak = sDb;
                    const long since = t - peakT;
                    if (sDb > minSincePeak + kOnsetDb)                       // a new hit before this one died away
                    {
                        endHit (threshDb, since);
                        beginHit (sDb);
                    }
                    else if (sDb <= std::fmax (peakDb - 40.0f, onsetFloorDb + 3.0f) || since > (long) (3.0 * sr))
                    {
                        endHit (threshDb, since);
                        state = State::idle;
                        floorDb = sDb;
                    }
                    break;
                }
            }
        }

        EnvelopeStats running() const
        {
            EnvelopeStats s;
            s.riseMs = riseRun.median(); s.decayMs = decayRun.median(); s.gapMs = gapRun.median();
            s.sustain = sustainRun; s.hits = riseRun.count;
            return s;
        }

        EnvelopeStats learned() const
        {
            EnvelopeStats s;
            s.riseMs = riseLearn.median(); s.decayMs = decayLearn.median(); s.gapMs = gapLearn.median();
            s.sustain = learnSustainN > 0 ? (float) (learnSustainSum / learnSustainN) : 0.5f;
            s.hits = learnHits;
            return s;
        }

        static constexpr float kOnsetDb = 6.0f;   // a hit = the level jumps 6 dB above the recent floor (or the dip since the last peak)

    private:
        enum class State { idle, rising, decaying };

        void clearLearn()
        {
            riseLearn.clear(); decayLearn.clear(); gapLearn.clear();
            learnSustainSum = 0.0; learnSustainN = 0; learnHits = 0;
        }

        void beginHit (float sDb)
        {
            state = State::rising;
            onsetT = t; peakT = t; peakDb = sDb;
            onsetFloorDb = floorDb;   // the level before the hit: the decay ends back there
        }

        void endHit (float threshDb, long decaySamples)
        {
            if (peakDb < threshDb) return;   // never steered anything
            const float ms = (float) (1000.0 / sr);
            const float rise = std::fmax (1.0f, (float) (peakT - onsetT) * ms);
            const float decay = std::fmax (1.0f, (float) decaySamples * ms);
            riseRun.add (rise); decayRun.add (decay);
            if (learning) { riseLearn.add (rise); decayLearn.add (decay); ++learnHits; }
            if (lastHitOnset >= 0)
            {
                const float gap = (float) (onsetT - lastHitOnset) * ms;
                if (gap < 4000.0f) { gapRun.add (gap); if (learning) gapLearn.add (gap); }
            }
            lastHitOnset = onsetT;
        }

        double sr = 48000.0;
        float  fastCoeff = 0, sustainCoeff = 0, floorRise = 0, peakFall = 0;
        float  sideMs = 0, mainMs = 0, floorDb = -120, mainPeakDb = -120;
        State  state = State::idle;
        long   t = 0, onsetT = 0, peakT = 0, lastHitOnset = -1;
        float  peakDb = -120, minSincePeak = -120, onsetFloorDb = -120;

        Ring<12> riseRun, decayRun, gapRun;
        float    sustainRun = 0.5f;
        long     sustainN = 0;

        bool     learning = false;
        Ring<64> riseLearn, decayLearn, gapLearn;
        double   learnSustainSum = 0.0;
        long     learnSustainN = 0;
        int      learnHits = 0;
    };
}
