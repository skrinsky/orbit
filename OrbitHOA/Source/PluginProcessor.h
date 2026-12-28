/*
  ==============================================================================

    Orbit: FOA sidechain spatial rotator (MVP).

  ==============================================================================
*/
#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>

#include "OrbitMath.h"
#include "OrbitDetect.h"
class OrbitAudioProcessor : public juce::AudioProcessor
{
public:
    using Vec3 = orbit::Vec3;

    //==============================================================================
    OrbitAudioProcessor();
    ~OrbitAudioProcessor() override;

    // AudioProcessor overrides
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Optional helpers for file presets:
    // in OrbitAudioProcessor (public:)
    juce::RangedAudioParameter* findParam (const juce::String& id) const;
    void savePresetToFile (const juce::File& file);
    void loadPresetFromFile (const juce::File& file);

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    // Editor
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    // Identity
    const juce::String getName() const override;

    // MIDI & tail
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    // Programs (unused)
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    // Snapshot for the editor's sphere visualizer (published once per block).
    // Directions are unit vectors in internal axes: x = left, y = front, z = up.
    struct VizState
    {
        Vec3  side, mainIn, mainOut, target;
        float sideMag = 0, mainMag = 0;   // energy-vector lengths (0 = diffuse/silent)
        float scale = 0;                  // steering amount 0..1
        float sideLevelDb = -100;         // sidechain level (omni, ~20 ms RMS)
        float threshDb = -30;             // current threshold, for the meter
        float rangeDb = 12;               // current range, for the meter
        bool  push = true;
        int   mainOrder = 1, sideOrder = 1; // ambisonic orders of the current layout (0 = unsupported)
        float angRelMsInUse = 350, holdMsInUse = 0;   // after Tempo Sync
        double bpm = 120; int tsNum = 4, tsDen = 4;   // host tempo (or the fallback)
        bool  tempoFromHost = false;
    };
    void getVizState (VizState& out) const;

    // ---- Tempo Sync ------------------------------------------------------------
    // Note values for Angle Rel and Hold. Bars follow the time signature.
    static juce::StringArray noteNames();               // "1/16" ... "4 bars"
    static double noteBeats (int index, int tsNum, int tsDen);   // in quarter-note beats
    bool showMoreTiming = false;                         // editor: "More timing" expanded


private:
    // Internal helpers
    void updateVirtualLayout();     // rebuild virtual speaker set
    void resetInternalState();      // reset envelopes & RMS
    static float emaCoeff (float tauSeconds, double sampleRate);
    // Visualizer snapshot (lock-free; a torn read just means one slightly-off frame)
    struct AtomicVec3 { std::atomic<float> x{0}, y{0}, z{0};
                        void store (const Vec3& v) { x.store (v.x); y.store (v.y); z.store (v.z); }
                        Vec3 load() const { return { x.load(), y.load(), z.load() }; } };
    AtomicVec3 viz_side, viz_mainIn, viz_mainOut, viz_target;
    std::atomic<float> viz_sideMag{0}, viz_mainMag{0}, viz_scale{0}, viz_sideDb{-100}, viz_threshDb{-30}, viz_rangeDb{12};
    std::atomic<bool>  viz_push{true};
    std::atomic<int>   viz_mainOrder{1}, viz_sideOrder{1};
    int lastNumPoints = 0;
    // Parameters (raw pointers are fine for MVP; APVTS later)
    juce::AudioParameterFloat* threshDb   = nullptr;  // sidechain level where steering starts (dB)
    juce::AudioParameterFloat* rangeDb    = nullptr;  // dB above threshold to reach full steering
    juce::AudioParameterFloat* depth      = nullptr;  // 0..1
    juce::AudioParameterFloat* gainAtkMs  = nullptr;  // ms
    juce::AudioParameterFloat* gainRelMs  = nullptr;  // ms
    juce::AudioParameterFloat* holdMs     = nullptr;  // ms: steering stays at its peak this long
    juce::AudioParameterBool*  tempoSync  = nullptr;  // Angle Rel / Hold as note values
    juce::AudioParameterChoice* aRelNote  = nullptr;  // synced Angle Rel
    juce::AudioParameterChoice* holdNote  = nullptr;  // synced Hold ("Off" + note values)
    juce::AudioParameterFloat* angAtkMs   = nullptr;  // ms
    juce::AudioParameterFloat* angRelMs   = nullptr;  // ms
    juce::AudioParameterFloat* maxAzDeg   = nullptr;  // deg
    juce::AudioParameterFloat* maxElDeg   = nullptr;  // deg
    juce::AudioParameterBool*  pushMode   = nullptr;  // push vs pull
    juce::AudioParameterInt*   numPoints  = nullptr;  // 8..128
    juce::AudioParameterChoice* detectMode = nullptr; // 0 = Average, 1 = Loudest


    // Analysis/rotation state
    double sr = 48000.0;
    float  rmsTauSec = 0.020f;  // ~20 ms energy window
    float  rmsCoeff  = 0.0f;

    float  gainEnv = 0.0f;      // smoothed steering amount 0..1 (before depth)
    float  heldAmount = 0.0f;   // steering amount with Hold applied
    float  holdMinSince = 0.0f; // lowest amount since the hold started (to spot a new hit)
    int    holdCounter = 0;     // samples of hold left
    std::atomic<float> viz_aRelInUse { 350 }, viz_holdInUse { 0 };
    std::atomic<double> viz_bpm { 120 };
    std::atomic<int>   viz_tsNum { 4 }, viz_tsDen { 4 };
    std::atomic<bool>  viz_tempoFromHost { false };
    float  sideMsW = 0.0f;      // sidechain W (omni) mean square, ~20 ms
    Vec3   steerSmoothed;       // smoothed steering rotation vector (axis * angle, radians)

    // HOA rotation (main scene of order 2+): matrices at the last update and the next,
    // blended per sample. rotPrev always holds the rotation for rotPrevSteer.
    orbit::SHRotation rotPrev, rotNext, rotBlend;
    Vec3   rotPrevSteer;
    std::array<Vec3, orbit::kRotationBlock> steerTraj{};   // steering per sample in a sub-block

    // Fixed-capacity storage so changing "pts" or the order never allocates on the audio thread.
    static constexpr int kMaxPoints = orbit::kMaxPoints;    // must match the "pts" parameter max
    int numActivePoints = 0;
    std::array<Vec3, kMaxPoints> points{};                  // virtual point unit vectors
    orbit::SceneDetector detSide, detMain;                  // per-scene beams, RMS, Loudest lock
    void configureDetectors (int mainOrder, int sideOrder); // rebuild beams for these orders

    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrbitAudioProcessor)
};
