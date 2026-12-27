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
#include "OrbitTiming.h"
class OrbitAudioProcessor : public juce::AudioProcessor,
                            private juce::Timer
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
        orbit::Timings timing;              // timing in use (the sliders, or Auto's scaled values)
        bool  autoTiming = false;           // Auto is on and has a reference to scale from
    };
    void getVizState (VizState& out) const;

    // ---- Learn (message thread) -------------------------------------------------------
    // Learn listens to the material, then sets the four timing sliders from what it
    // heard and keeps it as Auto's reference. See OrbitTiming.h.
    void startLearn();
    void stopLearn();                                  // result applied shortly after (timer)
    void cancelLearn();                                // stop without changing anything
    bool isLearning() const        { return learnActive.load(); }
    int  learnHitsSoFar() const    { return learnHitsLive.load(); }
    juce::String getTimingStatus() const;              // one line for the editor

    static constexpr int    kLearnHits    = 8;         // Learn finishes by itself after this many hits
    static constexpr double kLearnSeconds = 10.0;      // ... or after this much audio, whichever comes first

    // Auto's reference (saved with the session)
    orbit::EnvelopeStats getTimingReference() const;
    void setTimingReference (const orbit::EnvelopeStats& s, bool valid);
    bool hasTimingReference() const { return refValid.load(); }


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
    juce::AudioParameterFloat* angAtkMs   = nullptr;  // ms
    juce::AudioParameterFloat* angRelMs   = nullptr;  // ms
    juce::AudioParameterFloat* maxAzDeg   = nullptr;  // deg
    juce::AudioParameterFloat* maxElDeg   = nullptr;  // deg
    juce::AudioParameterBool*  pushMode   = nullptr;  // push vs pull
    juce::AudioParameterInt*   numPoints  = nullptr;  // 8..128
    juce::AudioParameterChoice* detectMode = nullptr; // 0 = Average, 1 = Loudest
    juce::AudioParameterBool*  autoTime   = nullptr;  // Auto timing on/off


    // Analysis/rotation state
    double sr = 48000.0;
    float  rmsTauSec = 0.020f;  // ~20 ms energy window
    float  rmsCoeff  = 0.0f;

    float  gainEnv = 0.0f;      // smoothed steering amount 0..1 (before depth)
    float  heldAmount = 0.0f;   // steering amount with Hold applied
    float  holdMinSince = 0.0f; // lowest amount since the hold started (to spot a new hit)
    int    holdCounter = 0;     // samples of hold left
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

    // ---- Timing analysis (Learn / Auto) ----
    void timerCallback() override;                          // applies a finished Learn
    orbit::TimingAnalyzer timingAn;                         // audio thread only
    orbit::Timings autoTimings;                             // Auto's smoothed values (audio thread)
    bool   autoWasOn = false;
    std::atomic<int>   learnCmd { 0 };                      // 1 = start, 2 = stop, 3 = cancel (UI -> audio)
    std::atomic<bool>  learnActive { false }, learnResultReady { false };
    std::atomic<int>   learnHitsLive { 0 };
    std::atomic<double> learnAudioSeconds { 0.0 };          // audio heard since Learn started
    double learnSamples = 0.0;                              // audio thread
    std::atomic<float> learnedRise { 0 }, learnedDecay { 0 }, learnedGap { 0 }, learnedSustain { 0.5f };
    std::atomic<int>   learnedHits { 0 };
    std::atomic<bool>  refValid { false };                  // Auto's reference (UI writes, audio reads)
    std::atomic<float> refRise { 0 }, refDecay { 0 }, refGap { 0 }, refSustain { 0.5f };
    std::atomic<int>   refHits { 0 };
    std::atomic<float> viz_gAtk { 10 }, viz_gRel { 80 }, viz_aAtk { 40 }, viz_aRel { 350 }, viz_hold { 0 };
    std::atomic<bool>  viz_auto { false };
    double learnStartedMs = 0.0;                            // message thread
    juce::String learnMessage;                              // message thread
    void configureDetectors (int mainOrder, int sideOrder); // rebuild beams for these orders

    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrbitAudioProcessor)
};
