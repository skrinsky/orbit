// Processor-level tests for Orbit HOA (its source compiled in directly).
//   holdWaits    Hold keeps the steering out while the sidechain decays
//   tempoSync    Angle Rel / Hold as note values of the host tempo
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
    double kickTau = 0.05;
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

// A playhead with a fixed tempo / time signature
struct FixedPlayHead : juce::AudioPlayHead
{
    double bpm; int num, den;
    FixedPlayHead (double b, int n, int d) : bpm (b), num (n), den (d) {}
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setTimeSignature (TimeSignature { num, den });
        return p;
    }
};

static void tempoSync()
{
    std::printf ("\n== Tempo Sync ==\n");
    OrbitAudioProcessor p;
    p.setPlayConfigDetails (8, 4, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    Feeder f { p };
    OrbitAudioProcessor::VizState v;

    // no playhead: 120 BPM 4/4 fallback; sync off: the ms sliders
    f.run (0.1); p.getVizState (v);
    check (std::fabs (v.angRelMsInUse - 350.0f) < 0.01f && v.holdMsInUse == 0.0f, "sync off: Angle Rel / Hold = sliders", v.angRelMsInUse);
    check (! v.tempoFromHost && std::fabs (v.bpm - 120.0) < 1e-9, "no host tempo: 120 BPM fallback", v.bpm);

    FixedPlayHead ph (100.0, 3, 4);   // beat = 600 ms, bar = 1800 ms
    p.setPlayHead (&ph);
    param (p, "sync")->setValueNotifyingHost (1.0f);
    struct C { int aRel, hold; float wantARel, wantHold; const char* what; };
    const C cases[] = {
        { 2, 0, 600.0f / 3.0f,  0.0f,    "1/4 -> 200 ms (600/3), hold Off -> 0" },
        { 4, 2, 1800.0f / 3.0f, 300.0f,  "1 bar (3/4) -> 600 ms, hold 1/8 -> 300 ms" },
        { 0, 7, 150.0f / 3.0f,  7200.0f, "1/16 -> 50 ms, hold 4 bars -> 7200 ms" },
    };
    for (auto& c : cases)
    {
        auto* an = param (p, "aRelNote"); auto* hn = param (p, "holdNote");
        an->setValueNotifyingHost (an->convertTo0to1 ((float) c.aRel));
        hn->setValueNotifyingHost (hn->convertTo0to1 ((float) c.hold));
        f.run (0.05); p.getVizState (v);
        std::printf ("  %-44s Angle Rel %.1f ms, Hold %.1f ms\n", c.what, v.angRelMsInUse, v.holdMsInUse);
        check (std::fabs (v.angRelMsInUse - c.wantARel) < 0.01f && std::fabs (v.holdMsInUse - c.wantHold) < 0.01f,
               juce::String ("100 BPM 3/4: ") + c.what, v.angRelMsInUse);
    }
    check (v.tempoFromHost, "tempo read from the host", v.bpm);
    p.setPlayHead (nullptr);
}

// Render the editor to PNGs (layout check): snapshot <dir>
static void snapshot (const juce::String& dir)
{
    OrbitAudioProcessor p;
    p.setPlayConfigDetails (8, 4, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    auto save = [&] (const char* name, bool more, bool sync)
    {
        p.showMoreTiming = more;
        param (p, "sync")->setValueNotifyingHost (sync ? 1.0f : 0.0f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::File f (dir + "/" + name);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::printf ("  wrote %s (%dx%d)\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
    };
    save ("editor_collapsed.png", false, false);
    save ("editor_more.png",      true,  false);
    save ("editor_more_sync.png", true,  true);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::String cmd = argc > 1 ? argv[1] : "all";
    if (cmd == "snapshot") { snapshot (argc > 2 ? argv[2] : "."); return 0; }
    if (cmd == "holdWaits" || cmd == "all") holdWaits();
    if (cmd == "tempoSync" || cmd == "all") tempoSync();
    std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
