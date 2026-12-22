#pragma once

#include "engine/AudioEngine.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace trami
{

/// Floating always-on-top Virtual MIDI Keyboard playable with computer keys (QWERTY) or mouse.
/// Routes live MIDI messages into AudioEngine's MidiInputQueue for all armed MIDI tracks.
class VirtualMidiKeyboardWindow : public juce::DocumentWindow
{
public:
    VirtualMidiKeyboardWindow(AudioEngine& engine, std::function<void()> onClose);
    ~VirtualMidiKeyboardWindow() override;

    void closeButtonPressed() override;
    void focusKeyboard();
    void releaseAllNotes();
    void setOnUnhandledKey(std::function<bool(const juce::KeyPress&)> cb);
    bool keyPressed(const juce::KeyPress& key) override;

    /// Adjusts the virtual keyboard to target the newly selected MIDI track
    /// (updates live routing, channel, drum octave, and window title/status).
    void setTargetTrack(int trackIndex, const juce::String& trackName, int midiInputChannel, bool isDrumMode);

    /// Returns the currently open VirtualMidiKeyboardWindow, or nullptr if closed.
    static VirtualMidiKeyboardWindow* activeInstance() noexcept { return activeInstance_; }

    /// Allows the main window to forward musical-typing keys when the floating keyboard is open
    /// (e.g. right after clicking Record or Play in the main window).
    bool handleForwardedKeyPressed(const juce::KeyPress& key);
    bool handleForwardedKeyStateChanged(bool isKeyDown);

private:
    class ContentComponent;
    inline static VirtualMidiKeyboardWindow* activeInstance_ = nullptr;
    std::function<void()> onClose_;
    std::function<bool(const juce::KeyPress&)> onUnhandledKey_;
    ContentComponent* content_ = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VirtualMidiKeyboardWindow)
};

} // namespace trami
