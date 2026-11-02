/*
  ==============================================================================

    Orbit: FOA sidechain spatial rotator (MVP).

  ==============================================================================
*/
#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
class OrbitAudioProcessor : public juce::AudioProcessor
{
public:
    // Make Vec3 visible to the .cpp (helpers use it)
    struct Vec3
    {
        float x{0.f}, y{0.f}, z{0.f};
        Vec3() = default;
        Vec3(float X, float Y, float Z) : x(X), y(Y), z(Z) {}
        float norm() const { return std::sqrt(x*x + y*y + z*z); }
        Vec3  scaled(float s) const { return {x*s, y*s, z*s}; }
        Vec3  operator+(const Vec3& o) const { return {x+o.x, y+o.y, z+o.z}; }
    };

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

    struct DebugState { float eRaw, scale, azDeg, elDeg, sideMag, mainMag; };
    void getDebugState (DebugState& out) const;


private:
    // Internal helpers
    void updateVirtualLayout();     // rebuild virtual speaker set
    void resetInternalState();      // reset envelopes & RMS
    static float emaCoeff (float tauSeconds, double sampleRate);
    std::atomic<float> dbg_eRaw{0}, dbg_scale{0}, dbg_az{0}, dbg_el{0}, dbg_sideMag{0}, dbg_mainMag{0};
    int lastNumPoints = 0;
    // Parameters (raw pointers are fine for MVP; APVTS later)
    juce::AudioParameterFloat* threshold  = nullptr;  // 0..1
    juce::AudioParameterFloat* ratio      = nullptr;  // 1..20
    juce::AudioParameterFloat* depth      = nullptr;  // 0..1
    juce::AudioParameterFloat* gainAtkMs  = nullptr;  // ms
    juce::AudioParameterFloat* gainRelMs  = nullptr;  // ms
    juce::AudioParameterFloat* angAtkMs   = nullptr;  // ms
    juce::AudioParameterFloat* angRelMs   = nullptr;  // ms
    juce::AudioParameterFloat* maxAzDeg   = nullptr;  // deg
    juce::AudioParameterFloat* maxElDeg   = nullptr;  // deg
    juce::AudioParameterBool*  pushMode   = nullptr;  // push vs pull
    juce::AudioParameterInt*   numPoints  = nullptr;  // 8..128
    juce::AudioParameterFloat* driveDb = nullptr; // -12..+24 dB


    // Analysis/rotation state
    double sr = 48000.0;
    float  rmsTauSec = 0.020f;  // ~20 ms energy window
    float  rmsCoeff  = 0.0f;

    float  gainEnv = 0.0f;      // sidechain energy envelope
    float  azSmoothed = 0.0f;   // radians
    float  elSmoothed = 0.0f;   // radians

    // Fixed-capacity storage so changing "pts" never allocates on the audio thread.
    static constexpr int kMaxPoints = 128;    // must match the "pts" parameter max
    int numActivePoints = 0;
    std::array<Vec3,  kMaxPoints> points{};                 // virtual speaker unit vectors
    std::array<float, kMaxPoints> rmsSide{}, rmsMain{};     // EMA of squared samples per point
    std::array<float, kMaxPoints> tmpRmsSide{}, tmpRmsMain{};// scratch RMS per sample

    // Smoothed horizontal direction of the main scene (internal X/Y), used as the
    // reference frame for elevation tilts.
    float mainFrameX = 0.0f, mainFrameY = 1.0f;

    //==============================================================================
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrbitAudioProcessor)
};
