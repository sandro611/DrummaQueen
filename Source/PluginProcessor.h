#pragma once
#include <array>
#include <limits>
#include <juce_audio_processors/juce_audio_processors.h>
#include "ClipCapture.h"

class SequencerProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numTracks = 16;
    static constexpr int maxSteps  = 128;   // 8 bars of 16 steps

    struct Step { int vel = 0; int prob = 100; int ratchet = 1; };   // vel 0 = step is off

    SequencerProcessor();
    ~SequencerProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Drum Sequencer"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- pattern access (message thread writes, audio thread reads, per-step atomic) ----
    Step getStep (int track, int step) const;
    void setStep (int track, int step, const Step& s);
    void clearPattern();
    void copyBarToAll (int bar);
    void generatePattern (int style, int seed);

    int getBars() const;
    int getTotalSteps() const { return getBars() * 16; }

    // ---- MIDI export (drag and drop) ----
    bool exportPatternMidi (const juce::File& target) const;
    juce::File getTempExportFile() const;

    // ---- status for the editor ----
    int getPlayStep() const { return playStep.load(); }
    bool fxActive (int fx) const;            // 0 beat repeat, 1 stutter, 2 warp
    static const char* getTrackName (int t);

    juce::AudioProcessorValueTreeState apvts;
    ClipCapture capture { apvts };           // records what is actually played (probability + effects)

private:
    void processGenerated (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    static uint32_t pack (const Step& s);
    static Step unpack (uint32_t v);

    std::array<std::atomic<uint32_t>, (size_t) (numTracks * maxSteps)> cells;
    std::atomic<int> playStep { -1 };
    std::array<std::atomic<bool>, 3> midiFx;

    std::atomic<float> *pBars, *pRate, *pSwing, *pHumanize, *pChannel, *pBrSize, *pStutterDiv,
        *pStutterDecay, *pWarpMode, *pWarpAmount, *pLatch, *pSeed, *pGenVar, *pLiveProb, *pBake;
    std::array<std::atomic<float>*, 3> pFx {};
    std::array<std::atomic<float>*, (size_t) numTracks> pNote {}, pMute {}, pSolo {};

    // scheduled note events (ratchets and note-offs can fall into later blocks)
    struct Pending { double ppq; int note; int velocity; int channel; bool on; };
    static constexpr int queueSize = 1024;
    std::array<Pending, (size_t) queueSize> queue {};
    int queueCount = 0;

    int64_t brK0 = std::numeric_limits<int64_t>::min();   // step where beat repeat engaged
    double lastEndPpq = -1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SequencerProcessor)
};
