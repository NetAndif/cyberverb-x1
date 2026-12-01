#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

class CyberverbX1AudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numAssignKnobs  = 8; // Rechte 8 Engine-Regler (Decay/Size/Damp/DlyFeed A & B)

    CyberverbX1AudioProcessor();
    ~CyberverbX1AudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

   #ifndef JucePlugin_PreferredChannelConfigurations
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
   #endif

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Engine Copy / Swap / Reset / Randomize
    void copySpaceParameters (int sourceSpace, int targetSpace);
    void swapSpaceParameters();
    void resetSpaceParameters (int space);
    void randomizeSpaceParameters (int space);

    // MIDI Learn & Soft-Takeover
    enum class MidiCCMode : int
    {
        Absolute = 0,
        RelativeTwosComp = 1,
        RelativeBinOffset = 2
    };

    void startMidiLearnForAssign (int assignIndex) noexcept
    {
        if (assignIndex >= 0 && assignIndex < numAssignKnobs)
            midiLearnTargetSlot.store (assignIndex, std::memory_order_release);
    }

    void cancelMidiLearn() noexcept { midiLearnTargetSlot.store (-1, std::memory_order_release); }
    int getMidiLearnTargetSlot() const noexcept { return midiLearnTargetSlot.load (std::memory_order_acquire); }

    int getAssignedMidiCC (int assignIndex) const noexcept
    {
        if (assignIndex >= 0 && assignIndex < numAssignKnobs)
            return assignKnobMidiCC[static_cast<size_t> (assignIndex)].load (std::memory_order_acquire);
        return -1;
    }

    int consumeLastLearnedAssignSlot() noexcept { return lastLearnedAssignSlot.exchange (-1, std::memory_order_acq_rel); }

    void setMidiPickupEnabled (bool enabled) noexcept
    {
        midiPickupEnabled.store (enabled, std::memory_order_release);
        if (enabled) resetAllPickupLocks();
    }

    bool isMidiPickupEnabled() const noexcept { return midiPickupEnabled.load (std::memory_order_acquire); }

    bool isAssignWaitingForPickup (int assignIndex) const noexcept
    {
        if (! isMidiPickupEnabled() || assignIndex < 0 || assignIndex >= numAssignKnobs) return false;
        if (getAssignMidiCCMode (assignIndex) != MidiCCMode::Absolute) return false;
        if (assignKnobMidiCC[static_cast<size_t> (assignIndex)].load (std::memory_order_acquire) < 0) return false;
        return ! assignPickupLocked[static_cast<size_t> (assignIndex)].load (std::memory_order_acquire);
    }

    void resetAllPickupLocks() noexcept
    {
        for (int k = 0; k < numAssignKnobs; ++k)
        {
            assignPickupLocked[static_cast<size_t> (k)].store (false, std::memory_order_release);
            lastMidiCCNorm[static_cast<size_t> (k)].store (-1.0f, std::memory_order_release);
        }
    }

    void clearMidiLearnForAssign (int assignIndex) noexcept
    {
        if (assignIndex >= 0 && assignIndex < numAssignKnobs)
        {
            const auto idx = static_cast<size_t> (assignIndex);
            assignKnobMidiCC[idx].store (-1, std::memory_order_release);
            assignPickupLocked[idx].store (false, std::memory_order_release);
            lastMidiCCNorm[idx].store (-1.0f, std::memory_order_release);
            assignKnobCCMode[idx].store (static_cast<int> (MidiCCMode::Absolute), std::memory_order_relaxed);
            if (midiLearnTargetSlot.load (std::memory_order_acquire) == assignIndex)
                midiLearnTargetSlot.store (-1, std::memory_order_release);
        }
    }

    void clearAllMidiMappings() noexcept
    {
        midiLearnTargetSlot.store (-1, std::memory_order_release);
        for (int k = 0; k < numAssignKnobs; ++k)
            clearMidiLearnForAssign (k);
    }

    void setAssignMidiCCMode (int assignIndex, MidiCCMode mode) noexcept
    {
        if (assignIndex >= 0 && assignIndex < numAssignKnobs)
        {
            const auto idx = static_cast<size_t> (assignIndex);
            assignKnobCCMode[idx].store (static_cast<int> (mode), std::memory_order_release);
            assignPickupLocked[idx].store (false, std::memory_order_release);
            lastMidiCCNorm[idx].store (-1.0f, std::memory_order_release);
        }
    }

    MidiCCMode getAssignMidiCCMode (int assignIndex) const noexcept
    {
        if (assignIndex >= 0 && assignIndex < numAssignKnobs)
            return static_cast<MidiCCMode> (assignKnobCCMode[static_cast<size_t> (assignIndex)].load (std::memory_order_acquire));
        return MidiCCMode::Absolute;
    }

    juce::File getMidiMapDirectory() const;
    bool saveMidiMappingToFile (const juce::File& file) const;
    bool loadMidiMappingFromFile (const juce::File& file);

    // Preset-Verwaltung
    struct PresetEntry
    {
        juce::String name;
        juce::String category;
        juce::String author;
        juce::String notes;
        juce::File file;
        bool isFactory = false;
        bool isInit    = false;
    };

    juce::File getPresetDirectory() const;
    juce::File getFactoryPresetDirectory() const { return getPresetDirectory().getChildFile ("Factory"); }
    juce::File getUserPresetDirectory() const    { return getPresetDirectory().getChildFile ("User"); }

    void ensureDefaultPresetExists();
    void installFactoryPresets (bool overwriteExisting = false);

    juce::Array<PresetEntry> getAllPresetEntries() const;
    juce::StringArray getAvailableCategories() const;
    juce::StringArray getPresetCategories() const { return getAvailableCategories(); }

    bool savePreset (const juce::String& presetName,
                     const juce::String& category = "User",
                     const juce::String& author = {},
                     const juce::String& notes = {});
    bool loadPresetByName (const juce::String& presetName);
    bool loadPresetEntry (const PresetEntry& entry);
    bool loadPresetFromFile (const juce::File& file, bool importToLibrary, const juce::String& targetCategory = "User");
    bool renameOrMoveCurrentUserPreset (const juce::String& newName, const juce::String& newCategory);
    bool deleteCurrentUserPreset();
    void restoreFactoryPresets();

    void loadInitPatch();
    void flushAudioTails();

    juce::String getCurrentPresetName() const     { return currentPresetName; }
    juce::String getCurrentPresetCategory() const { return currentPresetCategory; }
    juce::String getCurrentPresetAuthor() const   { return currentPresetAuthor; }
    juce::String getCurrentPresetNotes() const    { return currentPresetNotes; }
    bool isCurrentPresetSaved() const noexcept    { return currentPresetIsSaved; }
    bool isCurrentPresetFactory() const noexcept  { return currentPresetIsFactory; }

    // Globale System-Flags & Trims (UI-gesteuert, preset-unabhängig & im DAW-Projekt gespeichert)
    void setMixLockEnabled (bool b) noexcept { mixLockEnabled.store (b, std::memory_order_release); }
    bool isMixLockEnabled() const noexcept   { return mixLockEnabled.load (std::memory_order_acquire); }

    void setGlobalSyncEnabled (bool b) noexcept { globalSyncEnabled.store (b, std::memory_order_release); }
    bool isGlobalSyncEnabled() const noexcept   { return globalSyncEnabled.load (std::memory_order_acquire); }

    void setTailsEnabled (bool b) noexcept { tailsEnabled.store (b, std::memory_order_release); }
    bool isTailsEnabled() const noexcept   { return tailsEnabled.load (std::memory_order_acquire); }

    void setLinkABEnabled (bool b) noexcept { linkABEnabled.store (b, std::memory_order_release); }
    bool isLinkABEnabled() const noexcept   { return linkABEnabled.load (std::memory_order_acquire); }

    void setMuteInEnabled (bool b) noexcept { muteInEnabled.store (b, std::memory_order_release); }
    bool isMuteInEnabled() const noexcept   { return muteInEnabled.load (std::memory_order_acquire); }

    void setInputGainDb (float db) noexcept { inputGainDb.store (juce::jlimit (-24.0f, 12.0f, db), std::memory_order_release); }
    float getInputGainDb() const noexcept   { return inputGainDb.load (std::memory_order_acquire); }

    // Telemetrie für UI
    float consumeInputPeakLeft() noexcept  { return inputPeakL.exchange (0.0f); }
    float consumeInputPeakRight() noexcept { return inputPeakR.exchange (0.0f); }
    float consumePeakLeft() noexcept    { return outputPeakL.exchange (0.0f); }
    float consumePeakRight() noexcept   { return outputPeakR.exchange (0.0f); }
    float getLiveEnvFollower() const noexcept { return liveEnvFollowerOut.load (std::memory_order_relaxed); }
    float getLiveLfo1Value() const noexcept   { return liveLfo1Out.load (std::memory_order_relaxed); }
    float getLiveLfo2Value() const noexcept   { return liveLfo2Out.load (std::memory_order_relaxed); }
    float getLiveEffectiveMorph() const noexcept { return liveEffectiveMorph.load (std::memory_order_relaxed); }
    float getHostBpm() const noexcept            { return currentBpm.load (std::memory_order_relaxed); }
    double getCurrentSampleRateHz() const noexcept { return currentSampleRateHz.load (std::memory_order_relaxed); }
    bool consumeMidiActivity() noexcept          { return midiActivityFlag.exchange (false); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void cacheParameterPointers();
    void updateWetEqFilters();

    struct SpaceParamPointers
    {
        std::atomic<float>* on        = nullptr;
        std::atomic<float>* dlyTime   = nullptr;
        std::atomic<float>* dlySync   = nullptr;
        std::atomic<float>* dlyFeed   = nullptr;
        std::atomic<float>* dlyMode   = nullptr;
        std::atomic<float>* dlyTone   = nullptr;
        std::atomic<float>* dlyRevMix = nullptr;

        std::atomic<float>* revAlgo    = nullptr;
        std::atomic<float>* revDecay   = nullptr;
        std::atomic<float>* revSize    = nullptr;
        std::atomic<float>* revDamp    = nullptr;
        std::atomic<float>* revPreDly  = nullptr;
        std::atomic<float>* revDiffuse = nullptr;
        std::atomic<float>* revMod     = nullptr;
    };

    struct ModSlotPointers
    {
        std::atomic<float>* src    = nullptr;
        std::atomic<float>* dst    = nullptr;
        std::atomic<float>* amount = nullptr;
    };

    struct ParamCache
    {
        std::array<SpaceParamPointers, 2> spaces;

        // Global / Mix / Master
        std::atomic<float>* bypass      = nullptr;
        std::atomic<float>* freeze      = nullptr;
        std::atomic<float>* mixDry      = nullptr;
        std::atomic<float>* mixWet      = nullptr;
        std::atomic<float>* spaceALevel = nullptr;
        std::atomic<float>* spaceMorph  = nullptr;
        std::atomic<float>* spaceBLevel = nullptr;
        std::atomic<float>* outGainDb   = nullptr;
        std::atomic<float>* outWidth    = nullptr;

        // Routing & Dynamics
        std::atomic<float>* sysMode      = nullptr;
        std::atomic<float>* sysSplitFreq = nullptr;
        std::atomic<float>* sysDrive     = nullptr;
        std::atomic<float>* sysCrossFeed = nullptr;
        std::atomic<float>* duckAmt      = nullptr;
        std::atomic<float>* duckRel      = nullptr;
        std::atomic<float>* gateThr      = nullptr;
        std::atomic<float>* gateRel      = nullptr;

        // Modulation
        std::atomic<float>* lfo1Rate  = nullptr;
        std::atomic<float>* lfo1Shape = nullptr;
        std::atomic<float>* lfo2Rate  = nullptr;
        std::atomic<float>* lfo2Shape = nullptr;
        std::atomic<float>* envSens   = nullptr;
        std::atomic<float>* envAtk    = nullptr;
        std::atomic<float>* envRel    = nullptr;
        std::atomic<float>* envBias   = nullptr;

        // Wet EQ
        std::atomic<float>* eqLowFreq   = nullptr;
        std::atomic<float>* eqLowGain   = nullptr;
        std::atomic<float>* eqMid1Freq  = nullptr;
        std::atomic<float>* eqMid1Gain  = nullptr;
        std::atomic<float>* eqMid2Freq  = nullptr;
        std::atomic<float>* eqMid2Gain  = nullptr;
        std::atomic<float>* eqHighFreq  = nullptr;
        std::atomic<float>* eqHighGain  = nullptr;

        // Matrix
        std::array<ModSlotPointers, 4> modSlots;
    } params;

    // Optimierte 8x8-FDN-Reverb-Engine inkl. 8-Tap Stereo Early Reflections
    struct ModulatedFdnReverb
    {
        static constexpr int numChannels  = 8;
        static constexpr int numDiffusers = 4;
        static constexpr int numErTaps    = 4; // 4 Taps L + 4 Taps R = 8 diskrete Erstreflexionen

        static int nextPowerOfTwo (int v) noexcept
        {
            int p = 16;
            while (p < v) p <<= 1;
            return p;
        }

        static inline float fastSin01 (float ph) noexcept
        {
            const float x = ph * 2.0f - 1.0f;
            const float y = 4.0f * x * (1.0f - std::abs (x));
            return y * (0.775f + 0.225f * std::abs (y));
        }

        static inline float fastSoftLimit (float x) noexcept
        {
            const float ax = std::abs (x);
            if (ax <= 0.65f)
                return x;
            const float x2 = x * x;
            return x * (27.0f + x2) / (27.0f + 9.0f * x2);
        }

        // Stereo Early Reflections für echte Tiefenstaffelung ("Placement" im Raum)
        struct EarlyReflections
        {
            std::vector<float> bufL, bufR;
            int mask     = 4095;
            int writePos = 0;
            float lpL    = 0.0f;
            float lpR    = 0.0f;

            void allocate (int minSamples)
            {
                const int pow2 = nextPowerOfTwo (minSamples + 64);
                bufL.assign (static_cast<size_t> (pow2), 0.0f);
                bufR.assign (static_cast<size_t> (pow2), 0.0f);
                mask     = pow2 - 1;
                writePos = 0;
                lpL = lpR = 0.0f;
            }

            void reset()
            {
                std::fill (bufL.begin(), bufL.end(), 0.0f);
                std::fill (bufR.begin(), bufR.end(), 0.0f);
                writePos = 0;
                lpL = lpR = 0.0f;
            }

            inline void process (float inL, float inR,
                                 const std::array<int, numErTaps>& tapsL,
                                 const std::array<int, numErTaps>& tapsR,
                                 float dampCoeff,
                                 float& erOutL, float& erOutR) noexcept
            {
                bufL[static_cast<size_t> (writePos)] = inL;
                bufR[static_cast<size_t> (writePos)] = inR;

                // Abgestufte Pegel & gekreuzte Reflexionen (Wand links <-> rechts)
                constexpr float g[numErTaps] = { 0.44f, 0.34f, 0.26f, 0.19f };

                const float l0 = bufL[static_cast<size_t> ((writePos - tapsL[0]) & mask)] * g[0];
                const float l1 = bufR[static_cast<size_t> ((writePos - tapsL[1]) & mask)] * g[1];
                const float l2 = bufL[static_cast<size_t> ((writePos - tapsL[2]) & mask)] * g[2];
                const float l3 = bufR[static_cast<size_t> ((writePos - tapsL[3]) & mask)] * g[3];

                const float r0 = bufR[static_cast<size_t> ((writePos - tapsR[0]) & mask)] * g[0];
                const float r1 = bufL[static_cast<size_t> ((writePos - tapsR[1]) & mask)] * g[1];
                const float r2 = bufR[static_cast<size_t> ((writePos - tapsR[2]) & mask)] * g[2];
                const float r3 = bufL[static_cast<size_t> ((writePos - tapsR[3]) & mask)] * g[3];

                // Sanfte Wand-Absorption auf den Erstreflexionen
                lpL += dampCoeff * ((l0 + l1 + l2 + l3) - lpL);
                lpR += dampCoeff * ((r0 + r1 + r2 + r3) - lpR);

                erOutL = lpL;
                erOutR = lpR;

                writePos = (writePos + 1) & mask;
            }
        };

        struct AllpassStage
        {
            std::vector<float> bufL, bufR;
            int mask     = 15;
            int writePos = 0;
            int lengthL  = 1;
            int lengthR  = 1;

            void allocate (int minLen)
            {
                const int pow2 = nextPowerOfTwo (minLen + 16);
                bufL.assign (static_cast<size_t> (pow2), 0.0f);
                bufR.assign (static_cast<size_t> (pow2), 0.0f);
                mask     = pow2 - 1;
                writePos = 0;
            }

            void reset()
            {
                std::fill (bufL.begin(), bufL.end(), 0.0f);
                std::fill (bufR.begin(), bufR.end(), 0.0f);
                writePos = 0;
            }

            inline void process (float& l, float& r, float g) noexcept
            {
                const int readL = (writePos - lengthL) & mask;
                const int readR = (writePos - lengthR) & mask;

                const float dL = bufL[static_cast<size_t> (readL)];
                const float dR = bufR[static_cast<size_t> (readR)];

                const float vL = l + dL * g;
                const float vR = r + dR * g;

                bufL[static_cast<size_t> (writePos)] = vL;
                bufR[static_cast<size_t> (writePos)] = vR;

                l = dL - vL * g;
                r = dR - vR * g;

                writePos = (writePos + 1) & mask;
            }
        };

        struct GranularOctaveShifter
        {
            std::vector<float> bufL, bufR;
            int mask     = 511;
            int writePos = 0;
            float phase  = 0.0f;
            float lpL    = 0.0f;
            float lpR    = 0.0f;
            float hpL    = 0.0f;
            float hpR    = 0.0f;

            void allocate (int minSamples)
            {
                const int pow2 = nextPowerOfTwo (minSamples + 32);
                bufL.assign (static_cast<size_t> (pow2), 0.0f);
                bufR.assign (static_cast<size_t> (pow2), 0.0f);
                mask     = pow2 - 1;
                writePos = 0;
                phase    = 0.0f;
                lpL = lpR = hpL = hpR = 0.0f;
            }

            void reset()
            {
                std::fill (bufL.begin(), bufL.end(), 0.0f);
                std::fill (bufR.begin(), bufR.end(), 0.0f);
                writePos = 0;
                phase    = 0.0f;
                lpL = lpR = hpL = hpR = 0.0f;
            }

            inline void process (float inL, float inR, float& outL, float& outR, float grainLenSamples, float invGrainLen) noexcept
            {
                bufL[static_cast<size_t> (writePos)] = inL;
                bufR[static_cast<size_t> (writePos)] = inR;

                phase += invGrainLen;
                if (phase >= 1.0f)
                    phase -= 1.0f;

                const float pA = phase;
                const float pB = (phase >= 0.5f) ? (phase - 0.5f) : (phase + 0.5f);

                const float wA = 1.0f - std::abs (2.0f * pA - 1.0f);
                const float wB = 1.0f - std::abs (2.0f * pB - 1.0f);

                const float delayA = (1.0f - pA) * grainLenSamples + 2.0f;
                const float delayB = (1.0f - pB) * grainLenSamples + 2.0f;

                auto readInterp = [&] (const std::vector<float>& b, float dly) noexcept -> float
                {
                    const float rPos = static_cast<float> (writePos + mask + 1) - dly;
                    const int i0 = static_cast<int> (rPos);
                    const float frac = rPos - static_cast<float> (i0);
                    return b[static_cast<size_t> (i0 & mask)] * (1.0f - frac)
                         + b[static_cast<size_t> ((i0 + 1) & mask)] * frac;
                };

                float rawL = readInterp (bufL, delayA) * wA + readInterp (bufL, delayB) * wB;
                float rawR = readInterp (bufR, delayA) * wA + readInterp (bufR, delayB) * wB;

                hpL += 0.035f * (rawL - hpL);
                hpR += 0.035f * (rawR - hpR);
                rawL -= hpL;
                rawR -= hpR;

                lpL += 0.42f * (rawL - lpL);
                lpR += 0.42f * (rawR - lpR);

                outL = fastSoftLimit (lpL);
                outR = fastSoftLimit (lpR);

                writePos = (writePos + 1) & mask;
            }
        };

        EarlyReflections earlyReflections;
        std::array<AllpassStage, numDiffusers> diffusers;
        std::vector<float> flatTankBuf;
        int tankStride   = 16384;
        int tankMask     = 16383;
        std::array<int, numChannels> tankWritePos {};
        std::array<float, numChannels> smoothedDelays {};
        std::array<float, numChannels> dampFilterState {};
        std::array<float, numChannels> dcBlockX1 {};
        std::array<float, numChannels> dcBlockY1 {};
        std::array<float, numChannels> lfoPhase {};
        GranularOctaveShifter shimmerShifter;
        float bloomEnvelope = 0.0f;
        double sampleRate   = 44100.0;

        void prepare (double sr);
        void reset();
        void processBlock (juce::AudioBuffer<float>& buffer,
                           int spaceIndex,
                           int algoIndex,
                           float decaySeconds,
                           float sizeNorm,
                           float dampNorm,
                           float diffuseOrShimmerNorm,
                           float modDepthNorm,
                           bool freeze);
    };

    // Interne DSP-Instanzen pro Space (Delay + Pre-Delay + 8x8 FDN Reverb)
    struct SpaceDspUnit
    {
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Lagrange3rd> dlyLineL { 192000 };
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Lagrange3rd> dlyLineR { 192000 };
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear>      preDlyL  { 96000 };
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear>      preDlyR  { 96000 };

        juce::dsp::StateVariableTPTFilter<float> dlyToneFilterL;
        juce::dsp::StateVariableTPTFilter<float> dlyToneFilterR;
        ModulatedFdnReverb fdnReverb;

        float fbStateL = 0.0f;
        float fbStateR = 0.0f;
        float modPhase = 0.0f;

        void prepare (const juce::dsp::ProcessSpec& spec);
        void reset();
    };

    std::array<SpaceDspUnit, 2> dspSpaces;

    // Crossover & Wet EQ
    juce::dsp::LinkwitzRileyFilter<float> crossoverLow;
    juce::dsp::LinkwitzRileyFilter<float> crossoverHigh;

    using IIRFilter = juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
    IIRFilter wetEqLow, wetEqMid1, wetEqMid2, wetEqHigh;

    // Modulations- & Dynamik-Zustände
    float lfo1Phase = 0.0f;
    float lfo2Phase = 0.0f;
    float lfo1SmoothedSH = 0.0f;
    float lfo2SmoothedSH = 0.0f;
    float envFollowerState = 0.0f;
    float duckGainState    = 1.0f;
    float gateGainState    = 1.0f;
    float crossFbAtoB      = 0.0f;
    float crossFbBtoA      = 0.0f;
    float dryAirStateL     = 0.0f;
    float dryAirStateR     = 0.0f;

    juce::String currentPresetName     { "Init" };
    juce::String currentPresetCategory {};
    juce::String currentPresetAuthor   {};
    juce::String currentPresetNotes    {};
    juce::File   currentPresetFile     {};
    bool currentPresetIsSaved   = false;
    bool currentPresetIsFactory = false;

    std::atomic<bool> flushRequested    { false };
    std::atomic<bool> mixLockEnabled    { false };
    std::atomic<bool> globalSyncEnabled { false };

    std::atomic<bool> tailsEnabled      { true };
    std::atomic<bool> linkABEnabled     { false };
    std::atomic<bool> muteInEnabled     { false };
    std::atomic<float> inputGainDb      { 0.0f };

    std::atomic<double> currentSampleRateHz { 44100.0 };
    std::atomic<float>  currentBpm          { 120.0f };
    std::atomic<float>  inputPeakL          { 0.0f };
    std::atomic<float>  inputPeakR          { 0.0f };
    std::atomic<float>  outputPeakL         { 0.0f };
    std::atomic<float>  outputPeakR         { 0.0f };
    std::atomic<float>  liveEnvFollowerOut  { 0.0f };
    std::atomic<float>  liveLfo1Out         { 0.0f };
    std::atomic<float>  liveLfo2Out         { 0.0f };
    std::atomic<float>  liveEffectiveMorph  { 0.5f };
    std::atomic<bool>   midiActivityFlag    { false };

    std::array<std::atomic<int>, numAssignKnobs>   assignKnobMidiCC {};
    std::atomic<int>                               midiLearnTargetSlot   { -1 };
    std::atomic<int>                               lastLearnedAssignSlot { -1 };
    std::atomic<bool>                              midiPickupEnabled     { true };
    std::array<std::atomic<bool>, numAssignKnobs>  assignPickupLocked {};
    std::array<std::atomic<float>, numAssignKnobs> lastMidiCCNorm {};
    std::array<std::atomic<int>, numAssignKnobs>   assignKnobCCMode {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CyberverbX1AudioProcessor)
};