#pragma once

#include "engine/AudioData.h"
#include "engine/MidiInputQueue.h"
#include "engine/PlaybackSnapshot.h"
#include "engine/SnapshotExchange.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace trami
{

/// Compact MIDI event for audio-thread block delivery to external VST3 / AU instruments.
struct MidiBlockEvent
{
    int sampleOffset = 0;    ///< Sample offset within current audio block [0 .. numSamples-1]
    std::uint8_t status = 0; ///< Status byte (e.g. 0x90 NoteOn, 0x80 NoteOff, 0xB0 CC)
    std::uint8_t data1 = 0;  ///< Note or CC number
    std::uint8_t data2 = 0;  ///< Velocity or CC value
};

/// Timestamped MIDI event captured during live MIDI recording (audio thread -> message thread).
struct RecordedMidiEvent
{
    std::int64_t samplePosition = 0;
    int track = 0;
    std::uint8_t status = 0;
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;
};

/// Pure-C++ hook for hosting external VST3 / AU plugin chains and instruments (no built-in effects/synths).
class AudioPluginProcessor
{
public:
    struct MidiTrackJob
    {
        int trackIndex = 0;
        const MidiBlockEvent* events = nullptr;
        int numEvents = 0;
        float* left = nullptr;
        float* right = nullptr;
        int numSamples = 0;
    };

    virtual ~AudioPluginProcessor() = default;
    virtual void processClip(std::uint32_t clipId, float* left, float* right, int numSamples) noexcept = 0;
    virtual void processTrack(int trackIndex, float* left, float* right, int numSamples) noexcept = 0;
    virtual void processMidiTrack(int /*trackIndex*/,
                                  const MidiBlockEvent* /*events*/, int /*numEvents*/,
                                  float* /*left*/, float* /*right*/, int /*numSamples*/) noexcept {}
    /// Batch MIDI track processing hook. Implementations may execute independent tracks in parallel
    /// across worker threads; default falls back to sequential `processMidiTrack()`.
    virtual void processMidiTracksBatch(const MidiTrackJob* jobs, int numJobs) noexcept
    {
        for (int i = 0; i < numJobs; ++i)
            processMidiTrack(jobs[i].trackIndex, jobs[i].events, jobs[i].numEvents,
                             jobs[i].left, jobs[i].right, jobs[i].numSamples);
    }
    virtual void processBus(int /*busIndex*/, float* /*left*/, float* /*right*/, int /*numSamples*/) noexcept {}
    virtual void processMaster(float* left, float* right, int numSamples) noexcept = 0;

    /// Lock-free transport update called each audio block so hosted VST3/AU plugins receive live PlayHead info.
    virtual void updateTransport(bool /*isPlaying*/, double /*bpm*/, int /*timeSigNum*/, int /*timeSigDen*/,
                                 std::int64_t /*samplePosition*/, double /*ppqPosition*/, double /*sampleRate*/) noexcept {}

    /// Latency reported by hosted plugin chains (in samples) for Plugin Delay Compensation (PDC).
    virtual int clipLatencySamples(std::uint32_t /*clipId*/) const noexcept { return 0; }
    virtual int trackLatencySamples(int /*trackIndex*/) const noexcept { return 0; }
    virtual int busLatencySamples(int /*busIndex*/) const noexcept { return 0; }
    virtual int masterLatencySamples() const noexcept { return 0; }

    /// Clears internal DSP tails/voices before or after an offline bounce (called only when live audio is suspended).
    virtual void resetForOfflineRender() {}
};

/// Real-time sequencer. Triggers snapshot events at their exact sample
/// position and mixes the resulting voices, dedicated preview voice, and metronome.
///
/// Threading: `process()` runs on the audio thread and never allocates, locks
/// or frees.
class Sequencer
{
public:
    Sequencer(SnapshotExchange& exchange, double sampleRate);
    void setSampleRate(double sr) noexcept { sampleRate_ = std::max(8000.0, sr); }
    ~Sequencer();

    Sequencer(const Sequencer&) = delete;
    Sequencer& operator=(const Sequencer&) = delete;

    // --- Any thread ----------------------------------------------------------
    void requestPlaying(bool shouldPlay) noexcept
    {
        playRequested_.store(shouldPlay);
        if (!shouldPlay)
        {
            stopVoicesRequested_.store(true);
            stopPreviewRequested_.store(true);
            playing_.store(false);
        }
    }
    void requestRewind() noexcept
    {
        rewindRequested_.store(true);
        publishedPosition_.store(0);
    }
    void requestSeek(std::int64_t samplePosition) noexcept;
    void requestStop() noexcept
    {
        requestPlaying(false);
    }
    /// Sends Sustain Off (CC 64), All Notes Off (CC 123), and All Sound Off (CC 120) on all 16 channels
    /// to every MIDI track on the next audio block to silence any stuck notes immediately.
    void requestMidiPanic() noexcept
    {
        midiPanicRequested_.store(true, std::memory_order_release);
    }
    void setMetronomeEnabled(bool enabled) noexcept { metronomeEnabled_.store(enabled); }
    void setLoopingEnabled(bool enabled) noexcept { loopingEnabled_.store(enabled); }
    /// Triggers a single pre-count click on the dedicated metronome voice pool (independent of metronome toggle and playback state).
    void triggerCountInClick(bool accent, int delay = 0) noexcept;

    bool isPlaying() const noexcept { return playing_.load(); }
    bool isMetronomeEnabled() const noexcept { return metronomeEnabled_.load(); }
    bool isLoopingEnabled() const noexcept { return loopingEnabled_.load(); }
    std::int64_t position() const noexcept { return publishedPosition_.load(); }
    int activeVoiceCount() const noexcept { return activeVoiceCount_.load(std::memory_order_relaxed); }

    /// Plays an audio buffer as an audition/preview. Safely replaces any
    /// in-progress preview without locking or allocating on the audio thread.
    void triggerPreview(std::shared_ptr<const AudioData> audio, int startDelaySamples = 0,
                        bool loopPreview = false, std::int64_t initialReadPosition = 0);

    /// Stops any currently playing audition preview.
    void stopPreview() noexcept { stopPreviewRequested_.store(true); }

    /// Returns true if an audition preview is currently queued or actively playing.
    bool isPreviewActive() const noexcept
    {
        const bool hasPending = pendingPreview_.load(std::memory_order_acquire) != nullptr;
        if (hasPending)
            return true;
        if (stopPreviewRequested_.load(std::memory_order_acquire))
            return false;
        return previewPlaying_.load(std::memory_order_acquire);
    }

    /// Normalized progress [0.0 .. 1.0] of the currently playing preview.
    double previewProgress() const noexcept { return previewProgress_.load(std::memory_order_relaxed); }

    /// Real-time preview / audition volume gain [0.0 .. 1.5] (lock-free, applies to Explorer & Wave Editor previews).
    void setPreviewGain(float gain) noexcept
    {
        previewGain_.store(std::clamp(gain, 0.0f, 1.5f), std::memory_order_relaxed);
    }
    float previewGain() const noexcept { return previewGain_.load(std::memory_order_relaxed); }

    /// Real-time track mixer controls (effective immediately on active and upcoming voices).
    static constexpr int kMaxTracks = 64;
    static constexpr int kMaxBuses = 16;
    void setTrackMix(int track, float volume, float pan, bool muted, bool solo) noexcept;
    void setTrackVolume(int track, float volume) noexcept;
    void setTrackPan(int track, float pan) noexcept;
    void setTrackMuted(int track, bool muted) noexcept;
    void setTrackSolo(int track, bool solo) noexcept;
    void setTrackOutputBus(int track, int busIndex) noexcept;
    void setBusMix(int bus, float volume, float pan, bool muted, bool solo) noexcept;
    void setBusVolume(int bus, float volume) noexcept;
    void setBusPan(int bus, float pan) noexcept;
    void setBusMuted(int bus, bool muted) noexcept;
    void setBusSolo(int bus, bool solo) noexcept;
    void setBusCount(int count) noexcept;
    int busLatencySamples(int bus) const noexcept;
    std::pair<float, float> busPeakLevels(int bus) const noexcept;
    void setTrackLatencySamples(int track, int latencySamples) noexcept;
    int trackLatencySamples(int track) const noexcept;
    int trackCompensationSamples(int track) const noexcept;
    int maxTrackLatencySamples() const noexcept;
    void setPdcEnabled(bool enabled) noexcept { pdcEnabled_.store(enabled, std::memory_order_relaxed); }
    bool isPdcEnabled() const noexcept { return pdcEnabled_.load(std::memory_order_relaxed); }
    void setProjectLatencySamples(int samples) noexcept { projectLatencySamples_.store(std::max(0, samples), std::memory_order_relaxed); }
    int projectLatencySamples() const noexcept { return projectLatencySamples_.load(std::memory_order_relaxed); }
    int totalLatencySamples() const noexcept;
    void syncTrackMixFromSnapshot() noexcept;
    void resetTrackMix() noexcept;

    /// Master volume (0.0 to 2.0). Smoothly applied to final output.
    void setMasterVolume(float volume) noexcept;
    float masterVolume() const noexcept { return masterVolume_.load(std::memory_order_relaxed); }

    struct OutputLevels
    {
        float peakL = 0.0f;
        float peakR = 0.0f;
        float rmsL = 0.0f;
        float rmsR = 0.0f;
        float lufs = -70.0f;
        bool clipped = false;
    };
    OutputLevels outputLevels() const noexcept;
    void resetClipped() noexcept { clipOccurred_.store(false, std::memory_order_relaxed); }

    /// Live per-track stereo peak levels [0.0 .. 2.0+] for track header meters.
    std::pair<float, float> trackPeakLevels(int track) const noexcept;

    /// Attaches an external VST3 / AU plugin host processor (nullptr to disable).
    void setPluginProcessor(AudioPluginProcessor* processor) noexcept
    {
        pluginProcessor_.store(processor, std::memory_order_release);
    }

    /// Attaches a lock-free live MIDI input queue (nullptr to disable).
    void setMidiInputQueue(MidiInputQueue* queue) noexcept
    {
        midiInputQueue_.store(queue, std::memory_order_release);
    }

    // --- Live MIDI Recording (message thread control, wait-free audio capture) ---
    void startMidiRecording(int targetTrack) noexcept;
    std::vector<RecordedMidiEvent> peekRecordedMidiEvents() const;
    /// Drains captured MIDI events without stopping active recording (used for live loop overdub).
    std::vector<RecordedMidiEvent> drainRecordedMidiEvents();
    std::vector<RecordedMidiEvent> stopMidiRecording();
    bool isMidiRecording() const noexcept { return midiRecordingActive_.load(std::memory_order_relaxed); }

    /// Sets the currently selected track index so live MIDI plays it even when no MIDI track is armed.
    void setSelectedTrack(int trackIndex) noexcept { selectedTrack_.store(trackIndex, std::memory_order_relaxed); }

    /// Called on the message thread to safely delete retired preview buffers.
    void collectPreviewGarbage();

    // --- Audio thread --------------------------------------------------------
    /// Adds `numSamples` of output to the (pre-cleared) left/right buffers.
    void process(float* left, float* right, int numSamples) noexcept;

private:
    static constexpr int kMaxVoices = 64;
    static constexpr std::size_t kRetiredQueueCapacity = 32;
    static constexpr std::size_t kMaxRetiring = 8;

    struct Voice
    {
        const AudioData* audio = nullptr;
        const PlaybackSnapshot* owner = nullptr;
        std::int64_t readPosition = 0;
        std::int64_t startPosition = 0;
        std::int64_t endPosition = 0;
        int startDelay = 0;
        float baseGainLeft = 1.0f;
        float baseGainRight = 1.0f;
        float gainLeft = 1.0f;
        float gainRight = 1.0f;
        bool active = false;
        int track = -1;
        std::int64_t fadeInSamples = 0;
        std::int64_t fadeOutSamples = 0;
        std::uint32_t clipId = 0;
        bool reversed = false;
        bool hasClipFx = false;
        int clipLatencySamples = 0;
        std::int64_t clipFxTailSamples = 0;
        std::int64_t clipFxSilentSamples = 0;
        float fxSend = 0.0f;
        std::array<PlaybackEnvelopeNode, kMaxPlaybackEnvNodes> volEnv{};
        int volEnvCount = 0;
        std::array<PlaybackEnvelopeNode, kMaxPlaybackEnvNodes> panEnv{};
        int panEnvCount = 0;
    };

    struct TrackMixState
    {
        std::atomic<float> volume{1.0f};
        std::atomic<float> pan{0.0f};
        std::atomic<bool> muted{false};
        std::atomic<bool> solo{false};
        std::atomic<int> manualLatencySamples{0};
        std::atomic<int> fxLatencySamples{0};
        std::atomic<int> maxClipLatencySamples{0};
        std::atomic<bool> isMidi{false};
        std::atomic<bool> midiArmed{false};
        std::atomic<bool> midiMonitor{true};
        std::atomic<int> midiInputChannel{0};
        std::atomic<int> midiOutputChannel{0};
        std::atomic<int> instrumentTargetTrack{-1};
        std::atomic<int> outputBus{-1};
    };

    struct BusMixState
    {
        std::atomic<float> volume{1.0f};
        std::atomic<float> pan{0.0f};
        std::atomic<bool> muted{false};
        std::atomic<bool> solo{false};
        std::atomic<int> manualLatencySamples{0};
        std::atomic<int> fxLatencySamples{0};
    };

    struct PreviewItem
    {
        std::shared_ptr<const AudioData> audio;
        int startDelaySamples = 0;
        bool loopPreview = false;
        std::int64_t initialReadPosition = 0;
    };

    void adoptPendingSnapshot() noexcept;
    void handleTransportRequests() noexcept;
    void handlePreviewRequests() noexcept;
    void chaseActiveEvents(std::int64_t pos, int blockOffset = 0) noexcept;
    void scheduleRange(std::int64_t from, std::int64_t to, int blockOffset) noexcept;
    void scheduleMetronome(std::int64_t from, std::int64_t to, int blockOffset) noexcept;
    void startMetronomeVoice(const AudioData* audio, int delay, float gainL, float gainR) noexcept;
    void startVoice(const AudioData* audio, const PlaybackSnapshot* owner, int delay, float gainL, float gainR,
                    std::int64_t audioOffset = 0, std::int64_t maxFrames = -1, int track = -1,
                    std::int64_t fadeInSamples = 0, std::int64_t fadeOutSamples = 0,
                    std::uint32_t clipId = 0, bool reversed = false,
                    const PlaybackEvent* srcEvent = nullptr) noexcept;
    void renderVoices(float* left, float* right, int numSamples) noexcept;
    void renderPreview(float* left, float* right, int numSamples) noexcept;
    void renderMetronome(float* left, float* right, int numSamples) noexcept;
    void stopAllVoices(bool sendMidiPanic = false) noexcept;
    void stopTrackVoicesAt(int offsetInBlock) noexcept;
    void drainLiveMidiInput(int numSamples) noexcept;
    void sendMidiAllNotesOff(int offsetInBlock) noexcept;
    void releaseSequencedMidiNotesAt(int offsetInBlock) noexcept;
    void releaseOrphanedSequencedMidiNotes(int offsetInBlock) noexcept;
    bool isMidiHostTrackAudible(int hostTrack, bool anySolo) const noexcept;
    void pushRecordedMidiEvent(const RecordedMidiEvent& ev) noexcept;
    bool hasVoicesFrom(const PlaybackSnapshot* snapshot) const noexcept;
    void retirePreview(PreviewItem* item) noexcept;
    void updateVoiceGainsForTrack(int track) noexcept;
    void updateAllVoiceGains() noexcept;

    SnapshotExchange& exchange_;
    double sampleRate_ = 44100.0;
    PlaybackSnapshot* current_ = nullptr;
    std::array<PlaybackSnapshot*, kMaxRetiring> retiringSnapshots_{};

    std::array<Voice, kMaxVoices> voices_{};
    std::array<TrackMixState, kMaxTracks> trackMix_{};
    std::array<BusMixState, kMaxBuses> busMix_{};
    std::atomic<int> busCount_{0};
    std::atomic<bool> anySolo_{false};
    std::atomic<bool> anyBusSolo_{false};
    std::int64_t position_ = 0;

    AudioData click_;
    AudioData accentClick_;
    std::array<Voice, 8> metronomeVoices_{};

    // Dedicated preview state
    Voice previewVoice_{};
    bool previewLooping_ = false;
    PreviewItem* currentPreview_ = nullptr;
    std::atomic<PreviewItem*> pendingPreview_{nullptr};
    std::atomic<bool> stopPreviewRequested_{false};
    std::atomic<bool> previewPlaying_{false};
    std::atomic<double> previewProgress_{0.0};
    std::atomic<float> previewGain_{0.85f};

    // Pre-allocated audio-thread scratch buffers for per-clip & per-track plugin processing + metering.
    // Flat heap-allocated vectors (sizeof(ScratchBuffers) ~= 96 bytes) so MSVC never materializes
    // a 2 MB aggregate temporary on the 1 MB Windows stack inside make_unique<ScratchBuffers>().
    static constexpr int kMaxScratchSamples = 4096;
    static constexpr int kMaxMidiEventsPerTrack = 256;
    static constexpr int kPdcBufferSize = 65536; ///< Power-of-2 circular delay buffer per track (~1.36s at 48 kHz)
    static constexpr int kPdcBufferMask = kPdcBufferSize - 1;
    struct ScratchBuffers
    {
        std::vector<float> trackBufL;
        std::vector<float> trackBufR;
        std::vector<float> busBufL;
        std::vector<float> busBufR;
        std::vector<float> clipBufL;
        std::vector<float> clipBufR;
        std::vector<float> pdcRingL;
        std::vector<float> pdcRingR;
        struct ChannelNoteMask
        {
            std::uint64_t lo = 0; // notes 0..63
            std::uint64_t hi = 0; // notes 64..127
            void set(int note) noexcept
            {
                if (note < 0 || note > 127) return;
                if (note < 64) lo |= (std::uint64_t{1} << note);
                else hi |= (std::uint64_t{1} << (note - 64));
            }
            void clear(int note) noexcept
            {
                if (note < 0 || note > 127) return;
                if (note < 64) lo &= ~(std::uint64_t{1} << note);
                else hi &= ~(std::uint64_t{1} << (note - 64));
            }
            bool test(int note) const noexcept
            {
                if (note < 0 || note > 127) return false;
                return (note < 64) ? ((lo & (std::uint64_t{1} << note)) != 0)
                                   : ((hi & (std::uint64_t{1} << (note - 64))) != 0);
            }
            bool any() const noexcept { return lo != 0 || hi != 0; }
            void reset() noexcept { lo = 0; hi = 0; }
        };

        std::vector<MidiBlockEvent> trackMidiEvents;
        std::array<int, kMaxTracks> trackMidiEventCount{};
        std::array<std::uint16_t, kMaxTracks> trackActiveChannelsMask{};
        std::array<std::uint16_t, kMaxTracks> liveSustainMask{};
        std::array<std::array<ChannelNoteMask, 16>, kMaxTracks> seqActiveNotes{};
        std::array<std::array<ChannelNoteMask, 16>, kMaxTracks> liveActiveNotes{};
        std::array<int, kMaxTracks> pdcWritePos{};
        std::array<int, kMaxTracks> pdcActiveDelay{};
        std::array<int, kMaxTracks> trackTailRemaining{};
        std::array<int, kMaxTracks> lastClipLat{};

        ScratchBuffers()
            : trackBufL(static_cast<std::size_t>(kMaxTracks) * kMaxScratchSamples, 0.0f)
            , trackBufR(static_cast<std::size_t>(kMaxTracks) * kMaxScratchSamples, 0.0f)
            , busBufL(static_cast<std::size_t>(kMaxBuses) * kMaxScratchSamples, 0.0f)
            , busBufR(static_cast<std::size_t>(kMaxBuses) * kMaxScratchSamples, 0.0f)
            , clipBufL(static_cast<std::size_t>(kMaxScratchSamples), 0.0f)
            , clipBufR(static_cast<std::size_t>(kMaxScratchSamples), 0.0f)
            , pdcRingL(static_cast<std::size_t>(kMaxTracks) * kPdcBufferSize, 0.0f)
            , pdcRingR(static_cast<std::size_t>(kMaxTracks) * kPdcBufferSize, 0.0f)
            , trackMidiEvents(static_cast<std::size_t>(kMaxTracks) * kMaxMidiEventsPerTrack)
        {
        }

        MidiBlockEvent* midiEvents(int track) noexcept
        {
            return trackMidiEvents.data() + static_cast<std::size_t>(track) * kMaxMidiEventsPerTrack;
        }

        void pushMidiEvent(int track, const MidiBlockEvent& ev, bool isLive = false) noexcept
        {
            if (track < 0 || track >= kMaxTracks)
                return;
            const auto idx = static_cast<std::size_t>(track);
            const int count = trackMidiEventCount[idx];
            if (count >= kMaxMidiEventsPerTrack)
                return;
            midiEvents(track)[count] = ev;
            trackMidiEventCount[idx] = count + 1;

            const std::uint8_t msgType = ev.status & 0xF0;
            const std::uint8_t ch = ev.status & 0x0F;
            if (msgType == 0x90 && ev.data2 > 0)
            {
                trackActiveChannelsMask[idx] |= static_cast<std::uint16_t>(1u << ch);
                (isLive ? liveActiveNotes : seqActiveNotes)[idx][ch].set(ev.data1 & 0x7F);
            }
            else if (msgType == 0x80 || (msgType == 0x90 && ev.data2 == 0))
            {
                (isLive ? liveActiveNotes : seqActiveNotes)[idx][ch].clear(ev.data1 & 0x7F);
            }
            else if (isLive && msgType == 0xB0 && ev.data1 == 64)
            {
                if (ev.data2 >= 64)
                    liveSustainMask[idx] |= static_cast<std::uint16_t>(1u << ch);
                else
                    liveSustainMask[idx] &= static_cast<std::uint16_t>(~(1u << ch));
            }
        }

        float* trackL(int track) noexcept
        {
            return trackBufL.data() + static_cast<std::size_t>(track) * kMaxScratchSamples;
        }
        float* trackR(int track) noexcept
        {
            return trackBufR.data() + static_cast<std::size_t>(track) * kMaxScratchSamples;
        }
        float* busL(int bus) noexcept
        {
            return busBufL.data() + static_cast<std::size_t>(bus) * kMaxScratchSamples;
        }
        float* busR(int bus) noexcept
        {
            return busBufR.data() + static_cast<std::size_t>(bus) * kMaxScratchSamples;
        }
        float* ringL(int track) noexcept
        {
            return pdcRingL.data() + static_cast<std::size_t>(track) * kPdcBufferSize;
        }
        float* ringR(int track) noexcept
        {
            return pdcRingR.data() + static_cast<std::size_t>(track) * kPdcBufferSize;
        }

        void clearTrackPdc(int track) noexcept
        {
            if (track < 0 || track >= kMaxTracks)
                return;
            std::fill_n(ringL(track), kPdcBufferSize, 0.0f);
            std::fill_n(ringR(track), kPdcBufferSize, 0.0f);
            pdcWritePos[static_cast<std::size_t>(track)] = 0;
            pdcActiveDelay[static_cast<std::size_t>(track)] = 0;
            trackTailRemaining[static_cast<std::size_t>(track)] = 0;
            lastClipLat[static_cast<std::size_t>(track)] = 0;
        }

        void clearAllPdc() noexcept
        {
            for (int t = 0; t < kMaxTracks; ++t)
            {
                if (pdcActiveDelay[static_cast<std::size_t>(t)] > 0 ||
                    pdcWritePos[static_cast<std::size_t>(t)] != 0 ||
                    trackTailRemaining[static_cast<std::size_t>(t)] > 0)
                {
                    clearTrackPdc(t);
                }
            }
        }
    };
    std::unique_ptr<ScratchBuffers> scratch_;
    std::array<std::atomic<float>, kMaxTracks> trackPeakL_{};
    std::array<std::atomic<float>, kMaxTracks> trackPeakR_{};
    std::array<bool, kMaxTracks> midiTrackSilenced_{};
    std::array<std::atomic<float>, kMaxBuses> busPeakL_{};
    std::array<std::atomic<float>, kMaxBuses> busPeakR_{};
    std::atomic<AudioPluginProcessor*> pluginProcessor_{nullptr};
    std::atomic<MidiInputQueue*> midiInputQueue_{nullptr};

    // Wait-free SPSC ring buffer for live MIDI recording (audio thread -> message thread)
    static constexpr std::size_t kRecordedMidiCapacity = 4096;
    static constexpr std::size_t kRecordedMidiMask = kRecordedMidiCapacity - 1;
    std::array<RecordedMidiEvent, kRecordedMidiCapacity> recordedMidiRing_{};
    std::atomic<std::size_t> recordedMidiWrite_{0};
    std::atomic<std::size_t> recordedMidiRead_{0};

    struct HeldPreRollNote
    {
        std::uint8_t status = 0;
        std::uint8_t velocity = 0;
    };
    std::array<HeldPreRollNote, 128> recPreRollHeld_{};
    bool wasMidiRecActive_ = false;
    std::atomic<bool> midiRecordingActive_{false};
    std::atomic<int> midiRecordTargetTrack_{-1};
    std::atomic<int> selectedTrack_{-1};
    std::atomic<bool> pdcEnabled_{true};
    std::atomic<int> projectLatencySamples_{0};
    std::atomic<int> modelMasterLatencySamples_{0};

    // Lock-free SPSC ring buffer for retired preview items (audio thread -> message thread)
    std::array<PreviewItem*, kRetiredQueueCapacity> retiredPreviews_{};
    std::atomic<std::size_t> retiredWrite_{0};
    std::atomic<std::size_t> retiredRead_{0};

    std::atomic<bool> playRequested_{false};
    std::atomic<bool> stopVoicesRequested_{false};
    std::atomic<bool> midiPanicRequested_{false};
    std::atomic<bool> rewindRequested_{false};
    std::atomic<bool> seekRequested_{false};
    std::atomic<std::int64_t> seekRequestedPosition_{0};
    std::atomic<bool> metronomeEnabled_{false};
    std::atomic<bool> loopingEnabled_{true};
    std::atomic<bool> playing_{false};
    std::atomic<std::int64_t> publishedPosition_{0};
    std::atomic<int> activeVoiceCount_{0};

    // Master volume & loudness metering
    std::atomic<float> masterVolume_{1.0f};
    float currentMasterVol_ = 1.0f;
    std::atomic<float> outPeakL_{0.0f};
    std::atomic<float> outPeakR_{0.0f};
    std::atomic<float> outRmsL_{0.0f};
    std::atomic<float> outRmsR_{0.0f};
    std::atomic<float> outLufs_{-70.0f};
    double lufsMeanSq_ = 0.0;
    std::atomic<bool> clipOccurred_{false};
};

} // namespace trami
