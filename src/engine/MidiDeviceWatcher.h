#pragma once

#include <functional>
#include <memory>

namespace trami
{

/// OS-native MIDI endpoint hot-plug & property-change watcher (zero polling).
/// - macOS: Core MIDI notification block via `MIDIClientCreateWithBlock`
///   (reacts to object added, object removed, property changed, setup changed).
/// - Windows: Configuration Manager device-interface notification via `CM_Register_Notification`
///   on `DEVINTERFACE_MIDI_INPUT` (reacts to arrival and removal without polling `midiInGetNumDevs`).
class MidiDeviceWatcher
{
public:
    explicit MidiDeviceWatcher(std::function<void()> onDevicesChanged);
    ~MidiDeviceWatcher();

    MidiDeviceWatcher(const MidiDeviceWatcher&) = delete;
    MidiDeviceWatcher& operator=(const MidiDeviceWatcher&) = delete;

    /// Returns true if the OS notification hook was registered successfully.
    bool isActive() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace trami
