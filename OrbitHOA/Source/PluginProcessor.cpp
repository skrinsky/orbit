#include "PluginProcessor.h"
#include <cmath>
#include "PluginEditor.h"
//==============================================================================
// Utility
float OrbitAudioProcessor::emaCoeff (float tauSeconds, double sampleRate)
{
    if (tauSeconds <= 0.0f) return 1.0f;
    return 1.0f - std::exp (-1.0 / (tauSeconds * sampleRate));
}

//==============================================================================
// Constructor / destructor
OrbitAudioProcessor::OrbitAudioProcessor()
: AudioProcessor (BusesProperties()
    .withInput  ("Main In",  juce::AudioChannelSet::ambisonic (1), true)
    .withOutput ("Main Out", juce::AudioChannelSet::ambisonic (1), true)
    .withInput  ("Sidechain", juce::AudioChannelSet::ambisonic (1), true))
{
    using juce::ParameterID;
    using juce::NormalisableRange;

    // New IDs (not "thresh"/"ratio") so old sessions don't load a 0..1 threshold into dB
    // Float parameter whose text (shown by the host: automation lanes, generic UI)
    // has a fixed number of decimals and a unit. step > 0 snaps values (e.g. whole ms).
    auto makeFloat = [] (const char* id, const char* name, float lo, float hi, float step, float def,
                         int decimals, const juce::String& unit)
    {
        return new juce::AudioParameterFloat (ParameterID { id, 1 }, name,
                                              NormalisableRange<float> (lo, hi, step), def,
                                              juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                                                  [decimals, unit] (float v, int) { return juce::String (v, decimals) + unit; }));
    };
    const juce::String deg = juce::String (juce::CharPointer_UTF8 (" \xc2\xb0"));

    // New IDs (not "thresh"/"ratio") so old sessions don't load a 0..1 threshold into dB
    addParameter (threshDb  = makeFloat ("threshDb", "Threshold (dB)", -60.0f,    0.0f, 0.0f,  -30.0f, 1, " dB"));
    addParameter (rangeDb   = makeFloat ("rangeDb",  "Range (dB)",       1.0f,   48.0f, 0.0f,   12.0f, 1, " dB"));
    addParameter (depth     = makeFloat ("depth",    "Depth",            0.0f,    1.0f, 0.0f,    1.0f, 2, ""));

    // Timing: whole milliseconds
    addParameter (gainAtkMs = makeFloat ("gAtk", "Gain Atk (ms)",        1.0f,  200.0f, 1.0f,   10.0f, 0, " ms"));
    addParameter (gainRelMs = makeFloat ("gRel", "Gain Rel (ms)",        1.0f,  500.0f, 1.0f,   80.0f, 0, " ms"));
    addParameter (holdMs    = makeFloat ("hold", "Hold (ms)",            0.0f, 2000.0f, 1.0f,    0.0f, 0, " ms"));
    addParameter (angAtkMs  = makeFloat ("aAtk", "Angle Atk (ms)",       1.0f,  500.0f, 1.0f,   40.0f, 0, " ms"));
    addParameter (angRelMs  = makeFloat ("aRel", "Angle Rel (ms)",       5.0f, 1500.0f, 1.0f,  350.0f, 0, " ms"));

    addParameter (maxAzDeg  = makeFloat ("maxAz", "Max Az (deg)",        0.0f,  180.0f, 0.0f,  180.0f, 1, deg));
    // Up to 180: shortest-path moves over/under the head can tilt past straight up
    addParameter (maxElDeg  = makeFloat ("maxEl", "Max El (deg)",        0.0f,  180.0f, 0.0f,  180.0f, 1, deg));

    addParameter (pushMode = new juce::AudioParameterBool(
        ParameterID{"push", 1}, "Push (away)", true));  // leave as-is unless you want default OFF

    addParameter (numPoints = new juce::AudioParameterInt(
        ParameterID{"pts", 1}, "Virtual Points", 8, kMaxPoints, 64));  // 64 virtual speakers

    addParameter (detectMode = new juce::AudioParameterChoice(
        ParameterID{"detect", 1}, "Detect", juce::StringArray { "Average", "Loudest" }, 0));

    addParameter (autoTime = new juce::AudioParameterBool(
        ParameterID{"autoTime", 1}, "Auto Envelope", false));

    startTimerHz (10);   // applies a finished Learn on the message thread
        


}

OrbitAudioProcessor::~OrbitAudioProcessor()
{
    stopTimer();
}

//==============================================================================
// Identity / editor
const juce::String OrbitAudioProcessor::getName() const { return JucePlugin_Name; }

bool OrbitAudioProcessor::acceptsMidi() const   { return false; }
bool OrbitAudioProcessor::producesMidi() const  { return false; }
bool OrbitAudioProcessor::isMidiEffect() const  { return false; }
double OrbitAudioProcessor::getTailLengthSeconds() const { return 0.0; }

juce::AudioProcessorEditor* OrbitAudioProcessor::createEditor()
{
    return new OrbitAudioProcessorEditor (*this);
}

bool OrbitAudioProcessor::hasEditor() const { return true; }

// Programs (unused)
int OrbitAudioProcessor::getNumPrograms()                    { return 1; }
int OrbitAudioProcessor::getCurrentProgram()                 { return 0; }
void OrbitAudioProcessor::setCurrentProgram (int)            {}
const juce::String OrbitAudioProcessor::getProgramName (int) { return {}; }
void OrbitAudioProcessor::changeProgramName (int, const juce::String&) {}

//==============================================================================
// Lifecycle
void OrbitAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    sr = sampleRate;
    rmsCoeff = emaCoeff (rmsTauSec, sr);
    updateVirtualLayout();
    resetInternalState();

    timingAn.prepare (sr);
    if (learnActive.load() && learnCmd.load() != 2)
        timingAn.startLearn();   // keep learning across a host re-prepare
}

void OrbitAudioProcessor::releaseResources() {}

// Ambisonic order for a channel count: (N+1)^2 channels, N = 1..kMaxOrder; else 0.
static int orderFromNumChannels (int numChannels)
{
    for (int n = 1; n <= orbit::kMaxOrder; ++n)
        if (orbit::numChannelsForOrder (n) == numChannels)
            return n;
    return 0;
}

// Order of a bus layout. Ambisonic sets of order 1..7 count, and so do discrete
// sets of 4, 9, ... 64 channels (some hosts offer those instead), read as AmbiX.
static int orderFromChannelSet (const juce::AudioChannelSet& set)
{
    const int amb = set.getAmbisonicOrder();
    if (amb >= 1 && amb <= orbit::kMaxOrder)
        return amb;
    if (set.isDiscreteLayout())
        return orderFromNumChannels (set.size());
    return 0;
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool OrbitAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto scIn    = layouts.getChannelSet (true, 1); // input bus 1 == sidechain

    // Main in and out: the same order, 1..7. Sidechain: any order 1..7, independently.
    return mainIn == mainOut
        && orderFromChannelSet (mainIn) > 0
        && orderFromChannelSet (scIn)   > 0;
}
#endif

void OrbitAudioProcessor::getVizState (VizState& out) const
{
    out.side    = viz_side.load();
    out.mainIn  = viz_mainIn.load();
    out.mainOut = viz_mainOut.load();
    out.target  = viz_target.load();
    out.sideMag = viz_sideMag.load();
    out.mainMag = viz_mainMag.load();
    out.scale   = viz_scale.load();
    out.sideLevelDb = viz_sideDb.load();
    out.threshDb    = viz_threshDb.load();
    out.rangeDb     = viz_rangeDb.load();
    out.push    = viz_push.load();
    out.mainOrder = viz_mainOrder.load();
    out.sideOrder = viz_sideOrder.load();
    out.timing     = { viz_gAtk.load(), viz_gRel.load(), viz_aAtk.load(), viz_aRel.load(), viz_hold.load() };
    out.autoTiming = viz_auto.load();
}

//==============================================================================
// Learn / Auto timing (message thread side)
void OrbitAudioProcessor::startLearn()
{
    if (! autoTime->get()) return;   // Learn belongs to Auto Envelope
    learnMessage = {};
    learnResultReady.store (false);
    learnHitsLive.store (0);
    learnAudioSeconds.store (0.0);
    learnActive.store (true);
    learnStartedMs = juce::Time::getMillisecondCounterHiRes();
    learnCmd.store (1);
}

void OrbitAudioProcessor::stopLearn()
{
    if (learnActive.load())
    {
        learnStartedMs = juce::Time::getMillisecondCounterHiRes();   // now: when the stop was asked for
        learnCmd.store (2);
    }
}

void OrbitAudioProcessor::cancelLearn()
{
    if (learnActive.load())
    {
        learnCmd.store (3);
        learnActive.store (false);
        learnResultReady.store (false);
        learnMessage = "Learn cancelled.";
    }
}

void OrbitAudioProcessor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();

    if (learnActive.load() && ! autoTime->get())   // Auto Envelope switched off while learning
        cancelLearn();

    if (learnActive.load())
    {
        const int cmd = learnCmd.load();
        // enough hits, or enough audio heard (counted in audio, so a Learn started
        // before pressing play still hears its 10 s); 60 s wall clock as a safety net
        if (cmd == 0 && (learnHitsLive.load() >= kLearnHits || learnAudioSeconds.load() >= kLearnSeconds
                         || now - learnStartedMs > 60000.0))
            stopLearn();
        else if ((cmd == 2 && now - learnStartedMs > 1000.0)      // stop never picked up
                 || (cmd == 1 && now - learnStartedMs > 60000.0)) // start never picked up
        {
            learnCmd.store (0);
            learnActive.store (false);
            learnMessage = "Learn heard nothing: no audio came through.";
        }
    }

    if (! learnResultReady.exchange (false))
        return;

    orbit::EnvelopeStats st;
    st.riseMs = learnedRise.load(); st.decayMs = learnedDecay.load(); st.gapMs = learnedGap.load();
    st.sustain = learnedSustain.load(); st.hits = learnedHits.load();

    if (! st.valid())
    {
        learnMessage = st.hits == 0 ? "Learn heard no hits above the threshold. Nothing changed."
                                    : "Learn heard only 1 hit. Nothing changed.";
        return;
    }

    const auto t = orbit::timingsFromStats (st);
    auto set = [] (juce::AudioParameterFloat* prm, float v)
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        prm->endChangeGesture();
    };
    set (gainAtkMs, t.gAtk);  set (gainRelMs, t.gRel);
    set (angAtkMs,  t.aAtk);  set (angRelMs,  t.aRel);
    set (holdMs,    t.hold);
    setTimingReference (st, true);
    learnMessage = "Learned from " + juce::String (st.hits) + " hits";
}

juce::String OrbitAudioProcessor::getTimingStatus() const
{
    if (learnActive.load())
        return learnCmd.load() == 2 ? juce::String ("Finishing...")
                                    : "Learning: " + juce::String (juce::jmin (learnHitsLive.load(), kLearnHits)) + " of "
                                      + juce::String (kLearnHits) + " hits (finishes by itself, or press Stop)";
    if (! autoTime->get())
        return "Off: the four timing sliders are used as set.";
    juce::String s = learnMessage;
    if (s.isNotEmpty()) s << (s.endsWithChar ('.') ? " " : ". ");
    s << (refValid.load() ? "Following the material." : "Listening for a reference (or press Learn)...");
    return s;
}

orbit::EnvelopeStats OrbitAudioProcessor::getTimingReference() const
{
    orbit::EnvelopeStats s;
    s.riseMs = refRise.load(); s.decayMs = refDecay.load(); s.gapMs = refGap.load();
    s.sustain = refSustain.load(); s.hits = refHits.load();
    return s;
}

void OrbitAudioProcessor::setTimingReference (const orbit::EnvelopeStats& s, bool valid)
{
    refRise.store (s.riseMs); refDecay.store (s.decayMs); refGap.store (s.gapMs);
    refSustain.store (s.sustain); refHits.store (s.hits);
    refValid.store (valid);
}
// ===== PluginProcessor.cpp =====
namespace
{
    static std::unique_ptr<juce::XmlElement> makeStateXml (const OrbitAudioProcessor& p)
    {
        auto getF = [&p](const char* id, float def) {
            if (auto* rp = p.findParam (id))
                if (auto* f = dynamic_cast<juce::AudioParameterFloat*>(rp)) return f->get();
            return def;
        };
        auto getB = [&p](const char* id, bool def) {
            if (auto* rp = p.findParam (id))
                if (auto* b = dynamic_cast<juce::AudioParameterBool*>(rp)) return (bool) *b;
            return def;
        };
        auto getI = [&p](const char* id, int def) {
            if (auto* rp = p.findParam (id))
                if (auto* i = dynamic_cast<juce::AudioParameterInt*>(rp)) return (int) i->get();
            return def;
        };

        juce::ValueTree t ("State");
        t.setProperty ("v", 1, nullptr);
        t.setProperty ("threshDb", getF ("threshDb", -30.0f), nullptr);
        t.setProperty ("rangeDb",  getF ("rangeDb",   12.0f), nullptr);
        t.setProperty ("depth",  getF ("depth",  1.0f),  nullptr);
        t.setProperty ("gAtk",   getF ("gAtk",   10.0f), nullptr);
        t.setProperty ("gRel",   getF ("gRel",   80.0f), nullptr);
        t.setProperty ("hold",   getF ("hold",    0.0f), nullptr);
        t.setProperty ("aAtk",   getF ("aAtk",   40.0f), nullptr);
        t.setProperty ("aRel",   getF ("aRel",  350.0f), nullptr);
        t.setProperty ("maxAz",  getF ("maxAz", 180.0f), nullptr);
        t.setProperty ("maxEl",  getF ("maxEl",  90.0f), nullptr);
        t.setProperty ("push",   getB ("push",   true),  nullptr);
        t.setProperty ("pts",    getI ("pts",    64),    nullptr);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p.findParam ("detect")))
            t.setProperty ("detect", c->getIndex(), nullptr);
        t.setProperty ("autoTime", getB ("autoTime", false), nullptr);

        // Auto timing's reference (what Learn heard)
        const auto ref = p.getTimingReference();
        t.setProperty ("refValid", p.hasTimingReference(), nullptr);
        t.setProperty ("refRise",  ref.riseMs,  nullptr);
        t.setProperty ("refDecay", ref.decayMs, nullptr);
        t.setProperty ("refGap",   ref.gapMs,   nullptr);
        t.setProperty ("refSustain", ref.sustain, nullptr);
        t.setProperty ("refHits",  ref.hits,    nullptr);

        return t.createXml();
    }

    static void applyStateTree (OrbitAudioProcessor& p, const juce::ValueTree& t)
    {
        auto setF = [&p,&t](const char* id) {
            if (! t.hasProperty (id)) return;
            if (auto* rp = p.findParam (id))
                if (auto* f = dynamic_cast<juce::AudioParameterFloat*>(rp))
                    f->setValueNotifyingHost (f->getNormalisableRange().convertTo0to1 ((float) t[id]));
        };
        auto setB = [&p,&t](const char* id) {
            if (! t.hasProperty (id)) return;
            if (auto* rp = p.findParam (id))
                if (auto* b = dynamic_cast<juce::AudioParameterBool*>(rp))
                    b->setValueNotifyingHost ((bool) t[id] ? 1.0f : 0.0f);
        };
        auto setI = [&p,&t](const char* id) {
            if (! t.hasProperty (id)) return;
            if (auto* rp = p.findParam (id))
                if (auto* i = dynamic_cast<juce::AudioParameterInt*>(rp))
                    i->setValueNotifyingHost (i->getNormalisableRange().convertTo0to1 ((int) t[id]));
        };

        setF("threshDb"); setF("rangeDb"); setF("depth");
        setF("gAtk");   setF("gRel");  setF("aAtk"); setF("aRel"); setF("hold");
        setF("maxAz");  setF("maxEl"); setB("push");

        // If "pts" changes, processBlock will notice and call updateVirtualLayout().
        setI("pts");

        setB ("autoTime");
        if (t.hasProperty ("refValid"))
        {
            orbit::EnvelopeStats ref;
            ref.riseMs = (float) t["refRise"]; ref.decayMs = (float) t["refDecay"]; ref.gapMs = (float) t["refGap"];
            ref.sustain = (float) t["refSustain"]; ref.hits = (int) t["refHits"];
            p.setTimingReference (ref, (bool) t["refValid"]);
        }

        if (t.hasProperty ("detect"))
            if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p.findParam ("detect")))
                c->setValueNotifyingHost (c->convertTo0to1 ((float) (int) t["detect"]));
    }
}

namespace {
    // Works whether getParameterID() returns juce::String (JUCE 6-ish)
    // or juce::ParameterID (JUCE 7/8).
    static inline juce::String paramIdToString (const juce::String& s) { return s; }
   #if JUCE_MAJOR_VERSION >= 7
    static inline juce::String paramIdToString (const juce::ParameterID& pid) { return pid.getParamID(); }
   #endif
}



//==============================================================================
// Core processing
void OrbitAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    if (lastNumPoints != numPoints->get())
        updateVirtualLayout();   // allocation-free: rewrites fixed-size arrays in place

    juce::ScopedNoDenormals noDenormals;
    midi.clear();

    auto mainIn  = getBusBuffer (buffer, true,  0); // main input (AmbiX, order 1..7)
    auto sideIn  = getBusBuffer (buffer, true,  1); // sidechain input (AmbiX, order 1..7)
    auto mainOut = getBusBuffer (buffer, false, 0); // main output (same order as main input)

    const int numSamples = buffer.getNumSamples();
    const int mainOrder  = orderFromNumChannels (mainIn.getNumChannels());
    const int sideOrder  = orderFromNumChannels (sideIn.getNumChannels());
    const int numMainCh  = mainIn.getNumChannels();
    viz_mainOrder.store (mainOrder);
    viz_sideOrder.store (sideOrder);

    if (mainOrder == 0 || sideOrder == 0 || mainOut.getNumChannels() != numMainCh)
    {
        mainOut.makeCopyOf (mainIn, true);
        return;
    }

    // HOA rotation: rotPrev must describe rotPrevSteer at this order
    if (mainOrder > 1 && rotPrev.order != mainOrder)
        rotPrev.set (orbit::Mat3::fromRotationVector (rotPrevSteer), mainOrder);

    //mainOut.clear();

    // --- Learn commands from the UI ---
    switch (learnCmd.exchange (0))
    {
        case 1: timingAn.startLearn(); learnSamples = 0.0; break;
        case 3: timingAn.stopLearn();  break;   // cancelled: nothing is published
        case 2:
        {
            timingAn.stopLearn();
            const auto st = timingAn.learned();
            learnedRise.store (st.riseMs); learnedDecay.store (st.decayMs); learnedGap.store (st.gapMs);
            learnedSustain.store (st.sustain); learnedHits.store (st.hits);
            learnActive.store (false);
            learnResultReady.store (true);   // the message thread applies it (timerCallback)
            break;
        }
        default: break;
    }

    // --- Timing: the sliders, or (Auto) the sliders scaled by how the material
    //     differs from the reference. With Auto off this is exactly the sliders. ---
    const orbit::Timings sliders { gainAtkMs->get(), gainRelMs->get(), angAtkMs->get(), angRelMs->get(), holdMs->get() };
    orbit::Timings use = sliders;
    bool autoActive = false;
    if (autoTime->get())
    {
        if (! autoWasOn) autoTimings = sliders;
        const auto now = timingAn.running();
        if (! refValid.load() && now.hits >= 4)
            setTimingReference (now, true);   // no Learn yet: the first few seconds become the reference
        if (refValid.load() && now.valid())
        {
            const auto target = orbit::autoScale (sliders, orbit::timingsFromStats (now),
                                                  orbit::timingsFromStats (getTimingReference()));
            const float k = 1.0f - std::exp (-(float) numSamples / (float) sr);   // ~1 s glide
            autoTimings.gAtk += k * (target.gAtk - autoTimings.gAtk);
            autoTimings.gRel += k * (target.gRel - autoTimings.gRel);
            autoTimings.aAtk += k * (target.aAtk - autoTimings.aAtk);
            autoTimings.aRel += k * (target.aRel - autoTimings.aRel);
            autoTimings.hold += k * (target.hold - autoTimings.hold);
            autoActive = true;
        }
        use = autoTimings;
    }
    autoWasOn = autoTime->get();
    viz_gAtk.store (use.gAtk); viz_gRel.store (use.gRel); viz_aAtk.store (use.aAtk); viz_aRel.store (use.aRel);
    viz_hold.store (use.hold);
    const int holdSamples = (int) std::lround (use.hold * 0.001 * sr);
    viz_auto.store (autoActive);

    // --- Params (values) ---
    const float gAtk = juce::jmax (1e-6f, use.gAtk / 1000.0f);
    const float gRel = juce::jmax (1e-6f, use.gRel / 1000.0f);
    const float aAtk = juce::jmax (1e-6f, use.aAtk / 1000.0f);
    const float aRel = juce::jmax (1e-6f, use.aRel / 1000.0f);

    const float gAtkA = emaCoeff (gAtk, sr), gRelA = emaCoeff (gRel, sr);
    const float aAtkA = emaCoeff (aAtk, sr), aRelA = emaCoeff (aRel, sr);

    const float maxAz = juce::degreesToRadians (maxAzDeg->get());
    const float maxEl = juce::degreesToRadians (maxElDeg->get());

    const float depthVal = juce::jlimit (0.0f, 1.0f, depth->get());
    const float thDb     = threshDb->get();
    const float rgDb     = juce::jmax (0.1f, rangeDb->get());
    const bool  push     = pushMode->get();
    const auto  mode     = detectMode->getIndex() == 1 ? orbit::SceneDetector::Mode::loudest
                                                       : orbit::SceneDetector::Mode::average;

    if (detMain.getOrder() != mainOrder || detSide.getOrder() != sideOrder)
        configureDetectors (mainOrder, sideOrder);   // allocation-free
    detMain.setMode (mode);
    detSide.setMode (mode);

    const int numSideCh = sideIn.getNumChannels();
    const float* const* sidePtrs = sideIn.getArrayOfReadPointers();
    const float* const* mainPtrs = mainIn.getArrayOfReadPointers();
    float sideX[orbit::kMaxChannels], mainX[orbit::kMaxChannels];

    float blockScale = 0, blockSideMag = 0, blockMainMag = 0, blockSideDb = -100;
    Vec3  blockSide, blockMainIn, blockMainOut, blockTarget;

    // Sub-blocks of kRotationBlock samples: the per-sample pass below does the
    // analysis and steering (and, for a 1st-order main scene, the rotation itself);
    // for a 2nd+ order main scene the rotation follows once the sub-block's steering
    // is known, so no lookahead or latency is needed.
    for (int s0 = 0; s0 < numSamples; s0 += orbit::kRotationBlock)
    {
    const int s1 = juce::jmin (numSamples, s0 + orbit::kRotationBlock);

    // --- Per-sample ---
        for (int n = s0; n < s1; ++n)
    {
        // ---- Read AmbiX from the host (order: W, Y, Z, X) ----
        const float Mw = mainIn.getReadPointer(0)[n]; // W
        const float My = mainIn.getReadPointer(1)[n]; // Y = L/R
        const float Mz = mainIn.getReadPointer(2)[n]; // Z = Up/Down
        const float Mx = mainIn.getReadPointer(3)[n]; // X = Front/Back

        const float Sw = sideIn.getReadPointer(0)[n];   // sidechain level uses its W
        timingAn.push (Sw, Mw, thDb);                   // Learn / Auto timing analysis

        // ---- Map AmbiX -> internal axes used by our math ----
        // internal: X = left/right, Y = front/back, Z = up/down
        const float Xm = My;  // AmbiX Y -> internal X
        const float Ym = Mx;  // AmbiX X -> internal Y
        const float Zm = Mz;


        // ---- Detection: decode each scene to the virtual points, per-point RMS ----
        // (Average: the FOA Orbit's 1st-order beams, at any order; Loudest at 2nd+
        // order: max-rE beams at the scene's full order; see OrbitDetect.h)
        for (int c = 0; c < numSideCh; ++c) sideX[c] = sidePtrs[c][n];
        for (int c = 0; c < numMainCh; ++c) mainX[c] = mainPtrs[c][n];
        detSide.push (sideX);
        detMain.push (mainX);

        const Vec3 Vshat = detSide.direction();
        const Vec3 Vmhat = detMain.direction();
        const float sideMag = detSide.energyVector().norm();
        const float mainMag = detMain.energyVector().norm();
        
        // ---- Envelope -> steering amount ----
        // Sidechain level: omni (W) RMS over ~20 ms, in dB. Its own level only,
        // independent of how loud the main scene is.
        sideMsW += rmsCoeff * (Sw * Sw - sideMsW);
        const float sideDb = juce::Decibels::gainToDecibels (std::sqrt (juce::jmax (sideMsW, 0.0f)), -100.0f);

        // Steering amount: 0 below the threshold, rising linearly to 1 at threshold + range
        const float amount = juce::jlimit (0.0f, 1.0f, (sideDb - thDb) / rgDb);

        // Hold: after the sidechain peaks, keep the steering at that peak for Hold ms
        // (while the sidechain decays), then let it release. A new hit (the amount
        // rising again clearly) restarts the hold. Hold 0 = exactly no hold.
        if (amount >= heldAmount || amount > holdMinSince + 0.25f)
        {
            heldAmount   = juce::jmax (heldAmount, amount);
            holdMinSince = amount;
            holdCounter  = holdSamples;
        }
        else if (holdCounter > 0)
        {
            --holdCounter;
            holdMinSince = juce::jmin (holdMinSince, amount);
        }
        if (holdCounter <= 0)
            heldAmount = amount;

        // Attack/Release smoothing
        if (heldAmount > gainEnv) gainEnv += gAtkA * (heldAmount - gainEnv);
        else                      gainEnv += gRelA * (heldAmount - gainEnv);

        // Final scale (0..1)
        const float scale01 = juce::jlimit (0.0f, 1.0f, depthVal * gainEnv);

        // publish debug snapshot for HUD
        blockSideMag = sideMag;
        blockMainMag = mainMag;
        blockScale   = scale01;
        blockSideDb  = sideDb;


        // ---- Relative steering: rotate MAIN toward/away from SIDE ----
        // If pushing, target the opposite of the sidechain direction.
        const Vec3 target = push ? -Vshat : Vshat;

        // Rotation (as axis * angle) that carries the main direction toward the
        // target. Shortest path for nearby targets, turning around for targets
        // behind; no azimuth/elevation maths, so straight up/down are not special.
        // See orbit::steerVector.
        Vec3 steer = orbit::steerVector (Vmhat, target, scale01, steerSmoothed);

        // Limits: the vertical component of the rotation is the turning part
        // (Max Az), the horizontal component is the tilting part (Max El).
        steer.z = juce::jlimit (-maxAz, maxAz, steer.z);
        {
            const float tilt = std::sqrt (steer.x * steer.x + steer.y * steer.y);
            if (tilt > maxEl) { steer.x *= maxEl / tilt; steer.y *= maxEl / tilt; }
        }

        // ---- Smooth: angle attack while the steering grows, release while it shrinks ----
        const float aCoeff = (steer.norm() > steerSmoothed.norm()) ? aAtkA : aRelA;
        steerSmoothed = steerSmoothed + (steer - steerSmoothed).scaled (aCoeff);
        steerTraj[(size_t) (n - s0)] = steerSmoothed;

        if (mainOrder > 1)
        {
            if (n == numSamples - 1)
            {
                blockSide    = Vshat;
                blockMainIn  = Vmhat;
                blockMainOut = orbit::Mat3::fromRotationVector (steerSmoothed).apply (Vmhat);
                blockTarget  = target;
            }
            continue;   // rotated below, per sub-block
        }

        // ---- Rotate (1st order: exactly as the FOA Orbit) ----
        const auto R = orbit::Mat3::fromRotationVector (steerSmoothed);
        auto rotate = [&R] (float X, float Y, float Z) { return R.apply (X, Y, Z); };

        const Vec3 o = rotate (Xm, Ym, Zm);

        // ---- Write back in AmbiX order (W, Y, Z, X) ----
        mainOut.getWritePointer(0)[n] = Mw;  // W
        mainOut.getWritePointer(1)[n] = o.x; // Y  (internal X = L/R)
        mainOut.getWritePointer(2)[n] = o.z; // Z
        mainOut.getWritePointer(3)[n] = o.y; // X  (internal Y = F/B)

        if (n == numSamples - 1)
        {
            blockSide    = Vshat;
            blockMainIn  = Vmhat;
            blockMainOut = rotate (Vmhat.x, Vmhat.y, Vmhat.z); // rotating the field rotates its energy vector
            blockTarget  = target;
        }
    }

    // ---- HOA rotation for this sub-block ----
    if (mainOrder > 1)
    {
        const int len  = s1 - s0;
        const int segs = juce::jmin (len, orbit::numRotationSegments (rotPrevSteer, steerTraj[(size_t) (len - 1)], mainOrder));
        float in[orbit::kMaxChannels], out[orbit::kMaxChannels];
        const float* const* inPtrs  = mainIn.getArrayOfReadPointers();
        float* const*       outPtrs = mainOut.getArrayOfWritePointers();

        int n0 = 0;
        for (int sg = 0; sg < segs; ++sg)
        {
            const int n1 = (len * (sg + 1)) / segs;
            const Vec3 segEnd = steerTraj[(size_t) (n1 - 1)];
            rotNext.set (orbit::Mat3::fromRotationVector (segEnd), mainOrder);

            const float invLen = 1.0f / (float) (n1 - n0);
            for (int k = n0; k < n1; ++k)
            {
                const int n = s0 + k;
                rotBlend.setBlend (rotPrev, rotNext, (float) (k - n0 + 1) * invLen);
                for (int c = 0; c < numMainCh; ++c) in[c] = inPtrs[c][n];   // read all before writing (in-place buffers)
                rotBlend.apply (in, out);
                for (int c = 0; c < numMainCh; ++c) outPtrs[c][n] = out[c];
            }

            std::swap (rotPrev, rotNext);
            rotPrevSteer = segEnd;
            n0 = n1;
        }
    }
    } // sub-blocks

    if (mainOrder == 1)
    {
        // Keep the HOA state current, so a later switch to HOA starts from here
        rotPrevSteer = steerSmoothed;
        rotPrev.order = 0;   // forces a rebuild at the new order
    }

    learnHitsLive.store (timingAn.learnHitCount());
    if (timingAn.isLearning())
    {
        learnSamples += numSamples;
        learnAudioSeconds.store (learnSamples / sr);
    }

    viz_side.store    (blockSide);
    viz_mainIn.store  (blockMainIn);
    viz_mainOut.store (blockMainOut);
    viz_target.store  (blockTarget);
    viz_sideMag.store (blockSideMag);
    viz_mainMag.store (blockMainMag);
    viz_scale.store   (blockScale);
    viz_sideDb.store  (blockSideDb);
    viz_threshDb.store (thDb);
    viz_rangeDb.store (rgDb);
    viz_push.store    (push);


}

//==============================================================================
// State
juce::RangedAudioParameter* OrbitAudioProcessor::findParam (const juce::String& id) const
{
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (paramIdToString (rp->getParameterID()) == id)
                return rp;
    return nullptr;
}



void OrbitAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = makeStateXml (*this))
        copyXmlToBinary (*xml, destData);
}

void OrbitAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = juce::AudioProcessor::getXmlFromBinary (data, sizeInBytes))
        if (auto t = juce::ValueTree::fromXml (*xml); t.isValid())
            applyStateTree (*this, t);
}


void OrbitAudioProcessor::savePresetToFile (const juce::File& file)
{
    if (auto xml = makeStateXml (*this))
        file.replaceWithText (xml->toString());
}

void OrbitAudioProcessor::loadPresetFromFile (const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse (file))
        if (auto t = juce::ValueTree::fromXml (*xml); t.isValid())
            applyStateTree (*this, t);
}

//==============================================================================
// Factory
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new OrbitAudioProcessor();
}

void OrbitAudioProcessor::resetInternalState()
{
    gainEnv     = 0.0f;
    heldAmount  = 0.0f;
    holdMinSince = 0.0f;
    holdCounter = 0;
    sideMsW     = 0.0f;
    steerSmoothed = {};
    rotPrevSteer  = {};
    rotPrev.set (orbit::Mat3 {}, 0);   // re-made at the right order on the next block

    detMain.setRmsCoeff (rmsCoeff);
    detSide.setRmsCoeff (rmsCoeff);
    detMain.reset();
    detSide.reset();
}

// Real-time safe: no allocation, called from processBlock when "pts" changes.
void OrbitAudioProcessor::updateVirtualLayout()
{
    const int requested = numPoints->get();
    numActivePoints = orbit::makeVirtualPoints (requested, points.data());
    lastNumPoints   = requested;

    // the old per-point energies refer to the old layout
    configureDetectors (detMain.getOrder(), detSide.getOrder());
}

// Real-time safe: rebuilds both scenes' beams in place (when "pts" or an order changes).
void OrbitAudioProcessor::configureDetectors (int mainOrder, int sideOrder)
{
    detMain.configure (points.data(), numActivePoints, mainOrder);
    detSide.configure (points.data(), numActivePoints, sideOrder);
    detMain.setRmsCoeff (rmsCoeff);
    detSide.setRmsCoeff (rmsCoeff);
}
