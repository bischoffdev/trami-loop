#pragma once

#include "model/Ids.h"
#include "model/Song.h"
#include "ui/DAWTrackControls.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <unordered_map>
#include <unordered_set>

namespace trami
{

class TrackHeaderList : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        public juce::DragAndDropTarget,
                        private juce::Timer
{
public:
    using MixChangedCallback = std::function<void(int track)>;
    using TrackSelectedCallback = std::function<void(int track, SampleId sampleId)>;
    using TracksSelectedCallback = std::function<void(const std::unordered_set<int>& tracks, int primaryTrack)>;
    using FileDroppedCallback = std::function<void(const juce::String& filePath, int track)>;
    using AddTrackCallback = std::function<void()>;
    using TrackTypeChangedCallback = std::function<void(int track, SampleKind newKind)>;
    using DuplicateTrackCallback = std::function<void(int track)>;
    using DeleteTrackCallback = std::function<void(int track)>;
    using DeleteTracksCallback = std::function<void(const std::vector<int>& tracks)>;
    using MoveTrackCallback = std::function<void(int from, int to)>;
    using MoveTracksCallback = std::function<void(const std::vector<int>& tracks, int targetFolderId, int insertAtTrackIndex)>;
    using TrackRenamedCallback = std::function<void(int track, const std::string& name)>;
    using TrackPropertiesCallback = std::function<void(int track)>;
    using TrackFxCallback = std::function<void(int track)>;
    using TrackFxBypassCallback = std::function<void(int track)>;
    using TrackInstrumentCallback = std::function<void(int track, bool forcePicker)>;
    using TrackColorChangedCallback = std::function<void()>;
    using TrackPeakProvider = std::function<std::pair<float, float>(int track)>;
    using InputChannelNamesProvider = std::function<juce::StringArray()>;

    TrackHeaderList(Song& song, PatternId patternId, MixChangedCallback onMixChanged);
    ~TrackHeaderList() override;

    void setPattern(PatternId patternId);
    void updateFromModel();
    void setSelectedTrack(int track);
    void setSelectedTracks(const std::unordered_set<int>& tracks, int primaryTrack = -1);
    const std::unordered_set<int>& selectedTracks() const noexcept { return selectedTracks_; }
    int firstSelectedTrack() const noexcept;
    void setTrackHeight(int height);
    int trackHeight() const noexcept { return trackHeight_; }

    void setOnTrackSelected(TrackSelectedCallback cb) { onTrackSelected_ = std::move(cb); }
    void setOnTracksSelected(TracksSelectedCallback cb) { onTracksSelected_ = std::move(cb); }
    void setOnSelectionVisualsChanged(std::function<void(const std::unordered_set<int>&)> cb)
    {
        onSelectionVisualsChanged_ = std::move(cb);
    }
    void setOnFileDropped(FileDroppedCallback cb) { onFileDropped_ = std::move(cb); }
    void setOnAddTrack(AddTrackCallback cb) { onAddTrack_ = std::move(cb); }
    void setOnAddMidiTrack(AddTrackCallback cb) { onAddMidiTrack_ = std::move(cb); }
    void setOnTrackTypeChanged(TrackTypeChangedCallback cb) { onTrackTypeChanged_ = std::move(cb); }
    void setOnDuplicateTrack(DuplicateTrackCallback cb) { onDuplicateTrack_ = std::move(cb); }
    void setOnDuplicateTrackShared(DuplicateTrackCallback cb) { onDuplicateTrackShared_ = std::move(cb); }
    void setOnTrackMidiRoutingChanged(std::function<void(int)> cb) { onTrackMidiRoutingChanged_ = std::move(cb); }
    void setOnDeleteTrack(DeleteTrackCallback cb) { onDeleteTrack_ = std::move(cb); }
    void setOnDeleteTracks(DeleteTracksCallback cb) { onDeleteTracks_ = std::move(cb); }
    void setOnMoveTrack(MoveTrackCallback cb) { onMoveTrack_ = std::move(cb); }
    void setOnMoveTracks(MoveTracksCallback cb) { onMoveTracks_ = std::move(cb); }
    void setOnTrackRenamed(TrackRenamedCallback cb) { onTrackRenamed_ = std::move(cb); }
    void setOnTrackProperties(TrackPropertiesCallback cb) { onTrackProperties_ = std::move(cb); }
    void setOnTrackFx(TrackFxCallback cb) { onTrackFx_ = std::move(cb); }
    void setOnTrackFxBypass(TrackFxBypassCallback cb) { onTrackFxBypass_ = std::move(cb); }
    void setOnTrackInstrument(TrackInstrumentCallback cb) { onTrackInstrument_ = std::move(cb); }
    void setOnTrackColorChanged(TrackColorChangedCallback cb) { onTrackColorChanged_ = std::move(cb); }
    void setOnFoldersChanged(std::function<void()> cb) { onFoldersChanged_ = std::move(cb); }
    void setOnCreateBusForTracks(std::function<void(const std::vector<int>&)> cb) { onCreateBusForTracks_ = std::move(cb); }
    void setOnRouteTracksToBus(std::function<void(const std::vector<int>&, int)> cb) { onRouteTracksToBus_ = std::move(cb); }
    void setOnPushUndo(std::function<void()> cb) { onPushUndo_ = std::move(cb); }
    int totalTracksHeight() const;
    void createEmptyFolder();
    void setTrackPeakProvider(TrackPeakProvider cb);
    void setInputChannelNamesProvider(InputChannelNamesProvider cb) { inputChannelNamesProvider_ = std::move(cb); }
    void setInputDeviceNameProvider(std::function<juce::String()> cb) { inputDeviceNameProvider_ = std::move(cb); }
    void setOnOpenAudioSettings(std::function<void()> cb) { onOpenAudioSettings_ = std::move(cb); }

    std::function<void(const juce::MouseEvent&, const juce::MouseWheelDetails&)> onMouseWheel;
    std::function<void(const juce::MouseEvent&)> onMarqueeStart;
    std::function<void(const juce::MouseEvent&)> onMarqueeDrag;
    std::function<void(const juce::MouseEvent&)> onMarqueeEnd;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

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

    static constexpr int kHeaderWidth = 400;
    static constexpr int kMinHeaderWidth = 280;
    static constexpr int kMaxHeaderWidth = 580;
    static constexpr int kMinTrackHeight = 66;
    static constexpr int kFolderRowHeight = 36;
    static constexpr int kFolderIndent = 12;

private:
    struct FolderControls
    {
        int folderId = 0;
        std::unique_ptr<juce::Label> nameLabel;
        std::unique_ptr<DAWMuteButton> muteButton;
        std::unique_ptr<DAWSoloButton> soloButton;
    };

    struct TrackControls
    {
        std::unique_ptr<juce::Label> nameLabel;
        std::unique_ptr<juce::TextButton> fxButton;
        std::unique_ptr<juce::TextButton> midiOutChButton;
        std::unique_ptr<juce::TextButton> propsButton;
        std::unique_ptr<juce::TextButton> typeButton;
        std::unique_ptr<juce::TextButton> instrumentChangeButton;
        std::unique_ptr<juce::TextButton> deleteButton;
        std::unique_ptr<DAWMuteButton> muteButton;
        std::unique_ptr<DAWSoloButton> soloButton;
        std::unique_ptr<DAWArmButton> armButton;
        std::unique_ptr<DAWInputButton> inputButton;
        std::unique_ptr<juce::Label> volLabel;
        std::unique_ptr<juce::Slider> volumeSlider;
        std::unique_ptr<juce::Label> panLabel;
        std::unique_ptr<juce::Slider> panSlider;
    };

    void timerCallback() override;
    void rebuildVisualRows();
    void rebuildFolderControls();
    int pointToTrack(juce::Point<int> pt) const;
    int pointToVisualRow(juce::Point<int> pt) const;
    int visualRowTopYForTrack(int track) const;
    void resolveReorderDrop(juce::Point<int> pt);
    std::vector<int> targetTracksFor(int primaryTrack) const;
    void showColorPickerForTrack(int track, juce::Rectangle<int> anchorRect);
    void showColorPickerForFolder(int folderId, juce::Rectangle<int> anchorRect);
    void showFolderContextMenu(int folderId, juce::Point<int> screenPos);
    void showInputMenuForTrack(int track, juce::Component* anchorComp);
    void syncLinkedMixControls(const Pattern& pat, int hostIdx, int skipSliderTrack);

    Song& song_;
    PatternId patternId_;
    MixChangedCallback onMixChanged_;
    TrackSelectedCallback onTrackSelected_;
    TracksSelectedCallback onTracksSelected_;
    std::function<void(const std::unordered_set<int>&)> onSelectionVisualsChanged_;
    FileDroppedCallback onFileDropped_;
    AddTrackCallback onAddTrack_;
    AddTrackCallback onAddMidiTrack_;
    TrackTypeChangedCallback onTrackTypeChanged_;
    DuplicateTrackCallback onDuplicateTrack_;
    DuplicateTrackCallback onDuplicateTrackShared_;
    std::function<void(int)> onTrackMidiRoutingChanged_;
    DeleteTrackCallback onDeleteTrack_;
    DeleteTracksCallback onDeleteTracks_;
    MoveTrackCallback onMoveTrack_;
    MoveTracksCallback onMoveTracks_;
    TrackRenamedCallback onTrackRenamed_;
    TrackPropertiesCallback onTrackProperties_;
    TrackFxCallback onTrackFx_;
    TrackFxBypassCallback onTrackFxBypass_;
    TrackInstrumentCallback onTrackInstrument_;
    TrackColorChangedCallback onTrackColorChanged_;
    std::function<void()> onFoldersChanged_;
    std::function<void(const std::vector<int>&)> onCreateBusForTracks_;
    std::function<void(const std::vector<int>&, int)> onRouteTracksToBus_;
    std::function<void()> onPushUndo_;
    TrackPeakProvider trackPeakProvider_;
    InputChannelNamesProvider inputChannelNamesProvider_;
    std::function<juce::String()> inputDeviceNameProvider_;
    std::function<void()> onOpenAudioSettings_;
    std::vector<float> peakL_;
    std::vector<float> peakR_;
    std::unordered_set<int> selectedTracks_;
    int lastClickedTrack_ = -1;
    std::unordered_map<int, float> dragStartVols_;
    float dragAnchorVol_ = 1.0f;
    std::unordered_map<int, float> dragStartPans_;
    float dragAnchorPan_ = 0.0f;
    int trackHeight_ = kMinTrackHeight;
    int dragHoverTrack_ = -1;
    bool isReorderDrag_ = false;
    bool dragDropIntoFolder_ = false;
    int dragDropTargetFolderId_ = 0;
    int dragDropInsertTrackIdx_ = -1;
    int dragDropIndicatorY_ = -1;

    std::vector<VisualTrackRow> visualRows_;
    std::vector<FolderControls> folderControls_;
    std::vector<TrackControls> controls_;
};

} // namespace trami
