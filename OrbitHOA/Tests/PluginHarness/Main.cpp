// Orbit HOA test host. See CMakeLists.txt for how to build and run it.
//
//   layouts           which bus layouts Orbit HOA (VST3 and AU) accepts, orders 1..7
//   params <path>     list a plugin's parameters (name, normalised value, text)
//   rotation          Phase 3.2: Orbit HOA vs the IEM StereoEncoder, orders 2..7
//   detect            Phase 4: two sidechain sources, Average vs Loudest
//   timing            Auto timing: reference capture, state round trip
//   cpu               % of one core per configuration (measure the Release build)
//   foa               Phase 3.1 regression: Orbit HOA vs the old Orbit at 1st order
//   all               layouts + rotation + foa

#include <JuceHeader.h>
#include "OrbitMath.h"
#include <random>

namespace paths
{
    static juce::String home() { return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName(); }
    static juce::String orbitHoaVst3() { return home() + "/Library/Audio/Plug-Ins/VST3/Orbit HOA.vst3"; }
    static juce::String orbitOldVst3() { return home() + "/Library/Audio/Plug-Ins/VST3/Orbit.vst3"; }
    static juce::String orbitHoaAu()   { return home() + "/Library/Audio/Plug-Ins/Components/Orbit HOA.component"; }
    static juce::String iemEncoder()   { return "/Library/Audio/Plug-Ins/VST3/IEM/StereoEncoder.vst3"; }
}

static int failures = 0;
static void check (bool ok, const juce::String& what, double value)
{
    std::printf ("  [%s] %-64s %.4g\n", ok ? " ok " : "FAIL", what.toRawUTF8(), value);
    if (! ok) ++failures;
}

//==============================================================================
static std::unique_ptr<juce::AudioPluginInstance> load (juce::AudioPluginFormatManager& fm, const juce::String& path,
                                                       double sr = 48000.0, int bs = 512)
{
    for (auto* format : fm.getFormats())
    {
        if (! format->fileMightContainThisPluginType (path)) continue;
        juce::OwnedArray<juce::PluginDescription> found;
        format->findAllTypesForFile (found, path);
        if (found.isEmpty()) continue;
        juce::String err;
        auto inst = fm.createPluginInstance (*found[0], sr, bs, err);
        if (inst == nullptr) std::printf ("could not load %s: %s\n", path.toRawUTF8(), err.toRawUTF8());
        return inst;
    }
    std::printf ("no format for %s\n", path.toRawUTF8());
    return {};
}

static juce::AudioProcessorParameter* findParam (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* prm : p.getParameters())
        if (prm->getName (100) == name) return prm;
    std::printf ("  (no parameter named '%s')\n", name.toRawUTF8());
    return nullptr;
}

static void setNorm (juce::AudioPluginInstance& p, const juce::String& name, float norm)
{
    if (auto* prm = findParam (p, name)) prm->setValueNotifyingHost (norm);
}

// Orbit parameters, in plain units (ranges as in PluginProcessor.cpp)
static void setOrbit (juce::AudioPluginInstance& p, const juce::String& name, float plain)
{
    struct R { const char* n; float lo, hi; };
    static const R ranges[] = {
        { "Threshold (dB)", -60, 0 }, { "Range (dB)", 1, 48 }, { "Depth", 0, 1 },
        { "Gain Atk (ms)", 1, 200 },  { "Gain Rel (ms)", 1, 500 },
        { "Angle Atk (ms)", 1, 500 }, { "Angle Rel (ms)", 5, 1500 },
        { "Max Az (deg)", 0, 180 },   { "Max El (deg)", 0, 180 },
        { "Push (away)", 0, 1 },      { "Virtual Points", 8, 128 }, { "Detect", 0, 1 },
        { "Auto Envelope", 0, 1 }, { "Hold (ms)", 0, 2000 } };
    for (auto& r : ranges)
        if (name == r.n) { setNorm (p, name, (plain - r.lo) / (r.hi - r.lo)); return; }
    std::printf ("  (unknown Orbit parameter '%s')\n", name.toRawUTF8());
}

static bool setLayout (juce::AudioPluginInstance& p, std::initializer_list<juce::AudioChannelSet> ins,
                       std::initializer_list<juce::AudioChannelSet> outs)
{
    juce::AudioProcessor::BusesLayout l;
    for (auto& s : ins)  l.inputBuses.add (s);
    for (auto& s : outs) l.outputBuses.add (s);
    if (! p.setBusesLayout (l)) return false;
    return p.getBusesLayout() == l;
}

//==============================================================================
static void cmdParams (juce::AudioPluginFormatManager& fm, const juce::String& path)
{
    auto p = load (fm, path);
    if (! p) return;
    std::printf ("%s: %d in buses, %d out buses\n", p->getName().toRawUTF8(), p->getBusCount (true), p->getBusCount (false));
    for (auto* prm : p->getParameters())
        std::printf ("  %-28s %.4f  '%s'\n", prm->getName (100).toRawUTF8(), prm->getValue(),
                     prm->getCurrentValueAsText().toRawUTF8());
}

//==============================================================================
static void cmdLayouts (juce::AudioPluginFormatManager& fm)
{
    std::printf ("\n== Bus layouts accepted by Orbit HOA ==\n");
    for (auto path : { paths::orbitHoaVst3(), paths::orbitHoaAu() })
    {
        auto p = load (fm, path);
        if (! p) { ++failures; continue; }
        const bool isAu = path.endsWith (".component");
        std::printf ("%s (%s), default: main %d ch, side %d ch, out %d ch\n", p->getName().toRawUTF8(),
                     isAu ? "AU" : "VST3", p->getChannelCountOfBus (true, 0), p->getChannelCountOfBus (true, 1),
                     p->getChannelCountOfBus (false, 0));
        check (p->getChannelCountOfBus (true, 0) == 4 && p->getChannelCountOfBus (true, 1) == 4,
               "default layout is FOA on every bus", 0);

        juce::String ok, bad;
        for (int m = 1; m <= 7; ++m)
            for (int s : { 1, m, 7 })
            {
                const auto A = [] (int o) { return juce::AudioChannelSet::ambisonic (o); };
                const bool accepted = setLayout (*p, { A (m), A (s) }, { A (m) });
                (accepted ? ok : bad) << m << "/" << s << " ";
            }
        std::printf ("  main/side orders accepted: %s\n", ok.toRawUTF8());
        if (bad.isNotEmpty()) std::printf ("  REJECTED: %s\n", bad.toRawUTF8());
        check (bad.isEmpty(), juce::String (isAu ? "AU" : "VST3") + ": every main/side order 1..7 accepted", 0);

        const auto A = [] (int o) { return juce::AudioChannelSet::ambisonic (o); };
        check (! setLayout (*p, { A (3), A (1) }, { A (2) }), "main in/out of different orders rejected", 0);
        check (! setLayout (*p, { juce::AudioChannelSet::stereo(), A (1) }, { juce::AudioChannelSet::stereo() }),
               "stereo main rejected", 0);
    }
}

//==============================================================================
// Encode a mono signal with the IEM StereoEncoder (width 0 = a point source).
// IEM azimuth: degrees, positive to the left; elevation positive up.
struct IemEncoder
{
    std::unique_ptr<juce::AudioPluginInstance> p;
    int order = 1;

    bool init (juce::AudioPluginFormatManager& fm, int ord, int blockSize)
    {
        order = ord;
        p = load (fm, paths::iemEncoder(), 48000.0, blockSize);
        if (! p) return false;
        const int nch = orbit::numChannelsForOrder (ord);
        if (! setLayout (*p, { juce::AudioChannelSet::stereo() }, { juce::AudioChannelSet::discreteChannels (nch) })
            && ! setLayout (*p, { juce::AudioChannelSet::stereo() }, { juce::AudioChannelSet::ambisonic (ord) })
            && ! setLayout (*p, { juce::AudioChannelSet::stereo() }, { juce::AudioChannelSet::discreteChannels (64) }))
        { std::printf ("IEM encoder: no output layout for order %d\n", ord); return false; }
        p->prepareToPlay (48000.0, blockSize);
        // Choices are set by index (text lookup picks the wrong entry through VST3)
        // and every value is read back. Order choices: Auto, 0th, 1st, ... 7th.
        const juce::String ordText = juce::String (ord) + (ord == 1 ? "st" : ord == 2 ? "nd" : ord == 3 ? "rd" : "th");
        return setChecked ("Ambisonics Order", (float) (ord + 1) / 8.0f, ordText)
            && setChecked ("Normalization", 1.0f, "SN3D")
            && setChecked ("Stereo Width", 0.5f, "0.00");
    }
    bool setChecked (const juce::String& name, float norm, const juce::String& expectText)
    {
        auto* prm = findParam (*p, name);
        if (prm == nullptr) return false;
        prm->setValueNotifyingHost (norm);
        const auto got = prm->getCurrentValueAsText().replace ("-", "");
        if (got != expectText)
        {
            std::printf ("IEM encoder: %s is '%s', expected '%s'\n", name.toRawUTF8(), got.toRawUTF8(), expectText.toRawUTF8());
            return false;
        }
        return true;
    }
    // Azimuth and elevation: -180..180 deg, linear, set directly (read back to check)
    bool setDirection (float azDeg, float elDeg)
    {
        auto* az = findParam (*p, "Azimuth Angle");
        auto* el = findParam (*p, "Elevation Angle");
        az->setValueNotifyingHost ((azDeg + 180.0f) / 360.0f);
        el->setValueNotifyingHost ((elDeg + 180.0f) / 360.0f);
        const float gotAz = az->getCurrentValueAsText().getFloatValue(), gotEl = el->getCurrentValueAsText().getFloatValue();
        if (std::fabs (gotAz - azDeg) > 0.01f || std::fabs (gotEl - elDeg) > 0.01f)
        {
            std::printf ("IEM encoder: direction %.3f/%.3f read back as %.3f/%.3f\n", azDeg, elDeg, gotAz, gotEl);
            return false;
        }
        return true;
    }
    // mono (n samples) -> out (numChannelsForOrder(order) x n)
    void process (const float* mono, juce::AudioBuffer<float>& out, int n)
    {
        juce::AudioBuffer<float> buf (juce::jmax (2, p->getTotalNumOutputChannels()), n);
        buf.clear();
        buf.copyFrom (0, 0, mono, n);
        buf.copyFrom (1, 0, mono, n);
        juce::MidiBuffer midi;
        p->processBlock (buf, midi);
        for (int c = 0; c < out.getNumChannels(); ++c) out.copyFrom (c, 0, buf, c, 0, n);
    }
};

// Least-squares gain of each channel relative to the source signal
static std::vector<double> gains (const juce::AudioBuffer<float>& b, int start, int n, const float* src)
{
    double ss = 0;
    for (int i = 0; i < n; ++i) ss += (double) src[start + i] * src[start + i];
    std::vector<double> g ((size_t) b.getNumChannels());
    for (int c = 0; c < b.getNumChannels(); ++c)
    {
        double sx = 0;
        for (int i = 0; i < n; ++i) sx += (double) b.getSample (c, start + i) * src[start + i];
        g[(size_t) c] = sx / ss;
    }
    return g;
}

static double angleDeg (const orbit::Vec3& a, const orbit::Vec3& b)
{
    const double c = orbit::dot (a, b) / (a.norm() * b.norm());
    return std::acos (juce::jlimit (-1.0, 1.0, c)) * 180.0 / juce::MathConstants<double>::pi;
}

// internal axes (x = left, y = front, z = up) <-> IEM/AmbiX az (left +) / el
static orbit::Vec3 dirFromAzEl (double azDeg, double elDeg)
{
    const double a = juce::degreesToRadians (azDeg), e = juce::degreesToRadians (elDeg);
    return { (float) (std::cos (e) * std::sin (a)), (float) (std::cos (e) * std::cos (a)), (float) std::sin (e) };
}

static void cmdRotation (juce::AudioPluginFormatManager& fm)
{
    std::printf ("\n== Rotation: Orbit HOA vs IEM StereoEncoder ==\n");
    // Orbit (pull, full steering, 1 ms angle attack) carries the main scene's single
    // source onto the sidechain's direction. Then the IEM encoder, at the direction
    // where the source actually landed (read from Orbit's 1st-order output), must
    // give the same channels at every order. That checks channel order, signs and
    // normalisation of every harmonic, independently of the direction estimate.
    // The landing error itself (detection, 1st order) is reported too.
    const int bs = 512, sr = 48000, total = bs * 94;   // ~1 s, whole blocks; measure the last 0.25 s
    const int measureFrom = total - sr / 4;
    std::mt19937 rng (7);
    std::normal_distribution<float> g (0.0f, 0.1f);
    std::vector<float> srcMain ((size_t) total), srcSide ((size_t) total);
    for (auto& v : srcMain) v = g (rng);
    for (auto& v : srcSide) v = g (rng);

    struct Case { double mAz, mEl, sAz, sEl; };
    const Case cases[] = { { 0, 0, 90, 0 }, { 30, 20, -120, -30 }, { 170, -40, 10, 60 },
                           { -60, 10, -60, 85 }, { 100, 45, -80, -45 } };

    for (int order : { 2, 3, 5, 7 })
        for (int sideOrder : { 1, order })
        {
            double worstMatch = 0, worstLand = 0, worstLevel = 0;
            for (auto& cs : cases)
            {
                IemEncoder encMain, encSide;
                if (! encMain.init (fm, order, bs) || ! encSide.init (fm, sideOrder, bs)) { ++failures; return; }
                if (! encMain.setDirection ((float) cs.mAz, (float) cs.mEl)
                    || ! encSide.setDirection ((float) cs.sAz, (float) cs.sEl)) { ++failures; return; }

                auto orbitP = load (fm, paths::orbitHoaVst3(), sr, bs);
                if (! orbitP) { ++failures; return; }
                const int nm = orbit::numChannelsForOrder (order), ns = orbit::numChannelsForOrder (sideOrder);
                if (! setLayout (*orbitP, { juce::AudioChannelSet::ambisonic (order), juce::AudioChannelSet::ambisonic (sideOrder) },
                                 { juce::AudioChannelSet::ambisonic (order) }))
                { std::printf ("  Orbit HOA refused order %d/%d\n", order, sideOrder); ++failures; continue; }
                setOrbit (*orbitP, "Push (away)", 0);
                setOrbit (*orbitP, "Threshold (dB)", -60);
                setOrbit (*orbitP, "Range (dB)", 1);
                setOrbit (*orbitP, "Angle Atk (ms)", 1);
                orbitP->prepareToPlay (sr, bs);

                juce::AudioBuffer<float> outAll (nm, total), mainEnc (nm, bs), sideEnc (ns, bs), io (nm + ns, bs);
                juce::MidiBuffer midi;
                for (int pos = 0; pos < total; pos += bs)
                {
                    encMain.process (srcMain.data() + pos, mainEnc, bs);
                    encSide.process (srcSide.data() + pos, sideEnc, bs);
                    for (int c = 0; c < nm; ++c) io.copyFrom (c, 0, mainEnc, c, 0, bs);
                    for (int c = 0; c < ns; ++c) io.copyFrom (nm + c, 0, sideEnc, c, 0, bs);
                    orbitP->processBlock (io, midi);
                    for (int c = 0; c < nm; ++c) outAll.copyFrom (c, pos, io, c, 0, bs);
                }

                const auto go = gains (outAll, measureFrom, total - measureFrom, srcMain.data());
                // where did it land? order-1 gains: ACN 1 = left, 2 = up, 3 = front
                const orbit::Vec3 landed { (float) go[1], (float) go[3], (float) go[2] };
                const double lAz = juce::radiansToDegrees (std::atan2 ((double) landed.x, (double) landed.y));
                const double lEl = juce::radiansToDegrees (std::asin (landed.z / landed.norm()));
                worstLand = std::max (worstLand, angleDeg (landed, dirFromAzEl (cs.sAz, cs.sEl)));

                // reference: the IEM encoder at the landed direction
                IemEncoder ref;
                if (! ref.init (fm, order, bs) || ! ref.setDirection ((float) lAz, (float) lEl)) { ++failures; return; }
                juce::AudioBuffer<float> refAll (nm, total), tmp (nm, bs);
                for (int pos = 0; pos < total; pos += bs)
                {
                    ref.process (srcMain.data() + pos, tmp, bs);
                    for (int c = 0; c < nm; ++c) refAll.copyFrom (c, pos, tmp, c, 0, bs);
                }
                const auto gr = gains (refAll, measureFrom, total - measureFrom, srcMain.data());
                for (int c = 0; c < nm; ++c) worstMatch = std::max (worstMatch, std::fabs (go[(size_t) c] - gr[(size_t) c]));

                // per-order level kept?
                for (int l = 0; l <= order; ++l)
                {
                    double po = 0, pr = 0;
                    for (int c = l * l; c < (l + 1) * (l + 1); ++c) { po += go[(size_t) c] * go[(size_t) c]; pr += gr[(size_t) c] * gr[(size_t) c]; }
                    worstLevel = std::max (worstLevel, std::fabs (10.0 * std::log10 (po / pr)));
                }
            }
            const juce::String tag = "order " + juce::String (order) + ", sidechain order " + juce::String (sideOrder) + ": ";
            check (worstMatch < 5e-3, tag + "max channel gain difference vs IEM", worstMatch);
            check (worstLevel < 0.05, tag + "max per-order level difference, dB", worstLevel);
            check (worstLand < 2.0, tag + "landing error vs sidechain, deg", worstLand);
        }
}

//==============================================================================
// Phase 4: the sidechain has two sources, B 6 dB below A. Pull, full steering.
// Loudest (2nd+ order sidechain) must land the main scene on A; Average lands between.
static void cmdDetect (juce::AudioPluginFormatManager& fm)
{
    std::printf ("\n== Detection: two sidechain sources (B 6 dB below A), pull ==\n");
    const int bs = 512, sr = 48000, total = bs * 94;
    const int measureFrom = total - sr / 4;
    std::mt19937 rng (11);
    std::normal_distribution<float> g (0.0f, 0.1f);
    std::vector<float> sm ((size_t) total), sa ((size_t) total), sb ((size_t) total);
    for (auto& v : sm) v = g (rng);
    for (auto& v : sa) v = g (rng);
    for (auto& v : sb) v = g (rng) * 0.5f;

    struct Case { double mAz, mEl, aAz, aEl, bAz, bEl; };
    const Case cases[] = { { 0, 0, 90, 10, -20, 40 }, { 150, -20, -60, 0, 30, -30 }, { -100, 30, 20, 60, 170, 0 } };

    for (int order : { 1, 3, 7 })                 // main and sidechain at the same order
        for (int mode : { 0, 1 })
        {
            double worstA = 0;
            for (auto& cs : cases)
            {
                IemEncoder em, ea, eb;
                if (! em.init (fm, order, bs) || ! ea.init (fm, order, bs) || ! eb.init (fm, order, bs)
                    || ! em.setDirection ((float) cs.mAz, (float) cs.mEl) || ! ea.setDirection ((float) cs.aAz, (float) cs.aEl)
                    || ! eb.setDirection ((float) cs.bAz, (float) cs.bEl)) { ++failures; return; }
                auto p = load (fm, paths::orbitHoaVst3(), sr, bs);
                const int nch = orbit::numChannelsForOrder (order);
                if (! p || ! setLayout (*p, { juce::AudioChannelSet::ambisonic (order), juce::AudioChannelSet::ambisonic (order) },
                                         { juce::AudioChannelSet::ambisonic (order) })) { ++failures; return; }
                setOrbit (*p, "Push (away)", 0);
                setOrbit (*p, "Threshold (dB)", -60);
                setOrbit (*p, "Range (dB)", 1);
                setOrbit (*p, "Angle Atk (ms)", 1);
                setOrbit (*p, "Virtual Points", order >= 5 ? 128 : 64);
                setOrbit (*p, "Detect", (float) mode);
                p->prepareToPlay (sr, bs);

                juce::AudioBuffer<float> outAll (nch, total), bm (nch, bs), ba (nch, bs), bb (nch, bs), io (2 * nch, bs);
                juce::MidiBuffer midi;
                for (int pos = 0; pos < total; pos += bs)
                {
                    em.process (sm.data() + pos, bm, bs);
                    ea.process (sa.data() + pos, ba, bs);
                    eb.process (sb.data() + pos, bb, bs);
                    for (int c = 0; c < nch; ++c)
                    {
                        io.copyFrom (c, 0, bm, c, 0, bs);
                        io.copyFrom (nch + c, 0, ba, c, 0, bs);
                        io.addFrom  (nch + c, 0, bb, c, 0, bs);
                    }
                    p->processBlock (io, midi);
                    for (int c = 0; c < nch; ++c) outAll.copyFrom (c, pos, io, c, 0, bs);
                }
                const auto go = gains (outAll, measureFrom, total - measureFrom, sm.data());
                const orbit::Vec3 landed { (float) go[1], (float) go[3], (float) go[2] };
                worstA = std::max (worstA, angleDeg (landed, dirFromAzEl (cs.aAz, cs.aEl)));
            }
            const juce::String tag = "order " + juce::String (order) + (mode ? ", Loudest" : ", Average")
                                   + ": worst landing error vs A, deg";
            if (mode == 1 && order > 1) check (worstA < 2.0, tag, worstA);
            else                        std::printf ("  [info] %-64s %.4g\n", tag.toRawUTF8(), worstA);
        }
}

// Orbit's own state XML from a hosted plugin's state. Through VST3, JUCE's host
// wraps it: <VST3PluginState><IComponent>base64 of the plugin's state</IComponent>.
static std::unique_ptr<juce::XmlElement> orbitStateXml (const juce::MemoryBlock& state)
{
    auto outer = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    if (outer == nullptr)
        outer = juce::parseXML (state.toString());
    if (outer == nullptr) return {};
    if (outer->hasTagName ("State")) return outer;
    std::printf ("  (state wrapper: <%s>)\n", outer->getTagName().toRawUTF8());
    if (auto* comp = outer->getChildByName ("IComponent"))
    {
        juce::MemoryBlock inner;
        inner.fromBase64Encoding (comp->getAllSubText());
        return juce::AudioProcessor::getXmlFromBinary (inner.getData(), (int) inner.getSize());
    }
    return {};
}

//==============================================================================
// Auto timing: with Auto on and no Learn, the plugin takes the first hits as its
// reference; that reference is saved with the state and restored.
static void cmdTiming (juce::AudioPluginFormatManager& fm)
{
    std::printf ("\n== Auto timing: reference capture and state ==\n");
    const int bs = 512, sr = 48000, blocks = (sr * 6) / bs;
    auto p = load (fm, paths::orbitHoaVst3(), sr, bs);
    if (! p) { ++failures; return; }
    setOrbit (*p, "Auto Envelope", 1);
    setOrbit (*p, "Threshold (dB)", -40);
    p->prepareToPlay (sr, bs);

    std::mt19937 rng (4);
    std::normal_distribution<float> g (0.0f, 1.0f);
    juce::AudioBuffer<float> io (8, bs);
    juce::MidiBuffer midi;
    long n = 0;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < bs; ++i, ++n)
        {
            const double t = n / (double) sr, ph = std::fmod (t, 0.5);           // kick every 500 ms
            const float kick = g (rng) * 0.5f * (float) (ph < 0.002 ? ph / 0.002 : std::exp (-(ph - 0.002) / 0.05));
            const float pad  = g (rng) * 0.2f;
            const float sd[4] = { kick, kick * 0.7f, 0.0f, kick * 0.7f };        // sidechain front-left
            const float md[4] = { pad, 0.0f, 0.0f, pad };                        // main in front
            for (int c = 0; c < 4; ++c) { io.setSample (c, i, md[c]); io.setSample (4 + c, i, sd[c]); }
        }
        p->processBlock (io, midi);
    }
    juce::MemoryBlock state;
    p->getStateInformation (state);
    auto xml = orbitStateXml (state);
    if (xml == nullptr) { check (false, "state is readable XML", 0); return; }
    const bool valid = xml->getBoolAttribute ("refValid");
    const int hits = xml->getIntAttribute ("refHits");
    const double gap = xml->getDoubleAttribute ("refGap"), decay = xml->getDoubleAttribute ("refDecay");
    std::printf ("  reference: valid %d, %d hits, gap %.0f ms, decay %.0f ms, rise %.1f ms, sustain %.2f\n", valid, hits, gap, decay,
                 xml->getDoubleAttribute ("refRise"), xml->getDoubleAttribute ("refSustain"));
    check (valid && hits >= 4, "Auto captured a reference from the first hits", hits);
    check (std::fabs (gap - 500.0) < 10.0, "reference gap = 500 ms", gap);
    check (xml->getBoolAttribute ("autoTime"), "autoTime saved", 1);

    // round trip into a fresh instance
    auto q = load (fm, paths::orbitHoaVst3(), sr, bs);
    q->setStateInformation (state.getData(), (int) state.getSize());
    juce::MemoryBlock state2;
    q->getStateInformation (state2);
    auto xml2 = orbitStateXml (state2);
    check (xml2 != nullptr && xml2->getBoolAttribute ("refValid")
               && std::fabs (xml2->getDoubleAttribute ("refGap") - gap) < 1e-3
               && xml2->getBoolAttribute ("autoTime"),
           "reference and Auto restored in a new instance", xml2 ? xml2->getDoubleAttribute ("refGap") : -1);
}

//==============================================================================
// CPU: % of one core in real time (48 kHz, 512-sample blocks, noise input, steering on)
static void cmdCpu (juce::AudioPluginFormatManager& fm)
{
    std::printf ("\n== CPU (%% of one core, 48 kHz, block 512) ==\n");
    const int bs = 512, sr = 48000, blocks = (sr * 5) / bs;   // 5 s of audio
    std::printf ("   main side  pts | Average | Loudest\n");
    struct Cfg { int mo, so, pts; };
    for (auto cfg : { Cfg { 1, 1, 32 }, Cfg { 1, 1, 64 }, Cfg { 1, 1, 128 },
                      Cfg { 2, 2, 32 }, Cfg { 2, 2, 64 }, Cfg { 2, 2, 128 },
                      Cfg { 3, 3, 32 }, Cfg { 3, 3, 64 }, Cfg { 3, 3, 128 },
                      Cfg { 5, 5, 32 }, Cfg { 5, 5, 64 }, Cfg { 5, 5, 128 },
                      Cfg { 7, 7, 32 }, Cfg { 7, 7, 64 }, Cfg { 7, 7, 128 },
                      Cfg { 7, 1, 64 }, Cfg { 7, 3, 64 } })
    {
        double pct[2] {};
        for (int mode : { 0, 1 })
        {
            auto p = load (fm, paths::orbitHoaVst3(), sr, bs);
            if (! p || ! setLayout (*p, { juce::AudioChannelSet::ambisonic (cfg.mo), juce::AudioChannelSet::ambisonic (cfg.so) },
                                     { juce::AudioChannelSet::ambisonic (cfg.mo) })) { ++failures; return; }
            setOrbit (*p, "Virtual Points", (float) cfg.pts);
            setOrbit (*p, "Detect", (float) mode);
            setOrbit (*p, "Threshold (dB)", -60);
            p->prepareToPlay (sr, bs);
            const int nm = orbit::numChannelsForOrder (cfg.mo), ns = orbit::numChannelsForOrder (cfg.so);
            juce::AudioBuffer<float> io (nm + ns, bs);
            juce::MidiBuffer midi;
            std::mt19937 rng (3);
            std::normal_distribution<float> g (0.0f, 0.1f);
            juce::AudioBuffer<float> noise (nm + ns, bs);
            for (int c = 0; c < nm + ns; ++c) for (int n = 0; n < bs; ++n) noise.setSample (c, n, g (rng));
            double busy = 0;
            for (int b = 0; b < blocks; ++b)
            {
                io.makeCopyOf (noise, true);
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                p->processBlock (io, midi);
                busy += juce::Time::getMillisecondCounterHiRes() - t0;
            }
            pct[mode] = 100.0 * busy / (blocks * bs * 1000.0 / sr);
        }
        std::printf ("   %4d %4d %4d | %6.1f%% | %6.1f%%\n", cfg.mo, cfg.so, cfg.pts, pct[0], pct[1]);
    }
}

//==============================================================================
// FOA regression: the old Orbit and Orbit HOA must give the same output.
static void cmdFoa (juce::AudioPluginFormatManager& fm)
{
    std::printf ("\n== FOA: Orbit HOA vs the old Orbit (same input, same parameters) ==\n");
    const int sr = 48000, total = sr * 3;
    // Main: noise moving slowly around; sidechain: bursts from a direction that jumps.
    std::mt19937 rng (99);
    std::normal_distribution<float> g (0.0f, 0.1f);
    juce::AudioBuffer<float> input (8, total);
    for (int n = 0; n < total; ++n)
    {
        const double t = n / (double) sr;
        const auto md = dirFromAzEl (40.0 * t * 6.0, 20.0 * std::sin (t * 2.0));
        const int seg = (int) (t * 4.0);
        const auto sd = dirFromAzEl (seg * 97.0, (seg % 3 - 1) * 35.0);
        const float ms = g (rng), ss = g (rng) * ((seg % 2) ? 1.0f : 0.02f);
        const orbit::Vec3* d[2] = { &md, &sd };
        const float s[2] = { ms, ss };
        for (int b = 0; b < 2; ++b)
        {   // AmbiX FOA: W, Y (left), Z (up), X (front)
            input.setSample (b * 4 + 0, n, s[b]);
            input.setSample (b * 4 + 1, n, s[b] * d[b]->x);
            input.setSample (b * 4 + 2, n, s[b] * d[b]->z);
            input.setSample (b * 4 + 3, n, s[b] * d[b]->y);
        }
    }

    struct Setting { const char* label; std::vector<std::pair<const char*, float>> values; };
    const Setting settings[] = {
        { "defaults (push)", {} },
        { "pull, fast, 128 pts", { { "Push (away)", 0 }, { "Angle Atk (ms)", 3 }, { "Virtual Points", 128 } } },
        { "push, limits 60/30, 8 pts", { { "Max Az (deg)", 60 }, { "Max El (deg)", 30 }, { "Virtual Points", 8 }, { "Depth", 0.7f } } },
    };

    for (int bs : { 512, 37 })
        for (auto& st : settings)
        {
            juce::AudioBuffer<float> outs[2];
            const juce::String which[2] = { paths::orbitOldVst3(), paths::orbitHoaVst3() };
            for (int k = 0; k < 2; ++k)
            {
                auto p = load (fm, which[k], sr, bs);
                if (! p) { ++failures; return; }
                for (auto& [name, v] : st.values) setOrbit (*p, name, v);
                p->prepareToPlay (sr, bs);
                outs[k].setSize (4, total);
                outs[k].clear();
                juce::AudioBuffer<float> io (8, bs);
                juce::MidiBuffer midi;
                for (int pos = 0; pos + bs <= total; pos += bs)
                {
                    for (int c = 0; c < 8; ++c) io.copyFrom (c, 0, input, c, pos, bs);
                    p->processBlock (io, midi);
                    for (int c = 0; c < 4; ++c) outs[k].copyFrom (c, pos, io, c, 0, bs);
                }
            }
            const int processed = (total / bs) * bs;   // the tail after the last full block isn't processed
            double maxDiff = 0, maxMoved = 0;
            for (int c = 0; c < 4; ++c)
                for (int n = 0; n < processed; ++n)
                {
                    maxDiff  = std::max (maxDiff,  (double) std::fabs (outs[0].getSample (c, n) - outs[1].getSample (c, n)));
                    maxMoved = std::max (maxMoved, (double) std::fabs (outs[0].getSample (c, n) - input.getSample (c, n)));
                }
            check (maxMoved > 0.05, juce::String (st.label) + ", block " + juce::String (bs) + ": steering active (max change)", maxMoved);
            int firstDiff = -1;   // bit-exact comparison is intended here
            for (int n = 0; n < processed && firstDiff < 0; ++n)
                for (int c = 0; c < 4; ++c)
                    if (juce::exactlyEqual (outs[0].getSample (c, n), outs[1].getSample (c, n)) == false) { firstDiff = n; break; }
            if (firstDiff >= 0) std::printf ("    first difference at sample %d (block %d)\n", firstDiff, firstDiff / bs);
            // Bit-exact when both plugins are built the same way (verified with both Debug).
            // A Release build against a Debug one differs by rounding only (~1e-7).
            if (firstDiff >= 0) std::printf ("    (not bit-exact; fine if the two plugins are different build configurations)\n");
            check (maxDiff < 1e-6,
                   juce::String (st.label) + ", block " + juce::String (bs) + ": max sample difference", maxDiff);
        }
}

//==============================================================================
int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioPluginFormatManager fm;
    fm.addDefaultFormats();

    const juce::String cmd = argc > 1 ? argv[1] : "all";
    if (cmd == "params" && argc > 2) { cmdParams (fm, argv[2]); return 0; }
    if (cmd == "seq")   // run several commands in order, e.g. seq layouts foa
    {
        for (int i = 2; i < argc; ++i)
        {
            const juce::String c = argv[i];
            if (c == "layouts") cmdLayouts (fm);
            if (c == "rotation") cmdRotation (fm);
            if (c == "foa") cmdFoa (fm);
            if (c == "detect") cmdDetect (fm);
            if (c == "cpu") cmdCpu (fm);
            if (c == "timing") cmdTiming (fm);
        }
        std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILED\n", failures);
        return failures == 0 ? 0 : 1;
    }
    if (cmd == "encprobe")
    {
        for (int ord : { 1, 2 })
        {
            IemEncoder e;
            e.init (fm, ord, 512);
            e.setDirection (90.0f, 0.0f);
            std::printf ("order %d: out ch %d, order param '%s'\n", ord, e.p->getTotalNumOutputChannels(),
                         findParam (*e.p, "Ambisonics Order")->getCurrentValueAsText().toRawUTF8());
            std::vector<float> one (512, 0.5f);
            juce::AudioBuffer<float> out (orbit::numChannelsForOrder (ord), 512);
            for (int k = 0; k < 4; ++k) e.process (one.data(), out, 512);
            for (int c = 0; c < out.getNumChannels(); ++c) std::printf ("  ch%d %.3f\n", c, out.getSample (c, 511) / 0.5f);
        }
        return 0;
    }
    if (cmd == "layouts"  || cmd == "all") cmdLayouts (fm);
    if (cmd == "rotation" || cmd == "all") cmdRotation (fm);
    if (cmd == "detect"   || cmd == "all") cmdDetect (fm);
    if (cmd == "cpu") cmdCpu (fm);
    if (cmd == "timing"   || cmd == "all") cmdTiming (fm);
    if (cmd == "foa"      || cmd == "all") cmdFoa (fm);

    std::printf (failures == 0 ? "\nALL PASSED\n" : "\n%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
