#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace trami
{

/// Remote-controllable DAW actions that can be triggered via MIDI Learn or MMC.
enum class MidiRemoteAction : int
{
    PlayToggle = 0,
    Play,
    Stop,
    RecordToggle,
    Rewind,
    LoopToggle,
    MetronomeToggle,
    CountInToggle,
    Undo,
    Redo,
    PrevTrack,
    NextTrack,
    SelectedTrackMuteToggle,
    SelectedTrackSoloToggle,
    SelectedTrackArmToggle,
    SelectedTrackVolume,
    SelectedTrackPan,
    MasterVolume,
    Count
};

struct MidiRemoteBinding
{
    MidiRemoteAction action = MidiRemoteAction::PlayToggle;
    std::uint8_t statusType = 0xB0; ///< 0xB0 = Control Change, 0x90 = Note
    std::uint8_t channel = 0;       ///< 0 = Any channel (Omni), 1..16 = specific MIDI channel
    std::uint8_t number = 0;        ///< CC number or MIDI note [0..127]

    bool operator==(const MidiRemoteBinding& o) const noexcept
    {
        return action == o.action && statusType == o.statusType && channel == o.channel && number == o.number;
    }
};

struct MidiRemoteEvent
{
    MidiRemoteAction action = MidiRemoteAction::PlayToggle;
    float value = 1.0f; ///< 1.0f for button triggers; [0.0 .. 1.0] for continuous CC knobs/faders
};

/// Saved per-device MIDI routing roles (Instrument vs Controller) and learned controller mappings.
/// Identified by the OS's stable endpoint identifier (`deviceId`) when available, with
/// `deviceName` preserved for display and backward-compatible lookup of legacy saved profiles.
struct MidiDeviceProfile
{
    std::string deviceId;         ///< Stable OS MIDI endpoint identifier (e.g. CoreMIDI UniqueID / Windows endpoint ID).
    std::string deviceName;       ///< Human-readable display name (may change if the user renames the port).
    bool enableInstrument = true; ///< Route MIDI notes/CC from this device to armed MIDI instrument tracks.
    bool enableController = true; ///< Allow this device to trigger MMC & learned DAW remote controls.
    std::vector<MidiRemoteBinding> bindings;

    /// Returns the canonical profile lookup key (`deviceId` when present, otherwise legacy `deviceName`).
    const std::string& storageKey() const noexcept
    {
        return !deviceId.empty() ? deviceId : deviceName;
    }

    /// Returns true if this profile matches a live endpoint (by stable ID first, falling back to legacy name-only match).
    bool matchesEndpoint(const std::string& endpointId, const std::string& endpointName) const noexcept
    {
        if (!deviceId.empty() && !endpointId.empty())
            return deviceId == endpointId;
        if (deviceId.empty() && !deviceName.empty() && !endpointName.empty())
            return deviceName == endpointName;
        return false;
    }
};

/// Wait-free, allocation-free MIDI Remote Control & MMC mapper.
/// Safe to call `processSysEx()` / `processChannelMessage()` directly on the real-time MIDI input thread
/// while the UI thread reads/edits bindings, arms MIDI Learn, and pops triggered `MidiRemoteEvent`s.
class MidiRemoteMapper
{
public:
    static constexpr int kNumActions = static_cast<int>(MidiRemoteAction::Count);
    static constexpr std::size_t kEventQueueCapacity = 128;
    static constexpr std::size_t kEventQueueMask = kEventQueueCapacity - 1;

    MidiRemoteMapper() noexcept;

    // --- Metadata helpers ----------------------------------------------------
    static const char* actionId(MidiRemoteAction action) noexcept;
    static const char* actionDisplayName(MidiRemoteAction action) noexcept;
    static std::optional<MidiRemoteAction> actionFromId(const std::string& id) noexcept;
    static bool isContinuousAction(MidiRemoteAction action) noexcept;
    static std::string formatBindingLabel(const MidiRemoteBinding& b);

    // --- Configuration & MIDI Learn (any thread, wait-free) ------------------
    void setMmcEnabled(bool enabled) noexcept { mmcEnabled_.store(enabled, std::memory_order_relaxed); }
    bool isMmcEnabled() const noexcept { return mmcEnabled_.load(std::memory_order_relaxed); }

    void setBinding(const MidiRemoteBinding& binding) noexcept;
    void clearBinding(MidiRemoteAction action) noexcept;
    void clearAllBindings() noexcept;
    std::optional<MidiRemoteBinding> bindingFor(MidiRemoteAction action) const noexcept;
    std::vector<MidiRemoteBinding> allBindings() const;
    void setAllBindings(const std::vector<MidiRemoteBinding>& list) noexcept;

    void armLearn(MidiRemoteAction action) noexcept;
    void cancelLearn() noexcept { learningAction_.store(-1, std::memory_order_release); }
    std::optional<MidiRemoteAction> learningAction() const noexcept;

    /// Monotonic counter incremented whenever a binding is learned or modified.
    std::uint64_t bindingRevision() const noexcept { return bindingRevision_.load(std::memory_order_acquire); }

    // --- Real-time MIDI input thread (wait-free, zero allocations) -----------
    /// Checks for Universal Real-Time MMC SysEx (`F0 7F <dev> 06 <cmd> F7`).
    /// Returns true if recognized and queued as a remote transport event.
    bool processSysEx(const std::uint8_t* data, int size) noexcept;

    /// Checks incoming 2/3-byte channel message against active MIDI Learn or configured bindings.
    /// Returns true if consumed by remote control (caller must NOT forward to musical synth tracks).
    bool processChannelMessage(std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept;

    // --- Message thread consumer (wait-free) ---------------------------------
    bool popPendingEvent(MidiRemoteEvent& out) noexcept;
    void clearPendingEvents() noexcept;

private:
    static constexpr std::uint32_t kAssignedBit = 0x80000000u;
    static std::uint32_t packBinding(std::uint8_t statusType, std::uint8_t channel, std::uint8_t number) noexcept;
    static MidiRemoteBinding unpackBinding(MidiRemoteAction action, std::uint32_t word) noexcept;

    void pushEvent(MidiRemoteAction action, float value) noexcept;

    std::atomic<bool> mmcEnabled_{true};
    std::atomic<int> learningAction_{-1};
    std::atomic<std::uint64_t> bindingRevision_{1};
    std::array<std::atomic<std::uint32_t>, kNumActions> bindings_{};

    // Wait-free SPSC/MPSC event queue (producers guarded by lightweight atomic_flag)
    std::array<MidiRemoteEvent, kEventQueueCapacity> eventRing_{};
    std::atomic<std::size_t> eventHead_{0};
    std::atomic<std::size_t> eventTail_{0};
    std::atomic_flag eventWriteFlag_ = ATOMIC_FLAG_INIT;
};

} // namespace trami
