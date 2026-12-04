#include "ui/VirtualMidiKeyboardWindow.h"

#include "ui/TramiLookAndFeel.h"

#include <algorithm>
#include <array>
#include <unordered_map>

namespace trami
{

namespace
{
struct KeyMapping
{
    int keyCode;
    int altKeyCode; ///< Secondary keyCode for European layouts (e.g. German Ö/Ä)
    const char* label;
    int semitoneOffset;
};

// Standard DAW Musical Typing layout (1.5 octaves: C..F+1)
// White keys: A S D F G H J K L ; '
// Black keys: W E   T Y U   O P
constexpr std::array<KeyMapping, 18> kKeyMappings = {{
    {'A', 0, "A", 0},      // C
    {'W', 0, "W", 1},      // C#
    {'S', 0, "S", 2},      // D
    {'E', 0, "E", 3},      // D#
    {'D', 0, "D", 4},      // E
    {'F', 0, "F", 5},      // F
    {'T', 0, "T", 6},      // F#
    {'G', 0, "G", 7},      // G
    {'Y', 0, "Y", 8},      // G#
    {'H', 0, "H", 9},      // A
    {'U', 0, "U", 10},     // A#
    {'J', 0, "J", 11},     // B
    {'K', 0, "K", 12},     // C+1
    {'O', 0, "O", 13},     // C#+1
    {'L', 0, "L", 14},     // D+1
    {'P', 0, "P", 15},     // D#+1
    {';', 0xF6, ";", 16},  // E+1 (; or Ö)
    {'\'', 0xE4, "'", 17}  // F+1 (' or Ä)
}};

bool isMappingDown(const KeyMapping& m) noexcept
{
    if (juce::KeyPress::isKeyCurrentlyDown(m.keyCode))
        return true;
    if (m.keyCode >= 'A' && m.keyCode <= 'Z' && juce::KeyPress::isKeyCurrentlyDown(m.keyCode + ('a' - 'A')))
        return true;
    if (m.altKeyCode != 0 && juce::KeyPress::isKeyCurrentlyDown(m.altKeyCode))
        return true;
    return false;
}

bool isBlackSemitone(int semitone) noexcept
{
    const int pc = ((semitone % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

juce::String midiNoteName(int note)
{
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int pc = ((note % 12) + 12) % 12;
    const int oct = (note / 12) - 1;
    return juce::String(kNames[pc]) + juce::String(oct);
}
} // namespace

class VirtualMidiKeyboardWindow::ContentComponent : public juce::Component, private juce::Timer
{
public:
    explicit ContentComponent(AudioEngine& engine) : engine_(engine)
    {
        setWantsKeyboardFocus(true);
        startTimerHz(60);

        octDownBtn_.setButtonText("Oct - (Z)");
        octDownBtn_.setWantsKeyboardFocus(false);
        octDownBtn_.onClick = [this]() { changeOctave(-1); };
        addAndMakeVisible(octDownBtn_);

        octUpBtn_.setButtonText("Oct + (X)");
        octUpBtn_.setWantsKeyboardFocus(false);
        octUpBtn_.onClick = [this]() { changeOctave(1); };
        addAndMakeVisible(octUpBtn_);

        velDownBtn_.setButtonText("Vel - (C)");
        velDownBtn_.setWantsKeyboardFocus(false);
        velDownBtn_.onClick = [this]() { changeVelocity(-15); };
        addAndMakeVisible(velDownBtn_);

        velUpBtn_.setButtonText("Vel + (V)");
        velUpBtn_.setWantsKeyboardFocus(false);
        velUpBtn_.onClick = [this]() { changeVelocity(15); };
        addAndMakeVisible(velUpBtn_);

        channelCombo_.setWantsKeyboardFocus(false);
        for (int ch = 1; ch <= 16; ++ch)
            channelCombo_.addItem("Ch " + juce::String(ch), ch);
        channelCombo_.setSelectedId(1, juce::dontSendNotification);
        channelCombo_.onChange = [this]() {
            releaseAllNotes();
            midiChannel_ = std::clamp(channelCombo_.getSelectedId(), 1, 16);
            grabKeyboardFocus();
        };
        addAndMakeVisible(channelCombo_);

        statusLabel_.setFont(Typography::bold(11.5f));
        statusLabel_.setColour(juce::Label::textColourId, Palette::text);
        statusLabel_.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(statusLabel_);

        updateStatusText();
        setSize(640, 196);
    }

    ~ContentComponent() override
    {
        stopTimer();
        releaseAllNotes();
    }

    void releaseAllNotes()
    {
        const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
        for (const auto& [keyCode, note] : activeKeyNotes_)
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(note), 0);
        activeKeyNotes_.clear();

        if (mouseNote_ >= 0)
        {
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mouseNote_), 0);
            mouseNote_ = -1;
        }

        if (sustainHeld_)
        {
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0xB0 | ch), 64, 0);
            sustainHeld_ = false;
        }
        repaint();
    }

    void focusLost(FocusChangeType) override
    {
        releaseAllNotes();
    }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop(kTopBarH).reduced(8, 5);
        octDownBtn_.setBounds(top.removeFromLeft(66));
        top.removeFromLeft(4);
        octUpBtn_.setBounds(top.removeFromLeft(66));
        top.removeFromLeft(12);
        velDownBtn_.setBounds(top.removeFromLeft(64));
        top.removeFromLeft(4);
        velUpBtn_.setBounds(top.removeFromLeft(64));
        top.removeFromLeft(12);
        channelCombo_.setBounds(top.removeFromLeft(68));
        top.removeFromLeft(8);
        statusLabel_.setBounds(top);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::surface);

        // Top bar divider
        g.setColour(Palette::panelHeader);
        g.fillRect(0, 0, getWidth(), kTopBarH);
        g.setColour(Palette::gridLine);
        g.drawHorizontalLine(kTopBarH - 1, 0.0f, static_cast<float>(getWidth()));

        // Hint strip at bottom
        const int hintY = getHeight() - kHintBarH;
        g.setColour(Palette::panelBackground);
        g.fillRect(0, hintY, getWidth(), kHintBarH);
        g.setColour(Palette::gridLine);
        g.drawHorizontalLine(hintY, 0.0f, static_cast<float>(getWidth()));
        g.setFont(Typography::regular(10.5f));
        g.setColour(Palette::textDim);
        g.drawText("Play: A-K / W-P   |   Octave: Z / X   |   Velocity: C / V   |   Sustain: Tab" +
                       juce::String(sustainHeld_ ? "  [SUSTAIN ON]" : ""),
                   8, hintY, getWidth() - 16, kHintBarH, juce::Justification::centredLeft);

        const auto keysArea = keyboardArea();
        const int baseNote = baseMidiNote();
        const float whiteW = static_cast<float>(keysArea.getWidth()) / static_cast<float>(kNumWhiteKeys);
        const float whiteH = static_cast<float>(keysArea.getHeight());
        const float blackW = whiteW * 0.60f;
        const float blackH = whiteH * 0.60f;

        // 1. Draw white keys
        int whiteIdx = 0;
        for (int semi = 0; semi < kTotalSemitones; ++semi)
        {
            if (isBlackSemitone(semi))
                continue;

            const int midiNote = baseNote + semi;
            const bool active = isNoteActive(midiNote);
            const float x = static_cast<float>(keysArea.getX()) + static_cast<float>(whiteIdx) * whiteW;
            const juce::Rectangle<float> r(x, static_cast<float>(keysArea.getY()), whiteW, whiteH);

            g.setColour(active ? juce::Colour(0xff8b5cf6) : Palette::tone(0xffe6e8ef));
            g.fillRoundedRectangle(r.reduced(0.8f, 0.0f), 3.0f);
            g.setColour(Palette::tone(0xff23262f));
            g.drawRoundedRectangle(r.reduced(0.8f, 0.0f), 3.0f, 1.0f);

            // Octave C label
            if (midiNote % 12 == 0)
            {
                g.setFont(Typography::bold(9.5f));
                g.setColour(active ? Palette::onColour(juce::Colour(0xff8b5cf6)) : Palette::tone(0xff4b5563));
                g.drawText(midiNoteName(midiNote), r.withTop(r.getBottom() - 36.0f).withHeight(14.0f).toNearestInt(),
                           juce::Justification::centred, false);
            }

            // Computer key cap label
            if (const char* cap = keyCapForSemitone(semi))
            {
                g.setFont(Typography::bold(11.0f));
                g.setColour(active ? Palette::onColour(juce::Colour(0xff8b5cf6)) : Palette::tone(0xff1f2430));
                g.drawText(cap, r.withTop(r.getBottom() - 22.0f).withHeight(18.0f).toNearestInt(),
                           juce::Justification::centred, false);
            }

            ++whiteIdx;
        }

        // 2. Draw black keys on top
        whiteIdx = 0;
        for (int semi = 0; semi < kTotalSemitones; ++semi)
        {
            if (!isBlackSemitone(semi))
            {
                ++whiteIdx;
                continue;
            }

            const int midiNote = baseNote + semi;
            const bool active = isNoteActive(midiNote);
            const float boundaryX = static_cast<float>(keysArea.getX()) + static_cast<float>(whiteIdx) * whiteW;
            const juce::Rectangle<float> r(boundaryX - blackW * 0.5f, static_cast<float>(keysArea.getY()), blackW, blackH);

            g.setColour(active ? juce::Colour(0xffa78bfa) : Palette::tone(0xff1b1d24));
            g.fillRoundedRectangle(r, 3.0f);
            g.setColour(active ? Palette::onColour(juce::Colour(0xffa78bfa)).withAlpha(0.75f) : Palette::tone(0xff0d0f14));
            g.drawRoundedRectangle(r, 3.0f, 1.0f);

            if (const char* cap = keyCapForSemitone(semi))
            {
                g.setFont(Typography::bold(10.0f));
                g.setColour(active ? Palette::onColour(juce::Colour(0xffa78bfa)) : Palette::tone(0xffd1d5db));
                g.drawText(cap, r.withTop(r.getBottom() - 20.0f).withHeight(16.0f).toNearestInt(),
                           juce::Justification::centred, false);
            }
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        // Consume mapped keys & control keys so they don't trigger OS beep or bubble to main window
        const int code = std::toupper(key.getKeyCode());
        const auto chChar = static_cast<int>(juce::CharacterFunctions::toUpperCase(key.getTextCharacter()));
        if (code == 'Z') { changeOctave(-1); return true; }
        if (code == 'X') { changeOctave(1); return true; }
        if (code == 'C') { changeVelocity(-15); return true; }
        if (code == 'V') { changeVelocity(15); return true; }
        if (key == juce::KeyPress::tabKey)
        {
            syncKeyboardState();
            return true;
        }
        for (const auto& m : kKeyMappings)
        {
            if (code == m.keyCode || chChar == m.keyCode ||
                (m.altKeyCode != 0 && (key.getKeyCode() == m.altKeyCode || key.getTextCharacter() == static_cast<juce::juce_wchar>(m.altKeyCode))))
            {
                // Ensure immediate trigger even if OS key-state table lagged behind keyPressed
                if (activeKeyNotes_.find(m.keyCode) == activeKeyNotes_.end())
                {
                    const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
                    const int note = std::clamp(baseMidiNote() + m.semitoneOffset, 0, 127);
                    activeKeyNotes_[m.keyCode] = note;
                    lastNote_ = note;
                    engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x90 | ch),
                                            static_cast<std::uint8_t>(note),
                                            static_cast<std::uint8_t>(velocity_));
                    updateStatusText();
                    repaint();
                }
                return true;
            }
        }
        return false;
    }

    bool keyStateChanged(bool /*isKeyDown*/) override
    {
        return syncKeyboardState();
    }

    void timerCallback() override
    {
        if (!activeKeyNotes_.empty() || sustainHeld_)
            syncKeyboardState();
    }

    bool syncKeyboardState()
    {
        bool anyChange = false;
        const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
        const int baseNote = baseMidiNote();

        // Sustain pedal on Tab key
        const bool tabNow = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::tabKey);
        if (tabNow != sustainHeld_)
        {
            sustainHeld_ = tabNow;
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0xB0 | ch), 64, sustainHeld_ ? 127 : 0);
            anyChange = true;
        }

        // Check all musical typing keys for press / release transitions
        for (const auto& m : kKeyMappings)
        {
            const bool downNow = isMappingDown(m);
            const auto it = activeKeyNotes_.find(m.keyCode);
            const bool wasDown = (it != activeKeyNotes_.end());

            if (downNow && !wasDown)
            {
                const int note = std::clamp(baseNote + m.semitoneOffset, 0, 127);
                activeKeyNotes_[m.keyCode] = note;
                lastNote_ = note;
                engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x90 | ch),
                                        static_cast<std::uint8_t>(note),
                                        static_cast<std::uint8_t>(velocity_));
                anyChange = true;
            }
            else if (!downNow && wasDown)
            {
                const int note = it->second;
                activeKeyNotes_.erase(it);
                engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch),
                                        static_cast<std::uint8_t>(note), 0);
                anyChange = true;
            }
        }

        if (anyChange)
        {
            updateStatusText();
            repaint();
        }
        return anyChange;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        const int note = hitTestNote(e.getPosition());
        if (note >= 0)
            triggerMouseNote(note);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int note = hitTestNote(e.getPosition());
        if (note != mouseNote_)
        {
            if (note >= 0)
                triggerMouseNote(note);
            else
                releaseMouseNote();
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        releaseMouseNote();
    }

private:
    static constexpr int kTopBarH = 34;
    static constexpr int kHintBarH = 22;
    static constexpr int kTotalSemitones = 25; // 2 full octaves (C..C+2)
    static constexpr int kNumWhiteKeys = 15;   // C D E F G A B C D E F G A B C

    juce::Rectangle<int> keyboardArea() const noexcept
    {
        return {6, kTopBarH + 4, std::max(10, getWidth() - 12), std::max(40, getHeight() - kTopBarH - kHintBarH - 8)};
    }

    int baseMidiNote() const noexcept
    {
        return std::clamp((octave_ + 1) * 12, 0, 108);
    }

    bool isNoteActive(int midiNote) const noexcept
    {
        if (mouseNote_ == midiNote)
            return true;
        for (const auto& [k, n] : activeKeyNotes_)
            if (n == midiNote)
                return true;
        return false;
    }

    static const char* keyCapForSemitone(int semi) noexcept
    {
        for (const auto& m : kKeyMappings)
            if (m.semitoneOffset == semi)
                return m.label;
        return nullptr;
    }

    int hitTestNote(juce::Point<int> pt) const noexcept
    {
        const auto area = keyboardArea();
        if (!area.contains(pt))
            return -1;

        const int baseNote = baseMidiNote();
        const float whiteW = static_cast<float>(area.getWidth()) / static_cast<float>(kNumWhiteKeys);
        const float blackW = whiteW * 0.60f;
        const float blackH = static_cast<float>(area.getHeight()) * 0.60f;
        const float fx = static_cast<float>(pt.x);
        const float fy = static_cast<float>(pt.y);

        // Check black keys first (they sit on top)
        if (fy <= static_cast<float>(area.getY()) + blackH)
        {
            int whiteIdx = 0;
            for (int semi = 0; semi < kTotalSemitones; ++semi)
            {
                if (!isBlackSemitone(semi))
                {
                    ++whiteIdx;
                    continue;
                }
                const float bx = static_cast<float>(area.getX()) + static_cast<float>(whiteIdx) * whiteW;
                if (fx >= bx - blackW * 0.5f && fx <= bx + blackW * 0.5f)
                    return std::clamp(baseNote + semi, 0, 127);
            }
        }

        // White keys
        int whiteIdx = 0;
        for (int semi = 0; semi < kTotalSemitones; ++semi)
        {
            if (isBlackSemitone(semi))
                continue;
            const float x0 = static_cast<float>(area.getX()) + static_cast<float>(whiteIdx) * whiteW;
            if (fx >= x0 && fx <= x0 + whiteW)
                return std::clamp(baseNote + semi, 0, 127);
            ++whiteIdx;
        }
        return -1;
    }

    void triggerMouseNote(int note)
    {
        const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
        if (mouseNote_ >= 0)
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mouseNote_), 0);
        mouseNote_ = note;
        lastNote_ = note;
        engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x90 | ch),
                                static_cast<std::uint8_t>(note),
                                static_cast<std::uint8_t>(velocity_));
        updateStatusText();
        repaint();
    }

    void releaseMouseNote()
    {
        if (mouseNote_ >= 0)
        {
            const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mouseNote_), 0);
            mouseNote_ = -1;
            repaint();
        }
    }

    void changeOctave(int delta)
    {
        const int next = std::clamp(octave_ + delta, 0, 7);
        if (next != octave_)
        {
            releaseAllNotes();
            octave_ = next;
            updateStatusText();
            repaint();
        }
    }

    void changeVelocity(int delta)
    {
        velocity_ = std::clamp(velocity_ + delta, 15, 127);
        updateStatusText();
        repaint();
    }

    void updateStatusText()
    {
        juce::String txt = "Oct " + juce::String(octave_) + " (" + midiNoteName(baseMidiNote()) + ")  |  Vel " + juce::String(velocity_);
        if (lastNote_ >= 0)
            txt += "  |  " + midiNoteName(lastNote_);
        statusLabel_.setText(txt, juce::dontSendNotification);
    }

    AudioEngine& engine_;
    juce::TextButton octDownBtn_;
    juce::TextButton octUpBtn_;
    juce::TextButton velDownBtn_;
    juce::TextButton velUpBtn_;
    juce::ComboBox channelCombo_;
    juce::Label statusLabel_;

    int octave_ = 3; // Starts at C3 (MIDI 48)
    int velocity_ = 100;
    int midiChannel_ = 1;
    int lastNote_ = -1;
    int mouseNote_ = -1;
    bool sustainHeld_ = false;
    std::unordered_map<int, int> activeKeyNotes_;
};

VirtualMidiKeyboardWindow::VirtualMidiKeyboardWindow(AudioEngine& engine, std::function<void()> onClose)
    : juce::DocumentWindow("Virtual MIDI Keyboard",
                           Palette::surface,
                           juce::DocumentWindow::minimiseButton | juce::DocumentWindow::closeButton)
    , onClose_(std::move(onClose))
{
    auto comp = std::make_unique<ContentComponent>(engine);
    content_ = comp.get();
    setUsingNativeTitleBar(true);
    setContentOwned(comp.release(), true);
    setResizable(true, false);
    setResizeLimits(520, 170, 1100, 260);
    setAlwaysOnTop(true);
    centreWithSize(getWidth(), getHeight());
    activeInstance_ = this;
    setVisible(true);
    focusKeyboard();
}

VirtualMidiKeyboardWindow::~VirtualMidiKeyboardWindow()
{
    if (activeInstance_ == this)
        activeInstance_ = nullptr;
}

void VirtualMidiKeyboardWindow::closeButtonPressed()
{
    if (content_ != nullptr)
        content_->releaseAllNotes();
    if (onClose_)
        onClose_();
}

void VirtualMidiKeyboardWindow::focusKeyboard()
{
    toFront(true);
    if (content_ != nullptr)
        content_->grabKeyboardFocus();
}

bool VirtualMidiKeyboardWindow::handleForwardedKeyPressed(const juce::KeyPress& key)
{
    if (content_ == nullptr || !isVisible())
        return false;
    return content_->keyPressed(key);
}

bool VirtualMidiKeyboardWindow::handleForwardedKeyStateChanged(bool isKeyDown)
{
    if (content_ == nullptr || !isVisible())
        return false;
    return content_->keyStateChanged(isKeyDown);
}

} // namespace trami
