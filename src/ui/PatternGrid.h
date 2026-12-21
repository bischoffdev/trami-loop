#pragma once

#include "engine/StretchCache.h"
#include "model/Ids.h"
#include "model/Song.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <unordered_set>

namespace trami
{

class PatternGrid : public juce::Component,
                    public juce::TooltipClient,
                    public juce::FileDragAndDropTarget,
                    public juce::DragAndDropTarget
{
  public:
    juce::String getTooltip() override { return currentTooltip_; }
    struct ClipResizeInfo
    {
        ClipId clipId;
        double newStartStep = 0.0;
        double newLengthSteps = 0.0;
        double newOffsetSteps = 0.0;
    };

    struct ClipMoveInfo
    {
        ClipId clipId;
        int newTrack = 0;
        double newStep = 0.0;
    };

    enum class EditTool
    {
        Select = 0,
        Paint = 1,
        Erase = 2,
        Split = 3
    };

    class Listener
    {
      public:
        virtual ~Listener() = default;
        virtual void clipClicked(ClipId clipId) = 0;
        virtual void clipDoubleClicked(ClipId /*clipId*/) {}
        virtual void clipMoved(ClipId clipId, int newTrack, double newStep) = 0;
        virtual void clipsMoved(const std::vector<ClipMoveInfo>& moves)
        {
            for (const auto& m : moves)
                clipMoved(m.clipId, m.newTrack, m.newStep);
        }
        virtual void clipResized(ClipId clipId, double newStartStep, double newLengthSteps, double newOffsetSteps) = 0;
        virtual void clipsResized(const std::vector<ClipResizeInfo>& resizes)
        {
            for (const auto& r : resizes)
                clipResized(r.clipId, r.newStartStep, r.newLengthSteps, r.newOffsetSteps);
        }
        virtual void clipEnvelopeChanged(ClipId /*clipId*/, float /*gain*/, float /*fadeInSteps*/,
                                         float /*fadeOutSteps*/)
        {
        }
        virtual void clipVolumeEnvelopeChanged(ClipId /*clipId*/, std::vector<EnvelopePoint> /*points*/) {}
        virtual void clipPanEnvelopeChanged(ClipId /*clipId*/, std::vector<EnvelopePoint> /*points*/) {}
        virtual void trackAutomationChanged(int /*track*/, TrackEnvelopeType /*type*/, std::vector<EnvelopePoint> /*points*/) {}
        virtual void clipSplitRequested(const std::vector<ClipId>& /*clipIds*/, double /*splitStep*/) {}
        virtual void clipsJoinRequested(const std::vector<ClipId>& /*clipIds*/) {}
        virtual void clipPainted(int /*track*/, double /*startStep*/, double /*lengthSteps*/) {}
        virtual void markerAddRequested(double /*step*/) {}
        virtual void markerMoved(int /*markerId*/, double /*newStep*/) {}
        virtual void markerRenameRequested(int /*markerId*/) {}
        virtual void markerDeleteRequested(int /*markerId*/) {}
        virtual void tabLoopToMarkerSection(int /*direction*/) {}
        virtual void clipReverseRequested(ClipId /*clipId*/) {}
        virtual void clipsReverseRequested(const std::vector<ClipId>& /*clipIds*/) {}
        virtual void envelopeLockToggleRequested() {}
        virtual void clipFxRequested(ClipId /*clipId*/) {}
        virtual void clipFxBypassRequested(ClipId /*clipId*/) {}
        virtual void clipsTransposeDelta(const std::vector<ClipId>& /*clipIds*/, int /*deltaSemitones*/) {}
        virtual void clipsTransposeSet(const std::vector<ClipId>& /*clipIds*/, int /*semitones*/) {}
        virtual void clipDeleteRequested(ClipId clipId) = 0;
        virtual void clipsDeleteRequested(const std::vector<ClipId>& clipIds)
        {
            for (auto cid : clipIds)
                clipDeleteRequested(cid);
        }
        virtual void clipCutRequested(ClipId /*clipId*/) {}
        virtual void clipCopyRequested(ClipId /*clipId*/) {}
        virtual void clipPasteRequested(int /*track*/, int /*step*/) {}
        virtual void clipDuplicateRequested(ClipId /*clipId*/) {}
        virtual void clipDuplicatedTo(ClipId /*clipId*/, int /*track*/, double /*startStep*/) {}
        virtual void gridCellClicked(int track, int step) = 0;
        virtual void gridCellDoubleClicked(int track, int step) = 0;
        virtual void fileDroppedOnGrid(const juce::String& filePath, int track, int step) = 0;
        virtual void loopRegionChanged(int /*startStep*/, int /*endStep*/) {}
        virtual void playheadSeekRequested(int /*step*/) {}
        virtual void zoomRequested(float /*deltaX*/, float /*deltaY*/, juce::Point<int> /*anchorInGrid*/) {}
        virtual void zoomToLevelRequested(float /*targetZoomX*/, double /*anchorStep*/, int /*anchorViewportX*/) {}
        virtual void clipsDragging(const std::vector<DragClipOverride>& /*items*/) {}
        virtual void clipsDragEnded() {}
        virtual void patternLengthExtensionRequested(int /*minBars*/) {}
    };

    PatternGrid(const Song& song, StretchCache& stretchCache, PatternId patternId, Listener& listener);

    void setPattern(PatternId patternId);
    void setSelectedClip(ClipId clipId);
    void setSelectedClips(const std::vector<ClipId>& clipIds);
    void setSelectedTracks(const std::unordered_set<int>& tracks);
    bool isClipSelected(ClipId clipId) const noexcept;
    void deselectClip(ClipId clipId);
    void clearSelection();
    void startMarquee(juce::Point<int> pos, juce::ModifierKeys mods);
    void updateMarquee(juce::Point<int> pos);
    void finishMarquee();
    ClipId selectedClip() const noexcept { return selectedClips_.empty() ? ClipId{} : selectedClips_.back(); }
    const std::vector<ClipId>& selectedClips() const noexcept { return selectedClips_; }
    int selectedMarkerId() const noexcept { return selectedMarkerId_; }
    void clearSelectedMarker() noexcept { selectedMarkerId_ = -1; }
    void setCursorPosition(int track, int step);
    void clearCursor();
    int cursorTrack() const noexcept { return cursorTrack_; }
    int cursorStep() const noexcept { return cursorStep_; }
    double lastClickedStepOnClip() const noexcept { return lastClickedStepOnClip_; }
    void setPlayheadStep(double step);
    double playheadStep() const noexcept { return playheadStep_; }
    bool isRulerHorizontalDrag() const noexcept
    {
        return rulerDragMode_ == RulerDragMode::SeekPlayhead ||
               rulerDragMode_ == RulerDragMode::SetRegion ||
               rulerDragMode_ == RulerDragMode::MoveRegion ||
               rulerDragMode_ == RulerDragMode::ResizeStart ||
               rulerDragMode_ == RulerDragMode::ResizeEnd;
    }

    struct LiveRecordingPreview
    {
        bool active = false;
        int trackIndex = -1;
        double startStep = 0.0;
        double lengthSteps = 0.0;
        std::vector<float> peaks;
        std::vector<MidiNote> midiNotes;
    };
    void setLiveRecordingPreview(LiveRecordingPreview preview);
    void clearLiveRecordingPreview();
    double clipSpan(const Clip& clip, int trackIndex = -1) const;
    int loopStartStep() const noexcept { return loopStartStep_; }
    int loopEndStep() const noexcept { return loopEndStep_; }
    void setLoopRegion(int startStep, int endStep);
    void setLoopEnabled(bool enabled)
    {
        if (loopEnabled_ != enabled)
        {
            loopEnabled_ = enabled;
            repaint();
        }
    }
    bool isLoopEnabled() const noexcept { return loopEnabled_; }
    void paintRuler(juce::Graphics& g, int renderWidth);

    std::function<void(bool hovered)> onOnboardingExplorerHover;
    std::function<void()> onOnboardingExplorerClicked;
    std::function<void(bool hovered)> onOnboardingAddTrackHover;
    std::function<void()> onOnboardingAddTrackClicked;

    void setZoom(float zoomX, float zoomY);
    float zoomX() const noexcept { return zoomX_; }
    float zoomY() const noexcept { return zoomY_; }
    int stepWidth() const noexcept { return std::max(1, juce::roundToInt(stepWidth_)); }
    double stepWidthDouble() const noexcept { return stepWidth_; }
    int trackHeight() const noexcept { return trackHeight_; }

    int stepToX(double step) const;
    double xToStep(int x) const;
    int effectiveGridSnapSteps() const noexcept;
    int snapXToGridStep(int x, int totalSteps) const noexcept;

    void setRasterSteps(int steps);
    int rasterSteps() const noexcept { return rasterSteps_; }
    bool isGridDisabled() const noexcept { return rasterSteps_ == 0; }

    void setEditTool(EditTool tool) noexcept { editTool_ = tool; repaint(); }
    EditTool editTool() const noexcept { return editTool_; }

    void setWaveformDisplayGain(float scale) noexcept
    {
        const float clamped = std::clamp(scale, 0.5f, 4.0f);
        if (std::abs(waveformDisplayGain_ - clamped) > 0.001f)
        {
            waveformDisplayGain_ = clamped;
            repaint();
        }
    }
    float waveformDisplayGain() const noexcept { return waveformDisplayGain_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;
    bool keyPressed(const juce::KeyPress& key) override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // DragAndDropTarget
    bool isInterestedInDragSource(const SourceDetails& dragSourceDetails) override;
    void itemDragEnter(const SourceDetails& dragSourceDetails) override;
    void itemDragMove(const SourceDetails& dragSourceDetails) override;
    void itemDragExit(const SourceDetails& dragSourceDetails) override;
    void itemDropped(const SourceDetails& dragSourceDetails) override;

    static constexpr int kRulerHeight = 36;
    static constexpr int kDefaultTrackHeight = 66;
    static constexpr int kMinTrackHeight = 66;
    static constexpr int kFolderRowHeight = 36;
    static constexpr int kDefaultStepWidth = 16;
    static constexpr int kTrackHeight = kDefaultTrackHeight;
    static constexpr int kStepWidth = kDefaultStepWidth;

    int totalTracksHeight() const;
    int trackRowY(int track) const;
    int yToTrack(int y) const;

  private:
    enum class DragMode
    {
        None,
        Move,
        ResizeLeft,
        ResizeRight,
        FadeIn,
        FadeOut,
        Gain,
        EnvelopeNode,
        TrackAutoNode,
        PaintClip,
        EraseClips
    };

    using DragClipItem = DragClipOverride;

    struct DragState
    {
        std::vector<DragClipItem> items;
        ClipId primaryClipId;
        juce::Point<int> startMousePos;
        DragMode mode = DragMode::None;
        bool active = false;

        const DragClipItem* find(ClipId id) const noexcept
        {
            for (const auto& it : items)
                if (it.clipId == id)
                    return &it;
            return nullptr;
        }

        DragClipItem* find(ClipId id) noexcept
        {
            for (auto& it : items)
                if (it.clipId == id)
                    return &it;
            return nullptr;
        }
    };

    juce::Rectangle<int> clipBounds(int track, double step, double lengthSteps) const;
    juce::Rectangle<int> clipVisualBounds(int track, double step, double lengthSteps) const;
    std::pair<int, int> pointToTrackAndStep(juce::Point<int> pt) const;
    const Clip* findClipAt(juce::Point<int> pt) const;
    DragMode hitTestResize(juce::Point<int> pt, const Clip* targetClip = nullptr) const;
    int hitTestMarkerInRuler(juce::Point<int> pt) const noexcept;
    std::optional<double> findNearestClipEdgeSnap(const Pattern& pat, double targetStep, double thresholdSteps) const;
    bool hasOtherClipEdgeAt(const Pattern& pat, double step, double epsSteps = 0.002) const;
    juce::Colour sampleColour(SampleId id) const;

    const Song& song_;
    StretchCache& stretchCache_;
    PatternId patternId_;
    Listener& listener_;

    std::vector<ClipId> selectedClips_;
    bool isMarquee_ = false;
    juce::Point<int> marqueeStart_;
    juce::Point<int> marqueeEnd_;
    std::vector<ClipId> preMarqueeSelectedClips_;
    std::vector<ClipId> preShiftClickSelectedClips_;
    bool primaryClipWasSelectedOnDown_ = false;
    int cursorTrack_ = -1;
    int cursorStep_ = -1;
    double lastClickedStepOnClip_ = -1.0;
    int splitHoverTrack_ = -1;
    double splitHoverStep_ = -1.0;
    double playheadStep_ = -1.0;
    DragState drag_;
    double alignGuideStep_ = -1.0;
    juce::String dragTooltipText_;
    juce::Point<int> dragCurrentMousePos_;
    int dragHoverTrack_ = -1;
    int dragHoverStep_ = -1;

    float zoomX_ = 1.0f;
    float zoomY_ = 1.0f;
    double stepWidth_ = static_cast<double>(kDefaultStepWidth);
    int trackHeight_ = kDefaultTrackHeight;
    int rasterSteps_ = 2; // Default 1/16 (2 steps in 1/32 grid)
    EditTool editTool_ = EditTool::Select;

    // Paint / Envelope / Automation drag state
    int paintTrack_ = -1;
    double paintAnchorStep_ = 0.0;
    double paintCurrentStart_ = 0.0;
    double paintCurrentLen_ = 0.0;

    ClipId envDragClipId_;
    int envDragTrack_ = -1;
    int envDragPointIdx_ = -1;
    bool envDragIsPan_ = false;
    std::vector<EnvelopePoint> envDragPoints_;

    int autoDragTrack_ = -1;
    int autoDragPointIdx_ = -1;
    TrackEnvelopeType autoDragType_ = TrackEnvelopeType::None;
    std::vector<EnvelopePoint> autoDragPoints_;

    enum class RulerDragMode
    {
        None,
        RulerPending,
        SeekPlayhead,
        PanRuler,
        ZoomRuler,
        SetRegion,
        MoveRegion,
        ResizeStart,
        ResizeEnd,
        MoveMarker
    };

    int loopStartStep_ = 0;
    int loopEndStep_ = 16;
    bool loopEnabled_ = false;
    RulerDragMode rulerDragMode_ = RulerDragMode::None;
    int selectedMarkerId_ = -1;
    int draggingMarkerId_ = -1;
    double draggingMarkerStep_ = 0.0;
    juce::Point<int> rulerDragStartScreenPos_;
    float rulerDragStartZoomX_ = 1.0f;
    double rulerDragAnchorStep_ = 0.0;
    int rulerDragAnchorViewportX_ = 0;
    int rulerDragStartViewportX_ = 0;
    int rulerDragClickedStep_ = 0;
    int rulerDragRegionAnchorStep_ = 0;
    int rulerDragOriginalStart_ = 0;
    int rulerDragOriginalEnd_ = 16;
    juce::String currentTooltip_;
    juce::Rectangle<int> onboardingExplorerRect_;
    juce::Rectangle<int> onboardingAddTrackRect_;
    int hoveredOnboardingLink_ = 0; // 0 = none, 1 = Explorer, 2 = + Track
    LiveRecordingPreview liveRecording_;
    float waveformDisplayGain_ = 1.0f;
    std::unordered_set<int> selectedTracks_;
};

} // namespace trami
