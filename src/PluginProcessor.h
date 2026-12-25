#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <vector>

#include "Heavy_OpenGlitch.h"
#include "Glitch2Engine.h"
#include "LfoEngine.h"
#include "Regions.h"

class OpenGlitchAudioProcessor : public juce::AudioProcessor,
                                 private juce::AudioProcessorValueTreeState::Listener,
                                 private juce::AsyncUpdater
{
public:
    OpenGlitchAudioProcessor();
    ~OpenGlitchAudioProcessor() override { cancelPendingUpdate(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    // What the LFOs can move, indexed by lfo::Target: the submenu it's in, its
    // name, and the parameter behind it. Every knob with a range belongs here.
    struct LfoTarget { juce::String menu, name, param; };
    static const std::vector<LfoTarget>& lfoTargets();

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    // Exposed for the editor: parameter tree and the sequencer position last
    // reported by the Heavy context (-1 before playback). In Loop mode that is
    // the step within the pattern; in Song mode the absolute song 16th.
    juce::AudioProcessorValueTreeState apvts;
    int getCurrentStep() const noexcept { return playheadStep.load (std::memory_order_relaxed); }
    float getDisplayBpm() const noexcept { return displayBpm.load (std::memory_order_relaxed); }

    // Diagnostics for the UI status line: what the processor believes the
    // host is telling it. Invaluable for debugging hosting issues remotely.
    enum TransportMode { transportUnknown = -1, standaloneClock = 0, hostedStopped = 1, hostedPlaying = 2 };
    int getTransportMode() const noexcept { return diagTransport.load (std::memory_order_relaxed); }
    juce::uint32 getTickCount() const noexcept { return diagTickCount.load (std::memory_order_relaxed); }
    // 0..1+: how much the engine is changing the audio (rms of out-in vs in).
    float getWetActivity() const noexcept { return diagWet.load (std::memory_order_relaxed); }

    // Per-block output peak history for the LCD waveform (tearing is harmless).
    float getOutputPeak (int index) const noexcept { return outputPeaks[(size_t) index & 255]; }
    int getOutputPeakIndex() const noexcept { return outputPeakIndex.load (std::memory_order_relaxed); }

    // Only the Stretcher (9) comes in two versions for A/B comparison,
    // picked by their "fxN_engine" parameter: the Pd one, or the Glitch 2 one
    // (the default; see Glitch2Engine.h). Switching while the effect plays
    // restarts it. The first eight only have the C++ version.
    static constexpr int firstWithTwoVersions = 9;
    bool usesGlitch2 (int effect) const noexcept
    {
        if (effect < firstWithTwoVersions)
            return effect >= 1;
        return effect <= 9 && engineRaw[effect - 1]->load (std::memory_order_relaxed) < 0.5f;
    }

    // Sequencer modes. Loop repeats the pattern (up to 4 bars); Song plays the
    // whole song, where every placed effect sounds exactly once, at its own
    // spot. The mode is the automatable "seq_mode" parameter.
    static constexpr int maxLoopSteps = 64;                   // 4 bars of 4/4 in 16ths
    static constexpr int songCells = 1024 * 16;               // the song's 16ths: ~34 min at 120 BPM
    static constexpr int tieValue = glitch::tieValue;
    static constexpr std::int32_t loopTickLimit = maxLoopSteps * glitch::ticksPerSixteenth;
    static constexpr std::int32_t songTickLimit = songCells * glitch::ticksPerSixteenth;
    bool isSongMode() const noexcept { return modeRaw->load (std::memory_order_relaxed) >= 0.5f; }

    // The arrangement: regions (an effect from a start to an end, in ticks;
    // see Regions.h). The song holds one list; Loop mode plays the active
    // pattern bank's list. The plugin owns them: these lists are the master
    // copies, the audio thread plays snapshots of them, and they go into the
    // saved state only when the host asks for it. Call from the message
    // thread (any thread is safe, but edits from two at once race each other).
    glitch::RegionList getSongRegions() const;
    void setSongRegions (glitch::RegionList regions);
    glitch::RegionList getLoopRegions() const; // the active pattern
    void setLoopRegions (glitch::RegionList regions);
    // Bumped by every change to either list (edits, DICE, CLEAR, pattern
    // switches, session loads), so the editor knows when to re-read.
    int getRegionsVersion() const noexcept { return regionsVersion.load (std::memory_order_relaxed); }

    // Undo history for region edits (the UNDO / REDO buttons). Each step is
    // the timeline it changed (the song or one pattern bank) and that list as
    // it was before. Every edit through setSongRegions / setLoopRegions and
    // every pattern copy is one step, except inside a gesture: a drag opens
    // one with beginUndoGesture and closes it with endUndoGesture, and
    // becomes a single step. Knobs, swing and lengths are parameters and stay
    // with the host's undo. Loading a state clears the history. Message
    // thread only; each step and each undo/redo also tells the host the
    // session changed, so it asks to save.
    static constexpr int maxUndoSteps = 50;
    void beginUndoGesture();
    void endUndoGesture();
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();

    // The same arrangement seen as 16th cells (0 dry, 1..9 trigger, 10 Tie),
    // which is how the timeline edits it for now. Song cells are absolute
    // song 16ths; loop cells are the active pattern's 64 steps.
    int getSongCell (int cell) const;
    std::vector<int> getSongCells() const; // all songCells of them
    void writeSongCells (int firstCell, const std::vector<int>& values);
    void clearSongBars (int firstBar, int numBars);
    // The dice buttons in Song mode; fill leaves no dry gaps in the bars.
    void randomizeSongBars (int firstBar, int numBars, bool fill = false);
    std::vector<int> getLoopCells() const;              // maxLoopSteps of them
    void setLoopCells (const std::vector<int>& cells);

    // The longest region an effect can play at the current tempo and
    // settings, in ticks (0 = no limit). See glitch::maxRegionMs.
    std::int32_t getMaxRegionTicks (int effect) const noexcept;
    // The session's meter: the host's time signature when it reports one,
    // otherwise the manual one (saved with the session). See glitch::Meter.
    glitch::Meter getMeter() const noexcept;
    bool isMeterFromHost() const noexcept { return hostMeter.load (std::memory_order_relaxed) != 0; }
    glitch::Meter getManualMeter() const noexcept { return glitch::unpackMeter (manualMeter.load (std::memory_order_relaxed)); }
    void setManualMeter (glitch::Meter m) noexcept;
    int getSixteenthsPerBar() const noexcept { return getMeter().sixteenthsPerBar(); }
    // The most bars the song holds in the current meter (songCells 16ths of them).
    int getMaxSongBars() const noexcept { return songCells / getSixteenthsPerBar(); }

    // Song length in bars: the timeline's scroll range. Hosts don't report the
    // length of a project, so it is a setting that grows as playback passes it.
    int getSongBars() const noexcept { return juce::jmin (songBars.load (std::memory_order_relaxed), getMaxSongBars()); }
    void setSongBars (int bars) noexcept { songBars.store (juce::jlimit (1, songCells, bars), std::memory_order_relaxed); }

    // Editor and timeline view settings, saved with the session. Plain
    // values, so the editor can read them every frame without locking.
    int getTimelineZoom() const noexcept { return timelineZoom.load (std::memory_order_relaxed); } // 1, 2 or 4 bars
    void setTimelineZoom (int bars) noexcept { timelineZoom.store (bars >= 4 ? 4 : bars >= 2 ? 2 : 1, std::memory_order_relaxed); }
    bool getTimelineFollow() const noexcept { return timelineFollow.load (std::memory_order_relaxed); }
    void setTimelineFollow (bool shouldFollow) noexcept { timelineFollow.store (shouldFollow, std::memory_order_relaxed); }
    int getTimelineScroll() const noexcept { return timelineScroll.load (std::memory_order_relaxed); } // first bar on screen
    void setTimelineScroll (int bar) noexcept { timelineScroll.store (juce::jlimit (0, songCells - 1, bar), std::memory_order_relaxed); }
    glitch::Snap getTimelineSnap() const noexcept { return (glitch::Snap) timelineSnap.load (std::memory_order_relaxed); }
    void setTimelineSnap (glitch::Snap snap) noexcept { timelineSnap.store (juce::jlimit (0, glitch::numSnaps - 1, (int) snap), std::memory_order_relaxed); }
    double getEditorScale() const noexcept { return editorScale.load (std::memory_order_relaxed); }
    void setEditorScale (double scale) noexcept { editorScale.store (juce::jlimit (0.5, 2.5, scale), std::memory_order_relaxed); }

    // Waveform for the timeline: peak level into and out of the engine, 16
    // bins per 16th. The loop scope is binned across the pattern (Loop mode),
    // the song scope across the whole song (Song mode). Each pass overwrites
    // the bins it crosses, so the trace behind the playhead is fresh and
    // ahead of it is the previous pass.
    static constexpr int scopeBinsPerStep = 16;
    static constexpr int loopScopeBins = maxLoopSteps * scopeBinsPerStep;
    static constexpr int songScopeBins = songCells * scopeBinsPerStep;
    float getLoopScope (int bin, bool output) const noexcept
    {
        const auto& a = output ? scopeOut : scopeIn;
        return a[(size_t) juce::jlimit (0, loopScopeBins - 1, bin)].load (std::memory_order_relaxed);
    }
    float getSongScope (int bin, bool output) const noexcept
    {
        if (bin < 0 || bin >= songScopeBins)
            return 0.0f;
        const auto& a = output ? songScopeOut : songScopeIn;
        return (float) a[(size_t) bin].load (std::memory_order_relaxed) * (1.0f / 255.0f);
    }
    // Continuous song position in 16ths at the last block start; -1 while the
    // transport is stopped (the standalone clock always runs).
    double getSongSixteenth() const noexcept { return songSixteenth.load (std::memory_order_relaxed); }

    // Pattern system: 16 banks of loop regions plus a length each. Edits go
    // straight into the active bank; the length parameter mirrors the active
    // bank's length; switching loads another bank.
    static constexpr int numPatterns = 16;
    int getActivePattern() const noexcept { return activeSlot; }
    void copyActivePatternTo (int slot); // message thread only (shift-click in the UI)
    void randomizeActivePattern (bool fill = false); // message thread only (the dice buttons)
    void randomizeFxKnobs();             // message thread only (the FX dice button)
    void shiftActivePattern (int direction); // message thread only (< > arrows)
    void loadTemplate (int templateIndex);   // message thread only (template buttons)

    // Live modulation state for the scope: phases/values of both LFOs and
    // the current position within the bar (0..1).
    float getLfoPhase (int lfoIndex) const noexcept { return lfoPhaseA[lfoIndex].load (std::memory_order_relaxed); }
    float getLfoValue (int lfoIndex) const noexcept { return lfoValueA[lfoIndex].load (std::memory_order_relaxed); }
    float getBarPhase() const noexcept { return diagBarPhase.load (std::memory_order_relaxed); }

    // Standalone loop player: a dropped WAV/FLAC replaces the live input so
    // the standalone demos itself without any routing setup. Disabled when a
    // real plugin host supplies the input.
    bool loopPlayerAvailable() const noexcept
    {
        return wrapperType == wrapperType_Standalone || wrapperType == wrapperType_Undefined;
    }
    juce::String loadLoopFile (const juce::File& file); // message thread; "" on success
    void setLoopPlaying (bool shouldPlay);
    bool isLoopPlaying() const noexcept { return loopPlaying.load (std::memory_order_relaxed); }
    bool hasLoopFile() const noexcept { return loopLoaded.load (std::memory_order_relaxed); }
    juce::String getLoopFileName() const { return loopFileName; } // message thread only

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Pattern storage
    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    void storePatternLength (int slot);
    void loadPattern (int slot);

    juce::AudioParameterChoice* patternParam = nullptr;
    std::atomic<float>* modeRaw = nullptr;

    // Saved state. Hosts may save or load from any thread, including while
    // the editor is changing things, so the region lists, the pattern banks,
    // and the save and load themselves are guarded by stateLock. The audio
    // thread never takes it: it reads the snapshots below.
    mutable juce::CriticalSection stateLock;
    juce::ValueTree songToTree() const;     // the song as a SONG node
    juce::ValueTree patternsToTree() const; // the banks as a PATTERNS node
    void loadArrangementFrom (juce::ValueTree& state); // SONG and PATTERNS; strips them from state
    void publishSong();                     // under stateLock
    void publishLoop();                     // under stateLock
    glitch::RegionList songRegions;                                    // guarded by stateLock
    std::array<glitch::RegionList, numPatterns> patternRegions;        // guarded by stateLock
    std::array<int, numPatterns> patternLengths {};                    // guarded by stateLock

    // Undo history (guarded by stateLock). target: -1 the song, 0..15 a bank.
    struct UndoStep
    {
        int target = -1;
        glitch::RegionList regions;
    };
    std::deque<UndoStep> undoSteps, redoSteps;
    int gestureDepth = 0, gestureTarget = -1;
    glitch::RegionList gestureBefore;
    glitch::RegionList& regionsFor (int target);              // under stateLock
    bool recordStep (int target, glitch::RegionList before); // under stateLock; true if pushed
    void applyHistory (bool isUndo);
    void notifyHostOfEdit();                                  // outside stateLock

    // Snapshots for the audio thread: written (under stateLock) on every
    // change, acquired once per block.
    using SongSnapshot = glitch::RegionSnapshot<songCells>;
    using LoopSnapshot = glitch::RegionSnapshot<maxLoopSteps * 4>;
    glitch::TripleBuffer<SongSnapshot> songBuffer;
    glitch::TripleBuffer<LoopSnapshot> loopBuffer;
    std::atomic<int> regionsVersion { 0 };
    std::atomic<int> songBars { 32 }, timelineZoom { 1 }, timelineScroll { 0 }, timelineSnap { 0 };
    std::atomic<int> hostMeter { 0 };                                // packed; 0 = the host reports none
    std::atomic<int> manualMeter { glitch::packMeter (glitch::Meter {}) };
    std::atomic<bool> timelineFollow { true };
    std::atomic<double> editorScale { 1.0 };
    juce::RangedAudioParameter* lengthParam = nullptr;
    std::atomic<float>* lengthRaw = nullptr;
    std::atomic<float>* swingRaw = nullptr;
    std::atomic<float>* stretchSpeedRaw = nullptr;
    int activeSlot = 0;
    bool loadingPattern = false;
    std::atomic<bool> patternEdited { false }, patternSelected { false };
    std::atomic<int> pendingMidiPattern { -1 };
    static void heavySendHook (HeavyContextInterface* context, const char* sendName,
                               hv_uint32_t sendHash, const HvMessage* msg);

    // The Glitch 2 engine and its parameters.
    enum G2Param { tapeDown, tapeUp, tapeMode, modFreq, modDepth, modOsc, modFm, modAttack, modRelease, modSpread,
                   retrigStart, retrigEnd, retrigGlide, retrigDecay, retrigPitch, retrigLink,
                   shufSize, shufRange, shufReverse,
                   revLength, revBounce, lofiFreq, lofiBits, lofiType, lofiFm, lofiAttack, lofiRelease,
                   gateStep, gateSmooth, gateDuty, delayTime, delayFeedback,
                   strSpeed, strGrain, strSmooth, strJitter, strGm, strAttack, strRelease, numG2Params };
    static const char* const g2Ids[numG2Params];
    void updateG2Settings();
    std::int32_t regionLimit (int effect, double bpm) const noexcept;
    glitch2::Engine g2;
    glitch2::Settings g2Settings;             // rebuilt every block
    std::atomic<float>* engineRaw[9] = {}; // null for effects with one version
    std::atomic<float>* g2Raw[numG2Params] = {};
    int activeEffect = 0;       // audio thread: the last effect triggered
    bool activeIsG2 = false;    // and which version it started in
    float chaosNow = 0.0f;      // chaos with its LFO; rolled here, not in Pd
    juce::Random chaosRng;
    int lastSeed = -1;

    void pushChangedParameters();
    void pushTransport (int numSamples);
    void sendTick (int stepIndex, double delayMs);
    void resetScheduler() noexcept;

    struct HeavyContextDeleter
    {
        void operator() (HeavyContextInterface* ctx) const noexcept
        {
            // Not hv_delete: the context is hv_malloc'd (aligned when SIMD is
            // on) + placement-new'd, but hv_delete plain-deletes it — on the
            // Windows CRT that free/_aligned_malloc mismatch corrupts the heap.
            if (ctx != nullptr)
                hv_OpenGlitch_free (ctx);
        }
    };

    std::unique_ptr<HeavyContextInterface, HeavyContextDeleter> heavy;

    // One entry per DAW-facing parameter: the APVTS atomic it mirrors and the
    // Heavy receiver hash it feeds. Values are pushed from the audio thread.
    struct ParamLink
    {
        hv_uint32_t hash;
        std::atomic<float>* value;
        float lastSent;
        int modTarget = lfo::off; // lfo::Target this receiver can be modulated by
    };
    std::vector<ParamLink> paramLinks;

    // LFO engine (audio thread only). Contributions are rebuilt every block
    // and folded into the values pushed to Heavy.
    void updateLfos (int numSamples);
    lfo::State lfoStates[2];
    juce::Random lfoRng;
    float modContrib[lfo::numTargets] = {};
    juce::NormalisableRange<float> modRange[lfo::numTargets]; // of the knobs behind the targets
    float modulate (int target, float value) const noexcept;
    float outputKnob (int effect, lfo::Output knob) const noexcept; // with its LFOs
    float postKnob (int effect, int k) const noexcept               // the same for the Pd strip: mode, then the knobs
    {
        return k == 0 ? postRaw[effect - 1][0]->load (std::memory_order_relaxed) : outputKnob (effect, (lfo::Output) (k - 1));
    }
    std::atomic<float>* lfoRaw[2][4] = {}; // [lfo][shape, rate, depth, target]
    std::atomic<float>* modSyncRaw = nullptr;

    // Per-effect output stage (shared glitch_post receivers): the firing
    // effect's stored settings are dispatched with each trigger, and live
    // knob tweaks of the sounding effect stream immediately.
    void pushPostParameters();
    std::atomic<float>* postRaw[9][5] = {}; // [effect][mode, freq, pan, mix, gain]
    hv_uint32_t postHash[5] = {};
    int activePostEffect = 0; // audio thread; 0 = dry/neutral
    float lastSentPost[5] = {};
    std::atomic<float>* seedRaw = nullptr;
    int dicePressCount = 0;

    // Filter sweep envelopes: shape+amount per effect and for the master
    // filter, evaluated against the phase within the current step/span.
    std::atomic<float>* sweepRaw[9][2] = {};  // [effect][shape, amount]
    std::atomic<float>* masterSweepRaw[2] = {};
    std::atomic<float>* masterVolumeRaw = nullptr;
    double sweepSpanStart = 0.0;  // song 16th where the sounding span began
    double sweepSpanLength = 1.0; // its length in 16ths
    double currentSixteenth = 0.0; // continuous 16th position, set per block
    float postSweepFactor = 1.0f, masterSweepFactor = 1.0f;
    float lastAppliedVolume = 1.0f;

    juce::AudioParameterBool* bypassParam = nullptr;

    // Loop player plumbing: the message thread stages a decoded file under
    // loopLock, the audio thread adopts it with a try-lock swap — so buffers
    // are always freed on the message thread, never mid-callback.
    struct LoopSample
    {
        juce::AudioBuffer<float> audio; // always stereo (mono sources duplicated)
        double sampleRate = 44100.0;
    };
    void renderLoopInput (juce::AudioBuffer<float>& buffer, int numSamples);
    juce::CriticalSection loopLock;
    std::shared_ptr<LoopSample> loopStaged;  // guarded by loopLock
    bool loopSwapPending = false;            // guarded by loopLock
    std::shared_ptr<LoopSample> loopCurrent; // audio thread only
    double loopPosition = 0.0;               // audio thread, in source samples
    std::atomic<bool> loopPlaying { false };
    std::atomic<bool> loopLoaded { false };
    std::atomic<bool> loopRestart { false };
    juce::String loopFileName; // message thread only

    // Heavy's SIMD loads/stores require 16/32-byte aligned channel buffers.
    // Host buffers (and juce::AudioBuffer channels) don't guarantee that, so
    // audio is bounced through this explicitly aligned scratch block.
    void ensureScratch (int numSamples);
    juce::HeapBlock<float> scratchAllocation;
    float* scratch[6] = {}; // inL, inR, outL, outR, and the Glitch 2 engine's L, R
    int scratchCapacity = 0;

    // Transport state. hostSyncActive: -1 unknown, 0 = JUCE-driven (always).
    int hostSyncActive = -1;
    double standalonePpq = 0.0; // virtual timeline when no host provides one
    double lastSentBpm = 0.0;
    bool wasPlaying = false;
    bool lastSongMode = false;
    // What the scheduler has sent: the last 16th grid line, and the last
    // boundary of any kind as a song position in ticks.
    long long lastFiredGrid = std::numeric_limits<long long>::min();
    long long lastFiredPos = std::numeric_limits<long long>::min();

    std::atomic<int> playheadStep { -1 };
    std::atomic<float> displayBpm { 120.0f };
    std::atomic<int> diagTransport { transportUnknown };
    std::atomic<juce::uint32> diagTickCount { 0 };
    std::atomic<float> diagWet { 0.0f };
    std::atomic<float> diagBarPhase { 0.0f };
    std::atomic<float> lfoPhaseA[2] { 0.0f, 0.0f };
    std::atomic<float> lfoValueA[2] { 0.0f, 0.0f };
    float outputPeaks[256] = {};
    std::atomic<int> outputPeakIndex { 0 };

    // Timeline waveform capture (audio thread writes, editor reads).
    void captureScope (const float* inL, const float* inR, const float* outL,
                       const float* outR, int numSamples);
    void flushScopeBin();
    std::array<std::atomic<float>, loopScopeBins> scopeIn, scopeOut;
    std::unique_ptr<std::atomic<std::uint8_t>[]> songScopeIn, songScopeOut;
    bool blockSongMode = false;
    int scopeTarget = -1;               // 0 loop scope, 1 song scope
    std::atomic<double> songSixteenth { -1.0 };
    bool blockRunning = false;          // transport running this block
    double blockSixteenth = 0.0;        // 16th position at the block start
    double sixteenthsPerSample = 0.0;
    int scopeBin = -1;                  // bin currently being accumulated
    float scopeAccIn = 0.0f, scopeAccOut = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OpenGlitchAudioProcessor)
};
