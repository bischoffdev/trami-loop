#include "ui/PianoRollPanel.h"

#include "model/Timing.h"
#include "ui/TramiLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace trami
{

PianoRollPanel::PianoRollPanel(Song& song, AudioEngine& engine, PatternId patternId, MidiChangedCallback onMidiChanged)
    : song_(song)
    , engine_(engine)
    , patternId_(patternId)
    , onMidiChanged_(std::move(onMidiChanged))
{
    setWantsKeyboardFocus(true);

    titleLabel_.setFont(Typography::bold(11.5f));
    titleLabel_.setColour(juce::Label::textColourId, Palette::text);
    titleLabel_.setText("No MIDI clip selected", juce::dontSendNotification);
    addAndMakeVisible(titleLabel_);

    gridCombo_.addItem("1/4", 1);
    gridCombo_.addItem("1/8", 2);
    gridCombo_.addItem("1/16", 3);
    gridCombo_.addItem("1/32", 4);
    gridCombo_.setSelectedId(3, juce::dontSendNotification);
    gridCombo_.onChange = [this]() {
        const int id = gridCombo_.getSelectedId();
        const double beatSteps = static_cast<double>(std::max(1, song_.stepsPerBeat()));
        if (id == 1) gridDivisionSteps_ = beatSteps;
        else if (id == 2) gridDivisionSteps_ = beatSteps * 0.5;
        else if (id == 3) gridDivisionSteps_ = beatSteps * 0.25;
        else if (id == 4) gridDivisionSteps_ = beatSteps * 0.125;
        repaint();
    };
    addAndMakeVisible(gridCombo_);

    quantizeBtn_.setTooltip("Quantize selected notes (or all notes) directly using the selected Grid & Mode (Q)");
    quantizeBtn_.onClick = [this]() { applyCurrentQuantize(); };
    addAndMakeVisible(quantizeBtn_);

    quantizeModeCombo_.addItem("Starts", 1);
    quantizeModeCombo_.addItem("Starts + Len", 2);
    quantizeModeCombo_.addItem("50% Human", 3);
    quantizeModeCombo_.setSelectedId(1, juce::dontSendNotification);
    quantizeModeCombo_.setTooltip("Quantize mode used by the Quantize button and Q shortcut");
    addAndMakeVisible(quantizeModeCombo_);

    snapToggle_.setToggleState(true, juce::dontSendNotification);
    snapToggle_.setTooltip("Snap notes to grid when moving/resizing (hold Shift to temporarily bypass)");
    addAndMakeVisible(snapToggle_);

    auditionToggle_.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(auditionToggle_);

    zoomOutBtn_.setTooltip("Zoom Out (or drag up/down in measure ruler)");
    zoomOutBtn_.onClick = [this]() {
        const auto gArea = gridArea();
        zoomAroundX(pixelsPerStep_ * 0.78f, static_cast<float>(gArea.getCentreX()));
    };
    zoomInBtn_.setTooltip("Zoom In (or drag up/down in measure ruler)");
    zoomInBtn_.onClick = [this]() {
        const auto gArea = gridArea();
        zoomAroundX(pixelsPerStep_ * 1.28f, static_cast<float>(gArea.getCentreX()));
    };
    addAndMakeVisible(zoomOutBtn_);
    addAndMakeVisible(zoomInBtn_);

    startTimerHz(30);
}

PianoRollPanel::~PianoRollPanel()
{
    stopTimer();
    auditionNoteOff();
}

void PianoRollPanel::setPattern(PatternId patternId)
{
    patternId_ = patternId;
    clipId_ = {};
    trackIndex_ = -1;
    selectedIndices_.clear();
    refreshFromModel();
}

void PianoRollPanel::setClip(ClipId clipId, int trackIndex)
{
    clipId_ = clipId;
    trackIndex_ = trackIndex;
    selectedIndices_.clear();
    scrollXSteps_ = 0.0;

    if (const Clip* c = activeClip(); c != nullptr && !c->midiNotes.empty())
    {
        int minN = 127;
        int maxN = 0;
        for (const auto& n : c->midiNotes)
        {
            minN = std::min(minN, static_cast<int>(n.note));
            maxN = std::max(maxN, static_cast<int>(n.note));
        }
        const float visibleRows = std::max(10.0f, static_cast<float>(gridArea().getHeight()) / rowHeight_);
        const float midNote = 0.5f * static_cast<float>(minN + maxN);
        scrollTopNote_ = std::clamp(midNote + visibleRows * 0.5f, 12.0f, 127.0f);
    }
    else
    {
        scrollTopNote_ = 72.0f; // Center around C4 when empty
    }

    refreshFromModel();
}

void PianoRollPanel::refreshFromModel()
{
    const Clip* c = activeClip();
    if (c == nullptr)
    {
        titleLabel_.setText("Double-click a MIDI track lane or MIDI clip to edit notes", juce::dontSendNotification);
    }
    else
    {
        const std::string trkName = (trackIndex_ >= 0) ? song_.patternTrackName(patternId_, trackIndex_) : "";
        const juce::String label = (trkName.empty() ? ("MIDI Track " + juce::String(trackIndex_ + 1)) : juce::String::fromUTF8(trkName.c_str()))
            + "  |  " + juce::String(c->midiNotes.size()) + " note" + (c->midiNotes.size() == 1 ? "" : "s");
        titleLabel_.setText(label, juce::dontSendNotification);
    }
    repaint();
}

Clip* PianoRollPanel::activeClip() noexcept
{
    if (!clipId_.isValid())
        return nullptr;
    Clip* c = song_.findClip(patternId_, clipId_);
    return (c != nullptr && c->isMidi()) ? c : nullptr;
}

const Clip* PianoRollPanel::activeClip() const noexcept
{
    if (!clipId_.isValid())
        return nullptr;
    const Clip* c = song_.findClip(patternId_, clipId_);
    return (c != nullptr && c->isMidi()) ? c : nullptr;
}

double PianoRollPanel::activeClipLengthSteps() const noexcept
{
    const Clip* c = activeClip();
    if (c == nullptr)
        return static_cast<double>(song_.stepsPerBar());
    return (c->lengthSteps > 0.0) ? c->lengthSteps : static_cast<double>(song_.stepsPerBar());
}

juce::Rectangle<int> PianoRollPanel::rulerArea() const noexcept
{
    return {kKeyWidth, kToolbarH, std::max(1, getWidth() - kKeyWidth), kRulerH};
}

juce::Rectangle<int> PianoRollPanel::keyboardArea() const noexcept
{
    const int y = kToolbarH + kRulerH;
    const int h = std::max(1, getHeight() - y - kVelLaneH);
    return {0, y, kKeyWidth, h};
}

juce::Rectangle<int> PianoRollPanel::gridArea() const noexcept
{
    const int y = kToolbarH + kRulerH;
    const int h = std::max(1, getHeight() - y - kVelLaneH);
    return {kKeyWidth, y, std::max(1, getWidth() - kKeyWidth), h};
}

juce::Rectangle<int> PianoRollPanel::velocityArea() const noexcept
{
    return {kKeyWidth, std::max(kToolbarH + kRulerH, getHeight() - kVelLaneH),
            std::max(1, getWidth() - kKeyWidth), kVelLaneH};
}

float PianoRollPanel::stepToX(double step) const noexcept
{
    return static_cast<float>(kKeyWidth) + static_cast<float>(step - scrollXSteps_) * pixelsPerStep_;
}

double PianoRollPanel::xToStep(float x) const noexcept
{
    return scrollXSteps_ + static_cast<double>(x - static_cast<float>(kKeyWidth)) / static_cast<double>(pixelsPerStep_);
}

float PianoRollPanel::noteToY(int midiNote) const noexcept
{
    return static_cast<float>(kToolbarH + kRulerH) + (scrollTopNote_ - static_cast<float>(midiNote)) * rowHeight_;
}

int PianoRollPanel::yToNote(float y) const noexcept
{
    const float rel = (y - static_cast<float>(kToolbarH + kRulerH)) / rowHeight_;
    return std::clamp(static_cast<int>(std::floor(scrollTopNote_ - rel + 1.0f)), kMinNote, kMaxNote);
}

double PianoRollPanel::snapStep(double step) const noexcept
{
    if (!snapToggle_.getToggleState() || gridDivisionSteps_ <= 0.0)
        return std::max(0.0, step);
    return std::max(0.0, std::floor(step / gridDivisionSteps_) * gridDivisionSteps_);
}

bool PianoRollPanel::isBlackKey(int midiNote) noexcept
{
    const int pc = ((midiNote % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

juce::String PianoRollPanel::noteName(int midiNote)
{
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int pc = ((midiNote % 12) + 12) % 12;
    const int oct = (midiNote / 12) - 1;
    return juce::String(kNames[pc]) + juce::String(oct);
}

void PianoRollPanel::auditionNoteOn(int note, int velocity)
{
    if (!auditionToggle_.getToggleState() || trackIndex_ < 0)
        return;
    auditionNoteOff();
    auditioningNote_ = std::clamp(note, 0, 127);
    engine_.sendAuditionMidi(trackIndex_, 0x90, static_cast<std::uint8_t>(auditioningNote_),
                             static_cast<std::uint8_t>(std::clamp(velocity, 1, 127)));
}

void PianoRollPanel::auditionNoteOff()
{
    if (auditioningNote_ >= 0 && trackIndex_ >= 0)
    {
        engine_.sendAuditionMidi(trackIndex_, 0x80, static_cast<std::uint8_t>(auditioningNote_), 0);
        auditioningNote_ = -1;
    }
}

void PianoRollPanel::commitNotes(const std::vector<MidiNote>& notes, bool pushUndo)
{
    if (!clipId_.isValid())
        return;
    if (pushUndo && onPushUndo_)
        onPushUndo_();

    // Auto-grow the MIDI clip (and pattern length if needed) whenever notes extend past its current end
    if (const Clip* c = activeClip())
    {
        double maxNoteEnd = 0.0;
        for (const auto& n : notes)
            maxNoteEnd = std::max(maxNoteEnd, n.startStep + n.lengthSteps);

        const double curLen = (c->lengthSteps > 0.0) ? c->lengthSteps : static_cast<double>(song_.stepsPerBar());
        if (maxNoteEnd > curLen + 1e-6)
        {
            const int spb = std::max(1, song_.stepsPerBar());
            const double newLen = std::ceil(maxNoteEnd / static_cast<double>(spb)) * static_cast<double>(spb);
            if (const auto* pat = song_.findPattern(patternId_))
            {
                const double neededEnd = c->startStep + newLen;
                if (neededEnd > static_cast<double>(pat->lengthSteps()))
                {
                    const int neededBars = std::max(pat->lengthBars + 1,
                                                    static_cast<int>(std::ceil(neededEnd / static_cast<double>(spb))));
                    song_.setPatternLength(patternId_, neededBars);
                }
            }
            song_.resizeClip(patternId_, clipId_, c->startStep, newLen, c->offsetSteps);
        }
    }

    song_.setClipMidiNotes(patternId_, clipId_, notes);
    if (onMidiChanged_)
        onMidiChanged_();
    refreshFromModel();
}

int PianoRollPanel::hitTestNote(juce::Point<int> pt, bool& outRightEdge) const
{
    outRightEdge = false;
    const Clip* c = activeClip();
    if (c == nullptr)
        return -1;

    for (int i = static_cast<int>(c->midiNotes.size()) - 1; i >= 0; --i)
    {
        const auto& n = c->midiNotes[static_cast<std::size_t>(i)];
        const float x0 = stepToX(n.startStep);
        const float x1 = stepToX(n.startStep + n.lengthSteps);
        const float y0 = noteToY(n.note);
        const juce::Rectangle<float> r(x0, y0, std::max(6.0f, x1 - x0), rowHeight_);
        if (r.contains(pt.toFloat()))
        {
            outRightEdge = (pt.x >= static_cast<int>(r.getRight()) - 7);
            return i;
        }
    }
    return -1;
}

void PianoRollPanel::timerCallback()
{
    if (engine_.sequencer().isPlaying() && activeClip() != nullptr)
        repaint();
}

void PianoRollPanel::resized()
{
    auto top = getLocalBounds().removeFromTop(kToolbarH).reduced(8, 3);
    zoomInBtn_.setBounds(top.removeFromRight(24));
    top.removeFromRight(3);
    zoomOutBtn_.setBounds(top.removeFromRight(24));
    top.removeFromRight(10);
    auditionToggle_.setBounds(top.removeFromRight(80));
    top.removeFromRight(6);
    snapToggle_.setBounds(top.removeFromRight(62));
    top.removeFromRight(6);
    quantizeModeCombo_.setBounds(top.removeFromRight(92));
    top.removeFromRight(4);
    quantizeBtn_.setBounds(top.removeFromRight(68));
    top.removeFromRight(6);
    gridCombo_.setBounds(top.removeFromRight(60));
    top.removeFromRight(10);
    titleLabel_.setBounds(top);
}

void PianoRollPanel::paint(juce::Graphics& g)
{
    g.fillAll(Palette::background);

    // Top toolbar
    g.setColour(Palette::surface);
    g.fillRect(0, 0, getWidth(), kToolbarH);
    g.setColour(Palette::gridLine);
    g.drawHorizontalLine(kToolbarH - 1, 0.0f, static_cast<float>(getWidth()));

    const auto rArea = rulerArea();
    const auto kArea = keyboardArea();
    const auto gArea = gridArea();
    const auto vArea = velocityArea();

    // Ruler background
    g.setColour(Palette::panelHeader);
    g.fillRect(0, kToolbarH, getWidth(), kRulerH);
    g.setColour(Palette::gridLine);
    g.drawHorizontalLine(kToolbarH + kRulerH - 1, 0.0f, static_cast<float>(getWidth()));

    const Clip* c = activeClip();
    const double clipLen = activeClipLengthSteps();

    // Draw step ruler
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(rArea);
        const int spb = song_.stepsPerBeat();
        const int stepsPerBar = song_.stepsPerBar();
        const int totalSteps = static_cast<int>(std::ceil(clipLen)) + stepsPerBar;
        g.setFont(Typography::regular(10.0f));
        for (int s = 0; s <= totalSteps; s += spb)
        {
            const float x = stepToX(static_cast<double>(s));
            if (x < rArea.getX() - 40 || x > rArea.getRight() + 40)
                continue;
            const bool isBar = (s % stepsPerBar == 0);
            g.setColour(isBar ? Palette::text : Palette::textDim);
            g.drawVerticalLine(static_cast<int>(x), static_cast<float>(rArea.getY() + (isBar ? 2 : 10)),
                               static_cast<float>(rArea.getBottom()));
            if (isBar)
                g.drawText(juce::String(s / stepsPerBar + 1), static_cast<int>(x) + 4, rArea.getY(), 36, kRulerH,
                           juce::Justification::centredLeft);
        }
    }

    // Draw note grid & piano keys
    const int firstNote = std::clamp(static_cast<int>(std::floor(scrollTopNote_)) + 1, kMinNote, kMaxNote);
    const int visibleRows = static_cast<int>(std::ceil(static_cast<float>(gArea.getHeight()) / rowHeight_)) + 2;
    const int lastNote = std::max(kMinNote, firstNote - visibleRows);

    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(gArea);

        for (int n = firstNote; n >= lastNote; --n)
        {
            const float y = noteToY(n);
            const bool black = isBlackKey(n);
            g.setColour(black ? juce::Colour(0xff14161b) : juce::Colour(0xff1a1d24));
            g.fillRect(static_cast<float>(gArea.getX()), y, static_cast<float>(gArea.getWidth()), rowHeight_);

            g.setColour((n % 12 == 0) ? Palette::gridLine.brighter(0.15f) : Palette::gridLine.withAlpha(0.35f));
            g.drawHorizontalLine(static_cast<int>(y + rowHeight_), static_cast<float>(gArea.getX()),
                                 static_cast<float>(gArea.getRight()));
        }

        // Shade area past clip end
        const float clipEndX = stepToX(clipLen);
        if (clipEndX < static_cast<float>(gArea.getRight()))
        {
            g.setColour(juce::Colours::black.withAlpha(0.35f));
            g.fillRect(clipEndX, static_cast<float>(gArea.getY()),
                       static_cast<float>(gArea.getRight()) - clipEndX, static_cast<float>(gArea.getHeight()));
        }

        // Vertical grid lines
        const double stepInc = std::max(0.5, gridDivisionSteps_);
        const int spb = song_.stepsPerBeat();
        const int stepsPerBar = song_.stepsPerBar();
        for (double s = 0.0; s <= clipLen + stepsPerBar; s += stepInc)
        {
            const float x = stepToX(s);
            if (x < gArea.getX() || x > gArea.getRight())
                continue;
            const int si = static_cast<int>(std::round(s));
            const bool isWhole = std::abs(s - si) < 1e-4;
            const bool isBar = isWhole && (si % stepsPerBar == 0);
            const bool isBeat = isWhole && (si % spb == 0);
            g.setColour(isBar ? Palette::gridLine.brighter(0.3f)
                              : isBeat ? Palette::gridLine.withAlpha(0.7f)
                                       : Palette::gridLine.withAlpha(0.25f));
            g.drawVerticalLine(static_cast<int>(x), static_cast<float>(gArea.getY()), static_cast<float>(gArea.getBottom()));
        }

        // Notes
        if (c != nullptr)
        {
            g.setFont(Typography::bold(9.5f));
            for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
            {
                const auto& n = c->midiNotes[static_cast<std::size_t>(i)];
                const float x0 = stepToX(n.startStep);
                const float x1 = stepToX(n.startStep + n.lengthSteps);
                const float y0 = noteToY(n.note);
                if (x1 < gArea.getX() || x0 > gArea.getRight() || y0 + rowHeight_ < gArea.getY() || y0 > gArea.getBottom())
                    continue;

                const bool sel = selectedIndices_.count(i) > 0;
                const float velNorm = static_cast<float>(n.velocity) / 127.0f;
                const juce::Colour baseCol = sel
                    ? juce::Colour(0xff38bdf8)
                    : juce::Colour(0xff8b5cf6).interpolatedWith(juce::Colour(0xffc084fc), velNorm * 0.65f);

                const juce::Rectangle<float> nr(x0 + 0.5f, y0 + 1.0f, std::max(4.0f, x1 - x0 - 1.0f), rowHeight_ - 2.0f);
                g.setColour(baseCol);
                g.fillRoundedRectangle(nr, 2.5f);
                g.setColour(sel ? juce::Colours::white : baseCol.brighter(0.35f));
                g.drawRoundedRectangle(nr, 2.5f, sel ? 1.4f : 0.8f);

                if (nr.getWidth() >= 24.0f)
                {
                    g.setColour(juce::Colours::white.withAlpha(0.92f));
                    g.drawText(noteName(n.note), nr.reduced(3.0f, 0.0f).toNearestInt(),
                               juce::Justification::centredLeft, false);
                }
            }
        }
        else
        {
            g.setColour(Palette::textDim);
            g.setFont(Typography::regular(12.5f));
            g.drawText("Double-click a MIDI track lane to create a MIDI clip, or double-click an existing MIDI clip.",
                       gArea.reduced(16), juce::Justification::centred);
        }

        // Marquee selection box
        if (dragMode_ == DragMode::MarqueeSelect)
        {
            const auto mr = juce::Rectangle<int>::leftTopRightBottom(
                std::min(dragStartPt_.x, marqueeEndPt_.x),
                std::min(dragStartPt_.y, marqueeEndPt_.y),
                std::max(dragStartPt_.x, marqueeEndPt_.x),
                std::max(dragStartPt_.y, marqueeEndPt_.y)).toFloat();
            g.setColour(Palette::accent.withAlpha(0.18f));
            g.fillRect(mr);
            g.setColour(Palette::accent.withAlpha(0.85f));
            g.drawRect(mr, 1.2f);
        }

        // Live playhead inside clip
        if (c != nullptr && engine_.sequencer().isPlaying())
        {
            const Timing timing(song_.bpm(), std::max(8000.0, engine_.sampleRate()), song_.swing());
            const double curStep = static_cast<double>(engine_.sequencer().position()) / std::max(1.0, timing.samplesPerStep());
            const double relStep = curStep - c->startStep + c->offsetSteps;
            if (relStep >= 0.0 && relStep <= clipLen)
            {
                const float px = stepToX(relStep);
                g.setColour(Palette::accent);
                g.drawVerticalLine(static_cast<int>(px), static_cast<float>(gArea.getY()), static_cast<float>(gArea.getBottom()));
            }
        }
    }

    // Piano keyboard strip
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(kArea);
        g.setFont(Typography::bold(9.0f));
        for (int n = firstNote; n >= lastNote; --n)
        {
            const float y = noteToY(n);
            const bool black = isBlackKey(n);
            const bool isAud = (n == auditioningNote_);
            g.setColour(isAud ? Palette::accent : (black ? juce::Colour(0xff1e2028) : juce::Colour(0xffd4d6de)));
            g.fillRect(0.0f, y, static_cast<float>(kKeyWidth), rowHeight_);
            g.setColour(Palette::gridLine);
            g.drawHorizontalLine(static_cast<int>(y + rowHeight_), 0.0f, static_cast<float>(kKeyWidth));
            if (n % 12 == 0)
            {
                g.setColour(isAud ? juce::Colours::white : juce::Colour(0xff1f2430));
                g.drawText(noteName(n), 4, static_cast<int>(y), kKeyWidth - 8, static_cast<int>(rowHeight_),
                           juce::Justification::centredRight);
            }
        }
        g.setColour(Palette::gridLine);
        g.drawVerticalLine(kKeyWidth - 1, static_cast<float>(kArea.getY()), static_cast<float>(kArea.getBottom()));
    }

    // Velocity lane
    g.setColour(Palette::surface);
    g.fillRect(0, vArea.getY(), getWidth(), vArea.getHeight());
    g.setColour(Palette::gridLine);
    g.drawHorizontalLine(vArea.getY(), 0.0f, static_cast<float>(getWidth()));
    g.setFont(Typography::bold(9.5f));
    g.setColour(Palette::textDim);
    g.drawText("VEL", 4, vArea.getY() + 4, kKeyWidth - 8, 16, juce::Justification::centred);

    if (c != nullptr)
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(vArea);
        const float maxH = static_cast<float>(vArea.getHeight() - 10);
        for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
        {
            const auto& n = c->midiNotes[static_cast<std::size_t>(i)];
            const float x = stepToX(n.startStep);
            if (x < vArea.getX() - 8 || x > vArea.getRight() + 8)
                continue;
            const float h = (static_cast<float>(n.velocity) / 127.0f) * maxH;
            const float topY = static_cast<float>(vArea.getBottom() - 4) - h;
            const bool sel = selectedIndices_.count(i) > 0;
            g.setColour(sel ? juce::Colour(0xff38bdf8) : juce::Colour(0xffa78bfa));
            g.fillRect(x, topY, 4.0f, h);
            g.fillEllipse(x - 1.5f, topY - 2.5f, 7.0f, 5.0f);
        }
    }
}

void PianoRollPanel::zoomAroundX(float newPixelsPerStep, float mouseX)
{
    const float clamped = std::clamp(newPixelsPerStep, 4.0f, 128.0f);
    const double anchorStep = xToStep(mouseX);
    pixelsPerStep_ = clamped;
    scrollXSteps_ = std::max(0.0, anchorStep - static_cast<double>(mouseX - static_cast<float>(kKeyWidth)) / static_cast<double>(pixelsPerStep_));
    repaint();
}

void PianoRollPanel::mouseMove(const juce::MouseEvent& e)
{
    if (rulerArea().contains(e.getPosition()))
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }
    else if (gridArea().contains(e.getPosition()))
    {
        bool rightEdge = false;
        const int hit = hitTestNote(e.getPosition(), rightEdge);
        if (hit >= 0)
            setMouseCursor(rightEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        else
            setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    else
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
}

void PianoRollPanel::mouseDown(const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto pt = e.getPosition();

    if (rulerArea().contains(pt))
    {
        dragMode_ = DragMode::RulerZoom;
        dragStartPt_ = pt;
        dragStartPixelsPerStep_ = pixelsPerStep_;
        dragAnchorStep_ = xToStep(static_cast<float>(pt.x));
        return;
    }

    if (keyboardArea().contains(pt))
    {
        dragMode_ = DragMode::PianoKey;
        auditionNoteOn(yToNote(static_cast<float>(pt.y)), 100);
        repaint();
        return;
    }

    Clip* c = activeClip();
    if (c == nullptr)
        return;

    if (velocityArea().contains(pt))
    {
        // Find closest note horizontally
        int bestIdx = -1;
        float bestDist = 14.0f;
        for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
        {
            const float d = std::abs(stepToX(c->midiNotes[static_cast<std::size_t>(i)].startStep) - static_cast<float>(pt.x));
            if (d < bestDist)
            {
                bestDist = d;
                bestIdx = i;
            }
        }
        if (bestIdx >= 0)
        {
            selectedIndices_.clear();
            selectedIndices_.insert(bestIdx);
            dragMode_ = DragMode::Velocity;
            dragPrimaryIndex_ = bestIdx;
            dragOriginalNotes_ = c->midiNotes;
            dragUndoPushed_ = false;
            mouseDrag(e);
        }
        return;
    }

    if (gridArea().contains(pt))
    {
        bool rightEdge = false;
        const int hit = hitTestNote(pt, rightEdge);

        if (e.mods.isPopupMenu())
        {
            if (hit >= 0 && selectedIndices_.count(hit) == 0)
            {
                selectedIndices_.clear();
                selectedIndices_.insert(hit);
                repaint();
            }
            showContextMenu(pt, hit);
            return;
        }

        if (hit >= 0)
        {
            if (e.mods.isShiftDown())
            {
                if (selectedIndices_.count(hit) > 0)
                    selectedIndices_.erase(hit);
                else
                    selectedIndices_.insert(hit);
            }
            else if (selectedIndices_.count(hit) == 0)
            {
                selectedIndices_.clear();
                selectedIndices_.insert(hit);
            }
            dragPrimaryIndex_ = hit;
            dragStartPt_ = pt;
            dragOriginalNotes_ = c->midiNotes;
            dragUndoPushed_ = false;
            dragMode_ = rightEdge ? DragMode::ResizeNote : DragMode::MoveNotes;
            auditionNoteOn(c->midiNotes[static_cast<std::size_t>(hit)].note,
                           c->midiNotes[static_cast<std::size_t>(hit)].velocity);
            repaint();
        }
        else
        {
            if (!e.mods.isShiftDown())
                selectedIndices_.clear();
            marqueeBaseSelection_ = selectedIndices_;
            dragMode_ = DragMode::MarqueeSelect;
            dragStartPt_ = pt;
            marqueeEndPt_ = pt;
            repaint();
        }
    }
}

void PianoRollPanel::mouseDrag(const juce::MouseEvent& e)
{
    Clip* c = activeClip();
    const auto pt = e.getPosition();

    if (dragMode_ == DragMode::MarqueeSelect)
    {
        marqueeEndPt_ = pt;
        if (c != nullptr)
        {
            const auto mr = juce::Rectangle<float>::leftTopRightBottom(
                static_cast<float>(std::min(dragStartPt_.x, marqueeEndPt_.x)),
                static_cast<float>(std::min(dragStartPt_.y, marqueeEndPt_.y)),
                static_cast<float>(std::max(dragStartPt_.x, marqueeEndPt_.x)),
                static_cast<float>(std::max(dragStartPt_.y, marqueeEndPt_.y)));

            selectedIndices_ = marqueeBaseSelection_;
            for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
            {
                const auto& n = c->midiNotes[static_cast<std::size_t>(i)];
                const float x0 = stepToX(n.startStep);
                const float x1 = stepToX(n.startStep + n.lengthSteps);
                const float y0 = noteToY(n.note);
                const juce::Rectangle<float> nr(x0, y0, std::max(4.0f, x1 - x0), rowHeight_);
                if (mr.intersects(nr))
                    selectedIndices_.insert(i);
            }
        }
        repaint();
        return;
    }

    if (dragMode_ == DragMode::RulerZoom)
    {
        // Vertical drag zooms in (down) / out (up) anchored at the clicked step; horizontal drag pans smoothly
        const double dy = static_cast<double>(pt.y - dragStartPt_.y);
        const float factor = static_cast<float>(std::pow(2.0, dy / 70.0));
        pixelsPerStep_ = std::clamp(dragStartPixelsPerStep_ * factor, 4.0f, 128.0f);
        scrollXSteps_ = std::max(0.0, dragAnchorStep_ - static_cast<double>(pt.x - kKeyWidth) / static_cast<double>(pixelsPerStep_));
        repaint();
        return;
    }

    if (dragMode_ == DragMode::PianoKey)
    {
        const int n = yToNote(static_cast<float>(pt.y));
        if (n != auditioningNote_)
        {
            auditionNoteOn(n, 100);
            repaint();
        }
        return;
    }

    if (c == nullptr || dragPrimaryIndex_ < 0 || dragPrimaryIndex_ >= static_cast<int>(dragOriginalNotes_.size()))
        return;

    auto updated = dragOriginalNotes_;
    const double clipLen = activeClipLengthSteps();

    if (dragMode_ == DragMode::MoveNotes)
    {
        const double deltaStepsRaw = static_cast<double>(pt.x - dragStartPt_.x) / static_cast<double>(pixelsPerStep_);
        const bool shouldSnap = snapToggle_.getToggleState() && !e.mods.isShiftDown() && gridDivisionSteps_ > 0.0;
        const double origPrimaryStart = dragOriginalNotes_[static_cast<std::size_t>(dragPrimaryIndex_)].startStep;
        double effectiveDelta = deltaStepsRaw;
        if (shouldSnap)
        {
            // Snap the primary note's start directly onto the absolute grid (preserving relative chord offsets)
            const double rawTargetStart = std::max(0.0, origPrimaryStart + deltaStepsRaw);
            const double snappedStart = std::round(rawTargetStart / gridDivisionSteps_) * gridDivisionSteps_;
            effectiveDelta = snappedStart - origPrimaryStart;
        }
        const int deltaNote = -static_cast<int>(std::round(static_cast<float>(pt.y - dragStartPt_.y) / rowHeight_));

        for (int idx : selectedIndices_)
        {
            if (idx < 0 || idx >= static_cast<int>(updated.size()))
                continue;
            const auto& orig = dragOriginalNotes_[static_cast<std::size_t>(idx)];
            updated[static_cast<std::size_t>(idx)].startStep = std::max(0.0, orig.startStep + effectiveDelta);
            updated[static_cast<std::size_t>(idx)].note = static_cast<std::uint8_t>(std::clamp(static_cast<int>(orig.note) + deltaNote, kMinNote, kMaxNote));
        }

        const int newPrimaryNote = updated[static_cast<std::size_t>(dragPrimaryIndex_)].note;
        if (newPrimaryNote != auditioningNote_)
            auditionNoteOn(newPrimaryNote, updated[static_cast<std::size_t>(dragPrimaryIndex_)].velocity);

        commitNotes(updated, !dragUndoPushed_);
        dragUndoPushed_ = true;
    }
    else if (dragMode_ == DragMode::ResizeNote)
    {
        const double deltaStepsRaw = static_cast<double>(pt.x - dragStartPt_.x) / static_cast<double>(pixelsPerStep_);
        const bool shouldSnap = snapToggle_.getToggleState() && !e.mods.isShiftDown() && gridDivisionSteps_ > 0.0;
        const double deltaSteps = shouldSnap
            ? std::round(deltaStepsRaw / gridDivisionSteps_) * gridDivisionSteps_
            : deltaStepsRaw;
        const double minLen = shouldSnap ? gridDivisionSteps_ : 0.125;

        for (int idx : selectedIndices_)
        {
            if (idx < 0 || idx >= static_cast<int>(updated.size()))
                continue;
            const auto& orig = dragOriginalNotes_[static_cast<std::size_t>(idx)];
            updated[static_cast<std::size_t>(idx)].lengthSteps = std::max(minLen, orig.lengthSteps + deltaSteps);
        }
        commitNotes(updated, !dragUndoPushed_);
        dragUndoPushed_ = true;
    }
    else if (dragMode_ == DragMode::Velocity)
    {
        const auto vArea = velocityArea();
        const float norm = 1.0f - std::clamp((static_cast<float>(pt.y - vArea.getY()) - 4.0f) / std::max(1.0f, static_cast<float>(vArea.getHeight() - 8)), 0.0f, 1.0f);
        const auto vel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::round(norm * 126.0f)) + 1, 1, 127));
        updated[static_cast<std::size_t>(dragPrimaryIndex_)].velocity = vel;
        commitNotes(updated, !dragUndoPushed_);
        dragUndoPushed_ = true;
    }
}

void PianoRollPanel::mouseUp(const juce::MouseEvent&)
{
    auditionNoteOff();
    dragMode_ = DragMode::None;
    dragPrimaryIndex_ = -1;
    dragOriginalNotes_.clear();
    dragUndoPushed_ = false;
    repaint();
}

void PianoRollPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    Clip* c = activeClip();
    if (c == nullptr || !gridArea().contains(e.getPosition()))
        return;

    bool rightEdge = false;
    const int hit = hitTestNote(e.getPosition(), rightEdge);
    if (hit >= 0)
    {
        // Double-click existing note deletes it
        auto notes = c->midiNotes;
        notes.erase(notes.begin() + hit);
        selectedIndices_.clear();
        commitNotes(notes, true);
        return;
    }

    const double step = snapStep(xToStep(static_cast<float>(e.x)));
    const int note = yToNote(static_cast<float>(e.y));

    auto notes = c->midiNotes;
    MidiNote n;
    n.note = static_cast<std::uint8_t>(note);
    n.velocity = 100;
    n.channel = 1;
    n.startStep = step;
    n.lengthSteps = std::max(0.25, gridDivisionSteps_);
    notes.push_back(n);
    commitNotes(notes, true);
    auditionNoteOn(note, 100);
}

void PianoRollPanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown() || rulerArea().contains(e.getPosition()))
    {
        const float factor = (wheel.deltaY > 0.0f) ? 1.18f : 0.85f;
        zoomAroundX(pixelsPerStep_ * factor, static_cast<float>(e.x));
    }
    else if (e.mods.isShiftDown() || std::abs(wheel.deltaX) > std::abs(wheel.deltaY))
    {
        const float dx = (std::abs(wheel.deltaX) > 1e-4f) ? -wheel.deltaX : -wheel.deltaY;
        scrollXSteps_ = std::max(0.0, scrollXSteps_ + static_cast<double>(dx) * 4.0);
        repaint();
    }
    else
    {
        scrollTopNote_ = std::clamp(scrollTopNote_ + wheel.deltaY * 6.0f, 20.0f, 127.0f);
        repaint();
    }
}

void PianoRollPanel::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    zoomAroundX(pixelsPerStep_ * scaleFactor, static_cast<float>(e.x));
}

void PianoRollPanel::selectMatchingNotes(const std::vector<MidiNote>& targets)
{
    selectedIndices_.clear();
    const Clip* c = activeClip();
    if (c == nullptr)
        return;

    std::vector<bool> used(targets.size(), false);
    for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
    {
        const auto& n = c->midiNotes[static_cast<std::size_t>(i)];
        for (std::size_t j = 0; j < targets.size(); ++j)
        {
            if (!used[j] &&
                n.note == targets[j].note &&
                std::abs(n.startStep - targets[j].startStep) < 1e-4 &&
                std::abs(n.lengthSteps - targets[j].lengthSteps) < 1e-4)
            {
                used[j] = true;
                selectedIndices_.insert(i);
                break;
            }
        }
    }
    repaint();
}

void PianoRollPanel::copySelectedNotes()
{
    const Clip* c = activeClip();
    if (c == nullptr || selectedIndices_.empty())
        return;

    double minStart = 1e9;
    double maxEnd = 0.0;
    std::vector<MidiNote> copied;
    copied.reserve(selectedIndices_.size());

    for (int idx : selectedIndices_)
    {
        if (idx < 0 || idx >= static_cast<int>(c->midiNotes.size()))
            continue;
        const auto& n = c->midiNotes[static_cast<std::size_t>(idx)];
        minStart = std::min(minStart, n.startStep);
        maxEnd = std::max(maxEnd, n.startStep + n.lengthSteps);
        copied.push_back(n);
    }
    if (copied.empty())
        return;

    for (auto& n : copied)
        n.startStep -= minStart;

    noteClipboard_ = std::move(copied);
    clipboardSpanSteps_ = std::max(gridDivisionSteps_, maxEnd - minStart);
}

void PianoRollPanel::deleteSelectedNotes()
{
    Clip* c = activeClip();
    if (c == nullptr || selectedIndices_.empty())
        return;

    std::vector<MidiNote> remaining;
    remaining.reserve(c->midiNotes.size());
    for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
        if (selectedIndices_.count(i) == 0)
            remaining.push_back(c->midiNotes[static_cast<std::size_t>(i)]);
    selectedIndices_.clear();
    commitNotes(remaining, true);
}

void PianoRollPanel::cutSelectedNotes()
{
    copySelectedNotes();
    deleteSelectedNotes();
}

void PianoRollPanel::pasteNotesAt(double targetStep)
{
    Clip* c = activeClip();
    if (c == nullptr || noteClipboard_.empty())
        return;

    const double baseStep = std::max(0.0, targetStep);
    auto notes = c->midiNotes;
    std::vector<MidiNote> pasted;
    pasted.reserve(noteClipboard_.size());

    for (auto n : noteClipboard_)
    {
        n.startStep += baseStep;
        notes.push_back(n);
        pasted.push_back(n);
    }
    if (pasted.empty())
        return;

    commitNotes(notes, true);
    selectMatchingNotes(pasted);
}

void PianoRollPanel::duplicateSelectedNotes()
{
    const Clip* c = activeClip();
    if (c == nullptr || selectedIndices_.empty())
        return;

    double minStart = 1e9;
    double maxEnd = 0.0;
    std::vector<MidiNote> src;
    src.reserve(selectedIndices_.size());
    for (int idx : selectedIndices_)
    {
        if (idx < 0 || idx >= static_cast<int>(c->midiNotes.size()))
            continue;
        const auto& n = c->midiNotes[static_cast<std::size_t>(idx)];
        minStart = std::min(minStart, n.startStep);
        maxEnd = std::max(maxEnd, n.startStep + n.lengthSteps);
        src.push_back(n);
    }
    if (src.empty())
        return;

    double span = maxEnd - minStart;
    if (snapToggle_.getToggleState() && gridDivisionSteps_ > 0.0)
        span = std::ceil(span / gridDivisionSteps_ - 1e-6) * gridDivisionSteps_;
    span = std::max(gridDivisionSteps_, span);

    auto notes = c->midiNotes;
    std::vector<MidiNote> duped;
    duped.reserve(src.size());
    for (auto n : src)
    {
        n.startStep += span;
        notes.push_back(n);
        duped.push_back(n);
    }
    if (duped.empty())
        return;

    commitNotes(notes, true);
    selectMatchingNotes(duped);
}

void PianoRollPanel::quantizeNotes(double divisionSteps, bool quantizeLengths, double strength)
{
    const Clip* c = activeClip();
    if (c == nullptr || c->midiNotes.empty() || divisionSteps <= 0.0)
        return;

    auto notes = c->midiNotes;
    const bool onlySelected = !selectedIndices_.empty();
    std::vector<MidiNote> trackedSelected;

    for (int i = 0; i < static_cast<int>(notes.size()); ++i)
    {
        if (onlySelected && selectedIndices_.count(i) == 0)
            continue;
        auto& n = notes[static_cast<std::size_t>(i)];
        const double snappedStart = std::max(0.0, std::round(n.startStep / divisionSteps) * divisionSteps);
        n.startStep = n.startStep + (snappedStart - n.startStep) * std::clamp(strength, 0.0, 1.0);
        if (quantizeLengths)
        {
            const double snappedLen = std::max(divisionSteps, std::round(n.lengthSteps / divisionSteps) * divisionSteps);
            n.lengthSteps = n.lengthSteps + (snappedLen - n.lengthSteps) * std::clamp(strength, 0.0, 1.0);
        }
        if (onlySelected)
            trackedSelected.push_back(n);
    }

    commitNotes(notes, true);
    if (onlySelected)
        selectMatchingNotes(trackedSelected);
}

void PianoRollPanel::applyCurrentQuantize()
{
    const int mode = quantizeModeCombo_.getSelectedId();
    if (mode == 2)
        quantizeNotes(gridDivisionSteps_, true, 1.0);
    else if (mode == 3)
        quantizeNotes(gridDivisionSteps_, false, 0.5);
    else
        quantizeNotes(gridDivisionSteps_, false, 1.0);
}

void PianoRollPanel::selectAllWithPitch(std::uint8_t midiNote)
{
    const Clip* c = activeClip();
    if (c == nullptr)
        return;

    selectedIndices_.clear();
    for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
    {
        if (c->midiNotes[static_cast<std::size_t>(i)].note == midiNote)
            selectedIndices_.insert(i);
    }
    repaint();
}

void PianoRollPanel::showContextMenu(juce::Point<int> pt, int hitNoteIdx)
{
    const Clip* c = activeClip();
    const bool hasSelection = !selectedIndices_.empty();
    const bool hasClipboard = !noteClipboard_.empty();
    const bool hasNotes = c != nullptr && !c->midiNotes.empty();
    const double pasteStep = snapStep(xToStep(static_cast<float>(pt.x)));

    int samePitch = -1;
    if (c != nullptr && hitNoteIdx >= 0 && hitNoteIdx < static_cast<int>(c->midiNotes.size()))
        samePitch = c->midiNotes[static_cast<std::size_t>(hitNoteIdx)].note;

#if JUCE_MAC
    const juce::String mod = "Cmd+";
#else
    const juce::String mod = "Ctrl+";
#endif

    juce::PopupMenu m;
    m.addItem(1, "Copy\t" + mod + "C", hasSelection);
    m.addItem(2, "Cut\t" + mod + "X", hasSelection);
    m.addItem(3, "Paste Here\t" + mod + "V", hasClipboard);
    m.addItem(4, "Duplicate\t" + mod + "D", hasSelection);
    m.addSeparator();
    m.addItem(7, "Quantize Starts (" + gridCombo_.getText() + ")\tQ", hasNotes);
    m.addItem(8, "Quantize Starts + Lengths (" + gridCombo_.getText() + ")", hasNotes);
    m.addSeparator();
    if (samePitch >= 0)
        m.addItem(9, "Select all on note " + noteName(samePitch), hasNotes);
    m.addItem(5, "Select All\t" + mod + "A", hasNotes);
    m.addItem(6, "Delete", hasSelection);

    const auto screenPt = localPointToGlobal(pt);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPt.x, screenPt.y, 1, 1)),
                    [this, pasteStep, samePitch](int res) {
        if (res == 1) copySelectedNotes();
        else if (res == 2) cutSelectedNotes();
        else if (res == 3) pasteNotesAt(pasteStep);
        else if (res == 4) duplicateSelectedNotes();
        else if (res == 7) quantizeNotes(gridDivisionSteps_, false, 1.0);
        else if (res == 8) quantizeNotes(gridDivisionSteps_, true, 1.0);
        else if (res == 9 && samePitch >= 0) selectAllWithPitch(static_cast<std::uint8_t>(samePitch));
        else if (res == 5)
        {
            if (const Clip* clip = activeClip())
            {
                selectedIndices_.clear();
                for (int i = 0; i < static_cast<int>(clip->midiNotes.size()); ++i)
                    selectedIndices_.insert(i);
                repaint();
            }
        }
        else if (res == 6) deleteSelectedNotes();
    });
}

bool PianoRollPanel::keyPressed(const juce::KeyPress& key)
{
    Clip* c = activeClip();
    if (c == nullptr)
        return false;

    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && !selectedIndices_.empty())
    {
        deleteSelectedNotes();
        return true;
    }

    const bool isCmdOrCtrl = key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown();
    if (isCmdOrCtrl && key.isKeyCode('A'))
    {
        selectedIndices_.clear();
        for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
            selectedIndices_.insert(i);
        repaint();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('C'))
    {
        copySelectedNotes();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('X'))
    {
        cutSelectedNotes();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('V'))
    {
        double targetStep = snapStep(scrollXSteps_);
        if (!selectedIndices_.empty())
        {
            double maxEnd = 0.0;
            for (int idx : selectedIndices_)
                if (idx >= 0 && idx < static_cast<int>(c->midiNotes.size()))
                    maxEnd = std::max(maxEnd, c->midiNotes[static_cast<std::size_t>(idx)].startStep +
                                              c->midiNotes[static_cast<std::size_t>(idx)].lengthSteps);
            targetStep = snapToggle_.getToggleState() && gridDivisionSteps_ > 0.0
                ? std::ceil(maxEnd / gridDivisionSteps_ - 1e-6) * gridDivisionSteps_
                : maxEnd;
        }
        pasteNotesAt(targetStep);
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('D'))
    {
        duplicateSelectedNotes();
        return true;
    }

    if (!isCmdOrCtrl && (key.isKeyCode('Q') || key.getTextCharacter() == 'q' || key.getTextCharacter() == 'Q'))
    {
        applyCurrentQuantize();
        return true;
    }

    return false;
}

} // namespace trami
