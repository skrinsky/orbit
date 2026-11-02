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
        ParameterID{"pts", 1}, "Virtual Points", 8, kMaxPoints, 64));  // 64 virtual speakers
        
    addParameter (driveDb = new juce::AudioParameterFloat(
    juce::ParameterID{"drive", 1}, "Drive (dB)",
    juce::NormalisableRange<float>(-12.0f, 24.0f),  // range
    0.0f));                                         // default


}

OrbitAudioProcessor::~OrbitAudioProcessor() = default;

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
}

void OrbitAudioProcessor::releaseResources() {}

#ifndef JucePlugin_PreferredChannelConfigurations
bool OrbitAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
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

void OrbitAudioProcessor::getVizState (VizState& out) const
{
    out.side    = viz_side.load();
    out.mainIn  = viz_mainIn.load();
    out.mainOut = viz_mainOut.load();
    out.target  = viz_target.load();
    out.sideMag = viz_sideMag.load();
    out.mainMag = viz_mainMag.load();
    out.scale   = viz_scale.load();
    out.push    = viz_push.load();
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
void OrbitAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    if (lastNumPoints != numPoints->get())
        updateVirtualLayout();   // allocation-free: rewrites fixed-size arrays in place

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
    const float driveLin = juce::Decibels::decibelsToGain (driveDb->get());
    const int   numPts   = numActivePoints;

    constexpr float sqrtHalf = 0.70710678f;
    auto wrapPi = [] (float a) { return std::atan2 (std::sin(a), std::cos(a)); };
    
    float blockScale = 0, blockSideMag = 0, blockMainMag = 0;
    Vec3  blockSide, blockMainIn, blockMainOut, blockTarget;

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
        for (int i = 0; i < numPts; ++i)
        {
            const auto& v = points[(size_t) i];
            const float si = (Sw * sqrtHalf) + (Xs * v.x) + (Ys * v.y) + (Zs * v.z);
            const float mi = (Mw * sqrtHalf) + (Xm * v.x) + (Ym * v.y) + (Zm * v.z);

            rmsSide[(size_t) i] = rmsSide[(size_t) i] + rmsCoeff * (si*si - rmsSide[(size_t) i]);
            rmsMain[(size_t) i] = rmsMain[(size_t) i] + rmsCoeff * (mi*mi - rmsMain[(size_t) i]);

            const float rSide = std::sqrt (juce::jmax (rmsSide[(size_t) i], 0.0f));
            const float rMain = std::sqrt (juce::jmax (rmsMain[(size_t) i], 0.0f));
            tmpRmsSide[(size_t) i] = rSide;  tmpRmsMain[(size_t) i] = rMain;
            sumRmsSide += rSide;    sumRmsMain += rMain;
        }

        // ---- Energy vectors ----
        Vec3 Vside{0,0,0}, Vmain{0,0,0};
        for (int i = 0; i < numPts; ++i)
        {
            Vside = Vside + points[(size_t) i].scaled (tmpRmsSide[(size_t) i] / sumRmsSide);
            Vmain = Vmain + points[(size_t) i].scaled (tmpRmsMain[(size_t) i] / sumRmsMain);
        }
        auto norm = [] (const Vec3& v){ const float m = v.norm(); return (m > 1e-12f) ? v.scaled(1.0f/m) : Vec3{0,0,0}; };
        const Vec3 Vshat = norm (Vside);
        const Vec3 Vmhat = norm (Vmain);
        const float sideMag = Vside.norm();
        const float mainMag = Vmain.norm();
        
        // ---- Envelope → scale (relative, level-independent) ----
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

        // ---- Smooth ----
        if (az > azSmoothed) azSmoothed += aAtkA * (az - azSmoothed); else azSmoothed += aRelA * (az - azSmoothed);
        if (el > elSmoothed) elSmoothed += aAtkA * (el - elSmoothed); else elSmoothed += aRelA * (el - elSmoothed);

        // ---- Track the main scene's horizontal direction (reference frame for tilt) ----
        // Smoothed so the tilt axis doesn't jitter; held when the main scene has no
        // clear horizontal direction (diffuse or straight up/down).
        {
            const float h = std::sqrt (Vmhat.x * Vmhat.x + Vmhat.y * Vmhat.y);
            if (h > 1e-3f)
            {
                mainFrameX += aAtkA * (Vmhat.x / h - mainFrameX);
                mainFrameY += aAtkA * (Vmhat.y / h - mainFrameY);
                const float fn = std::sqrt (mainFrameX * mainFrameX + mainFrameY * mainFrameY);
                if (fn > 1e-6f) { mainFrameX /= fn; mainFrameY /= fn; }
                else            { mainFrameX = 0.0f; mainFrameY = 1.0f; }
            }
        }

        // ---- Rotate: R = Yaw(frame + az) * Tilt(el) * Yaw(-frame) ----
        // Yawing the main direction to the front first means the elevation tilt is
        // correct at any azimuth (a plain tilt about the L/R axis is only right for
        // frontal sources: it inverts behind and does nothing at the sides).
        // With el == 0 this reduces exactly to Yaw(az).
        const float sF = -mainFrameX, cF = mainFrameY;             // sin/cos(frame az)
        const float cy = std::cos (azSmoothed), sy = std::sin (azSmoothed);
        const float cp = std::cos (elSmoothed), sp = std::sin (elSmoothed);
        const float sFA = sF * cy + cF * sy, cFA = cF * cy - sF * sy; // sin/cos(frame + az)

        auto rotate = [&] (float X, float Y, float Z) -> Vec3
        {
            const float x1 =  cF * X + sF * Y;    // yaw by -frame
            const float y1 = -sF * X + cF * Y;
            const float y2 =  cp * y1 - sp * Z;   // tilt
            const float z2 =  sp * y1 + cp * Z;
            return { cFA * x1 - sFA * y2,         // yaw by frame + az
                     sFA * x1 + cFA * y2,
                     z2 };
        };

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

    viz_side.store    (blockSide);
    viz_mainIn.store  (blockMainIn);
    viz_mainOut.store (blockMainOut);
    viz_target.store  (blockTarget);
    viz_sideMag.store (blockSideMag);
    viz_mainMag.store (blockMainMag);
    viz_scale.store   (blockScale);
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
    azSmoothed  = 0.0f;
    elSmoothed  = 0.0f;
    mainFrameX  = 0.0f;
    mainFrameY  = 1.0f;

    rmsSide.fill (0.0f);
    rmsMain.fill (0.0f);
    tmpRmsSide.fill (0.0f);
    tmpRmsMain.fill (0.0f);
}

// Real-time safe: no allocation, called from processBlock when "pts" changes.
void OrbitAudioProcessor::updateVirtualLayout()
{
    const int requested = numPoints->get();
    const int N = juce::jlimit (8, kMaxPoints, requested);

    if (N <= 8)
    {
        const float el = juce::degreesToRadians (35.0f);
        const float azVals[4] = {
            juce::degreesToRadians (-135.0f),
            juce::degreesToRadians ( -45.0f),
            juce::degreesToRadians (  45.0f),
            juce::degreesToRadians ( 135.0f)
        };

        size_t k = 0;
        for (int s = 0; s < 2; ++s)
        {
            const float e  = (s == 0 ?  el : -el);
            const float ce = std::cos (e);
            const float se = std::sin (e);
            for (float az : azVals)
                points[k++] = { ce * std::sin (az), ce * std::cos (az), se };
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
            points[(size_t) i] = { r * std::sin (phi), r * std::cos (phi), z };
        }
    }

    numActivePoints = N;
    lastNumPoints   = requested;

    // the old per-point energies refer to the old layout
    rmsSide.fill (0.0f);
    rmsMain.fill (0.0f);
    tmpRmsSide.fill (0.0f);
    tmpRmsMain.fill (0.0f);
}
