#include "ui/VirtualMidiKeyboardWindow.h"

#include "ui/TramiLookAndFeel.h"

#include <algorithm>
#include <array>
#include <unordered_map>

namespace trami
{

namespace
{

enum class KeyboardLayout
{
    Qwerty = 1,
    Qwertz = 2,
    Azerty = 3
};

struct KeyMapping
{
    int keyCode;
    int altKeyCode; ///< Secondary keyCode / lowercase Unicode codepoint
    const char* label;
    int semitoneOffset;
};

struct LayoutSpec
{
    std::array<KeyMapping, 18> keys;
    int octDownKey;
    const char* octDownLabel;
    int octUpKey;
    const char* octUpLabel;
    int velDownKey;
    const char* velDownLabel;
    int velUpKey;
    const char* velUpLabel;
    const char* playRangeHint;
};

const LayoutSpec& layoutSpecFor(KeyboardLayout layout) noexcept
{
    static const LayoutSpec kQwerty = {
        {{
            {'A', 'a', "A", 0},       // C
            {'W', 'w', "W", 1},       // C#
            {'S', 's', "S", 2},       // D
            {'E', 'e', "E", 3},       // D#
            {'D', 'd', "D", 4},       // E
            {'F', 'f', "F", 5},       // F
            {'T', 't', "T", 6},       // F#
            {'G', 'g', "G", 7},       // G
            {'Y', 'y', "Y", 8},       // G#
            {'H', 'h', "H", 9},       // A
            {'U', 'u', "U", 10},      // A#
            {'J', 'j', "J", 11},      // B
            {'K', 'k', "K", 12},      // C+1
            {'O', 'o', "O", 13},      // C#+1
            {'L', 'l', "L", 14},      // D+1
            {'P', 'p', "P", 15},      // D#+1
            {';', ':', ";", 16},      // E+1
            {'\'', '"', "'", 17}      // F+1
        }},
        'Z', "Z", 'X', "X", 'C', "C", 'V', "V", "A-' / W-P"
    };

    static const LayoutSpec kQwertz = {
        {{
            {'A', 'a', "A", 0},           // C
            {'W', 'w', "W", 1},           // C#
            {'S', 's', "S", 2},           // D
            {'E', 'e', "E", 3},           // D#
            {'D', 'd', "D", 4},           // E
            {'F', 'f', "F", 5},           // F
            {'T', 't', "T", 6},           // F#
            {'G', 'g', "G", 7},           // G
            {'Z', 'z', "Z", 8},           // G# (Z on QWERTZ)
            {'H', 'h', "H", 9},           // A
            {'U', 'u', "U", 10},          // A#
            {'J', 'j', "J", 11},          // B
            {'K', 'k', "K", 12},          // C+1
            {'O', 'o', "O", 13},          // C#+1
            {'L', 'l', "L", 14},          // D+1
            {'P', 'p', "P", 15},          // D#+1
            {0xD6, 0xF6, "\xc3\x96", 16}, // E+1 (Ö)
            {0xC4, 0xE4, "\xc3\x84", 17}  // F+1 (Ä)
        }},
        'Y', "Y", 'X', "X", 'C', "C", 'V', "V", "A-\xc3\x84 / W-P"
    };

    static const LayoutSpec kAzerty = {
        {{
            {'Q', 'q', "Q", 0},           // C
            {'Z', 'z', "Z", 1},           // C#
            {'S', 's', "S", 2},           // D
            {'E', 'e', "E", 3},           // D#
            {'D', 'd', "D", 4},           // E
            {'F', 'f', "F", 5},           // F
            {'T', 't', "T", 6},           // F#
            {'G', 'g', "G", 7},           // G
            {'Y', 'y', "Y", 8},           // G#
            {'H', 'h', "H", 9},           // A
            {'U', 'u', "U", 10},          // A#
            {'J', 'j', "J", 11},          // B
            {'K', 'k', "K", 12},          // C+1
            {'O', 'o', "O", 13},          // C#+1
            {'L', 'l', "L", 14},          // D+1
            {'P', 'p', "P", 15},          // D#+1
            {'M', 'm', "M", 16},          // E+1
            {0xD9, 0xF9, "\xc3\x99", 17}  // F+1 (Ù)
        }},
        'W', "W", 'X', "X", 'C', "C", 'V', "V", "Q-\xc3\x99 / Z-P"
    };

    switch (layout)
    {
        case KeyboardLayout::Qwertz: return kQwertz;
        case KeyboardLayout::Azerty: return kAzerty;
        case KeyboardLayout::Qwerty:
        default:                     return kQwerty;
    }
}

KeyboardLayout detectDefaultKeyboardLayout()
{
    const auto region = juce::SystemStats::getUserRegion().toUpperCase();
    const auto lang = juce::SystemStats::getDisplayLanguage().toLowerCase();
    if (region == "DE" || region == "AT" || region == "CH" || lang.startsWith("de"))
        return KeyboardLayout::Qwertz;
    if (region == "FR" || region == "BE" || lang.startsWith("fr"))
        return KeyboardLayout::Azerty;
    return KeyboardLayout::Qwerty;
}

bool isMappingDown(const KeyMapping& m) noexcept
{
    if (juce::KeyPress::isKeyCurrentlyDown(m.keyCode))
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

/// Tactile segmented pill stepper button for the Virtual MIDI Keyboard toolbar.
class PillStepButton final : public juce::Button
{
public:
    enum class Side { Left, Right };

    PillStepButton(const juce::String& symbol, Side side, const juce::String& tooltip)
        : juce::Button(symbol), side_(side)
    {
        setWantsKeyboardFocus(false);
        setTooltip(tooltip);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat().reduced(0.5f);
        juce::Path p;
        const float r = 5.0f;
        p.addRoundedRectangle(b.getX(), b.getY(), b.getWidth(), b.getHeight(), r, r,
                              side_ == Side::Left, side_ == Side::Right,
                              side_ == Side::Left, side_ == Side::Right);

        const juce::Colour fill = down
            ? Palette::accent.withAlpha(0.38f)
            : (highlighted ? Palette::surface.brighter(0.14f) : Palette::surface.brighter(0.05f));
        g.setColour(fill);
        g.fillPath(p);

        g.setColour(down ? Palette::accent : Palette::gridLine.brighter(0.18f));
        g.strokePath(p, juce::PathStrokeType(1.0f));

        g.setColour(down ? Palette::accent : (highlighted ? Palette::text : Palette::textDim.brighter(0.25f)));
        g.setFont(Typography::bold(13.0f));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    }

private:
    Side side_;
};

} // namespace

class VirtualMidiKeyboardWindow::ContentComponent : public juce::Component, private juce::Timer
{
public:
    explicit ContentComponent(AudioEngine& engine)
        : engine_(engine)
        , layout_(detectDefaultKeyboardLayout())
    {
        setWantsKeyboardFocus(true);
        startTimerHz(60);

        octDownBtn_ = std::make_unique<PillStepButton>("-", PillStepButton::Side::Left, "Octave Down");
        octDownBtn_->onClick = [this]() { changeOctave(-1); };
        addAndMakeVisible(octDownBtn_.get());

        octUpBtn_ = std::make_unique<PillStepButton>("+", PillStepButton::Side::Right, "Octave Up");
        octUpBtn_->onClick = [this]() { changeOctave(1); };
        addAndMakeVisible(octUpBtn_.get());

        velDownBtn_ = std::make_unique<PillStepButton>("-", PillStepButton::Side::Left, "Velocity Down");
        velDownBtn_->onClick = [this]() { changeVelocity(-15); };
        addAndMakeVisible(velDownBtn_.get());

        velUpBtn_ = std::make_unique<PillStepButton>("+", PillStepButton::Side::Right, "Velocity Up");
        velUpBtn_->onClick = [this]() { changeVelocity(15); };
        addAndMakeVisible(velUpBtn_.get());

        layoutCombo_.setWantsKeyboardFocus(false);
        layoutCombo_.setTooltip("Computer keyboard layout (QWERTY / QWERTZ / AZERTY)");
        layoutCombo_.addItem("QWERTY", static_cast<int>(KeyboardLayout::Qwerty));
        layoutCombo_.addItem("QWERTZ", static_cast<int>(KeyboardLayout::Qwertz));
        layoutCombo_.addItem("AZERTY", static_cast<int>(KeyboardLayout::Azerty));
        layoutCombo_.setSelectedId(static_cast<int>(layout_), juce::dontSendNotification);
        layoutCombo_.onChange = [this]() {
            releaseAllNotes();
            const int id = layoutCombo_.getSelectedId();
            if (id == static_cast<int>(KeyboardLayout::Qwertz))      layout_ = KeyboardLayout::Qwertz;
            else if (id == static_cast<int>(KeyboardLayout::Azerty)) layout_ = KeyboardLayout::Azerty;
            else                                                     layout_ = KeyboardLayout::Qwerty;
            updateLayoutTooltips();
            repaint();
            grabKeyboardFocus();
        };
        addAndMakeVisible(layoutCombo_);

        channelCombo_.setWantsKeyboardFocus(false);
        channelCombo_.setTooltip("MIDI output channel (1-16)");
        for (int ch = 1; ch <= 16; ++ch)
            channelCombo_.addItem("Ch " + juce::String(ch), ch);
        channelCombo_.setSelectedId(1, juce::dontSendNotification);
        channelCombo_.onChange = [this]() {
            releaseAllNotes();
            midiChannel_ = std::clamp(channelCombo_.getSelectedId(), 1, 16);
            grabKeyboardFocus();
        };
        addAndMakeVisible(channelCombo_);

        updateLayoutTooltips();
        setSize(720, 210);
    }

    ~ContentComponent() override
    {
        stopTimer();
        releaseAllNotes();
    }

    void setTargetTrack(int trackIndex, const juce::String& trackName, int midiInputChannel, bool isDrumMode)
    {
        const bool trackChanged = (targetTrack_ != trackIndex);
        if (trackChanged)
            releaseAllNotes();

        const bool wasDrum = isDrumMode_;
        targetTrack_ = trackIndex;
        trackName_ = trackName;
        isDrumMode_ = isDrumMode;

        if (midiInputChannel >= 1 && midiInputChannel <= 16 && midiChannel_ != midiInputChannel)
        {
            if (!trackChanged)
                releaseAllNotes();
            midiChannel_ = midiInputChannel;
            channelCombo_.setSelectedId(midiChannel_, juce::dontSendNotification);
        }

        if (isDrumMode_ && !wasDrum)
        {
            savedMelodicOctave_ = octave_;
            octave_ = 2; // C2 (MIDI 36 = GM Kick)
        }
        else if (!isDrumMode_ && wasDrum)
        {
            octave_ = savedMelodicOctave_;
        }

        repaint();
    }

    void releaseAllNotes()
    {
        const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
        for (const auto& [keyCode, note] : activeKeyNotes_)
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(note), 0, targetTrack_);
        activeKeyNotes_.clear();

        if (mouseNote_ >= 0)
        {
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mouseNote_), 0, targetTrack_);
            mouseNote_ = -1;
        }

        if (sustainHeld_)
        {
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0xB0 | ch), 64, 0, targetTrack_);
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
        auto top = getLocalBounds().removeFromTop(kTopBarH).reduced(10, 7);

        // Octave pill stepper: [-] [ OCT 3 (C3) ] [+]
        octDownBtn_->setBounds(top.removeFromLeft(24));
        octReadoutBounds_ = top.removeFromLeft(74);
        octUpBtn_->setBounds(top.removeFromLeft(24));
        top.removeFromLeft(10);

        // Velocity pill stepper: [-] [ VEL 100 ] [+]
        velDownBtn_->setBounds(top.removeFromLeft(24));
        velReadoutBounds_ = top.removeFromLeft(68);
        velUpBtn_->setBounds(top.removeFromLeft(24));
        top.removeFromLeft(10);

        // Layout & Channel selectors
        layoutCombo_.setBounds(top.removeFromLeft(84));
        top.removeFromLeft(6);
        channelCombo_.setBounds(top.removeFromLeft(64));
        top.removeFromLeft(10);

        // Remaining right area for Track + Live Note pill
        statusBadgeBounds_ = top;
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::tone(0xff101218));

        // Top control bar with subtle vertical gradient
        {
            juce::ColourGradient barGrad(Palette::panelHeader.brighter(0.05f), 0.0f, 0.0f,
                                         Palette::panelBackground, 0.0f, static_cast<float>(kTopBarH), false);
            g.setGradientFill(barGrad);
            g.fillRect(0, 0, getWidth(), kTopBarH);
            g.setColour(Palette::gridLine);
            g.drawHorizontalLine(kTopBarH - 1, 0.0f, static_cast<float>(getWidth()));
        }

        // Draw center readout segments for Octave & Velocity pill steppers
        auto drawStepperCenter = [&](const juce::Rectangle<int>& r, const juce::String& text, float fillFrac)
        {
            const auto rf = r.toFloat().reduced(0.0f, 0.5f);
            g.setColour(Palette::panelBackground.darker(0.12f));
            g.fillRect(rf);
            if (fillFrac > 0.0f)
            {
                g.setColour(Palette::accent.withAlpha(0.18f));
                g.fillRect(rf.withWidth(rf.getWidth() * std::clamp(fillFrac, 0.0f, 1.0f)));
            }
            g.setColour(Palette::gridLine.brighter(0.18f));
            g.drawHorizontalLine(r.getY(), rf.getX(), rf.getRight());
            g.drawHorizontalLine(r.getBottom() - 1, rf.getX(), rf.getRight());

            g.setColour(Palette::text);
            g.setFont(Typography::small(true));
            g.drawText(text, r, juce::Justification::centred, false);
        };

        drawStepperCenter(octReadoutBounds_, "OCT " + juce::String(octave_) + " (" + midiNoteName(baseMidiNote()) + ")", 0.0f);
        drawStepperCenter(velReadoutBounds_, "VEL " + juce::String(velocity_), static_cast<float>(velocity_) / 127.0f);

        // Right-aligned Track + Last Note badge
        if (statusBadgeBounds_.getWidth() > 40)
        {
            const auto bf = statusBadgeBounds_.toFloat().reduced(0.0f, 0.5f);
            g.setColour(Palette::surface.withAlpha(0.75f));
            g.fillRoundedRectangle(bf, 5.0f);
            g.setColour(Palette::gridLine.brighter(0.12f));
            g.drawRoundedRectangle(bf, 5.0f, 1.0f);

            auto inner = statusBadgeBounds_.reduced(8, 0);
            if (lastNote_ >= 0)
            {
                auto noteBox = inner.removeFromRight(36).reduced(0, 3);
                g.setColour(Palette::accent.withAlpha(0.24f));
                g.fillRoundedRectangle(noteBox.toFloat(), 4.0f);
                g.setColour(Palette::accent);
                g.setFont(Typography::small(true));
                g.drawText(midiNoteName(lastNote_), noteBox, juce::Justification::centred, false);
                inner.removeFromRight(4);
            }

            // Active status dot
            const float dotR = 3.2f;
            const float dotX = static_cast<float>(inner.getX()) + dotR;
            const float dotY = static_cast<float>(inner.getCentreY());
            g.setColour(targetTrack_ >= 0 ? Palette::accent : Palette::textDim.withAlpha(0.6f));
            g.fillEllipse(dotX - dotR, dotY - dotR, dotR * 2.0f, dotR * 2.0f);
            inner.removeFromLeft(11);

            juce::String trackTxt = trackName_.isNotEmpty()
                ? (trackName_ + (isDrumMode_ ? " [Drum]" : ""))
                : "Armed MIDI Tracks";
            g.setColour(Palette::text);
            g.setFont(Typography::small(true));
            g.drawText(trackTxt, inner, juce::Justification::centredLeft, true);
        }

        // Hint strip at bottom
        const int hintY = getHeight() - kHintBarH;
        g.setColour(Palette::panelBackground);
        g.fillRect(0, hintY, getWidth(), kHintBarH);
        g.setColour(Palette::gridLine);
        g.drawHorizontalLine(hintY, 0.0f, static_cast<float>(getWidth()));

        const auto& spec = layoutSpecFor(layout_);
        const juce::String hintText =
            "Play: " + juce::String::fromUTF8(spec.playRangeHint) +
            "   |   Octave: " + juce::String(spec.octDownLabel) + " / " + juce::String(spec.octUpLabel) +
            "   |   Velocity: " + juce::String(spec.velDownLabel) + " / " + juce::String(spec.velUpLabel) +
            "   |   Sustain: Tab" + (sustainHeld_ ? "   [SUSTAIN ON]" : "");
        g.setFont(Typography::small(false));
        g.setColour(sustainHeld_ ? Palette::accent : Palette::textDim);
        g.drawText(hintText, 10, hintY, getWidth() - 20, kHintBarH, juce::Justification::centredLeft, true);

        // Recessed dark keybed frame
        const auto keysArea = keyboardArea();
        g.setColour(juce::Colour(0xff090b0f));
        g.fillRoundedRectangle(keysArea.expanded(2, 2).toFloat(), 5.0f);

        const int baseNote = baseMidiNote();
        const float whiteW = static_cast<float>(keysArea.getWidth()) / static_cast<float>(kNumWhiteKeys);
        const float whiteH = static_cast<float>(keysArea.getHeight());
        const float blackW = whiteW * 0.60f;
        const float blackH = whiteH * 0.59f;

        // 1. Draw sculpted white keys
        int whiteIdx = 0;
        for (int semi = 0; semi < kTotalSemitones; ++semi)
        {
            if (isBlackSemitone(semi))
                continue;

            const int midiNote = baseNote + semi;
            const bool active = isNoteActive(midiNote);
            const bool hovered = (!active && hoverNote_ == midiNote);
            const float x = static_cast<float>(keysArea.getX()) + static_cast<float>(whiteIdx) * whiteW;
            const juce::Rectangle<float> r(x + 0.9f, static_cast<float>(keysArea.getY()), whiteW - 1.8f, whiteH);

            juce::Path keyPath;
            keyPath.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(),
                                        4.5f, 4.5f, false, false, true, true);

            if (active)
            {
                juce::ColourGradient grad(Palette::accent.darker(0.12f), r.getX(), r.getY(),
                                          Palette::accent.brighter(0.22f), r.getX(), r.getBottom(), false);
                g.setGradientFill(grad);
            }
            else
            {
                const juce::Colour topCol = hovered ? juce::Colour(0xffffffff) : juce::Colour(0xfff4f6fb);
                const juce::Colour botCol = hovered ? juce::Colour(0xffe5e9f4) : juce::Colour(0xffd6dbe7);
                juce::ColourGradient grad(topCol, r.getX(), r.getY(), botCol, r.getX(), r.getBottom(), false);
                g.setGradientFill(grad);
            }
            g.fillPath(keyPath);

            // Subtle bottom lip shadow on unpressed white keys for 3D depth
            if (!active)
            {
                g.setColour(juce::Colour(0xffaeb5c6).withAlpha(0.55f));
                g.fillRect(r.getX() + 1.0f, r.getBottom() - 3.0f, r.getWidth() - 2.0f, 2.0f);
            }

            g.setColour(active ? Palette::accent.darker(0.35f) : juce::Colour(0xff1d2028));
            g.strokePath(keyPath, juce::PathStrokeType(1.0f));

            // Octave C label
            if (midiNote % 12 == 0)
            {
                g.setFont(Typography::bold(9.5f));
                g.setColour(active ? Palette::onColour(Palette::accent).withAlpha(0.9f) : juce::Colour(0xff525b6e));
                g.drawText(midiNoteName(midiNote), r.withTop(r.getBottom() - 40.0f).withHeight(14.0f).toNearestInt(),
                           juce::Justification::centred, false);
            }

            // Tactile keycap pill label
            if (const char* cap = keyCapForSemitone(semi))
            {
                const auto capRect = juce::Rectangle<float>(r.getCentreX() - 10.5f, r.getBottom() - 24.0f, 21.0f, 17.0f);
                g.setColour(active ? Palette::onColour(Palette::accent).withAlpha(0.20f)
                                   : juce::Colour(0xff1e2432).withAlpha(0.11f));
                g.fillRoundedRectangle(capRect, 4.0f);
                g.setFont(Typography::small(true));
                g.setColour(active ? Palette::onColour(Palette::accent) : juce::Colour(0xff1f2430));
                g.drawText(juce::String::fromUTF8(cap), capRect.toNearestInt(), juce::Justification::centred, false);
            }

            ++whiteIdx;
        }

        // Subtle shadow cast by top keybed lip onto white keys
        {
            juce::ColourGradient lipShadow(juce::Colours::black.withAlpha(0.45f),
                                           0.0f, static_cast<float>(keysArea.getY()),
                                           juce::Colours::transparentBlack,
                                           0.0f, static_cast<float>(keysArea.getY() + 7), false);
            g.setGradientFill(lipShadow);
            g.fillRect(keysArea.withHeight(7));
        }

        // 2. Draw sculpted 3D black keys on top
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
            const bool hovered = (!active && hoverNote_ == midiNote);
            const float boundaryX = static_cast<float>(keysArea.getX()) + static_cast<float>(whiteIdx) * whiteW;
            const juce::Rectangle<float> r(boundaryX - blackW * 0.5f, static_cast<float>(keysArea.getY()), blackW, blackH);

            // Soft drop shadow cast onto adjacent white keys
            g.setColour(juce::Colours::black.withAlpha(0.38f));
            g.fillRoundedRectangle(r.translated(1.2f, 2.2f), 3.5f);

            juce::Path keyPath;
            keyPath.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(),
                                        3.5f, 3.5f, false, false, true, true);

            if (active)
            {
                juce::ColourGradient grad(Palette::accent.brighter(0.25f), r.getX(), r.getY(),
                                          Palette::accent.darker(0.05f), r.getX(), r.getBottom(), false);
                g.setGradientFill(grad);
            }
            else
            {
                const juce::Colour topCol = hovered ? juce::Colour(0xff383e4d) : juce::Colour(0xff2c313d);
                const juce::Colour botCol = hovered ? juce::Colour(0xff1e222b) : juce::Colour(0xff14171f);
                juce::ColourGradient grad(topCol, r.getX(), r.getY(), botCol, r.getX(), r.getBottom(), false);
                g.setGradientFill(grad);
            }
            g.fillPath(keyPath);

            // Inner specular bevel face on unpressed black keys
            if (!active)
            {
                const auto face = r.reduced(2.2f, 0.0f).withTrimmedBottom(6.5f);
                g.setColour(juce::Colours::white.withAlpha(0.06f));
                g.fillRoundedRectangle(face, 2.0f);
            }

            g.setColour(active ? Palette::onColour(Palette::accent).withAlpha(0.75f) : juce::Colour(0xff08090d));
            g.strokePath(keyPath, juce::PathStrokeType(1.0f));

            if (const char* cap = keyCapForSemitone(semi))
            {
                g.setFont(Typography::bold(9.5f));
                g.setColour(active ? Palette::onColour(Palette::accent) : juce::Colour(0xffcbd5e1));
                g.drawText(juce::String::fromUTF8(cap), r.withTop(r.getBottom() - 20.0f).withHeight(15.0f).toNearestInt(),
                           juce::Justification::centred, false);
            }
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        // Let Cmd/Ctrl/Alt shortcuts (Cmd+S, Cmd+Z, Cmd+K, etc.) bubble to the main window
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
            return false;

        // Consume mapped keys & control keys so they don't trigger OS beep or bubble to main window
        const auto& spec = layoutSpecFor(layout_);
        const int code = std::toupper(key.getKeyCode());
        const auto chChar = static_cast<int>(juce::CharacterFunctions::toUpperCase(key.getTextCharacter()));

        if (code == spec.octDownKey || chChar == spec.octDownKey) { changeOctave(-1); return true; }
        if (code == spec.octUpKey   || chChar == spec.octUpKey)   { changeOctave(1);  return true; }
        if (code == spec.velDownKey || chChar == spec.velDownKey) { changeVelocity(-10); return true; }
        if (code == spec.velUpKey   || chChar == spec.velUpKey)   { changeVelocity(10);  return true; }
        if (key == juce::KeyPress::tabKey)
        {
            syncKeyboardState();
            return true;
        }
        for (const auto& m : spec.keys)
        {
            if (code == m.keyCode || chChar == m.keyCode ||
                (m.altKeyCode != 0 && (key.getKeyCode() == m.altKeyCode ||
                                       key.getTextCharacter() == static_cast<juce::juce_wchar>(m.altKeyCode) ||
                                       chChar == m.altKeyCode)))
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
                                            static_cast<std::uint8_t>(velocity_),
                                            targetTrack_);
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
        const auto& spec = layoutSpecFor(layout_);
        const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
        const int baseNote = baseMidiNote();

        // Sustain pedal on Tab key
        const bool tabNow = juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::tabKey);
        if (tabNow != sustainHeld_)
        {
            sustainHeld_ = tabNow;
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0xB0 | ch), 64, sustainHeld_ ? 127 : 0, targetTrack_);
            anyChange = true;
        }

        // Check all musical typing keys for press / release transitions
        for (const auto& m : spec.keys)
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
                                        static_cast<std::uint8_t>(velocity_),
                                        targetTrack_);
                anyChange = true;
            }
            else if (!downNow && wasDown)
            {
                const int note = it->second;
                activeKeyNotes_.erase(it);
                engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch),
                                        static_cast<std::uint8_t>(note), 0, targetTrack_);
                anyChange = true;
            }
        }

        if (anyChange)
            repaint();
        return anyChange;
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int n = hitTestNote(e.getPosition());
        if (n != hoverNote_)
        {
            hoverNote_ = n;
            setMouseCursor(n >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoverNote_ >= 0)
        {
            hoverNote_ = -1;
            setMouseCursor(juce::MouseCursor::NormalCursor);
            repaint();
        }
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
    static constexpr int kTopBarH = 38;
    static constexpr int kHintBarH = 22;
    static constexpr int kTotalSemitones = 25; // 2 full octaves (C..C+2)
    static constexpr int kNumWhiteKeys = 15;   // C D E F G A B C D E F G A B C

    juce::Rectangle<int> keyboardArea() const noexcept
    {
        return {8, kTopBarH + 5, std::max(10, getWidth() - 16), std::max(40, getHeight() - kTopBarH - kHintBarH - 10)};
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

    const char* keyCapForSemitone(int semi) const noexcept
    {
        for (const auto& m : layoutSpecFor(layout_).keys)
            if (m.semitoneOffset == semi)
                return m.label;
        return nullptr;
    }

    void updateLayoutTooltips()
    {
        const auto& spec = layoutSpecFor(layout_);
        octDownBtn_->setTooltip("Octave Down (" + juce::String(spec.octDownLabel) + ")");
        octUpBtn_->setTooltip("Octave Up (" + juce::String(spec.octUpLabel) + ")");
        velDownBtn_->setTooltip("Velocity Down (" + juce::String(spec.velDownLabel) + ")");
        velUpBtn_->setTooltip("Velocity Up (" + juce::String(spec.velUpLabel) + ")");
    }

    int hitTestNote(juce::Point<int> pt) const noexcept
    {
        const auto area = keyboardArea();
        if (!area.contains(pt))
            return -1;

        const int baseNote = baseMidiNote();
        const float whiteW = static_cast<float>(area.getWidth()) / static_cast<float>(kNumWhiteKeys);
        const float blackW = whiteW * 0.60f;
        const float blackH = static_cast<float>(area.getHeight()) * 0.59f;
        const float fx = static_cast<float>(pt.x);
        const float fy = static_cast<float>(pt.y);

        // Check black keys first (they sit on top of white keys)
        int whiteIdx = 0;
        for (int semi = 0; semi < kTotalSemitones; ++semi)
        {
            if (!isBlackSemitone(semi))
            {
                ++whiteIdx;
                continue;
            }
            const float boundaryX = static_cast<float>(area.getX()) + static_cast<float>(whiteIdx) * whiteW;
            const juce::Rectangle<float> r(boundaryX - blackW * 0.5f, static_cast<float>(area.getY()), blackW, blackH);
            if (r.contains(fx, fy))
                return std::clamp(baseNote + semi, 0, 127);
        }

        // Then check white keys
        whiteIdx = 0;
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
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mouseNote_), 0, targetTrack_);
        mouseNote_ = note;
        lastNote_ = note;
        engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x90 | ch),
                                static_cast<std::uint8_t>(note),
                                static_cast<std::uint8_t>(velocity_),
                                targetTrack_);
        repaint();
    }

    void releaseMouseNote()
    {
        if (mouseNote_ >= 0)
        {
            const std::uint8_t ch = static_cast<std::uint8_t>(midiChannel_ - 1);
            engine_.sendVirtualMidi(static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(mouseNote_), 0, targetTrack_);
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
            repaint();
        }
    }

    void changeVelocity(int delta)
    {
        velocity_ = std::clamp(velocity_ + delta, 15, 127);
        repaint();
    }

    AudioEngine& engine_;
    KeyboardLayout layout_ = KeyboardLayout::Qwerty;
    std::unique_ptr<PillStepButton> octDownBtn_;
    std::unique_ptr<PillStepButton> octUpBtn_;
    std::unique_ptr<PillStepButton> velDownBtn_;
    std::unique_ptr<PillStepButton> velUpBtn_;
    juce::ComboBox layoutCombo_;
    juce::ComboBox channelCombo_;
    juce::Rectangle<int> octReadoutBounds_;
    juce::Rectangle<int> velReadoutBounds_;
    juce::Rectangle<int> statusBadgeBounds_;

    int targetTrack_ = -1;
    juce::String trackName_;
    bool isDrumMode_ = false;
    int savedMelodicOctave_ = 3;
    int octave_ = 3; // Starts at C3 (MIDI 48)
    int velocity_ = 100;
    int midiChannel_ = 1;
    int lastNote_ = -1;
    int hoverNote_ = -1;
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
    setResizeLimits(580, 185, 1200, 280);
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

void VirtualMidiKeyboardWindow::releaseAllNotes()
{
    if (content_ != nullptr)
        content_->releaseAllNotes();
}

void VirtualMidiKeyboardWindow::setOnUnhandledKey(std::function<bool(const juce::KeyPress&)> cb)
{
    onUnhandledKey_ = std::move(cb);
}

bool VirtualMidiKeyboardWindow::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        closeButtonPressed();
        return true;
    }
    if (onUnhandledKey_ && onUnhandledKey_(key))
        return true;
    return juce::DocumentWindow::keyPressed(key);
}

void VirtualMidiKeyboardWindow::setTargetTrack(int trackIndex, const juce::String& trackName,
                                               int midiInputChannel, bool isDrumMode)
{
    if (content_ != nullptr)
        content_->setTargetTrack(trackIndex, trackName, midiInputChannel, isDrumMode);
    if (trackIndex >= 0 && trackName.isNotEmpty())
        setName("Virtual MIDI Keyboard - " + trackName);
    else
        setName("Virtual MIDI Keyboard");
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
