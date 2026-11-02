#include "PluginProcessor.h"
#include <cmath>
#include "PluginEditor.h"   // <-- add this
//==============================================================================
// Utility
float NewProjectAudioProcessor::emaCoeff (float tauSeconds, double sampleRate)
{
    if (tauSeconds <= 0.0f) return 1.0f;
    return 1.0f - std::exp (-1.0 / (tauSeconds * sampleRate));
}

//==============================================================================
// Constructor / destructor
NewProjectAudioProcessor::NewProjectAudioProcessor()
: AudioProcessor (BusesProperties()
    .withInput  ("Main In",  juce::AudioChannelSet::ambisonic (1), true)
    .withOutput ("Main Out", juce::AudioChannelSet::ambisonic (1), true)
    .withInput  ("Sidechain", juce::AudioChannelSet::ambisonic (1), true))
{
    using juce::ParameterID;
    using juce::NormalisableRange;

    addParameter (threshold = new juce::AudioParameterFloat(
        ParameterID{"thresh", 1}, "Threshold", NormalisableRange<float>(0.0f, 1.0f), 0.90f));   // 0.9

    addParameter (ratio = new juce::AudioParameterFloat(
        ParameterID{"ratio", 1}, "Ratio", NormalisableRange<float>(1.0f, 20.0f), 2.0f));       // 2

    addParameter (depth = new juce::AudioParameterFloat(
        ParameterID{"depth", 1}, "Depth", NormalisableRange<float>(0.0f, 1.0f), 1.0f));        // 1.0

    addParameter (gainAtkMs = new juce::AudioParameterFloat(
        ParameterID{"gAtk", 1}, "Gain Atk (ms)", NormalisableRange<float>(0.5f, 200.0f), 10.0f)); // 10 ms

    addParameter (gainRelMs = new juce::AudioParameterFloat(
        ParameterID{"gRel", 1}, "Gain Rel (ms)", NormalisableRange<float>(1.0f, 500.0f), 80.0f)); // 80 ms

    addParameter (angAtkMs = new juce::AudioParameterFloat(
        ParameterID{"aAtk", 1}, "Angle Atk (ms)", NormalisableRange<float>(1.0f, 500.0f), 40.0f)); // 40 ms

    addParameter (angRelMs = new juce::AudioParameterFloat(
        ParameterID{"aRel", 1}, "Angle Rel (ms)", NormalisableRange<float>(5.0f, 1500.0f), 350.0f)); // 350 ms

    addParameter (maxAzDeg = new juce::AudioParameterFloat(
        ParameterID{"maxAz", 1}, "Max Az (deg)", NormalisableRange<float>(0.0f, 180.0f), 180.0f)); // 180°

    addParameter (maxElDeg = new juce::AudioParameterFloat(
        ParameterID{"maxEl", 1}, "Max El (deg)", NormalisableRange<float>(0.0f, 90.0f), 90.0f));  // 90°

    addParameter (pushMode = new juce::AudioParameterBool(
        ParameterID{"push", 1}, "Push (away)", true));  // leave as-is unless you want default OFF

    addParameter (numPoints = new juce::AudioParameterInt(
        ParameterID{"pts", 1}, "Virtual Points", 8, 128, 64));  // 64 virtual speakers
        
    addParameter (driveDb = new juce::AudioParameterFloat(
    juce::ParameterID{"drive", 1}, "Drive (dB)",
    juce::NormalisableRange<float>(-12.0f, 24.0f),  // range
    0.0f));                                         // default


}

NewProjectAudioProcessor::~NewProjectAudioProcessor() = default;

//==============================================================================
// Identity / editor
const juce::String NewProjectAudioProcessor::getName() const { return "DynamicSpatialSidechainFOA"; }

bool NewProjectAudioProcessor::acceptsMidi() const   { return false; }
bool NewProjectAudioProcessor::producesMidi() const  { return false; }
bool NewProjectAudioProcessor::isMidiEffect() const  { return false; }
double NewProjectAudioProcessor::getTailLengthSeconds() const { return 0.0; }

juce::AudioProcessorEditor* NewProjectAudioProcessor::createEditor()
{
    return new NewProjectAudioProcessorEditor (*this);
}

bool NewProjectAudioProcessor::hasEditor() const { return true; }

// Programs (unused)
int NewProjectAudioProcessor::getNumPrograms()                    { return 1; }
int NewProjectAudioProcessor::getCurrentProgram()                 { return 0; }
void NewProjectAudioProcessor::setCurrentProgram (int)            {}
const juce::String NewProjectAudioProcessor::getProgramName (int) { return {}; }
void NewProjectAudioProcessor::changeProgramName (int, const juce::String&) {}

//==============================================================================
// Lifecycle
void NewProjectAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    sr = sampleRate;
    rmsCoeff = emaCoeff (rmsTauSec, sr);
    updateVirtualLayout();
    resetInternalState();
}

void NewProjectAudioProcessor::releaseResources() {}

#ifndef JucePlugin_PreferredChannelConfigurations
bool NewProjectAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto foa = juce::AudioChannelSet::ambisonic (1);

    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();
    const auto scIn    = layouts.getChannelSet (true, 1); // input bus 1 == sidechain

    if (mainIn != foa || mainOut != foa || scIn != foa)
        return false;

    return true;
}
#endif

void NewProjectAudioProcessor::getDebugState (DebugState& out) const
{
    out.eRaw    = dbg_eRaw.load();
    out.scale   = dbg_scale.load();
    out.azDeg   = juce::radiansToDegrees (dbg_az.load());
    out.elDeg   = juce::radiansToDegrees (dbg_el.load());
    out.sideMag = dbg_sideMag.load();
    out.mainMag = dbg_mainMag.load();
}
// ===== PluginProcessor.cpp =====
namespace
{
    static std::unique_ptr<juce::XmlElement> makeStateXml (const NewProjectAudioProcessor& p)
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
        t.setProperty ("thresh", getF ("thresh", 0.90f), nullptr);
        t.setProperty ("ratio",  getF ("ratio",  2.0f),  nullptr);
        t.setProperty ("depth",  getF ("depth",  1.0f),  nullptr);
        t.setProperty ("gAtk",   getF ("gAtk",   10.0f), nullptr);
        t.setProperty ("gRel",   getF ("gRel",   80.0f), nullptr);
        t.setProperty ("aAtk",   getF ("aAtk",   40.0f), nullptr);
        t.setProperty ("aRel",   getF ("aRel",  350.0f), nullptr);
        t.setProperty ("maxAz",  getF ("maxAz", 180.0f), nullptr);
        t.setProperty ("maxEl",  getF ("maxEl",  90.0f), nullptr);
        t.setProperty ("push",   getB ("push",   true),  nullptr);
        t.setProperty ("pts",    getI ("pts",    64),    nullptr);
        t.setProperty ("drive",  getF ("drive", 0.0f), nullptr);

        return t.createXml();
    }

    static void applyStateTree (NewProjectAudioProcessor& p, const juce::ValueTree& t)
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

        setF("thresh"); setF("ratio"); setF("depth");
        setF("gAtk");   setF("gRel");  setF("aAtk"); setF("aRel");
        setF("maxAz");  setF("maxEl"); setB("push"); setF ("drive");

        // If "pts" changes, processBlock will notice and call updateVirtualLayout().
        setI("pts");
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
void NewProjectAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    if (lastNumPoints != numPoints->get()) { updateVirtualLayout(); lastNumPoints = numPoints->get(); }

    juce::ScopedNoDenormals noDenormals;
    midi.clear();

    auto mainIn  = getBusBuffer (buffer, true,  0); // main input (FOA)
    auto sideIn  = getBusBuffer (buffer, true,  1); // sidechain input (FOA)
    auto mainOut = getBusBuffer (buffer, false, 0); // main output (FOA)

    const int numSamples = buffer.getNumSamples();
    if (mainIn.getNumChannels() != 4 || mainOut.getNumChannels() != 4 || sideIn.getNumChannels() != 4)
    {
        mainOut.makeCopyOf (mainIn, true);
        return;
    }

    //mainOut.clear();

    // --- Params (values) ---
    const float gAtk = juce::jmax (1e-6f, gainAtkMs->get() / 1000.0f);
    const float gRel = juce::jmax (1e-6f, gainRelMs->get() / 1000.0f);
    const float aAtk = juce::jmax (1e-6f, angAtkMs ->get() / 1000.0f);
    const float aRel = juce::jmax (1e-6f, angRelMs ->get() / 1000.0f);

    const float gAtkA = emaCoeff (gAtk, sr), gRelA = emaCoeff (gRel, sr);
    const float aAtkA = emaCoeff (aAtk, sr), aRelA = emaCoeff (aRel, sr);

    const float maxAz = juce::degreesToRadians (maxAzDeg->get());
    const float maxEl = juce::degreesToRadians (maxElDeg->get());

    const float depthVal = juce::jlimit (0.0f, 1.0f, depth->get());
    const float thresh   = threshold->get();
    const float ratioVal = ratio->get();
    const bool  push     = pushMode->get();

    constexpr float sqrtHalf = 0.70710678f;
    auto wrapPi = [] (float a) { return std::atan2 (std::sin(a), std::cos(a)); };
    
    float blockEraw=0, blockScale=0, blockSideMag=0, blockMainMag=0;

    // --- Per-sample ---
        for (int n = 0; n < numSamples; ++n)
    {
        // ---- Read AmbiX from the host (order: W, Y, Z, X) ----
        const float Mw = mainIn.getReadPointer(0)[n]; // W
        const float My = mainIn.getReadPointer(1)[n]; // Y = L/R
        const float Mz = mainIn.getReadPointer(2)[n]; // Z = Up/Down
        const float Mx = mainIn.getReadPointer(3)[n]; // X = Front/Back

        const float Sw = sideIn.getReadPointer(0)[n];
        const float Sy = sideIn.getReadPointer(1)[n];
        const float Sz = sideIn.getReadPointer(2)[n];
        const float Sx = sideIn.getReadPointer(3)[n];

        // ---- Map AmbiX -> internal axes used by our math ----
        // internal: X = left/right, Y = front/back, Z = up/down
        const float Xm = My;  // AmbiX Y -> internal X
        const float Ym = Mx;  // AmbiX X -> internal Y
        const float Zm = Mz;

        const float Xs = Sy;  // AmbiX Y -> internal X
        const float Ys = Sx;  // AmbiX X -> internal Y
        const float Zs = Sz;

        // ---- Decode to virtual points & EMA RMS (unchanged) ----
        float sumRmsSide = 1e-12f, sumRmsMain = 1e-12f;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const auto& v = points[i];
            const float si = (Sw * sqrtHalf) + (Xs * v.x) + (Ys * v.y) + (Zs * v.z);
            const float mi = (Mw * sqrtHalf) + (Xm * v.x) + (Ym * v.y) + (Zm * v.z);

            rmsSide[i] = rmsSide[i] + rmsCoeff * (si*si - rmsSide[i]);
            rmsMain[i] = rmsMain[i] + rmsCoeff * (mi*mi - rmsMain[i]);

            const float rSide = std::sqrt (juce::jmax (rmsSide[i], 0.0f));
            const float rMain = std::sqrt (juce::jmax (rmsMain[i], 0.0f));
            tmpRmsSide[i] = rSide;  tmpRmsMain[i] = rMain;
            sumRmsSide += rSide;    sumRmsMain += rMain;
        }

        // ---- Energy vectors ----
        Vec3 Vside{0,0,0}, Vmain{0,0,0};
        for (size_t i = 0; i < points.size(); ++i)
        {
            Vside = Vside + points[i].scaled (tmpRmsSide[i] / sumRmsSide);
            Vmain = Vmain + points[i].scaled (tmpRmsMain[i] / sumRmsMain);
        }
        auto norm = [] (const Vec3& v){ const float m = v.norm(); return (m > 1e-12f) ? v.scaled(1.0f/m) : Vec3{0,0,0}; };
        const Vec3 Vshat = norm (Vside);
        const Vec3 Vmhat = norm (Vmain);
        const float sideMag = Vside.norm();
        const float mainMag = Vmain.norm();
        
        // ---- Envelope → scale (relative, level-independent) ----
        const float driveLin = juce::Decibels::decibelsToGain (driveDb->get());

        float Erel = sumRmsSide / (sumRmsMain + 1e-12f); // side vs main
        Erel *= driveLin;                                // DRIVE

        const float E01  = Erel / (Erel + 1.0f);        // squash to 0..1

        const float comp = (E01 <= thresh) ? E01
                                   : (thresh + (E01 - thresh) / juce::jmax (1.0f, ratioVal));

        // Attack/Release smoothing
        if (comp > gainEnv) gainEnv += gAtkA * (comp - gainEnv);
        else                gainEnv += gRelA * (comp - gainEnv);

        // Final scale (0..1)
        const float scale01 = juce::jlimit (0.0f, 1.0f, depthVal * gainEnv);

        // publish debug snapshot for HUD
        blockSideMag = sideMag;
        blockMainMag = mainMag;
        blockEraw    = E01;
        blockScale   = scale01;


        // ---- Relative steering: rotate MAIN toward/away from SIDE ----
        // If pushing, target the opposite of the sidechain direction.
        const Vec3 target = push ? Vec3{ -Vshat.x, -Vshat.y, -Vshat.z } : Vshat;

        // az/el in our internal axes (X=L/R, Y=F/B, Z=U/D), az measured clockwise
        auto azFrom = [&wrapPi](const Vec3& v){ return wrapPi (std::atan2 (-v.x, v.y)); };
        auto elFrom = [&wrapPi](const Vec3& v){ return wrapPi (std::atan2 ( v.z, std::sqrt (v.x*v.x + v.y*v.y))); };

        const float azT = azFrom (target);
        const float elT = elFrom (target);
        const float azM = azFrom (Vmhat);
        const float elM = elFrom (Vmhat);

        // shortest signed deltas from MAIN to TARGET
        float dAz = wrapPi (azT - azM);
        float dEl = wrapPi (elT - elM);

        // apply envelope/depth and clamp to maxima
        float az = juce::jlimit (-maxAz, maxAz, dAz * scale01);
        float el = juce::jlimit (-maxEl, maxEl, dEl * scale01);

        // ---- Smooth & rotate (unchanged) ----
        if (az > azSmoothed) azSmoothed += aAtkA * (az - azSmoothed); else azSmoothed += aRelA * (az - azSmoothed);
        if (el > elSmoothed) elSmoothed += aAtkA * (el - elSmoothed); else elSmoothed += aRelA * (el - elSmoothed);

        const float cy = std::cos (azSmoothed), sy = std::sin (azSmoothed);
        const float cp = std::cos (elSmoothed), sp = std::sin (elSmoothed);
        const float x1 =  cy * Xm - sy * Ym;
        const float y1 =  sy * Xm + cy * Ym;
        const float z1 =  Zm;
        const float x2 =  x1;
        const float y2 =  cp * y1 - sp * z1;
        const float z2 =  sp * y1 + cp * z1;

        // ---- Write back in AmbiX order (W, Y, Z, X) ----
        mainOut.getWritePointer(0)[n] = Mw; // W
        mainOut.getWritePointer(1)[n] = x2; // Y  (internal X = L/R)
        mainOut.getWritePointer(2)[n] = z2; // Z
        mainOut.getWritePointer(3)[n] = y2; // X  (internal Y = F/B)
    }
    
    dbg_eRaw.store   (blockEraw);
    dbg_scale.store  (blockScale);
    dbg_sideMag.store(blockSideMag);
    dbg_mainMag.store(blockMainMag);
    dbg_az.store     (azSmoothed);
    dbg_el.store     (elSmoothed);


}

//==============================================================================
// State
juce::RangedAudioParameter* NewProjectAudioProcessor::findParam (const juce::String& id) const
{
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (paramIdToString (rp->getParameterID()) == id)
                return rp;
    return nullptr;
}



void NewProjectAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = makeStateXml (*this))
        copyXmlToBinary (*xml, destData);
}

void NewProjectAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = juce::AudioProcessor::getXmlFromBinary (data, sizeInBytes))
        if (auto t = juce::ValueTree::fromXml (*xml); t.isValid())
            applyStateTree (*this, t);
}


void NewProjectAudioProcessor::savePresetToFile (const juce::File& file)
{
    if (auto xml = makeStateXml (*this))
        file.replaceWithText (xml->toString());
}

void NewProjectAudioProcessor::loadPresetFromFile (const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse (file))
        if (auto t = juce::ValueTree::fromXml (*xml); t.isValid())
            applyStateTree (*this, t);
}

//==============================================================================
// Factory
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NewProjectAudioProcessor();
}

void NewProjectAudioProcessor::resetInternalState()
{
    gainEnv     = 0.0f;
    azSmoothed  = 0.0f;
    elSmoothed  = 0.0f;

    rmsSide.assign    (points.size(), 0.0f);
    rmsMain.assign    (points.size(), 0.0f);
    tmpRmsSide.assign (points.size(), 0.0f);
    tmpRmsMain.assign (points.size(), 0.0f);
}

void NewProjectAudioProcessor::updateVirtualLayout()
{
    const int N = juce::jlimit (8, 128, numPoints->get());

    points.clear();
    points.reserve ((size_t) N);

    if (N <= 8)
    {
        const float el = juce::degreesToRadians (35.0f);
        const float azVals[4] = {
            juce::degreesToRadians (-135.0f),
            juce::degreesToRadians ( -45.0f),
            juce::degreesToRadians (  45.0f),
            juce::degreesToRadians ( 135.0f)
        };

        for (int s = 0; s < 2; ++s)
        {
            const float e  = (s == 0 ?  el : -el);
            const float ce = std::cos (e);
            const float se = std::sin (e);
            for (float az : azVals)
            {
                const float x = ce * std::sin (az);
                const float y = ce * std::cos (az);
                const float z = se;
                points.emplace_back (x, y, z);
            }
        }
    }
    else
    {
        const float golden = (1.0f + std::sqrt (5.0f)) * 0.5f;
        for (int i = 0; i < N; ++i)
        {
            const float t   = (i + 0.5f) / (float) N;
            const float z   = 1.0f - 2.0f * t;
            const float r   = std::sqrt (juce::jmax (0.0f, 1.0f - z*z));
            const float phi = 2.0f * juce::MathConstants<float>::pi * (float) i / golden;
            const float x   = r * std::sin (phi);
            const float y   = r * std::cos (phi);
            points.emplace_back (x, y, z);
        }
    }

    // keep RMS buffers in sync with the new layout
    rmsSide.assign    (points.size(), 0.0f);
    rmsMain.assign    (points.size(), 0.0f);
    tmpRmsSide.assign (points.size(), 0.0f);
    tmpRmsMain.assign (points.size(), 0.0f);
}

