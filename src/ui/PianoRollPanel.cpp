#include "ui/PianoRollPanel.h"

#include "model/Timing.h"
#include "ui/TramiLookAndFeel.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace trami
{

PianoRollPanel::PianoRollPanel(Song& song, AudioEngine& engine, PatternId patternId, MidiChangedCallback onMidiChanged)
    : song_(song)
    , engine_(engine)
    , patternId_(patternId)
    , onMidiChanged_(std::move(onMidiChanged))
{
    setWantsKeyboardFocus(true);

    titleLabel_.setFont(Typography::body(true));
    titleLabel_.setColour(juce::Label::textColourId, Palette::text);
    titleLabel_.setText("No MIDI clip selected", juce::dontSendNotification);
    addAndMakeVisible(titleLabel_);

    modeCombo_.addItem("Piano", 1);
    modeCombo_.addItem("Drum", 2);
    modeCombo_.setSelectedId(1, juce::dontSendNotification);
    modeCombo_.setTooltip("Switch between Piano Roll and GM Drum Editor");
    modeCombo_.onChange = [this]() {
        const bool drum = isDrumMode();
        if (trackIndex_ >= 0)
            song_.setPatternTrackDrumMode(patternId_, trackIndex_, drum);
        updateScaleButtonText();
        rebuildVisibleRows();
        centerScrollOnClipNotes();
        resized();
        repaint();
    };
    addAndMakeVisible(modeCombo_);

    // Backing state combos/toggles kept hidden; controlled via compact Scale / Quantize / Snap / Aud buttons
    static constexpr const char* kRootNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int i = 0; i < 12; ++i)
        scaleRootCombo_.addItem(kRootNames[i], i + 1);
    const int initialRoot = ((song_.projectRootNote() % 12) + 12) % 12;
    scaleRootCombo_.setSelectedId(initialRoot + 1, juce::dontSendNotification);

    scaleCombo_.addItem("Off", 1);
    scaleCombo_.addItem("Major", 2);
    scaleCombo_.addItem("Minor", 3);
    scaleCombo_.addItem("Dorian", 4);
    scaleCombo_.addItem("Mixolydian", 5);
    scaleCombo_.addItem("Harm. Minor", 6);
    scaleCombo_.addItem("Pent. Maj", 7);
    scaleCombo_.addItem("Pent. Min", 8);
    scaleCombo_.addItem("Blues", 9);
    scaleCombo_.setSelectedId(1, juce::dontSendNotification);

    foldToggle_.setToggleState(false, juce::dontSendNotification);

    scaleMenuBtn_.setTooltip("Scale Highlighting & Fold Mode (in Drum Mode, toggles Fold to used rows)");
    scaleMenuBtn_.onClick = [this]() { showScaleMenu(); };
    addAndMakeVisible(scaleMenuBtn_);
    updateScaleButtonText();

    gridCombo_.addItem("1/4", 1);
    gridCombo_.addItem("1/8", 2);
    gridCombo_.addItem("1/16", 3);
    gridCombo_.addItem("1/32", 4);
    gridCombo_.setSelectedId(3, juce::dontSendNotification);
    gridCombo_.setTooltip("Piano Roll Grid Resolution");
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

    quantizeBtn_.setTooltip("Quantize selected notes (or all notes) directly (Q)");
    quantizeBtn_.onClick = [this]() { applyCurrentQuantize(); };
    addAndMakeVisible(quantizeBtn_);

    quantizeModeCombo_.addItem("Starts", 1);
    quantizeModeCombo_.addItem("Starts + Len", 2);
    quantizeModeCombo_.addItem("50% Human", 3);
    quantizeModeCombo_.setSelectedId(1, juce::dontSendNotification);

    quantizeModeBtn_.setButtonText(juce::String::fromUTF8("\xe2\x96\xbe"));
    quantizeModeBtn_.setTooltip("Choose Quantize Mode (Starts / Starts + Lengths / 50% Human)");
    quantizeModeBtn_.onClick = [this]() { showQuantizeModeMenu(); };
    addAndMakeVisible(quantizeModeBtn_);

    snapToggle_.setToggleState(true, juce::dontSendNotification);
    snapBtn_.setClickingTogglesState(true);
    snapBtn_.setToggleState(true, juce::dontSendNotification);
    snapBtn_.setColour(juce::TextButton::buttonOnColourId, Palette::accent.withAlpha(0.32f));
    snapBtn_.setColour(juce::TextButton::textColourOnId, Palette::accent);
    snapBtn_.setTooltip("Snap notes to grid when moving/resizing (hold Shift to temporarily bypass)");
    snapBtn_.onClick = [this]() {
        snapToggle_.setToggleState(snapBtn_.getToggleState(), juce::dontSendNotification);
    };
    addAndMakeVisible(snapBtn_);

    auditionToggle_.setToggleState(true, juce::dontSendNotification);
    auditionBtn_.setClickingTogglesState(true);
    auditionBtn_.setToggleState(true, juce::dontSendNotification);
    auditionBtn_.setColour(juce::TextButton::buttonOnColourId, Palette::accent.withAlpha(0.32f));
    auditionBtn_.setColour(juce::TextButton::textColourOnId, Palette::accent);
    auditionBtn_.setTooltip("Audition notes when clicking keys or placing/dragging notes");
    auditionBtn_.onClick = [this]() {
        auditionToggle_.setToggleState(auditionBtn_.getToggleState(), juce::dontSendNotification);
    };
    addAndMakeVisible(auditionBtn_);

    soloBtn_.setClickingTogglesState(true);
    soloBtn_.setTooltip("Solo this MIDI track");
    soloBtn_.setColour(juce::TextButton::buttonColourId, Palette::surface);
    soloBtn_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffeab308));
    soloBtn_.setColour(juce::TextButton::textColourOffId, Palette::text);
    soloBtn_.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff111827));
    soloBtn_.onClick = [this]()
    {
        auto* pat = song_.findPattern(patternId_);
        if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
            return;
        pat->tracks[static_cast<std::size_t>(trackIndex_)].solo = soloBtn_.getToggleState();
        if (onTrackSoloChanged)
            onTrackSoloChanged(trackIndex_);
        refreshFromModel();
    };
    addAndMakeVisible(soloBtn_);

    panicBtn_.setClickingTogglesState(false);
    panicBtn_.setTooltip("MIDI Panic — immediately silence all stuck notes on all MIDI instruments");
    panicBtn_.setColour(juce::TextButton::buttonColourId, Palette::danger.withAlpha(0.22f));
    panicBtn_.setColour(juce::TextButton::textColourOffId, Palette::danger);
    panicBtn_.onClick = [this]()
    {
        auditionNoteOff();
        engine_.sequencer().requestMidiPanic();
    };
    addAndMakeVisible(panicBtn_);

    zoomCorner_.onZoomXChanged = [this](float newZoomX)
    {
        const float logMinZ = std::log2(StudioOneZoomCorner::kMinZoomX);
        const float logMaxZ = std::log2(StudioOneZoomCorner::kMaxZoomX);
        const float t = std::clamp((std::log2(std::clamp(newZoomX, StudioOneZoomCorner::kMinZoomX, StudioOneZoomCorner::kMaxZoomX)) - logMinZ) / (logMaxZ - logMinZ), 0.0f, 1.0f);
        const float newPps = std::pow(2.0f, std::log2(4.0f) + t * (std::log2(128.0f) - std::log2(4.0f)));
        const auto gArea = gridArea();
        zoomAroundX(newPps, static_cast<float>(gArea.getCentreX()));
    };
    zoomCorner_.onZoomYChanged = [this](float newZoomY)
    {
        const float t = std::clamp((newZoomY - 1.0f) / 1.5f, 0.0f, 1.0f);
        const float newRowH = 8.0f + t * (36.0f - 8.0f);
        const auto gArea = gridArea();
        zoomAroundY(newRowH, static_cast<float>(gArea.getCentreY()));
    };
    zoomCorner_.onResetZoom = [this]()
    {
        pixelsPerStep_ = 24.0f;
        rowHeight_ = 14.0f;
        centerScrollOnClipNotes();
        syncZoomCorner();
        repaint();
    };
    addAndMakeVisible(zoomCorner_);

    rebuildVisibleRows();
    syncZoomCorner();
    startTimerHz(30);
}

void PianoRollPanel::updateScaleButtonText()
{
    const bool folded = foldToggle_.getToggleState();
    if (isDrumMode())
    {
        scaleMenuBtn_.setButtonText(folded ? "Fold: ON" : "Fold");
        scaleMenuBtn_.setColour(juce::TextButton::buttonColourId,
                                folded ? Palette::accent.withAlpha(0.28f) : Palette::surface);
        scaleMenuBtn_.setColour(juce::TextButton::textColourOffId,
                                folded ? Palette::accent : Palette::text);
        return;
    }

    const int scaleId = scaleCombo_.getSelectedId();
    const bool active = (scaleId > 1 || folded);
    juce::String txt;
    if (scaleId > 1)
    {
        txt = scaleRootCombo_.getText() + " " + scaleCombo_.getText();
        if (folded)
            txt += " [F]";
    }
    else if (folded)
    {
        txt = "Fold: ON";
    }
    else
    {
        txt = "Scale " + juce::String::fromUTF8("\xe2\x96\xbe");
    }
    scaleMenuBtn_.setButtonText(txt);
    scaleMenuBtn_.setColour(juce::TextButton::buttonColourId,
                            active ? Palette::accent.withAlpha(0.26f) : Palette::surface);
    scaleMenuBtn_.setColour(juce::TextButton::textColourOffId,
                            active ? Palette::accent : Palette::text);
}

void PianoRollPanel::showScaleMenu()
{
    if (isDrumMode())
    {
        foldToggle_.setToggleState(!foldToggle_.getToggleState(), juce::dontSendNotification);
        updateScaleButtonText();
        rebuildVisibleRows();
        centerScrollOnClipNotes();
        repaint();
        return;
    }

    juce::PopupMenu menu;
    menu.addItem(100, "Fold Rows (Hide Out-of-Scale / Unused)", true, foldToggle_.getToggleState());
    menu.addSeparator();

    juce::PopupMenu rootMenu;
    for (int i = 1; i <= scaleRootCombo_.getNumItems(); ++i)
        rootMenu.addItem(200 + i, scaleRootCombo_.getItemText(i - 1), true, scaleRootCombo_.getSelectedId() == i);
    menu.addSubMenu("Root Note (" + scaleRootCombo_.getText() + ")", rootMenu);
    menu.addSeparator();

    for (int i = 1; i <= scaleCombo_.getNumItems(); ++i)
        menu.addItem(300 + i, scaleCombo_.getItemText(i - 1), true, scaleCombo_.getSelectedId() == i);

    juce::Component::SafePointer<PianoRollPanel> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&scaleMenuBtn_),
                       [safeThis](int res)
                       {
                           if (safeThis == nullptr || res == 0)
                               return;
                           if (res == 100)
                           {
                               safeThis->foldToggle_.setToggleState(!safeThis->foldToggle_.getToggleState(), juce::dontSendNotification);
                               safeThis->rebuildVisibleRows();
                               safeThis->centerScrollOnClipNotes();
                           }
                           else if (res >= 201 && res <= 212)
                           {
                               safeThis->scaleRootCombo_.setSelectedId(res - 200, juce::dontSendNotification);
                               safeThis->rebuildVisibleRows();
                           }
                           else if (res >= 301 && res <= 320)
                           {
                               safeThis->scaleCombo_.setSelectedId(res - 300, juce::dontSendNotification);
                               safeThis->rebuildVisibleRows();
                           }
                           safeThis->updateScaleButtonText();
                           safeThis->resized();
                           safeThis->repaint();
                       });
}

void PianoRollPanel::showQuantizeModeMenu()
{
    juce::PopupMenu menu;
    for (int i = 1; i <= quantizeModeCombo_.getNumItems(); ++i)
        menu.addItem(i, quantizeModeCombo_.getItemText(i - 1), true, quantizeModeCombo_.getSelectedId() == i);

    juce::Component::SafePointer<PianoRollPanel> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&quantizeModeBtn_),
                       [safeThis](int res)
                       {
                           if (safeThis != nullptr && res >= 1 && res <= 3)
                           {
                               safeThis->quantizeModeCombo_.setSelectedId(res, juce::dontSendNotification);
                               static constexpr const char* kQLabels[] = {"Q: Starts", "Q: S+Len", "Q: 50%"};
                               safeThis->quantizeBtn_.setButtonText(kQLabels[res - 1]);
                           }
                       });
}

void PianoRollPanel::applyToolPreferences(bool snap, bool audition, int gridId, int quantizeModeId,
                                          int scaleRootId, int scaleId, bool fold)
{
    snapToggle_.setToggleState(snap, juce::dontSendNotification);
    snapBtn_.setToggleState(snap, juce::dontSendNotification);
    auditionToggle_.setToggleState(audition, juce::dontSendNotification);
    auditionBtn_.setToggleState(audition, juce::dontSendNotification);

    gridCombo_.setSelectedId(std::clamp(gridId, 1, 4), juce::sendNotificationSync);
    quantizeModeCombo_.setSelectedId(std::clamp(quantizeModeId, 1, 3), juce::dontSendNotification);
    scaleRootCombo_.setSelectedId(std::clamp(scaleRootId, 1, 12), juce::dontSendNotification);
    scaleCombo_.setSelectedId(std::clamp(scaleId, 1, 9), juce::dontSendNotification);
    foldToggle_.setToggleState(fold, juce::dontSendNotification);
    updateScaleButtonText();
    rebuildVisibleRows();
    repaint();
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
    selectedClipIds_.clear();
    trackIndex_ = -1;
    selectedIndices_.clear();
    refreshFromModel();
}

void PianoRollPanel::setTrack(PatternId patternId, int trackIndex, const std::unordered_set<ClipId>& selectedClips)
{
    patternId_ = patternId;
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pat->tracks.size()) ||
        !pat->tracks[static_cast<std::size_t>(trackIndex)].isMidi())
        return;

    const bool trackChanged = (trackIndex_ != trackIndex);
    trackIndex_ = trackIndex;
    const auto& trk = pat->tracks[static_cast<std::size_t>(trackIndex_)];

    selectedClipIds_.clear();
    ClipId firstSelectedOnTrack;
    ClipId firstClipOnTrack;
    bool currentClipStillOnTrack = false;
    for (const auto& cl : trk.clips)
    {
        if (!cl.isMidi())
            continue;
        if (!firstClipOnTrack.isValid())
            firstClipOnTrack = cl.id;
        if (cl.id == clipId_)
            currentClipStillOnTrack = true;
        if (selectedClips.count(cl.id) > 0)
        {
            selectedClipIds_.insert(cl.id);
            if (!firstSelectedOnTrack.isValid())
                firstSelectedOnTrack = cl.id;
        }
    }

    if (firstSelectedOnTrack.isValid())
    {
        if (clipId_ != firstSelectedOnTrack)
            selectedIndices_.clear();
        clipId_ = firstSelectedOnTrack;
    }
    else if (!currentClipStillOnTrack)
    {
        selectedIndices_.clear();
        clipId_ = firstClipOnTrack;
    }

    if (trackChanged)
    {
        selectedIndices_.clear();
        const bool wantDrum = song_.patternTrackDrumMode(patternId_, trackIndex_);
        modeCombo_.setSelectedId(wantDrum ? 2 : 1, juce::dontSendNotification);
        updateScaleButtonText();
        resized();

        // Scroll horizontally to the active/first clip on this track (or bar 1)
        if (const Clip* c = activeClip())
            scrollXSteps_ = std::max(0.0, c->startStep);
        else
            scrollXSteps_ = 0.0;

        rebuildVisibleRows();
        centerScrollOnClipNotes();
    }

    refreshFromModel();
}

void PianoRollPanel::setSelectedClips(const std::unordered_set<ClipId>& selectedClips, ClipId primaryClip, int trackIndex)
{
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr)
        return;

    // If a MIDI track was specified and differs from current track, switch to it!
    if (trackIndex >= 0 && trackIndex < static_cast<int>(pat->tracks.size()) &&
        pat->tracks[static_cast<std::size_t>(trackIndex)].isMidi() &&
        trackIndex != trackIndex_)
    {
        setTrack(patternId_, trackIndex, selectedClips);
        if (primaryClip.isValid())
        {
            if (const Clip* c = song_.findClip(patternId_, primaryClip); c != nullptr && c->isMidi())
                clipId_ = primaryClip;
        }
        refreshFromModel();
        return;
    }

    // Update highlighted clips on the currently shown MIDI track
    selectedClipIds_.clear();
    if (const PatternTrack* trk = activeTrack())
    {
        for (const auto& cl : trk->clips)
        {
            if (cl.isMidi() && selectedClips.count(cl.id) > 0)
                selectedClipIds_.insert(cl.id);
        }
        if (primaryClip.isValid() && selectedClipIds_.count(primaryClip) > 0)
        {
            if (clipId_ != primaryClip)
                selectedIndices_.clear();
            clipId_ = primaryClip;
        }
    }
    refreshFromModel();
}

void PianoRollPanel::setClip(ClipId clipId, int trackIndex)
{
    std::unordered_set<ClipId> sel;
    if (clipId.isValid())
        sel.insert(clipId);
    const bool sameTrack = (trackIndex_ == trackIndex);
    setTrack(patternId_, trackIndex, sel);
    if (clipId.isValid())
        clipId_ = clipId;
    if (const Clip* c = activeClip())
        scrollXSteps_ = std::max(0.0, c->startStep);
    if (sameTrack)
    {
        rebuildVisibleRows();
        centerScrollOnClipNotes();
    }
    refreshFromModel();
}

void PianoRollPanel::refreshFromModel()
{
    const PatternTrack* trk = activeTrack();
    soloBtn_.setEnabled(trk != nullptr);
    soloBtn_.setToggleState(trk != nullptr && trk->solo, juce::dontSendNotification);
    if (trk == nullptr)
    {
        titleLabel_.setText("Select a MIDI track or double-click a MIDI clip to edit notes", juce::dontSendNotification);
    }
    else
    {
        std::size_t totalNotes = 0;
        int midiClipCount = 0;
        int selectedClipCount = 0;
        for (const auto& cl : trk->clips)
        {
            if (!cl.isMidi())
                continue;
            ++midiClipCount;
            totalNotes += cl.midiNotes.size();
            if (selectedClipIds_.count(cl.id) > 0)
                ++selectedClipCount;
        }
        const std::string trkName = (trackIndex_ >= 0) ? song_.patternTrackName(patternId_, trackIndex_) : "";
        juce::String label = (trkName.empty() ? ("MIDI Track " + juce::String(trackIndex_ + 1)) : juce::String::fromUTF8(trkName.c_str()))
            + "  |  " + juce::String(totalNotes) + " note" + (totalNotes == 1 ? "" : "s");
        if (selectedClipCount > 0)
            label += "  (" + juce::String(selectedClipCount) + (selectedClipCount == 1 ? " clip selected)" : " clips selected)");
        else if (midiClipCount > 0)
            label += "  (" + juce::String(midiClipCount) + (midiClipCount == 1 ? " clip)" : " clips)");
        titleLabel_.setText(label, juce::dontSendNotification);
    }
    rebuildVisibleRows();
    repaint();
}

PatternTrack* PianoRollPanel::activeTrack() noexcept
{
    auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
        return nullptr;
    auto& trk = pat->tracks[static_cast<std::size_t>(trackIndex_)];
    return trk.isMidi() ? &trk : nullptr;
}

const PatternTrack* PianoRollPanel::activeTrack() const noexcept
{
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr || trackIndex_ < 0 || trackIndex_ >= static_cast<int>(pat->tracks.size()))
        return nullptr;
    const auto& trk = pat->tracks[static_cast<std::size_t>(trackIndex_)];
    return trk.isMidi() ? &trk : nullptr;
}

Clip* PianoRollPanel::activeClip() noexcept
{
    if (clipId_.isValid())
    {
        Clip* c = song_.findClip(patternId_, clipId_);
        if (c != nullptr && c->isMidi())
            return c;
    }
    if (auto* trk = activeTrack())
    {
        for (auto& cl : trk->clips)
        {
            if (cl.isMidi())
            {
                clipId_ = cl.id;
                return &cl;
            }
        }
    }
    return nullptr;
}

const Clip* PianoRollPanel::activeClip() const noexcept
{
    if (clipId_.isValid())
    {
        const Clip* c = song_.findClip(patternId_, clipId_);
        if (c != nullptr && c->isMidi())
            return c;
    }
    if (const auto* trk = activeTrack())
    {
        for (const auto& cl : trk->clips)
        {
            if (cl.isMidi())
                return &cl;
        }
    }
    return nullptr;
}

Clip* PianoRollPanel::findClipContainingStep(double absStep) noexcept
{
    auto* trk = activeTrack();
    if (trk == nullptr)
        return nullptr;

    // Prefer active clip or selected clip if overlapping
    Clip* fallback = nullptr;
    for (auto& cl : trk->clips)
    {
        if (!cl.isMidi())
            continue;
        const double endStep = cl.startStep + std::max(0.25, cl.lengthSteps);
        if (absStep >= cl.startStep - 1e-6 && absStep < endStep + 1e-6)
        {
            if (cl.id == clipId_ || selectedClipIds_.count(cl.id) > 0)
                return &cl;
            if (fallback == nullptr)
                fallback = &cl;
        }
    }
    return fallback;
}

Clip* PianoRollPanel::ensureClipForStep(double absStep, bool pushUndo) noexcept
{
    if (Clip* existing = findClipContainingStep(absStep))
    {
        clipId_ = existing->id;
        return existing;
    }

    auto* trk = activeTrack();
    if (trk == nullptr || trackIndex_ < 0)
        return nullptr;

    const int spb = std::max(1, song_.stepsPerBar());
    const double barStart = std::max(0.0, std::floor(absStep / static_cast<double>(spb)) * static_cast<double>(spb));
    const double barLen = static_cast<double>(spb);

    if (pushUndo && onPushUndo_)
        onPushUndo_();

    if (const auto* pat = song_.findPattern(patternId_))
    {
        if (barStart + barLen > static_cast<double>(pat->lengthSteps()))
        {
            const int neededBars = std::max(pat->lengthBars + 1,
                                            static_cast<int>(std::ceil((barStart + barLen) / static_cast<double>(spb))));
            song_.setPatternLength(patternId_, neededBars);
        }
    }

    if (auto newId = song_.placeMidiClip(patternId_, trackIndex_, barStart, barLen))
    {
        clipId_ = *newId;
        return song_.findClip(patternId_, *newId);
    }
    return nullptr;
}

double PianoRollPanel::activeClipLengthSteps() const noexcept
{
    const Clip* c = activeClip();
    if (c == nullptr)
        return static_cast<double>(song_.stepsPerBar());
    return (c->lengthSteps > 0.0) ? c->lengthSteps : static_cast<double>(song_.stepsPerBar());
}

double PianoRollPanel::trackTimelineLengthSteps() const noexcept
{
    double len = static_cast<double>(song_.stepsPerBar());
    if (const auto* pat = song_.findPattern(patternId_))
        len = std::max(len, static_cast<double>(pat->lengthSteps()));
    if (const auto* trk = activeTrack())
    {
        for (const auto& cl : trk->clips)
        {
            if (cl.isMidi())
                len = std::max(len, cl.startStep + std::max(0.25, cl.lengthSteps));
        }
    }
    return len;
}

int PianoRollPanel::keyStripWidth() const noexcept
{
    return isDrumMode() ? drumKeyWidth_ : pianoKeyWidth_;
}

bool PianoRollPanel::isDrumMode() const noexcept
{
    return modeCombo_.getSelectedId() == 2;
}

bool PianoRollPanel::isScaleActive() const noexcept
{
    return !isDrumMode() && scaleCombo_.getSelectedId() > 1;
}

bool PianoRollPanel::isScaleRoot(int midiNote) const noexcept
{
    if (!isScaleActive())
        return false;
    const int root = std::max(0, scaleRootCombo_.getSelectedId() - 1) % 12;
    return (((midiNote % 12) + 12) % 12) == root;
}

bool PianoRollPanel::isNoteInScale(int midiNote) const noexcept
{
    const int scaleId = scaleCombo_.getSelectedId();
    if (scaleId <= 1 || isDrumMode())
        return true;

    const int root = std::max(0, scaleRootCombo_.getSelectedId() - 1) % 12;
    const int interval = (((midiNote - root) % 12) + 12) % 12;

    // Bitmasks over 12 pitch classes (bit 0 = root)
    static constexpr std::uint16_t kScaleMasks[] = {
        0x0FFF, // 1: Off (chromatic)
        0x0AB5, // 2: Major        (0,2,4,5,7,9,11)
        0x05AD, // 3: Minor        (0,2,3,5,7,8,10)
        0x06AD, // 4: Dorian       (0,2,3,5,7,9,10)
        0x06B5, // 5: Mixolydian   (0,2,4,5,7,9,10)
        0x09AD, // 6: Harm. Minor  (0,2,3,5,7,8,11)
        0x0295, // 7: Pent. Major  (0,2,4,7,9)
        0x04A9, // 8: Pent. Minor  (0,3,5,7,10)
        0x04E9  // 9: Blues        (0,3,5,6,7,10)
    };
    const int idx = std::clamp(scaleId - 1, 0, static_cast<int>(std::size(kScaleMasks)) - 1);
    return (kScaleMasks[idx] & (1u << interval)) != 0;
}

void PianoRollPanel::rebuildVisibleRows()
{
    visibleNotes_.clear();
    noteToRow_.fill(-1);

    const bool fold = foldToggle_.getToggleState();
    std::array<bool, 128> usedNotes{};
    bool hasClipNotes = false;
    if (const PatternTrack* trk = activeTrack())
    {
        for (const auto& cl : trk->clips)
        {
            if (!cl.isMidi())
                continue;
            for (const auto& n : cl.midiNotes)
            {
                if (n.note <= 127)
                {
                    usedNotes[n.note] = true;
                    hasClipNotes = true;
                }
            }
        }
    }

    if (!fold)
    {
        visibleNotes_.reserve(128);
        for (int n = kMaxNote; n >= kMinNote; --n)
            visibleNotes_.push_back(n);
    }
    else if (!isDrumMode() && isScaleActive())
    {
        for (int n = kMaxNote; n >= kMinNote; --n)
        {
            if (isNoteInScale(n) || usedNotes[static_cast<std::size_t>(n)])
                visibleNotes_.push_back(n);
        }
    }
    else
    {
        // Fold to used notes (if clip is empty, show a sensible core range)
        if (hasClipNotes)
        {
            for (int n = kMaxNote; n >= kMinNote; --n)
            {
                if (usedNotes[static_cast<std::size_t>(n)])
                    visibleNotes_.push_back(n);
            }
        }
        else if (isDrumMode())
        {
            for (int n = 59; n >= 35; --n)
                visibleNotes_.push_back(n);
        }
        else
        {
            for (int n = 72; n >= 48; --n)
                visibleNotes_.push_back(n);
        }
    }

    for (int r = 0; r < static_cast<int>(visibleNotes_.size()); ++r)
        noteToRow_[static_cast<std::size_t>(visibleNotes_[static_cast<std::size_t>(r)])] = r;

    const float visibleRowCount = std::max(1.0f, static_cast<float>(gridArea().getHeight()) / rowHeight_);
    const float maxScroll = std::max(0.0f, static_cast<float>(visibleNotes_.size()) - visibleRowCount);
    scrollTopRow_ = std::clamp(scrollTopRow_, 0.0f, maxScroll);
}

void PianoRollPanel::centerScrollOnClipNotes()
{
    if (visibleNotes_.empty())
    {
        scrollTopRow_ = 0.0f;
        return;
    }

    const float visibleRows = std::max(8.0f, static_cast<float>(gridArea().getHeight()) / rowHeight_);
    const float maxScroll = std::max(0.0f, static_cast<float>(visibleNotes_.size()) - visibleRows);

    if (const PatternTrack* trk = activeTrack())
    {
        int minRow = static_cast<int>(visibleNotes_.size()) - 1;
        int maxRow = 0;
        bool found = false;
        for (const auto& cl : trk->clips)
        {
            if (!cl.isMidi())
                continue;
            for (const auto& n : cl.midiNotes)
            {
                const int r = noteToRow_[n.note];
                if (r >= 0)
                {
                    minRow = std::min(minRow, r);
                    maxRow = std::max(maxRow, r);
                    found = true;
                }
            }
        }
        if (found)
        {
            const float midRow = 0.5f * static_cast<float>(minRow + maxRow);
            scrollTopRow_ = std::clamp(midRow - visibleRows * 0.5f, 0.0f, maxScroll);
            return;
        }
    }

    // Default center: GM Drum Kit (MIDI 46) in Drum Mode, C4 (MIDI 60) in Piano Mode
    const int targetNote = isDrumMode() ? 46 : 60;
    int bestRow = 0;
    int bestDist = 999;
    for (int r = 0; r < static_cast<int>(visibleNotes_.size()); ++r)
    {
        const int d = std::abs(visibleNotes_[static_cast<std::size_t>(r)] - targetNote);
        if (d < bestDist)
        {
            bestDist = d;
            bestRow = r;
        }
    }
    scrollTopRow_ = std::clamp(static_cast<float>(bestRow) - visibleRows * 0.5f, 0.0f, maxScroll);
}

juce::Colour PianoRollPanel::trackNoteColour() const
{
    if (trackIndex_ >= 0)
    {
        if (const auto* pat = song_.findPattern(patternId_))
        {
            if (trackIndex_ < static_cast<int>(pat->tracks.size()))
            {
                const auto argb = pat->tracks[static_cast<std::size_t>(trackIndex_)].colorArgb;
                if (argb != 0)
                    return juce::Colour(argb);
            }
        }
        return juce::Colour(Palette::kTrackColors[static_cast<std::size_t>(trackIndex_) % std::size(Palette::kTrackColors)]);
    }
    return juce::Colour(0xff8b5cf6);
}

juce::Rectangle<int> PianoRollPanel::rulerArea() const noexcept
{
    const int kw = keyStripWidth();
    return {kw, kToolbarH, std::max(1, getWidth() - kw), kRulerH};
}

juce::Rectangle<int> PianoRollPanel::keyboardArea() const noexcept
{
    const int y = kToolbarH + kRulerH;
    const int h = std::max(1, getHeight() - y - kVelLaneH);
    return {0, y, keyStripWidth(), h};
}

juce::Rectangle<int> PianoRollPanel::gridArea() const noexcept
{
    const int kw = keyStripWidth();
    const int y = kToolbarH + kRulerH;
    const int h = std::max(1, getHeight() - y - kVelLaneH);
    return {kw, y, std::max(1, getWidth() - kw), h};
}

juce::Rectangle<int> PianoRollPanel::velocityArea() const noexcept
{
    const int kw = keyStripWidth();
    return {kw, std::max(kToolbarH + kRulerH, getHeight() - kVelLaneH),
            std::max(1, getWidth() - kw), kVelLaneH};
}

float PianoRollPanel::stepToX(double step) const noexcept
{
    return static_cast<float>(keyStripWidth()) + static_cast<float>(step - scrollXSteps_) * pixelsPerStep_;
}

double PianoRollPanel::xToStep(float x) const noexcept
{
    return scrollXSteps_ + static_cast<double>(x - static_cast<float>(keyStripWidth())) / static_cast<double>(pixelsPerStep_);
}

float PianoRollPanel::rowToY(int rowIndex) const noexcept
{
    return static_cast<float>(kToolbarH + kRulerH) + (static_cast<float>(rowIndex) - scrollTopRow_) * rowHeight_;
}

int PianoRollPanel::yToRow(float y) const noexcept
{
    if (visibleNotes_.empty())
        return 0;
    const float rel = (y - static_cast<float>(kToolbarH + kRulerH)) / rowHeight_;
    return std::clamp(static_cast<int>(std::floor(scrollTopRow_ + rel)),
                      0, static_cast<int>(visibleNotes_.size()) - 1);
}

float PianoRollPanel::noteToY(int midiNote) const noexcept
{
    if (midiNote >= 0 && midiNote < 128 && noteToRow_[static_cast<std::size_t>(midiNote)] >= 0)
        return rowToY(noteToRow_[static_cast<std::size_t>(midiNote)]);
    return -10000.0f;
}

int PianoRollPanel::yToNote(float y) const noexcept
{
    if (visibleNotes_.empty())
        return 60;
    return visibleNotes_[static_cast<std::size_t>(yToRow(y))];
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

juce::String PianoRollPanel::drumName(int midiNote)
{
    switch (midiNote)
    {
        case 35: return "Ac. Kick";
        case 36: return "Kick";
        case 37: return "Side Stick";
        case 38: return "Snare";
        case 39: return "Hand Clap";
        case 40: return "El. Snare";
        case 41: return "Low Floor Tom";
        case 42: return "Closed Hat";
        case 43: return "Hi Floor Tom";
        case 44: return "Pedal Hat";
        case 45: return "Low Tom";
        case 46: return "Open Hat";
        case 47: return "Low-Mid Tom";
        case 48: return "Hi-Mid Tom";
        case 49: return "Crash 1";
        case 50: return "High Tom";
        case 51: return "Ride 1";
        case 52: return "China";
        case 53: return "Ride Bell";
        case 54: return "Tambourine";
        case 55: return "Splash";
        case 56: return "Cowbell";
        case 57: return "Crash 2";
        case 58: return "Vibraslap";
        case 59: return "Ride 2";
        case 60: return "Hi Bongo";
        case 61: return "Low Bongo";
        case 62: return "Mute Conga";
        case 63: return "Open Conga";
        case 64: return "Low Conga";
        case 65: return "Hi Timbale";
        case 66: return "Low Timbale";
        case 67: return "Hi Agogo";
        case 68: return "Low Agogo";
        case 69: return "Cabasa";
        case 70: return "Maracas";
        case 75: return "Claves";
        case 76: return "Hi Woodblk";
        case 77: return "Low Woodblk";
        case 80: return "Mute Tri";
        case 81: return "Open Tri";
        default: return noteName(midiNote);
    }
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

    const bool drum = isDrumMode();
    for (int i = static_cast<int>(c->midiNotes.size()) - 1; i >= 0; --i)
    {
        const auto& n = c->midiNotes[static_cast<std::size_t>(i)];
        if (noteToRow_[n.note] < 0)
            continue;
        const double absStart = c->startStep + (n.startStep - c->offsetSteps);
        const float x0 = stepToX(absStart);
        const float y0 = noteToY(n.note);
        if (drum)
        {
            const float rad = std::clamp(rowHeight_ * 0.44f, 5.0f, 10.0f);
            const float cx = x0 + rad + 1.0f;
            const float cy = y0 + rowHeight_ * 0.5f;
            const juce::Rectangle<float> r(cx - rad - 2.0f, cy - rad - 2.0f, (rad + 2.0f) * 2.0f, (rad + 2.0f) * 2.0f);
            if (r.contains(pt.toFloat()))
                return i;
        }
        else
        {
            const float x1 = stepToX(absStart + n.lengthSteps);
            const juce::Rectangle<float> r(x0, y0, std::max(6.0f, x1 - x0), rowHeight_);
            if (r.contains(pt.toFloat()))
            {
                outRightEdge = (pt.x >= static_cast<int>(r.getRight()) - 7);
                return i;
            }
        }
    }
    return -1;
}

bool PianoRollPanel::hitTestAnyNote(juce::Point<int> pt, ClipId& outClipId, int& outNoteIdx, bool& outRightEdge) const
{
    outClipId = {};
    outNoteIdx = -1;
    outRightEdge = false;

    const PatternTrack* trk = activeTrack();
    if (trk == nullptr)
        return false;

    const bool drum = isDrumMode();
    auto testClip = [&](const Clip& cl) -> bool
    {
        for (int i = static_cast<int>(cl.midiNotes.size()) - 1; i >= 0; --i)
        {
            const auto& n = cl.midiNotes[static_cast<std::size_t>(i)];
            if (noteToRow_[n.note] < 0)
                continue;
            const double absStart = cl.startStep + (n.startStep - cl.offsetSteps);
            const float x0 = stepToX(absStart);
            const float y0 = noteToY(n.note);
            if (drum)
            {
                const float rad = std::clamp(rowHeight_ * 0.44f, 5.0f, 10.0f);
                const float cx = x0 + rad + 1.0f;
                const float cy = y0 + rowHeight_ * 0.5f;
                const juce::Rectangle<float> r(cx - rad - 2.0f, cy - rad - 2.0f, (rad + 2.0f) * 2.0f, (rad + 2.0f) * 2.0f);
                if (r.contains(pt.toFloat()))
                {
                    outClipId = cl.id;
                    outNoteIdx = i;
                    outRightEdge = false;
                    return true;
                }
            }
            else
            {
                const float x1 = stepToX(absStart + n.lengthSteps);
                const juce::Rectangle<float> r(x0, y0, std::max(6.0f, x1 - x0), rowHeight_);
                if (r.contains(pt.toFloat()))
                {
                    outClipId = cl.id;
                    outNoteIdx = i;
                    outRightEdge = (pt.x >= static_cast<int>(r.getRight()) - 7);
                    return true;
                }
            }
        }
        return false;
    };

    // Prefer active/selected clips first
    for (const auto& cl : trk->clips)
    {
        if (cl.isMidi() && (cl.id == clipId_ || selectedClipIds_.count(cl.id) > 0))
            if (testClip(cl))
                return true;
    }
    for (const auto& cl : trk->clips)
    {
        if (cl.isMidi() && cl.id != clipId_ && selectedClipIds_.count(cl.id) == 0)
            if (testClip(cl))
                return true;
    }
    return false;
}

void PianoRollPanel::timerCallback()
{
    if (dragMode_ == DragMode::MoveNotes)
    {
        const auto gArea = gridArea();
        constexpr int kEdgeZone = 18;
        bool scrolled = false;

        const float visibleRows = std::max(1.0f, static_cast<float>(gArea.getHeight()) / rowHeight_);
        const float maxScrollRow = std::max(0.0f, static_cast<float>(visibleNotes_.size()) - visibleRows);

        if (lastDragPt_.y < gArea.getY() + kEdgeZone)
        {
            const float dist = static_cast<float>((gArea.getY() + kEdgeZone) - lastDragPt_.y);
            const float speed = std::clamp(0.3f + dist * 0.035f, 0.3f, 2.2f);
            const float next = std::clamp(scrollTopRow_ - speed, 0.0f, maxScrollRow);
            if (std::abs(next - scrollTopRow_) > 1e-4f)
            {
                scrollTopRow_ = next;
                scrolled = true;
            }
        }
        else if (lastDragPt_.y > gArea.getBottom() - kEdgeZone)
        {
            const float dist = static_cast<float>(lastDragPt_.y - (gArea.getBottom() - kEdgeZone));
            const float speed = std::clamp(0.3f + dist * 0.035f, 0.3f, 2.2f);
            const float next = std::clamp(scrollTopRow_ + speed, 0.0f, maxScrollRow);
            if (std::abs(next - scrollTopRow_) > 1e-4f)
            {
                scrollTopRow_ = next;
                scrolled = true;
            }
        }

        if (lastDragPt_.x < gArea.getX() + kEdgeZone)
        {
            const float dist = static_cast<float>((gArea.getX() + kEdgeZone) - lastDragPt_.x);
            const double stepSpeed = std::clamp(0.25 + static_cast<double>(dist) * 0.04, 0.25, 3.0);
            const double nextX = std::max(0.0, scrollXSteps_ - stepSpeed);
            if (std::abs(nextX - scrollXSteps_) > 1e-4)
            {
                scrollXSteps_ = nextX;
                scrolled = true;
            }
        }
        else if (lastDragPt_.x > gArea.getRight() - kEdgeZone)
        {
            const float dist = static_cast<float>(lastDragPt_.x - (gArea.getRight() - kEdgeZone));
            const double stepSpeed = std::clamp(0.25 + static_cast<double>(dist) * 0.04, 0.25, 3.0);
            scrollXSteps_ += stepSpeed;
            scrolled = true;
        }

        if (scrolled)
        {
            applyMoveNotesDrag(lastDragPt_, lastDragShiftDown_);
            repaint();
        }
    }

    const std::int64_t curPos = engine_.sequencer().position();
    if (activeTrack() != nullptr && (engine_.sequencer().isPlaying() || curPos != lastPaintedPlayheadPos_))
    {
        lastPaintedPlayheadPos_ = curPos;
        repaint();
    }
}

void PianoRollPanel::resized()
{
    auto top = getLocalBounds().removeFromTop(kToolbarH).reduced(8, 3);
    panicBtn_.setBounds(top.removeFromRight(46));
    top.removeFromRight(4);
    soloBtn_.setBounds(top.removeFromRight(26));
    top.removeFromRight(4);
    auditionBtn_.setBounds(top.removeFromRight(44));
    top.removeFromRight(4);
    snapBtn_.setBounds(top.removeFromRight(48));
    top.removeFromRight(6);
    quantizeModeBtn_.setBounds(top.removeFromRight(22));
    top.removeFromRight(1);
    quantizeBtn_.setBounds(top.removeFromRight(68));
    top.removeFromRight(6);
    gridCombo_.setBounds(top.removeFromRight(68));
    top.removeFromRight(6);
    scaleMenuBtn_.setBounds(top.removeFromRight(isDrumMode() ? 66 : 96));
    top.removeFromRight(6);
    modeCombo_.setBounds(top.removeFromRight(78));
    top.removeFromRight(8);
    titleLabel_.setBounds(top);

    constexpr int kZoomSize = StudioOneZoomCorner::kSliderLength + StudioOneZoomCorner::kThickness;
    zoomCorner_.setBounds(getWidth() - kZoomSize, getHeight() - kZoomSize, kZoomSize, kZoomSize);
    zoomCorner_.toFront(false);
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

    const PatternTrack* trk = activeTrack();
    const double trackLen = trackTimelineLengthSteps();
    const juce::Colour trackCol = trackNoteColour();

    // Draw step ruler + clip selection bars
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(rArea);
        const int spb = song_.stepsPerBeat();
        const int stepsPerBar = song_.stepsPerBar();
        const int totalSteps = static_cast<int>(std::ceil(trackLen)) + stepsPerBar;

        // Draw clip span bars along bottom of ruler
        if (trk != nullptr)
        {
            for (const auto& cl : trk->clips)
            {
                if (!cl.isMidi())
                    continue;
                const float cx0 = stepToX(cl.startStep);
                const float cx1 = stepToX(cl.startStep + std::max(0.25, cl.lengthSteps));
                if (cx1 < rArea.getX() || cx0 > rArea.getRight())
                    continue;
                const bool isSelClip = selectedClipIds_.count(cl.id) > 0;
                if (isSelClip)
                {
                    g.setColour(Palette::accent.withAlpha(0.24f));
                    g.fillRect(cx0, static_cast<float>(rArea.getY()), cx1 - cx0, static_cast<float>(rArea.getHeight()));
                    g.setColour(Palette::accent);
                    g.fillRect(cx0, static_cast<float>(rArea.getBottom() - 3), cx1 - cx0, 3.0f);
                }
                else
                {
                    g.setColour(trackCol.withAlpha(0.45f));
                    g.fillRect(cx0, static_cast<float>(rArea.getBottom() - 3), cx1 - cx0, 3.0f);
                }
            }
        }

        g.setFont(Typography::micro(false));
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

        // Playhead triangle marker in ruler (visible both while playing and when stopped)
        if (trk != nullptr)
        {
            const Timing timing(song_.bpm(), std::max(8000.0, engine_.sampleRate()), song_.swing());
            const double curStep = static_cast<double>(engine_.sequencer().position()) / std::max(1.0, timing.samplesPerStep());
            const float px = stepToX(curStep);
            if (px >= static_cast<float>(rArea.getX()) - 6.0f && px <= static_cast<float>(rArea.getRight()) + 6.0f)
            {
                juce::Path tri;
                const float bottomY = static_cast<float>(rArea.getBottom());
                tri.addTriangle(px - 5.0f, bottomY - 8.0f, px + 5.0f, bottomY - 8.0f, px, bottomY);
                g.setColour(Palette::accent);
                g.fillPath(tri);
            }
        }
    }

    // Draw note grid & piano/drum rows
    const bool drumMode = isDrumMode();
    const bool scaleActive = isScaleActive();
    const int kw = keyStripWidth();
    const int totalRows = static_cast<int>(visibleNotes_.size());
    const int firstRow = std::clamp(static_cast<int>(std::floor(scrollTopRow_)), 0, std::max(0, totalRows - 1));
    const int visibleRowSpan = static_cast<int>(std::ceil(static_cast<float>(gArea.getHeight()) / rowHeight_)) + 2;
    const int lastRow = std::min(totalRows - 1, firstRow + visibleRowSpan);

    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(gArea);

        for (int r = firstRow; r <= lastRow; ++r)
        {
            const int n = visibleNotes_[static_cast<std::size_t>(r)];
            const float y = rowToY(r);

            juce::Colour rowBg;
            if (drumMode)
            {
                const bool isCoreGm = (n >= 35 && n <= 59);
                rowBg = (r % 2 == 0)
                            ? (isCoreGm ? Palette::tone(0xff1d2028) : Palette::tone(0xff16181e))
                            : (isCoreGm ? Palette::tone(0xff181b22) : Palette::tone(0xff13151a));
            }
            else if (scaleActive)
            {
                if (isScaleRoot(n))
                    rowBg = Palette::tone(0xff1d212b).interpolatedWith(Palette::accent, 0.14f);
                else if (isNoteInScale(n))
                    rowBg = Palette::tone(0xff1f232c);
                else
                    rowBg = Palette::tone(0xff12141a);
            }
            else
            {
                rowBg = isBlackKey(n) ? Palette::tone(0xff14161b) : Palette::tone(0xff1a1d24);
            }

            g.setColour(rowBg);
            g.fillRect(static_cast<float>(gArea.getX()), y, static_cast<float>(gArea.getWidth()), rowHeight_);

            const bool isOctaveDivider = !drumMode && (n % 12 == 0);
            g.setColour(isOctaveDivider ? Palette::gridLine.brighter(0.15f) : Palette::gridLine.withAlpha(0.35f));
            g.drawHorizontalLine(static_cast<int>(y + rowHeight_), static_cast<float>(gArea.getX()),
                                 static_cast<float>(gArea.getRight()));
        }

        // Highlight MIDI clip regions on this track (selected clips stand out clearly)
        if (trk != nullptr)
        {
            for (const auto& cl : trk->clips)
            {
                if (!cl.isMidi())
                    continue;
                const float cx0 = stepToX(cl.startStep);
                const float cx1 = stepToX(cl.startStep + std::max(0.25, cl.lengthSteps));
                if (cx1 < gArea.getX() || cx0 > gArea.getRight())
                    continue;

                const bool isSelClip = selectedClipIds_.count(cl.id) > 0;
                if (isSelClip)
                {
                    g.setColour(Palette::accent.withAlpha(0.11f));
                    g.fillRect(cx0, static_cast<float>(gArea.getY()), cx1 - cx0, static_cast<float>(gArea.getHeight()));
                    g.setColour(Palette::accent.withAlpha(0.85f));
                    g.fillRect(cx0, static_cast<float>(gArea.getY()), cx1 - cx0, 2.5f);
                    g.drawVerticalLine(static_cast<int>(cx0), static_cast<float>(gArea.getY()), static_cast<float>(gArea.getBottom()));
                    g.drawVerticalLine(static_cast<int>(cx1), static_cast<float>(gArea.getY()), static_cast<float>(gArea.getBottom()));
                }
                else
                {
                    g.setColour(trackCol.withAlpha(0.035f));
                    g.fillRect(cx0, static_cast<float>(gArea.getY()), cx1 - cx0, static_cast<float>(gArea.getHeight()));
                    g.setColour(Palette::gridLine.brighter(0.25f));
                    g.drawVerticalLine(static_cast<int>(cx0), static_cast<float>(gArea.getY()), static_cast<float>(gArea.getBottom()));
                    g.drawVerticalLine(static_cast<int>(cx1), static_cast<float>(gArea.getY()), static_cast<float>(gArea.getBottom()));
                }
            }
        }

        // Shade area past track timeline end
        const float trackEndX = stepToX(trackLen);
        if (trackEndX < static_cast<float>(gArea.getRight()))
        {
            g.setColour(juce::Colours::black.withAlpha(0.28f));
            g.fillRect(trackEndX, static_cast<float>(gArea.getY()),
                       static_cast<float>(gArea.getRight()) - trackEndX, static_cast<float>(gArea.getHeight()));
        }

        // Vertical grid lines
        const double stepInc = std::max(0.5, gridDivisionSteps_);
        const int spb = song_.stepsPerBeat();
        const int stepsPerBar = song_.stepsPerBar();
        for (double s = 0.0; s <= trackLen + stepsPerBar; s += stepInc)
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

        // Notes across ALL MIDI clips on the selected MIDI track
        if (trk != nullptr)
        {
            const bool hasClipSelection = !selectedClipIds_.empty();
            g.setFont(Typography::bold(9.5f));
            for (const auto& cl : trk->clips)
            {
                if (!cl.isMidi())
                    continue;
                const bool isInSelectedClip = selectedClipIds_.count(cl.id) > 0;
                const bool isDimmedClip = hasClipSelection && !isInSelectedClip;

                for (int i = 0; i < static_cast<int>(cl.midiNotes.size()); ++i)
                {
                    const auto& n = cl.midiNotes[static_cast<std::size_t>(i)];
                    if (noteToRow_[n.note] < 0)
                        continue;
                    const double absStart = cl.startStep + (n.startStep - cl.offsetSteps);
                    const float x0 = stepToX(absStart);
                    const float x1 = stepToX(absStart + n.lengthSteps);
                    const float y0 = noteToY(n.note);
                    if (y0 + rowHeight_ < gArea.getY() || y0 > gArea.getBottom())
                        continue;

                    const bool sel = (cl.id == clipId_ && selectedIndices_.count(i) > 0);
                    const float velNorm = static_cast<float>(n.velocity) / 127.0f;
                    const juce::Colour velCol = trackCol.darker(0.28f).interpolatedWith(trackCol.brighter(0.22f), velNorm);
                    juce::Colour baseCol = sel ? velCol.brighter(0.30f)
                                               : (isInSelectedClip ? velCol.brighter(0.10f) : velCol);
                    if (isDimmedClip)
                        baseCol = baseCol.withAlpha(0.50f);

                    const juce::Colour borderCol = sel
                        ? Palette::ink()
                        : (isInSelectedClip ? Palette::accent.interpolatedWith(Palette::ink(), 0.25f)
                                            : baseCol.brighter(0.35f));
                    const float borderW = sel ? 1.7f : (isInSelectedClip ? 1.25f : 0.8f);

                    if (drumMode)
                    {
                        const float rad = std::clamp(rowHeight_ * 0.42f, 4.5f, 9.5f);
                        const float cx = x0 + rad + 1.0f;
                        const float cy = y0 + rowHeight_ * 0.5f;
                        if (cx + rad < gArea.getX() || cx - rad > gArea.getRight())
                            continue;

                        juce::Path diamond;
                        diamond.startNewSubPath(cx, cy - rad);
                        diamond.lineTo(cx + rad, cy);
                        diamond.lineTo(cx, cy + rad);
                        diamond.lineTo(cx - rad, cy);
                        diamond.closeSubPath();

                        g.setColour(baseCol);
                        g.fillPath(diamond);
                        g.setColour(borderCol);
                        g.strokePath(diamond, juce::PathStrokeType(borderW));
                    }
                    else
                    {
                        if (x1 < gArea.getX() || x0 > gArea.getRight())
                            continue;
                        const juce::Rectangle<float> nr(x0 + 0.5f, y0 + 1.0f, std::max(4.0f, x1 - x0 - 1.0f), rowHeight_ - 2.0f);
                        g.setColour(baseCol);
                        g.fillRoundedRectangle(nr, 2.5f);
                        g.setColour(borderCol);
                        g.drawRoundedRectangle(nr, 2.5f, borderW);

                        if (nr.getWidth() >= 24.0f && rowHeight_ >= 11.0f)
                        {
                            g.setColour(Palette::onColour(baseCol).withAlpha(isDimmedClip ? 0.65f : 1.0f));
                            g.drawText(noteName(n.note), nr.reduced(3.0f, 0.0f).toNearestInt(),
                                       juce::Justification::centredLeft, false);
                        }
                    }
                }
            }
        }
        else
        {
            g.setColour(Palette::textDim);
            g.setFont(Typography::label(false));
            g.drawText("Select a MIDI track or double-click a MIDI clip to edit notes.",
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

        // Playhead line across track timeline (visible both while playing and when stopped)
        if (trk != nullptr)
        {
            const Timing timing(song_.bpm(), std::max(8000.0, engine_.sampleRate()), song_.swing());
            const double curStep = static_cast<double>(engine_.sequencer().position()) / std::max(1.0, timing.samplesPerStep());
            const float px = stepToX(curStep);
            if (px >= static_cast<float>(gArea.getX()) && px <= static_cast<float>(gArea.getRight()))
            {
                g.setColour(engine_.sequencer().isPlaying() ? Palette::accent : Palette::accent.withAlpha(0.85f));
                g.drawVerticalLine(static_cast<int>(px), static_cast<float>(gArea.getY()), static_cast<float>(gArea.getBottom()));
            }
        }
    }

    // Left keyboard / drum pad label strip
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(kArea);
        g.setFont(Typography::micro(true));
        const bool folded = foldToggle_.getToggleState();

        for (int r = firstRow; r <= lastRow; ++r)
        {
            const int n = visibleNotes_[static_cast<std::size_t>(r)];
            const float y = rowToY(r);
            const bool isAud = (n == auditioningNote_);

            if (drumMode)
            {
                const bool isCoreGm = (n >= 35 && n <= 59);
                const juce::Colour padBg = isAud
                    ? trackCol
                    : (isCoreGm ? Palette::panelHeader.brighter(0.06f) : Palette::panelBackground);
                g.setColour(padBg);
                g.fillRect(0.0f, y, static_cast<float>(kw), rowHeight_);
                g.setColour(Palette::gridLine);
                g.drawHorizontalLine(static_cast<int>(y + rowHeight_), 0.0f, static_cast<float>(kw));

                if (rowHeight_ >= 10.0f)
                {
                    const auto label = drumName(n);
                    const auto pitchStr = noteName(n);
                    const bool isNamedDrum = (label != pitchStr);
                    g.setColour(isAud ? Palette::onColour(trackCol) : (isCoreGm ? Palette::text : Palette::textDim));
                    g.drawText(label, 5, static_cast<int>(y), kw - (isNamedDrum ? 30 : 10), static_cast<int>(rowHeight_),
                               juce::Justification::centredLeft, true);
                    if (isNamedDrum)
                    {
                        g.setColour(isAud ? Palette::onColour(trackCol).withAlpha(0.85f) : Palette::textDim.withAlpha(0.75f));
                        g.drawText(pitchStr, kw - 28, static_cast<int>(y), 24, static_cast<int>(rowHeight_),
                                   juce::Justification::centredRight, false);
                    }
                }
            }
            else
            {
                const bool black = isBlackKey(n);
                const bool isRoot = isScaleRoot(n);
                const bool inScale = isNoteInScale(n);

                juce::Colour keyCol = isAud
                    ? Palette::accent
                    : (black ? juce::Colour(0xff1e2028) : juce::Colour(0xffd4d6de));
                if (!isAud && scaleActive && !inScale)
                    keyCol = black ? juce::Colour(0xff14161b) : juce::Colour(0xff8c909c);

                g.setColour(keyCol);
                g.fillRect(0.0f, y, static_cast<float>(kw), rowHeight_);

                if (isRoot && !isAud)
                {
                    g.setColour(Palette::accent);
                    g.fillRect(0.0f, y, 4.0f, rowHeight_);
                }

                g.setColour(Palette::gridLine);
                g.drawHorizontalLine(static_cast<int>(y + rowHeight_), 0.0f, static_cast<float>(kw));

                const bool isOctaveC = (n % 12 == 0);
                const bool showLabel = (rowHeight_ >= 10.0f) || isOctaveC || folded || isRoot;
                if (showLabel && rowHeight_ >= 8.5f)
                {
                    const float labelSize = std::clamp(rowHeight_ * 0.68f, 8.0f, 10.5f);
                    g.setFont(isOctaveC || isRoot ? Typography::bold(labelSize) : Typography::regular(labelSize));
                    const juce::Colour baseText = isAud ? Palette::onColour(Palette::accent) : Palette::onColour(keyCol);
                    g.setColour((isOctaveC || isRoot || isAud) ? baseText : baseText.withAlpha(0.76f));
                    g.drawText(noteName(n), 5, static_cast<int>(y), kw - 9, static_cast<int>(rowHeight_),
                               juce::Justification::centredRight, false);
                }
            }
        }
        g.setColour(Palette::gridLine);
        g.drawVerticalLine(kw - 1, static_cast<float>(kArea.getY()), static_cast<float>(kArea.getBottom()));
    }

    // Velocity lane
    g.setColour(Palette::surface);
    g.fillRect(0, vArea.getY(), getWidth(), vArea.getHeight());
    g.setColour(Palette::gridLine);
    g.drawHorizontalLine(vArea.getY(), 0.0f, static_cast<float>(getWidth()));
    g.setFont(Typography::bold(9.5f));
    g.setColour(Palette::textDim);
    g.drawText("VEL", 4, vArea.getY() + 4, kw - 8, 16, juce::Justification::centred);

    if (trk != nullptr)
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(vArea);
        const float maxH = static_cast<float>(vArea.getHeight() - 10);
        const bool hasClipSelection = !selectedClipIds_.empty();
        for (const auto& cl : trk->clips)
        {
            if (!cl.isMidi())
                continue;
            const bool isDimmedClip = hasClipSelection && selectedClipIds_.count(cl.id) == 0;
            for (int i = 0; i < static_cast<int>(cl.midiNotes.size()); ++i)
            {
                const auto& n = cl.midiNotes[static_cast<std::size_t>(i)];
                const float x = stepToX(cl.startStep + (n.startStep - cl.offsetSteps));
                if (x < vArea.getX() - 8 || x > vArea.getRight() + 8)
                    continue;
                const float h = (static_cast<float>(n.velocity) / 127.0f) * maxH;
                const float topY = static_cast<float>(vArea.getBottom() - 4) - h;
                const bool sel = (cl.id == clipId_ && selectedIndices_.count(i) > 0);
                g.setColour(sel ? Palette::ink() : (isDimmedClip ? trackCol.withAlpha(0.45f) : trackCol));
                g.fillRect(x, topY, 4.0f, h);
                g.fillEllipse(x - 1.5f, topY - 2.5f, 7.0f, 5.0f);
            }
        }
    }
}

void PianoRollPanel::zoomAroundX(float newPixelsPerStep, float mouseX)
{
    const float clamped = std::clamp(newPixelsPerStep, 4.0f, 128.0f);
    const double anchorStep = xToStep(mouseX);
    pixelsPerStep_ = clamped;
    scrollXSteps_ = std::max(0.0, anchorStep - static_cast<double>(mouseX - static_cast<float>(keyStripWidth())) / static_cast<double>(pixelsPerStep_));
    syncZoomCorner();
    repaint();
}

void PianoRollPanel::zoomAroundY(float newRowHeight, float mouseY)
{
    const float clamped = std::clamp(newRowHeight, 8.0f, 36.0f);
    const float gridTop = static_cast<float>(kToolbarH + kRulerH);
    const float anchorRow = scrollTopRow_ + (mouseY - gridTop) / rowHeight_;
    rowHeight_ = clamped;
    const float visibleRows = std::max(1.0f, static_cast<float>(gridArea().getHeight()) / rowHeight_);
    const float maxScroll = std::max(0.0f, static_cast<float>(visibleNotes_.size()) - visibleRows);
    scrollTopRow_ = std::clamp(anchorRow - (mouseY - gridTop) / rowHeight_, 0.0f, maxScroll);
    syncZoomCorner();
    repaint();
}

void PianoRollPanel::syncZoomCorner()
{
    const float tx = std::clamp((std::log2(std::clamp(pixelsPerStep_, 4.0f, 128.0f)) - std::log2(4.0f)) /
                                    (std::log2(128.0f) - std::log2(4.0f)),
                                0.0f, 1.0f);
    const float logMinZ = std::log2(StudioOneZoomCorner::kMinZoomX);
    const float logMaxZ = std::log2(StudioOneZoomCorner::kMaxZoomX);
    const float zx = std::pow(2.0f, logMinZ + tx * (logMaxZ - logMinZ));

    const float ty = std::clamp((rowHeight_ - 8.0f) / (36.0f - 8.0f), 0.0f, 1.0f);
    const float zy = 1.0f + ty * 1.5f;
    zoomCorner_.setZoomLevels(zx, zy);
}

void PianoRollPanel::mouseMove(const juce::MouseEvent& e)
{
    const auto pt = e.getPosition();
    if (pt.y >= kToolbarH && std::abs(pt.x - keyStripWidth()) <= 4)
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    }
    else if (rulerArea().contains(pt))
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }
    else if (gridArea().contains(e.getPosition()))
    {
        ClipId hitClip;
        int hitIdx = -1;
        bool rightEdge = false;
        if (hitTestAnyNote(e.getPosition(), hitClip, hitIdx, rightEdge))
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

    if (pt.y >= kToolbarH && std::abs(pt.x - keyStripWidth()) <= 4)
    {
        dragMode_ = DragMode::ResizeKeyStrip;
        dragStartPt_ = pt;
        return;
    }

    if (rulerArea().contains(pt))
    {
        const Timing timing(song_.bpm(), std::max(8000.0, engine_.sampleRate()), song_.swing());
        const double curStep = static_cast<double>(engine_.sequencer().position()) / std::max(1.0, timing.samplesPerStep());
        const float playheadPx = stepToX(curStep);
        if (std::abs(static_cast<float>(pt.x) - playheadPx) <= 10.0f)
        {
            dragMode_ = DragMode::ScrubPlayhead;
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
            return;
        }

        dragMode_ = DragMode::RulerZoom;
        rulerDragged_ = false;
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

    if (activeTrack() == nullptr)
        return;

    if (velocityArea().contains(pt))
    {
        // Select the clip under the cursor if any, else activeClip()
        const double absStep = xToStep(static_cast<float>(pt.x));
        if (Clip* under = findClipContainingStep(absStep); under != nullptr && under->id != clipId_)
        {
            clipId_ = under->id;
            selectedIndices_.clear();
        }
        Clip* c = activeClip();
        if (c == nullptr)
            return;
        dragMode_ = DragMode::Velocity;
        dragStartPt_ = pt;
        lastVelDragPt_ = pt;
        dragPrimaryIndex_ = -1;
        dragOriginalNotes_ = c->midiNotes;
        dragUndoPushed_ = false;
        mouseDrag(e);
        return;
    }

    if (gridArea().contains(pt))
    {
        ClipId hitClipId;
        int hit = -1;
        bool rightEdge = false;
        if (hitTestAnyNote(pt, hitClipId, hit, rightEdge) && hitClipId.isValid())
        {
            if (clipId_ != hitClipId)
            {
                clipId_ = hitClipId;
                selectedIndices_.clear();
            }
        }

        Clip* c = activeClip();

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

        if (hit >= 0 && c != nullptr)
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

            // Alt+Drag on a note duplicates all selected notes and drags the copies in one gesture
            if (!rightEdge && e.mods.isAltDown())
            {
                auto notes = c->midiNotes;
                std::unordered_set<int> newSel;
                int newPrimary = hit;
                for (int idx : selectedIndices_)
                {
                    if (idx >= 0 && idx < static_cast<int>(c->midiNotes.size()))
                    {
                        const int dupIdx = static_cast<int>(notes.size());
                        notes.push_back(c->midiNotes[static_cast<std::size_t>(idx)]);
                        newSel.insert(dupIdx);
                        if (idx == hit)
                            newPrimary = dupIdx;
                    }
                }
                commitNotes(notes, true);
                selectedIndices_ = std::move(newSel);
                hit = newPrimary;
                dragUndoPushed_ = true;
            }
            else
            {
                dragUndoPushed_ = false;
            }

            dragPrimaryIndex_ = hit;
            dragStartPt_ = pt;
            lastDragPt_ = pt;
            lastDragShiftDown_ = e.mods.isShiftDown();
            dragStartScrollTopRow_ = scrollTopRow_;
            dragStartScrollXSteps_ = scrollXSteps_;
            dragOriginalNotes_ = c->midiNotes;
            dragMode_ = rightEdge ? DragMode::ResizeNote : DragMode::MoveNotes;
            auditionNoteOn(c->midiNotes[static_cast<std::size_t>(hit)].note,
                           c->midiNotes[static_cast<std::size_t>(hit)].velocity);
            repaint();
        }
        else
        {
            const double absStep = xToStep(static_cast<float>(pt.x));
            if (Clip* under = findClipContainingStep(absStep); under != nullptr && under->id != clipId_)
            {
                clipId_ = under->id;
                selectedIndices_.clear();
            }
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

    if (dragMode_ == DragMode::ResizeKeyStrip)
    {
        if (isDrumMode())
            drumKeyWidth_ = std::clamp(pt.x, 84, 220);
        else
            pianoKeyWidth_ = std::clamp(pt.x, 54, 180);
        repaint();
        return;
    }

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

            const bool drum = isDrumMode();
            selectedIndices_ = marqueeBaseSelection_;
            for (int i = 0; i < static_cast<int>(c->midiNotes.size()); ++i)
            {
                const auto& n = c->midiNotes[static_cast<std::size_t>(i)];
                if (noteToRow_[n.note] < 0)
                    continue;
                const double absStart = c->startStep + (n.startStep - c->offsetSteps);
                const float x0 = stepToX(absStart);
                const float y0 = noteToY(n.note);
                juce::Rectangle<float> nr;
                if (drum)
                {
                    const float rad = std::clamp(rowHeight_ * 0.42f, 4.5f, 9.5f);
                    nr = juce::Rectangle<float>(x0 + 1.0f, y0 + rowHeight_ * 0.5f - rad, rad * 2.0f, rad * 2.0f);
                }
                else
                {
                    const float x1 = stepToX(absStart + n.lengthSteps);
                    nr = juce::Rectangle<float>(x0, y0, std::max(4.0f, x1 - x0), rowHeight_);
                }
                if (mr.intersects(nr))
                    selectedIndices_.insert(i);
            }
        }
        repaint();
        return;
    }

    if (dragMode_ == DragMode::ScrubPlayhead)
    {
        const double rawStep = std::max(0.0, xToStep(static_cast<float>(pt.x)));
        const double targetStep = e.mods.isShiftDown() ? rawStep : std::max(0.0, snapStep(rawStep));
        if (onSeekRequested)
        {
            onSeekRequested(juce::roundToInt(targetStep));
        }
        else
        {
            const Timing timing(song_.bpm(), engine_.sampleRate(), song_.swing());
            engine_.sequencer().requestSeek(timing.stepToSample(targetStep));
        }
        lastPaintedPlayheadPos_ = -1;
        repaint();
        return;
    }

    if (dragMode_ == DragMode::RulerZoom)
    {
        if (!rulerDragged_ && pt.getDistanceFrom(dragStartPt_) >= 3)
            rulerDragged_ = true;
        if (!rulerDragged_)
            return;

        // Vertical drag zooms in (down) / out (up) anchored at the clicked step; horizontal drag pans smoothly
        const double dy = static_cast<double>(pt.y - dragStartPt_.y);
        const float factor = static_cast<float>(std::pow(2.0, dy / 70.0));
        pixelsPerStep_ = std::clamp(dragStartPixelsPerStep_ * factor, 4.0f, 128.0f);
        scrollXSteps_ = std::max(0.0, dragAnchorStep_ - static_cast<double>(pt.x - keyStripWidth()) / static_cast<double>(pixelsPerStep_));
        syncZoomCorner();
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

    if (dragMode_ == DragMode::PaintDrum)
    {
        if (!gridArea().contains(pt))
            return;
        const double absStep = snapStep(xToStep(static_cast<float>(pt.x)));
        const int note = yToNote(static_cast<float>(pt.y));
        if (std::abs(absStep - lastPaintedDrumStep_) < 1e-4 && note == lastPaintedDrumNote_)
            return;

        Clip* targetClip = ensureClipForStep(absStep, false);
        if (targetClip == nullptr)
            return;
        const double relStep = std::max(0.0, absStep - targetClip->startStep + targetClip->offsetSteps);

        // Avoid duplicate hit at the exact same (step, note)
        for (const auto& existing : targetClip->midiNotes)
        {
            if (existing.note == note && std::abs(existing.startStep - relStep) < 1e-3)
            {
                lastPaintedDrumStep_ = absStep;
                lastPaintedDrumNote_ = note;
                return;
            }
        }

        auto notes = targetClip->midiNotes;
        MidiNote n;
        n.note = static_cast<std::uint8_t>(note);
        n.velocity = 100;
        n.channel = 1;
        n.startStep = relStep;
        n.lengthSteps = std::max(0.25, gridDivisionSteps_);
        notes.push_back(n);
        selectedIndices_.insert(static_cast<int>(notes.size()) - 1);
        lastPaintedDrumStep_ = absStep;
        lastPaintedDrumNote_ = note;
        commitNotes(notes, false);
        auditionNoteOn(note, 100);
        return;
    }

    if (dragMode_ == DragMode::Velocity)
    {
        if (c == nullptr)
            return;
        const auto vArea = velocityArea();
        const float minX = static_cast<float>(std::min(lastVelDragPt_.x, pt.x)) - 8.0f;
        const float maxX = static_cast<float>(std::max(lastVelDragPt_.x, pt.x)) + 8.0f;
        const float dx = static_cast<float>(pt.x - lastVelDragPt_.x);
        const bool filterSelection = !selectedIndices_.empty();

        auto updated = c->midiNotes;
        bool changed = false;
        for (int i = 0; i < static_cast<int>(updated.size()); ++i)
        {
            if (filterSelection && selectedIndices_.count(i) == 0)
                continue;
            const float nx = stepToX(c->startStep + (updated[static_cast<std::size_t>(i)].startStep - c->offsetSteps));
            if (nx < minX || nx > maxX)
                continue;

            float interpY = static_cast<float>(pt.y);
            if (std::abs(dx) > 1.0f)
            {
                const float t = std::clamp((nx - static_cast<float>(lastVelDragPt_.x)) / dx, 0.0f, 1.0f);
                interpY = static_cast<float>(lastVelDragPt_.y) + t * static_cast<float>(pt.y - lastVelDragPt_.y);
            }
            const float norm = 1.0f - std::clamp(
                (interpY - static_cast<float>(vArea.getY()) - 4.0f) / std::max(1.0f, static_cast<float>(vArea.getHeight() - 8)),
                0.0f, 1.0f);
            const auto vel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::round(norm * 126.0f)) + 1, 1, 127));
            if (updated[static_cast<std::size_t>(i)].velocity != vel)
            {
                updated[static_cast<std::size_t>(i)].velocity = vel;
                changed = true;
            }
        }
        lastVelDragPt_ = pt;
        if (changed)
        {
            commitNotes(updated, !dragUndoPushed_);
            dragUndoPushed_ = true;
        }
        return;
    }

    if (c == nullptr || dragPrimaryIndex_ < 0 || dragPrimaryIndex_ >= static_cast<int>(dragOriginalNotes_.size()))
        return;

    auto updated = dragOriginalNotes_;
    const double clipLen = activeClipLengthSteps();

    if (dragMode_ == DragMode::MoveNotes)
    {
        lastDragPt_ = pt;
        lastDragShiftDown_ = e.mods.isShiftDown();
        applyMoveNotesDrag(pt, e.mods.isShiftDown());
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
}

void PianoRollPanel::applyMoveNotesDrag(juce::Point<int> pt, bool shiftDown)
{
    Clip* c = activeClip();
    if (c == nullptr || dragPrimaryIndex_ < 0 || dragPrimaryIndex_ >= static_cast<int>(dragOriginalNotes_.size()))
        return;

    auto updated = dragOriginalNotes_;
    const double deltaStepsRaw =
        static_cast<double>(pt.x - dragStartPt_.x) / static_cast<double>(pixelsPerStep_) +
        (scrollXSteps_ - dragStartScrollXSteps_);
    const bool shouldSnap = snapToggle_.getToggleState() && !shiftDown && gridDivisionSteps_ > 0.0;
    const double origPrimaryStart = dragOriginalNotes_[static_cast<std::size_t>(dragPrimaryIndex_)].startStep;
    double effectiveDelta = deltaStepsRaw;
    if (shouldSnap)
    {
        const double rawAbsTarget = std::max(c->startStep, c->startStep + (origPrimaryStart - c->offsetSteps) + deltaStepsRaw);
        const double snappedAbsStart = std::round(rawAbsTarget / gridDivisionSteps_) * gridDivisionSteps_;
        effectiveDelta = (snappedAbsStart - c->startStep + c->offsetSteps) - origPrimaryStart;
    }
    const int deltaRow = static_cast<int>(std::round(
        static_cast<float>(pt.y - dragStartPt_.y) / rowHeight_ + (scrollTopRow_ - dragStartScrollTopRow_)));

    for (int idx : selectedIndices_)
    {
        if (idx < 0 || idx >= static_cast<int>(updated.size()))
            continue;
        const auto& orig = dragOriginalNotes_[static_cast<std::size_t>(idx)];
        updated[static_cast<std::size_t>(idx)].startStep = std::max(0.0, orig.startStep + effectiveDelta);
        if (!visibleNotes_.empty() && noteToRow_[orig.note] >= 0)
        {
            const int targetRow = std::clamp(noteToRow_[orig.note] + deltaRow,
                                             0, static_cast<int>(visibleNotes_.size()) - 1);
            updated[static_cast<std::size_t>(idx)].note =
                static_cast<std::uint8_t>(visibleNotes_[static_cast<std::size_t>(targetRow)]);
        }
        else
        {
            updated[static_cast<std::size_t>(idx)].note =
                static_cast<std::uint8_t>(std::clamp(static_cast<int>(orig.note) - deltaRow, kMinNote, kMaxNote));
        }
    }

    const int newPrimaryNote = updated[static_cast<std::size_t>(dragPrimaryIndex_)].note;
    if (newPrimaryNote != auditioningNote_)
        auditionNoteOn(newPrimaryNote, updated[static_cast<std::size_t>(dragPrimaryIndex_)].velocity);

    commitNotes(updated, !dragUndoPushed_);
    dragUndoPushed_ = true;
}

void PianoRollPanel::mouseUp(const juce::MouseEvent& e)
{
    if (dragMode_ == DragMode::RulerZoom && !rulerDragged_)
    {
        const double rawStep = std::max(0.0, xToStep(static_cast<float>(e.x)));
        const double targetStep = e.mods.isShiftDown() ? rawStep : std::max(0.0, snapStep(rawStep));
        if (onSeekRequested)
        {
            onSeekRequested(juce::roundToInt(targetStep));
        }
        else
        {
            const Timing timing(song_.bpm(), engine_.sampleRate(), song_.swing());
            engine_.sequencer().requestSeek(timing.stepToSample(targetStep));
        }
        lastPaintedPlayheadPos_ = -1;
        repaint();
    }
    if (dragMode_ == DragMode::ScrubPlayhead)
        setMouseCursor(juce::MouseCursor::NormalCursor);
    rulerDragged_ = false;
    auditionNoteOff();
    dragMode_ = DragMode::None;
    dragPrimaryIndex_ = -1;
    lastPaintedDrumStep_ = -1.0;
    lastPaintedDrumNote_ = -1;
    dragOriginalNotes_.clear();
    dragUndoPushed_ = false;
    repaint();
}

void PianoRollPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (activeTrack() == nullptr || !gridArea().contains(e.getPosition()))
        return;

    ClipId hitClipId;
    int hit = -1;
    bool rightEdge = false;
    if (hitTestAnyNote(e.getPosition(), hitClipId, hit, rightEdge) && hitClipId.isValid())
    {
        clipId_ = hitClipId;
        if (Clip* c = activeClip())
        {
            auto notes = c->midiNotes;
            notes.erase(notes.begin() + hit);
            selectedIndices_.clear();
            commitNotes(notes, true);
        }
        return;
    }

    const double absStep = snapStep(xToStep(static_cast<float>(e.x)));
    const int note = yToNote(static_cast<float>(e.y));

    Clip* targetClip = ensureClipForStep(absStep, true);
    if (targetClip == nullptr)
        return;

    const double relStep = std::max(0.0, absStep - targetClip->startStep + targetClip->offsetSteps);
    auto notes = targetClip->midiNotes;
    MidiNote n;
    n.note = static_cast<std::uint8_t>(note);
    n.velocity = 100;
    n.channel = 1;
    n.startStep = relStep;
    n.lengthSteps = std::max(0.25, gridDivisionSteps_);
    notes.push_back(n);
    selectedIndices_.clear();
    selectedIndices_.insert(static_cast<int>(notes.size()) - 1);
    commitNotes(notes, true);
    auditionNoteOn(note, 100);
    juce::Component::SafePointer<PianoRollPanel> safeThis(this);
    const int playedNote = note;
    juce::Timer::callAfterDelay(200, [safeThis, playedNote]() {
        if (safeThis != nullptr && safeThis->auditioningNote_ == playedNote)
            safeThis->auditionNoteOff();
    });
}

void PianoRollPanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isAltDown())
    {
        const float factor = (wheel.deltaY > 0.0f) ? 1.16f : 0.86f;
        zoomAroundY(rowHeight_ * factor, static_cast<float>(e.y));
    }
    else if (e.mods.isCommandDown() || e.mods.isCtrlDown() || rulerArea().contains(e.getPosition()))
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
        const float visibleRows = std::max(1.0f, static_cast<float>(gridArea().getHeight()) / rowHeight_);
        const float maxScroll = std::max(0.0f, static_cast<float>(visibleNotes_.size()) - visibleRows);
        scrollTopRow_ = std::clamp(scrollTopRow_ - wheel.deltaY * 6.0f, 0.0f, maxScroll);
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

    double maxEnd = 0.0;
    for (auto n : noteClipboard_)
    {
        n.startStep += baseStep;
        maxEnd = std::max(maxEnd, n.startStep + n.lengthSteps);
        notes.push_back(n);
        pasted.push_back(n);
    }
    if (pasted.empty())
        return;

    const double neededLen = maxEnd - c->offsetSteps;
    if (neededLen > c->lengthSteps)
    {
        const int spb = std::max(1, song_.stepsPerBar());
        const double grownLen = std::ceil(neededLen / static_cast<double>(spb)) * static_cast<double>(spb);
        song_.resizeClip(patternId_, c->id, c->startStep, grownLen, c->offsetSteps);
    }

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
    const double absPasteStep = snapStep(xToStep(static_cast<float>(pt.x)));
    const double pasteStep = (c != nullptr) ? std::max(0.0, absPasteStep - c->startStep + c->offsetSteps) : 0.0;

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
    {
        const auto targetLabel = isDrumMode() ? drumName(samePitch) : ("note " + noteName(samePitch));
        m.addItem(9, "Select all on " + targetLabel, hasNotes);
    }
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
    const bool isCmdOrCtrl = key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown();

    if (isCmdOrCtrl && key.isKeyCode('V') && !noteClipboard_.empty() && activeTrack() != nullptr)
    {
        const Timing timing(song_.bpm(), std::max(8000.0, engine_.sampleRate()), song_.swing());
        const double playheadAbsStep =
            static_cast<double>(engine_.sequencer().position()) / std::max(1.0, timing.samplesPerStep());
        const double targetAbsStep =
            std::max(0.0, snapToggle_.getToggleState() ? snapStep(playheadAbsStep) : playheadAbsStep);
        if (Clip* targetClip = ensureClipForStep(targetAbsStep, false))
        {
            const double relStep = std::max(0.0, targetAbsStep - targetClip->startStep + targetClip->offsetSteps);
            pasteNotesAt(relStep);
            return true;
        }
    }

    Clip* c = activeClip();
    if (c == nullptr)
        return false;

    if ((key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) && !selectedIndices_.empty())
    {
        deleteSelectedNotes();
        return true;
    }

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

    if (key == juce::KeyPress::escapeKey)
    {
        if (!selectedIndices_.empty())
        {
            selectedIndices_.clear();
            repaint();
            return true;
        }
        return false;
    }

    if (!selectedIndices_.empty() &&
        (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey ||
         key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey))
    {
        if (onPushUndo_)
            onPushUndo_();

        const bool isShift = key.getModifiers().isShiftDown();
        if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
        {
            const int delta = (key == juce::KeyPress::upKey ? 1 : -1) * (isShift ? 12 : 1);
            int lastPitch = -1;
            int lastVel = 100;
            for (int idx : selectedIndices_)
            {
                if (idx >= 0 && idx < static_cast<int>(c->midiNotes.size()))
                {
                    auto& n = c->midiNotes[static_cast<std::size_t>(idx)];
                    n.note = static_cast<std::uint8_t>(std::clamp(static_cast<int>(n.note) + delta, 0, 127));
                    lastPitch = n.note;
                    lastVel = n.velocity;
                }
            }
            if (lastPitch >= 0)
            {
                auditionNoteOn(lastPitch, lastVel);
                juce::Component::SafePointer<PianoRollPanel> safeThis(this);
                const int playedNote = lastPitch;
                juce::Timer::callAfterDelay(180, [safeThis, playedNote]() {
                    if (safeThis != nullptr && safeThis->auditioningNote_ == playedNote)
                        safeThis->auditionNoteOff();
                });
            }
        }
        else
        {
            const double nudge = (key == juce::KeyPress::rightKey ? 1.0 : -1.0) *
                                 (isShift ? 0.25 : std::max(0.25, gridDivisionSteps_));
            for (int idx : selectedIndices_)
            {
                if (idx >= 0 && idx < static_cast<int>(c->midiNotes.size()))
                {
                    auto& n = c->midiNotes[static_cast<std::size_t>(idx)];
                    n.startStep = std::max(0.0, n.startStep + nudge);
                }
            }
        }
        if (onMidiChanged_)
            onMidiChanged_();
        repaint();
        return true;
    }

    return false;
}

} // namespace trami
