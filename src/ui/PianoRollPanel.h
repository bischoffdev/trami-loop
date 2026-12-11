#pragma once

#include "engine/AudioEngine.h"
#include "model/Ids.h"
#include "model/Song.h"
#include "ui/StudioOneZoomCorner.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <unordered_set>
#include <vector>

namespace trami
{

/// Docked Piano Roll MIDI editor (hosted in BottomDockPanel's "MIDI" tab).
class PianoRollPanel : public juce::Component, private juce::Timer
{
public:
    using MidiChangedCallback = std::function<void()>;

    PianoRollPanel(Song& song, AudioEngine& engine, PatternId patternId, MidiChangedCallback onMidiChanged);
    ~PianoRollPanel() override;

    void setPattern(PatternId patternId);
    void setTrack(PatternId patternId, int trackIndex, const std::unordered_set<ClipId>& selectedClips = {});
    void setSelectedClips(const std::unordered_set<ClipId>& selectedClips, ClipId primaryClip, int trackIndex);
    void setClip(ClipId clipId, int trackIndex);
    void refreshFromModel();
    int currentTrackIndex() const noexcept { return trackIndex_; }

    void setOnPushUndo(std::function<void()> cb) { onPushUndo_ = std::move(cb); }

    bool isSnapEnabled() const noexcept { return snapToggle_.getToggleState(); }
    bool isAuditionEnabled() const noexcept { return auditionToggle_.getToggleState(); }
    int gridComboId() const noexcept { return gridCombo_.getSelectedId(); }
    int quantizeModeId() const noexcept { return quantizeModeCombo_.getSelectedId(); }
    int scaleRootId() const noexcept { return scaleRootCombo_.getSelectedId(); }
    int scaleId() const noexcept { return scaleCombo_.getSelectedId(); }
    bool isFolded() const noexcept { return foldToggle_.getToggleState(); }
    void applyToolPreferences(bool snap, bool audition, int gridId, int quantizeModeId,
                              int scaleRootId, int scaleId, bool fold);

    std::function<void(int)> onTrackSoloChanged;
    std::function<void(int)> onSeekRequested;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void focusLost(FocusChangeType cause) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;

private:
    enum class DragMode
    {
        None,
        MoveNotes,
        ResizeNote,
        Velocity,
        PianoKey,
        RulerZoom,
        ScrubPlayhead,
        MarqueeSelect,
        PaintDrum,
        ResizeKeyStrip
    };

    void timerCallback() override;
    PatternTrack* activeTrack() noexcept;
    const PatternTrack* activeTrack() const noexcept;
    Clip* activeClip() noexcept;
    const Clip* activeClip() const noexcept;
    Clip* findClipContainingStep(double absStep) noexcept;
    Clip* ensureClipForStep(double absStep, bool pushUndo) noexcept;
    double activeClipLengthSteps() const noexcept;
    double trackTimelineLengthSteps() const noexcept;

    juce::Rectangle<int> gridArea() const noexcept;
    juce::Rectangle<int> rulerArea() const noexcept;
    juce::Rectangle<int> keyboardArea() const noexcept;
    juce::Rectangle<int> velocityArea() const noexcept;
    int keyStripWidth() const noexcept;

    bool isDrumMode() const noexcept;
    bool isScaleActive() const noexcept;
    bool isNoteInScale(int midiNote) const noexcept;
    bool isScaleRoot(int midiNote) const noexcept;
    void rebuildVisibleRows();
    void centerScrollOnClipNotes();
    juce::Colour trackNoteColour() const;

    float stepToX(double step) const noexcept;
    double xToStep(float x) const noexcept;
    float rowToY(int rowIndex) const noexcept;
    int yToRow(float y) const noexcept;
    float noteToY(int midiNote) const noexcept;
    int yToNote(float y) const noexcept;
    double snapStep(double step) const noexcept;
    int hitTestNote(juce::Point<int> pt, bool& outRightEdge) const;
    bool hitTestAnyNote(juce::Point<int> pt, ClipId& outClipId, int& outNoteIdx, bool& outRightEdge) const;
    void auditionNoteOn(int note, int velocity);
    void auditionNoteOff();
    void commitNotes(const std::vector<MidiNote>& notes, bool pushUndo);
    void copySelectedNotes();
    void cutSelectedNotes();
    void pasteNotesAt(double targetStep);
    void duplicateSelectedNotes();
    void deleteSelectedNotes();
    void quantizeNotes(double divisionSteps, bool quantizeLengths, double strength = 1.0);
    void applyCurrentQuantize();
    void selectMatchingNotes(const std::vector<MidiNote>& targets);
    void selectAllWithPitch(std::uint8_t midiNote);
    void showContextMenu(juce::Point<int> pt, int hitNoteIdx);
    void zoomAroundX(float newPixelsPerStep, float mouseX);
    void zoomAroundY(float newRowHeight, float mouseY);
    void syncZoomCorner();
    void applyMoveNotesDrag(juce::Point<int> pt, bool shiftDown);

    static bool isBlackKey(int midiNote) noexcept;
    static juce::String noteName(int midiNote);
    static juce::String drumName(int midiNote);

    static constexpr int kToolbarH = 28;
    static constexpr int kRulerH = 20;
    static constexpr int kKeyWidth = 80;
    static constexpr int kDrumKeyWidth = 118;
    static constexpr int kVelLaneH = 54;
    static constexpr int kMinNote = 0;
    static constexpr int kMaxNote = 127;

    Song& song_;
    AudioEngine& engine_;
    PatternId patternId_;
    ClipId clipId_;
    std::unordered_set<ClipId> selectedClipIds_;
    int trackIndex_ = -1;
    MidiChangedCallback onMidiChanged_;
    std::function<void()> onPushUndo_;

    void updateScaleButtonText();
    void showScaleMenu();
    void showQuantizeModeMenu();

    juce::Label titleLabel_;
    juce::ComboBox modeCombo_;
    juce::TextButton scaleMenuBtn_{"Scale"};
    juce::ComboBox scaleRootCombo_;
    juce::ComboBox scaleCombo_;
    juce::ToggleButton foldToggle_{"Fold"};
    juce::ComboBox gridCombo_;
    juce::TextButton quantizeBtn_{"Quantize"};
    juce::TextButton quantizeModeBtn_{};
    juce::ComboBox quantizeModeCombo_;
    juce::TextButton snapBtn_{"Snap"};
    juce::TextButton auditionBtn_{"Aud"};
    juce::TextButton soloBtn_{"S"};
    juce::ToggleButton snapToggle_{"Snap"};
    juce::ToggleButton auditionToggle_{"Audition"};
    juce::TextButton zoomOutBtn_{"-"};
    juce::TextButton zoomInBtn_{"+"};
    StudioOneZoomCorner zoomCorner_;

    double gridDivisionSteps_ = 2.0; ///< 8.0 = 1/4, 4.0 = 1/8, 2.0 = 1/16, 1.0 = 1/32 (32 steps/bar)
    int pianoKeyWidth_ = kKeyWidth;
    int drumKeyWidth_ = kDrumKeyWidth;
    float pixelsPerStep_ = 20.0f;
    float rowHeight_ = 14.0f;
    double scrollXSteps_ = 0.0;
    float scrollTopRow_ = 51.0f; ///< Top visible row index in visibleNotes_ (51 -> E5 when unfolded)
    std::vector<int> visibleNotes_;
    std::array<int, 128> noteToRow_{};

    std::unordered_set<int> selectedIndices_;
    std::unordered_set<int> marqueeBaseSelection_;
    DragMode dragMode_ = DragMode::None;
    int dragPrimaryIndex_ = -1;
    juce::Point<int> dragStartPt_;
    juce::Point<int> lastDragPt_;
    bool lastDragShiftDown_ = false;
    float dragStartScrollTopRow_ = 0.0f;
    double dragStartScrollXSteps_ = 0.0;
    juce::Point<int> lastVelDragPt_;
    juce::Point<int> marqueeEndPt_;
    double lastPaintedDrumStep_ = -1.0;
    int lastPaintedDrumNote_ = -1;
    std::int64_t lastPaintedPlayheadPos_ = -1;
    float dragStartPixelsPerStep_ = 20.0f;
    double dragAnchorStep_ = 0.0;
    bool rulerDragged_ = false;
    std::vector<MidiNote> dragOriginalNotes_;
    bool dragUndoPushed_ = false;
    int auditioningNote_ = -1;
    int auditionAutoOffTicks_ = 0;

    inline static std::vector<MidiNote> noteClipboard_;
    inline static double clipboardSpanSteps_ = 1.0;
};

} // namespace trami
