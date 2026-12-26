#pragma once

#include "engine/AudioRecorder.h"
#include "engine/MidiDeviceWatcher.h"
#include "engine/MidiInputQueue.h"
#include "engine/MidiRemoteMapper.h"
#include "engine/PluginHost.h"
#include "engine/Sequencer.h"
#include "engine/SnapshotExchange.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace trami
{

/// Owns the audio & MIDI devices and connects them to the Sequencer and AudioRecorder.
class AudioEngine : private juce::AudioIODeviceCallback,
                    private juce::MidiInputCallback,
                    private juce::ChangeListener,
                    private juce::Timer,
                    private juce::AsyncUpdater
{
public:
    AudioEngine();
    ~AudioEngine() override;

    juce::String start();
    void saveDeviceSettings() const;
    static juce::File deviceSettingsFile();

    double sampleRate() const noexcept { return sampleRate_; }
    int inputLatencySamples() const noexcept;
    int outputLatencySamples() const noexcept;
    int recordingLatencySamples() const noexcept;

    /// Returns names of active hardware input channels on the current audio input device (empty if none).
    juce::StringArray inputChannelNames() const;
    /// Returns the name of the currently active audio input device (empty if none).
    juce::String inputDeviceName() const;
    int numInputChannels() const noexcept;

    /// Returns live (L, R) input peak levels for the specified 0-based `inputChannel` and `stereo` mode.
    std::pair<float, float> inputPeakLevels(int inputChannel, bool stereo) const noexcept;

    /// Returns combined (L, R) meter levels for `trackIndex`, reflecting live input level when the track is armed.
    std::pair<float, float> trackMeterLevels(const PatternTrack& track, int trackIndex) const noexcept;

    // --- MIDI Input Devices & Auditioning ------------------------------------
    juce::Array<juce::MidiDeviceInfo> availableMidiInputs() const;
    bool isMidiInputEnabled(const juce::String& identifier) const;
    void setMidiInputEnabled(const juce::String& identifier, bool enabled);
    void enableAllAvailableMidiInputs();
    std::uint64_t midiActivityCount() const noexcept { return midiActivityCount_.load(std::memory_order_relaxed); }
    /// Monotonic revision incremented whenever OS MIDI hot-plug / property notifications arrive.
    std::uint64_t midiDevicesRevision() const noexcept { return midiDevicesRevision_.load(std::memory_order_acquire); }

    /// Injects a single MIDI message for immediate live auditioning on `trackIndex` (e.g. Piano Roll click).
    void sendAuditionMidi(int trackIndex, std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept;

    /// Injects a live MIDI message from the Virtual MIDI Keyboard.
    /// When `targetTrack >= 0`, routes directly to that MIDI track; otherwise routes to armed MIDI tracks (or selected track).
    void sendVirtualMidi(std::uint8_t status, std::uint8_t data1, std::uint8_t data2, int targetTrack = -1) noexcept;

    MidiInputQueue& midiInputQueue() noexcept { return midiInputQueue_; }
    MidiRemoteMapper& midiRemote() noexcept { return midiRemote_; }
    const MidiRemoteMapper& midiRemote() const noexcept { return midiRemote_; }

    /// Per-device MIDI roles (Instrument vs Controller) and saved per-keyboard controller mappings.
    /// Profiles are keyed by stable OS endpoint identifier (`deviceId`) with legacy `deviceName` fallback.
    void setMidiDeviceProfiles(const std::vector<MidiDeviceProfile>& profiles);
    std::vector<MidiDeviceProfile> midiDeviceProfiles() const;
    MidiDeviceProfile midiDeviceProfile(const juce::String& deviceId, const juce::String& deviceName = {}) const;
    void setMidiDeviceRoles(const juce::String& deviceId, const juce::String& deviceName,
                            bool enableInstrument, bool enableController);
    void deleteMidiDeviceProfile(const juce::String& deviceKey);
    /// Returns the dedicated MidiRemoteMapper for `deviceId` (or global `midiRemote()` when empty).
    MidiRemoteMapper& midiRemoteForDevice(const juce::String& deviceId, const juce::String& deviceName = {});
    /// Monotonic revision across global + all per-device remote mappers.
    std::uint64_t totalRemoteBindingRevision() const noexcept;

    /// Invoked on the message thread when a mapped MIDI remote control or MMC command fires.
    std::function<void(const MidiRemoteEvent&)> onRemoteAction;
    /// Invoked on the message thread whenever a MIDI Learn binding is captured or modified.
    std::function<void()> onRemoteMappingChanged;
    /// Invoked on the message thread whenever MIDI endpoints are added, removed, or renamed by the OS.
    std::function<void()> onMidiDevicesChanged;
    /// Invoked on the message thread whenever the active audio device sample rate changes
    /// (e.g. when sharing CoreAudio/WASAPI with another audio app) so snapshots/caches resync.
    std::function<void()> onAudioDeviceConfigChanged;

    struct PerformanceMetrics
    {
        float cpuLoad = 0.0f;       ///< Real-time audio callback CPU load [0.0 .. 1.0]
        float secondaryLoad = 0.0f; ///< Voice / Disk / Peak DSP load [0.0 .. 1.0]
        int activeVoices = 0;       ///< Number of currently playing voices
        int pdcLatencySamples = 0;  ///< Total active Plugin Delay Compensation latency in samples
    };
    PerformanceMetrics performanceMetrics() const noexcept;

    Sequencer& sequencer() noexcept { return *sequencer_; }
    AudioRecorder& recorder() noexcept { return recorder_; }
    PluginHost& pluginHost() noexcept { return pluginHost_; }
    juce::AudioDeviceManager& deviceManager() noexcept { return deviceManager_; }

    void publish(std::unique_ptr<PlaybackSnapshot> snapshot) { exchange_.publish(std::move(snapshot)); }

    /// Suspends live audio output & plugin processing so an offline export has exclusive, glitch-free
    /// access to `pluginHost()` at `exportSampleRate` (no audible fast-forward leak or SpinLock contention).
    void beginOfflineExport(double exportSampleRate, int exportBlockSize);
    /// Restores real-time plugin processing and live audio output after offline export completes.
    void endOfflineExport();

private:
    void audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs,
                                          int numOutputs, int numSamples,
                                          const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void handleAsyncUpdate() override;
    void syncMidiDevicesFromOs();
    void timerCallback() override
    {
        exchange_.collectGarbage();
        if (sequencer_ != nullptr)
            sequencer_->collectPreviewGarbage();
#if defined(_WIN32)
        if (pendingWinMidiRefreshTicks_ > 0 && --pendingWinMidiRefreshTicks_ == 0)
            syncMidiDevicesFromOs();
#endif
    }

    struct DeviceProfileEntry
    {
        std::string deviceId;
        std::string deviceName;
        bool enableInstrument = true;
        bool enableController = true;
        std::shared_ptr<MidiRemoteMapper> mapper;
    };

    juce::AudioDeviceManager deviceManager_;
    SnapshotExchange exchange_;
    PluginHost pluginHost_;
    MidiInputQueue midiInputQueue_;
    MidiRemoteMapper midiRemote_;
    std::unique_ptr<MidiDeviceWatcher> midiDeviceWatcher_;
    mutable juce::SpinLock midiProfilesLock_;
    std::unordered_map<std::string, DeviceProfileEntry> midiDeviceEntries_;
    std::uint64_t lastNotifiedRemoteRev_ = 1;
    std::atomic<std::uint64_t> midiDevicesRevision_{1};
    std::atomic<bool> midiDevicesChanged_{false};
    std::atomic<bool> deviceConfigChanged_{false};
#if defined(_WIN32)
    int pendingWinMidiRefreshTicks_ = 0;
#endif
    double sampleRate_ = 0.0;
    std::unique_ptr<Sequencer> sequencer_;
    AudioRecorder recorder_;
    std::atomic<float> dspLoad_{0.0f};
    std::atomic<float> peakDspLoad_{0.0f};
    std::atomic<std::uint64_t> midiActivityCount_{0};
    std::atomic<std::int64_t> lastCallbackTicks_{0};
    std::atomic<int> currentBlockSize_{512};
    std::atomic<bool> offlineExportActive_{false};
    std::atomic<bool> audioCallbackInFlight_{false};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};

} // namespace trami
