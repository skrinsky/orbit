// Processor-level tests for Orbit HOA (its source compiled in directly).
//   autoToggle   Auto Envelope on -> off -> on: does Auto come back each time?
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <random>

static int failures = 0;
static void check (bool ok, const juce::String& what, double v)
{
    std::printf ("  [%s] %-60s %.4g\n", ok ? " ok " : "FAIL", what.toRawUTF8(), v);
    if (! ok) ++failures;
}

static juce::RangedAudioParameter* param (OrbitAudioProcessor& p, const juce::String& id)
{
    for (auto* prm : p.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
            if (r->getParameterID() == id) return r;
    return nullptr;
}

struct Feeder
{
    OrbitAudioProcessor& p;
    int bs = 512; double sr = 48000.0;
    long n = 0;
    std::mt19937 rng { 4 };
    std::normal_distribution<float> g { 0.0f, 1.0f };
    double kickTau = 0.05;   // can change the material mid-test
    float  kickGain = 1.0f;

    void run (double seconds)
    {
        juce::AudioBuffer<float> io (8, bs);
        juce::MidiBuffer midi;
        for (int b = 0; b < (int) (seconds * sr / bs); ++b)
        {
            for (int i = 0; i < bs; ++i, ++n)
            {
                const double t = n / sr, ph = std::fmod (t, 0.5);
                const float kick = kickGain * g (rng) * 0.5f * (float) (ph < 0.002 ? ph / 0.002 : std::exp (-(ph - 0.002) / kickTau));
                const float pad = g (rng) * 0.2f;
                const float sd[4] = { kick, kick * 0.7f, 0.0f, kick * 0.7f };
                const float md[4] = { pad, 0.0f, 0.0f, pad };
                for (int c = 0; c < 4; ++c) { io.setSample (c, i, md[c]); io.setSample (4 + c, i, sd[c]); }
            }
            p.processBlock (io, midi);
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);   // let timers run
    }
};

static void report (OrbitAudioProcessor& p, const char* label, OrbitAudioProcessor::VizState& v)
{
    p.getVizState (v);
    std::printf ("  %-26s auto %d  in use: gain %.1f / %.1f  angle %.1f / %.1f   status: %s\n", label, v.autoTiming,
                 v.timing.gAtk, v.timing.gRel, v.timing.aAtk, v.timing.aRel, p.getTimingStatus().toRawUTF8());
}

static void autoToggle()
{
    std::printf ("\n== Auto Envelope on -> off -> on ==\n");
    OrbitAudioProcessor p;
    p.setPlayConfigDetails (8, 4, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    param (p, "threshDb")->setValueNotifyingHost (param (p, "threshDb")->convertTo0to1 (-40.0f));
    auto* autoP = param (p, "autoTime");
    Feeder f { p };
    OrbitAudioProcessor::VizState v;

    autoP->setValueNotifyingHost (1.0f);
    f.run (4.0);  report (p, "on (kicks, 50 ms tail)", v);
    const bool on1 = v.autoTiming;
    f.kickTau = 0.015;   // tighter kicks: Auto should shorten the release
    f.run (6.0);  report (p, "on, tighter kicks", v);
    const float rel1 = v.timing.gRel;

    autoP->setValueNotifyingHost (0.0f);
    f.run (2.0);  report (p, "off", v);
    const bool off = ! v.autoTiming;

    autoP->setValueNotifyingHost (1.0f);
    f.run (0.5);  report (p, "on again, 0.5 s", v);
    f.run (3.0);  report (p, "on again, 3.5 s", v);
    const bool on2 = v.autoTiming;
    const float rel2 = v.timing.gRel;

    check (on1, "first on: Auto active", on1);
    check (off, "off: Auto inactive", off);
    check (on2, "second on: Auto active again", on2);
    check (std::fabs (rel2 - rel1) < 0.15f * rel1, "second on: same adapted release as before off", rel2);
}

// Auto on -> off -> move Angle Rel -> on: the new slider value must show up
static void sliderWhileOff()
{
    std::printf ("\n== Auto on -> off -> Angle Rel 350 -> 1000 -> on ==\n");
    OrbitAudioProcessor p;
    p.setPlayConfigDetails (8, 4, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    param (p, "threshDb")->setValueNotifyingHost (param (p, "threshDb")->convertTo0to1 (-40.0f));
    auto* autoP = param (p, "autoTime");
    auto* aRel  = param (p, "aRel");
    Feeder f { p };
    OrbitAudioProcessor::VizState v;

    autoP->setValueNotifyingHost (1.0f);
    f.run (6.0);  report (p, "on", v);
    const float before = v.timing.aRel;

    autoP->setValueNotifyingHost (0.0f);
    f.run (1.0);
    aRel->setValueNotifyingHost (aRel->convertTo0to1 (1000.0f));
    f.run (1.0);  report (p, "off, Angle Rel -> 1000", v);

    autoP->setValueNotifyingHost (1.0f);
    f.run (0.2);  report (p, "on again, 0.2 s", v);
    f.run (4.0);  report (p, "on again, 4.2 s", v);
    check (v.timing.aRel > before * 2.0f, "on again: Angle Rel in use follows the new slider (x 1000/350)", v.timing.aRel / before);
}

// Learn finishes by itself (8 hits or 10 s) and sets the sliders
static void learnStops()
{
    std::printf ("\n== Learn finishes by itself ==\n");
    for (float kickGain : { 1.0f, 0.0f })   // kicks, then silence (no hits)
    {
        OrbitAudioProcessor p;
        p.setPlayConfigDetails (8, 4, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        param (p, "threshDb")->setValueNotifyingHost (param (p, "threshDb")->convertTo0to1 (-40.0f));
        param (p, "autoTime")->setValueNotifyingHost (1.0f);
        Feeder f { p };
        f.kickGain = kickGain;
        p.startLearn();
        double t = 0;
        while (p.isLearning() && t < 15.0) { f.run (0.1); t += 0.1; }
        for (int i = 0; i < 5; ++i) f.run (0.1);   // let the result be applied
        const float rel = param (p, "gRel")->convertFrom0to1 (param (p, "gRel")->getValue());
        std::printf ("  %s: learned for %.1f s, Gain Rel slider now %.0f ms, status: %s\n",
                     kickGain > 0 ? "kicks" : "no hits", t, rel, p.getTimingStatus().toRawUTF8());
        if (kickGain > 0)
        {
            check (t < 6.0, "kicks every 500 ms: stops after 8 hits (~4 s)", t);
            check (std::fabs (rel - 80.0f) > 1.0f, "sliders set from what was heard", rel);
        }
        else
        {
            check (t >= 9.9 && t < 11.0, "no hits: stops after 10 s of audio", t);
            check (std::fabs (rel - 80.0f) < 0.5f, "no hits: sliders unchanged", rel);
        }
    }
    // Learn is ignored while Auto Envelope is off
    OrbitAudioProcessor p;
    p.setPlayConfigDetails (8, 4, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    p.startLearn();
    check (! p.isLearning(), "Auto Envelope off: Learn does nothing", p.isLearning());
}

// Hold keeps the steering out while the sidechain decays
static void holdWaits()
{
    std::printf ("\n== Hold: steering over one kick (decays 40 dB in ~230 ms), every 500 ms ==\n");
    double outFor[2] {};
    int k = 0;
    for (float hold : { 0.0f, 230.0f })
    {
        OrbitAudioProcessor p;
        p.setPlayConfigDetails (8, 4, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        param (p, "threshDb")->setValueNotifyingHost (param (p, "threshDb")->convertTo0to1 (-30.0f));
        param (p, "gRel")->setValueNotifyingHost (param (p, "gRel")->convertTo0to1 (20.0f));
        param (p, "hold")->setValueNotifyingHost (param (p, "hold")->convertTo0to1 (hold));
        Feeder f { p };
        f.bs = 96;                 // 2 ms resolution
        f.run (2.0);               // settle
        // one kick period: how long does the steering stay above 90%?
        OrbitAudioProcessor::VizState v;
        double above = 0;
        for (int b = 0; b < (int) (0.5 * 48000 / f.bs); ++b)
        {
            f.run ((double) f.bs / 48000.0);
            p.getVizState (v);
            if (v.scale > 0.9f) above += f.bs / 48.0;
        }
        std::printf ("  Hold %4.0f ms: steering > 90%% for %.0f ms of each 500 ms\n", hold, above);
        outFor[k++] = above;
    }
    check (outFor[1] > outFor[0] + 120.0, "Hold 230 ms keeps it out ~the decay longer than Hold 0", outFor[1] - outFor[0]);
    check (outFor[1] < 400.0, "... and it still swings back before the next hit", outFor[1]);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String cmd = argc > 1 ? argv[1] : "all";
    if (cmd == "autoToggle" || cmd == "all") autoToggle();
    if (cmd == "sliderWhileOff" || cmd == "all") sliderWhileOff();
    if (cmd == "learnStops" || cmd == "all") learnStops();
    if (cmd == "holdWaits" || cmd == "all") holdWaits();
    std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
