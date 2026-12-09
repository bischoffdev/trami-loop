#pragma once

#include "engine/Sequencer.h"
#include "model/Pattern.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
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

    /// Known scanned VST3 / AU effect & instrument plugins.
    const juce::KnownPluginList& knownPlugins() const noexcept { return knownPlugins_; }
    juce::Array<juce::PluginDescription> availableEffectPlugins() const;
    juce::Array<juce::PluginDescription> availableInstrumentPlugins() const;
    static bool isAudioEffectPlugin(const juce::PluginDescription& desc) noexcept;
    static bool isInstrumentPlugin(const juce::PluginDescription& desc) noexcept;

    /// Scans system VST3 / AU directories for audio effect plugins and caches the list.
    int scanDefaultPluginPaths(std::function<void(const juce::String&)> onStatus = nullptr);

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

    // --- AudioPluginProcessor (audio thread, non-blocking try-lock) ----------
    void processClip(std::uint32_t clipId, float* left, float* right, int numSamples) noexcept override;
    void processTrack(int trackIndex, float* left, float* right, int numSamples) noexcept override;
    void processMidiTrack(int trackIndex, const MidiBlockEvent* events, int numEvents,
                          float* left, float* right, int numSamples) noexcept override;
    void processBus(int busIndex, float* left, float* right, int numSamples) noexcept override;
    void processMaster(float* left, float* right, int numSamples) noexcept override;

    int clipLatencySamples(std::uint32_t clipId) const noexcept override;
    int trackLatencySamples(int trackIndex) const noexcept override;
    int busLatencySamples(int busIndex) const noexcept override;
    int masterLatencySamples() const noexcept override;

private:
    struct HostedSlot
    {
        std::string identifierString;
        bool bypassed = false;
        int latencySamples = 0;
        std::unique_ptr<juce::AudioPluginInstance> instance;
    };

    class EditorWindow;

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
    void syncTrackChain(int trackIndex, const std::vector<PluginSlot>& modelChain);
    void syncTrackInstrument(int trackIndex, const std::optional<PluginSlot>& modelInst);
    void syncClipChain(std::uint32_t clipId, const std::vector<PluginSlot>& modelChain);
    bool openInstanceEditor(juce::AudioPluginInstance* instance, const std::string& pluginKey, bool toggleIfOpen);
    static juce::File thumbnailFileForKey(const std::string& identifierString);
    void captureChainStates(const std::vector<HostedSlot>& liveChain, std::vector<PluginSlot>& modelChain);
    static void syncChainLatencies(const std::vector<HostedSlot>& liveChain, std::vector<PluginSlot>& modelChain);
    static int computeChainLatency(const std::vector<HostedSlot>& chain) noexcept;
    void processChain(std::vector<HostedSlot>& chain, float* left, float* right, int numSamples) noexcept;

    juce::AudioPluginFormatManager formatManager_;
    juce::KnownPluginList knownPlugins_;

    double sampleRate_ = 44100.0;
    int maxBlockSize_ = 512;

    mutable juce::SpinLock audioLock_;
    std::unordered_map<std::uint32_t, std::vector<HostedSlot>> clipChains_;
    std::unordered_map<int, std::vector<HostedSlot>> trackChains_;
    std::unordered_map<int, std::vector<HostedSlot>> busChains_;
    std::unordered_map<int, HostedSlot> trackInstruments_;
    std::vector<HostedSlot> masterChain_;

    // Pre-allocated scratch buffer for AudioPluginInstance::processBlock (no allocations on audio thread)
    juce::AudioBuffer<float> scratchBuffer_;
    juce::MidiBuffer emptyMidi_;
    juce::MidiBuffer liveMidi_;

    std::vector<std::unique_ptr<EditorWindow>> openEditors_;
    mutable std::unordered_map<std::string, juce::Image> thumbnailCache_;

    // Incremental scan state
    bool scanActive_ = false;
    int scanFormatIndex_ = 0;
    int scanSkippedCount_ = 0;
    int scanScannedCount_ = 0;
    std::unique_ptr<juce::PluginDirectoryScanner> activeScanner_;
};

} // namespace trami
