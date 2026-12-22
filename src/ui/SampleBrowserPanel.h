#pragma once

#include "engine/AudioEngine.h"
#include "engine/StretchCache.h"
#include "io/AcidChunkReader.h"
#include "io/SampleImporter.h"
#include "model/Song.h"
#include "ui/IconButton.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace trami
{

class SampleBrowserPanel : public juce::Component,
                           private juce::Timer
{
public:
    using SampleImportedCallback = std::function<void(SampleId newSampleId)>;
    using AddToNewTrackCallback = std::function<void(const juce::String& filePath, SampleKind kind)>;
    using OpenInWaveEditorCallback = std::function<void(const juce::File& file, std::shared_ptr<const AudioData> audio)>;

    SampleBrowserPanel(Song& song, AudioEngine& engine, StretchCache& stretchCache,
                       SampleImportedCallback onImported);
    ~SampleBrowserPanel() override;

    void setOnAddToNewTrack(AddToNewTrackCallback cb) { onAddToNewTrack_ = std::move(cb); }
    void setOnOpenInWaveEditor(OpenInWaveEditorCallback cb) { onOpenInWaveEditor_ = std::move(cb); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

    void previewCurrentSelection(double startNorm = 0.0, bool forceStart = false);
    void importCurrentSelection(SampleKind kind, int loopBars = 1);
    void refreshDrives();
    void setProjectDirectory(const juce::File& projectDir);
    void selectDirectory(juce::File dir);

    juce::String currentDirectoryPath() const { return currentDirectory_.getFullPathName(); }
    const juce::StringArray& favoriteFolders() const noexcept { return favoriteFolders_; }
    void setFavoriteFolders(const juce::StringArray& favs);
    bool isAutoPreviewEnabled() const noexcept { return autoPreviewToggle_.getToggleState(); }
    bool isSyncPreviewEnabled() const noexcept { return syncPreviewToggle_.getToggleState(); }
    float previewVolume() const noexcept { return static_cast<float>(previewVolumeSlider_.getValue()); }
    void setPreviewVolume(float gain);
    int treeWidth() const noexcept { return treeWidth_; }
    void applyToolPreferences(const juce::String& dirPath, bool autoPrev, bool syncPrev, int treeW);

private:
    class AudioFileListView;
    class FolderTreeSplitter;
    class FolderTreeItem;
    class FolderTreeRootItem;

    void rebuildFolderTreeRoots();
    void revealDirectoryInTree(const juce::File& dir);
    void populateFilesForDirectory(juce::File dir);
    void onAudioFileSelected(juce::File file);
    void onAudioFileDoubleClicked(juce::File file);
    void startSampleDrag(const juce::File& file);
    void previewWorkerLoop();
    void applyLoadedPreview(std::uint64_t gen, const juce::File& file,
                            std::shared_ptr<const AudioData> audio,
                            std::optional<AcidMetadata> acidMeta,
                            bool autoPlay);
    void timerCallback() override;

    Song& song_;
    AudioEngine& engine_;
    StretchCache& stretchCache_;
    SampleImportedCallback onImported_;
    AddToNewTrackCallback onAddToNewTrack_;
    OpenInWaveEditorCallback onOpenInWaveEditor_;

    SampleImporter importer_;

    // Left pane: true lazy-loaded hierarchical folder tree
    std::unique_ptr<juce::TreeView> folderTree_;
    std::unique_ptr<FolderTreeRootItem> folderTreeRoot_;
    bool suppressTreeSelection_ = false;
    std::atomic<std::uint64_t> treeGeneration_{0};
    std::atomic<std::uint64_t> dirScanGeneration_{0};

    // Resizable vertical divider between folder tree and multi-column file list
    std::unique_ptr<FolderTreeSplitter> paneSplitter_;
    int treeWidth_ = 230;

    // Right pane: multi-column horizontal-scrolling audio file list
    std::unique_ptr<AudioFileListView> fileListView_;
    std::unique_ptr<juce::Viewport> fileListViewport_;

    juce::ComboBox driveSelector_;
    IconButton upFolderButton_{"Up", IconButton::Icon::Undo, ""};
    IconButton browseFolderButton_{"Browse", IconButton::Icon::Open, ""};
    juce::TextButton pinFolderButton_{"Pin"};
    juce::StringArray favoriteFolders_;
    void togglePinCurrentFolder();
    void updatePinButtonState();
    std::unique_ptr<juce::FileChooser> folderChooser_;
    std::vector<juce::File> driveList_;

    IconButton previewButton_{"Preview", IconButton::Icon::Play, "Preview"};
    juce::TextButton chopButton_{"Wave Edit"};
    juce::ToggleButton autoPreviewToggle_{"Auto"};
    juce::ToggleButton syncPreviewToggle_{"Sync"};
    juce::Label previewVolLabel_{"PrevVol", "Vol:"};
    juce::Slider previewVolumeSlider_{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};
    IconButton addLoopButton_{"AddLoop", IconButton::Icon::Duplicate, "+ Loop"};
    IconButton addOneShotButton_{"AddOneShot", IconButton::Icon::Duplicate, "+ One-Shot"};

    juce::Label pathLabel_;
    juce::TextEditor searchBox_;
    std::vector<juce::File> allDirectoryFiles_;
    int allDirectoryFolderCount_ = 0;
    void applyFileFilter();
    juce::Label fileNameLabel_;
    juce::Label fileDetailsLabel_;

    juce::File projectDirectory_;
    juce::File currentDirectory_;
    juce::File selectedFile_;
    std::string selectedAudioPath_;
    std::shared_ptr<const AudioData> selectedAudio_;
    std::optional<AcidMetadata> selectedAcidMeta_;
    std::string currentPreviewPath_;
    bool previewLoading_ = false;
    double previewDuration_ = 0.0;
    double previewProgress_ = 0.0;
    juce::Rectangle<int> waveformRect_;
    juce::Rectangle<int> previewStripRect_;

    // Persistent background worker for non-blocking preview loading (huge WAV/FLAC/MP3/CD tracks)
    struct PreviewLoadJob
    {
        std::uint64_t generation = 0;
        juce::File file;
        double sampleRate = 48000.0;
        bool autoPlay = false;
    };
    std::atomic<std::uint64_t> previewGeneration_{0};
    std::mutex previewMutex_;
    std::condition_variable previewCv_;
    std::optional<PreviewLoadJob> pendingPreviewJob_;
    bool stopPreviewWorker_ = false;
    std::thread previewWorkerThread_;
};

} // namespace trami
