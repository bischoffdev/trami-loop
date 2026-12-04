#pragma once

#include "engine/AudioEngine.h"
#include "engine/StretchCache.h"
#include "io/AcidChunkReader.h"
#include "io/SampleImporter.h"
#include "model/Song.h"
#include "ui/IconButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace trami
{

class SampleBrowserPanel : public juce::Component,
                           public juce::FileBrowserListener,
                           private juce::Timer
{
public:
    using SampleImportedCallback = std::function<void(SampleId newSampleId)>;
    using AddToNewTrackCallback = std::function<void(const juce::String& filePath, SampleKind kind)>;

    SampleBrowserPanel(Song& song, AudioEngine& engine, StretchCache& stretchCache,
                       SampleImportedCallback onImported);
    ~SampleBrowserPanel() override;

    void setOnAddToNewTrack(AddToNewTrackCallback cb) { onAddToNewTrack_ = std::move(cb); }

    void paint(juce::Graphics& g) override;
    void resized() override;

    // FileBrowserListener (for left folder tree)
    void selectionChanged() override;
    void fileClicked(const juce::File& file, const juce::MouseEvent& e) override;
    void fileDoubleClicked(const juce::File& file) override;
    void browserRootChanged(const juce::File& newRoot) override;

    void previewCurrentSelection();
    void importCurrentSelection(SampleKind kind, int loopBars = 1);
    void refreshDrives();
    void selectDirectory(juce::File dir);

    juce::String currentDirectoryPath() const { return currentDirectory_.getFullPathName(); }
    bool isAutoPreviewEnabled() const noexcept { return autoPreviewToggle_.getToggleState(); }
    bool isSyncPreviewEnabled() const noexcept { return syncPreviewToggle_.getToggleState(); }
    int treeWidth() const noexcept { return treeWidth_; }
    void applyToolPreferences(const juce::String& dirPath, bool autoPrev, bool syncPrev, int treeW);

private:
    class AudioFileListView;
    class FolderTreeSplitter;

    void populateFilesForDirectory(juce::File dir);
    void onAudioFileSelected(juce::File file);
    void onAudioFileDoubleClicked(juce::File file);
    void startSampleDrag(const juce::File& file);
    void timerCallback() override;

    Song& song_;
    AudioEngine& engine_;
    StretchCache& stretchCache_;
    SampleImportedCallback onImported_;
    AddToNewTrackCallback onAddToNewTrack_;

    SampleImporter importer_;
    juce::TimeSliceThread formatThread_{"AudioFormatThread"};

    // Left pane: folder-only hierarchical tree (Sonic Foundry ACID style)
    juce::WildcardFileFilter dirFilter_{"", "*", "Folders"};
    std::unique_ptr<juce::DirectoryContentsList> directoryList_;
    std::unique_ptr<juce::FileTreeComponent> folderTree_;

    // Resizable vertical divider between folder tree and multi-column file list
    std::unique_ptr<FolderTreeSplitter> paneSplitter_;
    int treeWidth_ = 230;

    // Right pane: multi-column horizontal-scrolling audio file list
    std::unique_ptr<AudioFileListView> fileListView_;
    std::unique_ptr<juce::Viewport> fileListViewport_;

    juce::ComboBox driveSelector_;
    IconButton upFolderButton_{"Up", IconButton::Icon::Undo, ""};
    IconButton browseFolderButton_{"Browse", IconButton::Icon::Open, ""};
    std::unique_ptr<juce::FileChooser> folderChooser_;
    std::vector<juce::File> driveList_;

    IconButton previewButton_{"Preview", IconButton::Icon::Play, "Preview"};
    juce::ToggleButton autoPreviewToggle_{"Auto"};
    juce::ToggleButton syncPreviewToggle_{"Sync"};
    IconButton addLoopButton_{"AddLoop", IconButton::Icon::Duplicate, "+ Loop"};
    IconButton addOneShotButton_{"AddOneShot", IconButton::Icon::Duplicate, "+ One-Shot"};
    IconButton addDiskButton_{"AddDisk", IconButton::Icon::Duplicate, "+ Disk"};

    juce::Label pathLabel_;
    juce::Label fileNameLabel_;
    juce::Label fileDetailsLabel_;

    juce::File currentDirectory_;
    juce::File selectedFile_;
    std::shared_ptr<const AudioData> selectedAudio_;
    std::optional<AcidMetadata> selectedAcidMeta_;
    std::string currentPreviewPath_;
    double previewDuration_ = 0.0;
    double previewProgress_ = 0.0;
    juce::Rectangle<int> waveformRect_;
    juce::Rectangle<int> previewStripRect_;
};

} // namespace trami
