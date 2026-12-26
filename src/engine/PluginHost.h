#pragma once

#include "engine/Sequencer.h"
#include "model/Pattern.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <unordered_map>
#include <vector>

namespace trami
{

/// External VST3 / AudioUnit plugin host (zero built-in effects).
/// Manages plugin scanning, live plugin chains for Clips, Tracks, and Master Bus,
/// native plugin editor windows, and lock-free-friendly audio processing.
class PluginHost : public AudioPluginProcessor
{
public:
    enum class TargetKind
    {
        Clip,
        Track,
        Master,
        Bus
    };

    PluginHost();
    ~PluginHost() override;

    void prepareToPlay(double sampleRate, int maxBlockSize);
    void releaseResources();

    /// Prepares all hosted plugins/instruments for clean offline bounce at `sampleRate` / `blockSize`
    /// (`setNonRealtime(true)`, `prepareToPlay`, `reset`). Call on the message thread while live audio is suspended.
    void prepareForOfflineExport(double sampleRate, int blockSize);
    /// Restores all hosted plugins/instruments back to real-time playback (`setNonRealtime(false)`, `prepareToPlay`, `reset`).
    void finishOfflineExport(double liveSampleRate, int liveBlockSize);
    void resetForOfflineRender() override;

    /// Known scanned VST3 / AU effect & instrument plugins.
    const juce::KnownPluginList& knownPlugins() const noexcept { return knownPlugins_; }
    /// Returns true if a plugin scan has already been cached to disk (or plugins are loaded in memory).
    bool hasCachedPluginScan() const;
    juce::Array<juce::PluginDescription> availableEffectPlugins() const;
    juce::Array<juce::PluginDescription> availableInstrumentPlugins() const;
    static bool isAudioEffectPlugin(const juce::PluginDescription& desc) noexcept;
    static bool isInstrumentPlugin(const juce::PluginDescription& desc) noexcept;

    /// Scans system VST3 / AU directories for audio effect plugins and caches the list.
    int scanDefaultPluginPaths(std::function<void(const juce::String&)> onStatus = nullptr);

    /// Entry point for the isolated out-of-process plugin scan worker (`--scan-plugin`).
    static int runOutOfProcessScanWorker(const juce::String& formatName,
                                         const juce::String& fileOrIdentifier,
                                         const juce::String& outputXmlPath);

    /// Entry point for the persistent headless plugin scan worker (`--scan-worker`).
    static int runPersistentScanWorker(const juce::String& workDirPath,
                                       const juce::String& sessionId);

    /// Incremental, non-blocking scan API (safe to pump from a UI timer on the message thread).
    void beginDefaultPluginScan();
    bool scanNextPlugin(juce::String& outStatus, int& outSkippedCount);
    /// Fast incremental scan that skips already-cached/blacklisted plugins immediately and only scans new or modified ones.
    bool scanNextNewPlugin(juce::String& outStatus, int& outSkippedCount);
    float scanProgress() const noexcept;
    int finishPluginScan();
    bool isScanning() const noexcept { return scanActive_; }

    /// Synchronizes live plugin instances with the Song's current Pattern model.
    void syncFromPattern(const Pattern& pattern);

    /// Updates `PluginSlot::latencySamples` in `pattern` from live hosted plugin instances.
    void syncLatenciesIntoPattern(Pattern& pattern) const;

    /// Captures current Base64 state (and latencySamples) from live plugin instances back into the model's PluginSlot structs.
    void captureStatesIntoPattern(Pattern& pattern);

    /// Opens (or brings to front) the native VST3/AU GUI editor window for a hosted plugin slot.
    /// Opens the native plugin editor window. If `toggleIfOpen` is true and the editor is already open, it is closed instead.
    bool openPluginEditor(TargetKind kind, std::uint32_t targetId, int slotIndex, bool toggleIfOpen = false);

    /// Opens (or toggles) the native VST3/AU GUI editor window for a MIDI track's hosted instrument.
    bool openInstrumentEditor(int trackIndex, bool toggleIfOpen = false);

    /// Closes all open plugin editor windows.
    void closeAllEditors();

    /// Returns a cached preview thumbnail image for a plugin (invalid Image if not yet captured).
    juce::Image pluginThumbnail(const std::string& identifierString) const;

    /// Saves a downscaled preview thumbnail for `identifierString` to disk and updates the in-memory cache.
    void savePluginThumbnail(const std::string& identifierString, const juce::Image& snapshot);

    /// Called on the message thread whenever a plugin preview thumbnail is captured or updated.
    std::function<void()> onThumbnailUpdated;

    /// Clears all hosted plugin chains (e.g. when loading a new project).
    void clearAllChains();

    static constexpr int kMaxMeterSlots = 16;
    struct ChainMeterSnapshot
    {
        float inPeak = 0.0f;
        float outPeak = 0.0f;
        float instrumentPeak = 0.0f;
        int numSlots = 0;
        std::array<float, kMaxMeterSlots> slotInPeak{};
        std::array<float, kMaxMeterSlots> slotOutPeak{};
        std::array<bool, kMaxMeterSlots> slotBypassed{};
    };

    /// Non-blocking UI-thread query returning live instantaneous signal peaks across an FX chain.
    ChainMeterSnapshot readChainMeters(TargetKind kind, std::uint32_t targetId) const noexcept;

    /// Enables or disables parallel multi-core rendering of independent MIDI instruments.
    void setMultiCoreEnabled(bool enabled) noexcept { multiCoreEnabled_.store(enabled, std::memory_order_relaxed); }
    bool isMultiCoreEnabled() const noexcept { return multiCoreEnabled_.load(std::memory_order_relaxed); }

    // --- AudioPluginProcessor (audio thread, non-blocking try-lock) ----------
    void processClip(std::uint32_t clipId, float* left, float* right, int numSamples) noexcept override;
    void processTrack(int trackIndex, float* left, float* right, int numSamples) noexcept override;
    void processMidiTrack(int trackIndex, const MidiBlockEvent* events, int numEvents,
                          float* left, float* right, int numSamples) noexcept override;
    void processMidiTracksBatch(const MidiTrackJob* jobs, int numJobs) noexcept override;
    void processBus(int busIndex, float* left, float* right, int numSamples) noexcept override;
    void processMaster(float* left, float* right, int numSamples) noexcept override;
    void updateTransport(bool isPlaying, double bpm, int timeSigNum, int timeSigDen,
                         std::int64_t samplePosition, double ppqPosition, double sampleRate) noexcept override;

    int clipLatencySamples(std::uint32_t clipId) const noexcept override;
    int trackLatencySamples(int trackIndex) const noexcept override;
    int busLatencySamples(int busIndex) const noexcept override;
    int masterLatencySamples() const noexcept override;

private:
    struct SlotMeterAtomics
    {
        std::atomic<float> peakIn{0.0f};
        std::atomic<float> peakOut{0.0f};
        std::atomic<std::uint64_t> lastBlock{0};

        SlotMeterAtomics() noexcept = default;
        SlotMeterAtomics(const SlotMeterAtomics& o) noexcept
            : peakIn(o.peakIn.load(std::memory_order_relaxed)),
              peakOut(o.peakOut.load(std::memory_order_relaxed)),
              lastBlock(o.lastBlock.load(std::memory_order_relaxed))
        {
        }
        SlotMeterAtomics& operator=(const SlotMeterAtomics& o) noexcept
        {
            if (this != &o)
            {
                peakIn.store(o.peakIn.load(std::memory_order_relaxed), std::memory_order_relaxed);
                peakOut.store(o.peakOut.load(std::memory_order_relaxed), std::memory_order_relaxed);
                lastBlock.store(o.lastBlock.load(std::memory_order_relaxed), std::memory_order_relaxed);
            }
            return *this;
        }
    };

    struct HostedSlot
    {
        std::string identifierString;
        std::uint64_t trackRuntimeId = 0;
        bool bypassed = false;
        int latencySamples = 0;
        SlotMeterAtomics meter;
        std::unique_ptr<juce::AudioPluginInstance> instance;
    };

    struct TrackDspSlot
    {
        mutable juce::SpinLock lock;
        HostedSlot instrument;
        std::vector<HostedSlot> fxChain;
        std::uint64_t runtimeId = 0;
        std::atomic<int> cachedLatencySamples{0};
        std::atomic<bool> hasActiveInstrument{false};
        // Lock-free preservation of NoteOff / Sustain Off / AllNotesOff if tryLock fails during UI sync
        std::array<std::atomic<std::uint64_t>, 16> missedNoteOffLo{};
        std::array<std::atomic<std::uint64_t>, 16> missedNoteOffHi{};
        std::atomic<std::uint16_t> missedSustainOffMask{0};
        std::atomic<std::uint16_t> missedAllNotesOffMask{0};
        juce::AudioBuffer<float> scratchBuffer;
        juce::MidiBuffer liveMidi;
        juce::MidiBuffer emptyMidi;
    };

    class EditorWindow;
    class TramiPlayHead final : public juce::AudioPlayHead
    {
    public:
        void update(bool isPlaying, double bpm, int tsNum, int tsDen,
                    std::int64_t samplePos, double ppqPos, double sampleRate) noexcept
        {
            playing_.store(isPlaying, std::memory_order_relaxed);
            bpm_.store(bpm, std::memory_order_relaxed);
            tsNum_.store(tsNum, std::memory_order_relaxed);
            tsDen_.store(tsDen, std::memory_order_relaxed);
            samplePos_.store(samplePos, std::memory_order_relaxed);
            ppqPos_.store(ppqPos, std::memory_order_relaxed);
            sampleRate_.store(sampleRate, std::memory_order_relaxed);
        }

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            const double sr = std::max(8000.0, sampleRate_.load(std::memory_order_relaxed));
            const auto pos = samplePos_.load(std::memory_order_relaxed);
            info.setIsPlaying(playing_.load(std::memory_order_relaxed));
            info.setBpm(bpm_.load(std::memory_order_relaxed));
            info.setTimeSignature(TimeSignature{tsNum_.load(std::memory_order_relaxed),
                                                tsDen_.load(std::memory_order_relaxed)});
            info.setTimeInSamples(pos);
            info.setTimeInSeconds(static_cast<double>(pos) / sr);
            info.setPpqPosition(ppqPos_.load(std::memory_order_relaxed));
            return info;
        }

    private:
        std::atomic<bool> playing_{false};
        std::atomic<double> bpm_{120.0};
        std::atomic<int> tsNum_{4};
        std::atomic<int> tsDen_{4};
        std::atomic<std::int64_t> samplePos_{0};
        std::atomic<double> ppqPos_{0.0};
        std::atomic<double> sampleRate_{44100.0};
    };

    void loadPluginCache();
    void savePluginCache() const;
    juce::File pluginCacheFile() const;

    std::unique_ptr<juce::AudioPluginInstance> instantiateSlot(const PluginSlot& slot);
    void closeEditorsForChain(const std::vector<HostedSlot>& retiredChain);
    std::vector<HostedSlot> buildNextChain(const std::vector<HostedSlot>& currentChain,
                                           const std::vector<PluginSlot>& modelChain,
                                           std::vector<std::unique_ptr<juce::AudioPluginInstance>>& newlyCreated);
    void syncMasterChain(const std::vector<PluginSlot>& modelChain);
    void syncBusChain(int busIndex, const std::vector<PluginSlot>& modelChain);
    void syncTrackChain(int trackIndex, std::uint64_t trackRuntimeId, const std::vector<PluginSlot>& modelChain);
    void syncTrackInstrument(int trackIndex, std::uint64_t trackRuntimeId, const std::optional<PluginSlot>& modelInst);
    void syncClipChain(std::uint32_t clipId, const std::vector<PluginSlot>& modelChain);
    bool openInstanceEditor(juce::AudioPluginInstance* instance, const std::string& pluginKey, bool toggleIfOpen);
    static juce::File thumbnailFileForKey(const std::string& identifierString);
    void captureChainStates(const std::vector<HostedSlot>& liveChain, std::vector<PluginSlot>& modelChain);
    static void syncChainLatencies(const std::vector<HostedSlot>& liveChain, std::vector<PluginSlot>& modelChain);
    static int computeChainLatency(const std::vector<HostedSlot>& chain) noexcept;
    static std::string slotIdentifierKey(const PluginSlot& slot);
    static bool chainsMatchKeys(const std::vector<HostedSlot>& liveChain, const std::vector<PluginSlot>& modelChain) noexcept;
    static bool chainsMatchExact(const std::vector<HostedSlot>& liveChain, const std::vector<PluginSlot>& modelChain) noexcept;
    void updateTrackCachedState(TrackDspSlot& ts) noexcept;
    void processChain(std::vector<HostedSlot>& chain, float* left, float* right, int numSamples) noexcept;
    void processChainWithScratch(std::vector<HostedSlot>& chain, juce::AudioBuffer<float>& scratch,
                                 juce::MidiBuffer& emptyMidi, float* left, float* right, int numSamples) noexcept;
    void startMidiWorkers();
    void stopMidiWorkers();
    void midiWorkerLoop();
    void runMidiJob(const MidiTrackJob& job) noexcept;

    juce::AudioPluginFormatManager formatManager_;
    juce::KnownPluginList knownPlugins_;

    double sampleRate_ = 44100.0;
    int maxBlockSize_ = 512;

    mutable juce::SpinLock audioLock_;
    std::unordered_map<std::uint32_t, std::vector<HostedSlot>> clipChains_;
    std::array<TrackDspSlot, kTracksPerPattern> tracks_;
    std::unordered_map<int, std::vector<HostedSlot>> busChains_;
    std::vector<HostedSlot> masterChain_;

    // Pre-allocated scratch buffer for AudioPluginInstance::processBlock (no allocations on audio thread)
    juce::AudioBuffer<float> scratchBuffer_;
    juce::MidiBuffer emptyMidi_;
    TramiPlayHead playHead_;

    // Lock-free cached latencies for wait-free audio-thread PDC queries
    std::atomic<int> cachedMasterLatencySamples_{0};
    std::array<std::atomic<int>, Sequencer::kMaxBuses> cachedBusLatencySamples_{};
    std::atomic<std::uint64_t> audioBlockCounter_{1};

    // Persistent real-time worker pool for lock-free parallel multi-track MIDI instrument rendering
    std::atomic<bool> multiCoreEnabled_{true};
    std::vector<std::thread> midiWorkers_;
    std::atomic<bool> workersStop_{false};
    std::atomic<const MidiTrackJob*> activeBatchJobs_{nullptr};
    std::atomic<int> activeBatchCount_{0};
    std::atomic<std::uint64_t> workerGeneration_{0};
    std::atomic<int> nextBatchJob_{0};
    std::atomic<int> completedBatchJobs_{0};

    std::vector<std::unique_ptr<EditorWindow>> openEditors_;
    mutable std::unordered_map<std::string, juce::Image> thumbnailCache_;

    // Incremental scan state
    bool ensureScanWorkerRunning();
    bool scanPluginWithPersistentWorker(const juce::String& formatName,
                                        const juce::String& fileOrIdentifier,
                                        const juce::File& resultFile,
                                        bool& outTimedOut);
    void stopScanWorker();

    bool scanActive_ = false;
    int scanFormatIndex_ = 0;
    int scanSkippedCount_ = 0;
    int scanScannedCount_ = 0;
    std::unique_ptr<juce::PluginDirectoryScanner> activeScanner_;
    std::unique_ptr<juce::ChildProcess> scanWorker_;
    juce::File scanWorkerDir_;
    int scanWorkerJobId_ = 0;
};

} // namespace trami
