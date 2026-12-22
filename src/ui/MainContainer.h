#pragma once

#include "engine/AudioEngine.h"
#include "engine/StretchCache.h"
#include "io/ProjectSerializer.h"
#include "io/SampleImporter.h"
#include "io/UpdateChecker.h"
#include "io/WavExporter.h"
#include "model/Song.h"
#include "model/UndoManager.h"
#include "ui/IconButton.h"
#include "ui/LayoutManager.h"
#include "ui/PatternView.h"
#include "ui/ToastOverlay.h"
#include "ui/TransportBar.h"
#include "ui/VirtualMidiKeyboardWindow.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <filesystem>
#include <optional>

namespace trami
{

class MainContainer : public juce::Component,
                      public juce::DragAndDropContainer,
                      public juce::MenuBarModel
{
public:
    MainContainer(Song& song, AudioEngine& engine, StretchCache& stretchCache);
    ~MainContainer() override;

    // juce::MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int topLevelMenuIndex, const juce::String& menuName) override;
    void menuItemSelected(int menuItemID, int topLevelMenuIndex) override;

    void newProjectDialog();
    void createNewProject();
    void createNewProjectAt(const std::filesystem::path& dir);
    void promptNewProjectLocation();
    void saveProjectDialog(bool promptForNewLocation = false,
                           std::function<void()> onSaved = {},
                           bool confirmOverwrite = false);
    void renameProjectDialog();
    void openProjectDialog();
    void showRecentProjectsPopup(juce::Rectangle<int> anchorScreenBounds);
    void openProjectFile(const std::filesystem::path& chosen);
    void showExportDialog();
    void importMidiFileDialog();
    void importMidiFile(const std::filesystem::path& path, int startStep = 0);
    void exportMidiFileDialog();
    void exportPortableArchiveDialog();
    void findMissingSamplesDialog();
    void collectAllAndSave();
    void showSettingsDialog();
    void showMidiSettingsDialog();
    void showKeyboardShortcutsDialog();
    void showAboutDialog();
    void checkForUpdates(bool manualTrigger);
    void setLightTheme(bool light);
    void setBaseFontSize(float pt);
    void toggleVirtualMidiKeyboard();

    bool isDirty() const noexcept { return isDirty_; }
    void markDirty(bool dirty = true);
    void confirmDiscardUnsavedChanges(const juce::String& actionLabel, std::function<void()> onProceed);

    ViewLayout captureCurrentLayout(const juce::String& name = {}) const;
    void applyLayout(const ViewLayout& layout, bool applyMainWindowBounds = true);
    void saveCurrentLayoutAsDialog();
    void restoreLastSessionLayout();
    void saveLastSessionLayout();

    void showToast(const juce::String& message, bool isError = false);

    void performUndo();
    void performRedo();
    void pushUndoState();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;

private:
    void updateAllViews();
    void updateWindowTitle();
    void handleMidiRemoteEvent(const MidiRemoteEvent& ev);
    void saveMidiRemotePreferences();
    juce::String activeProjectDisplayName() const;
    void loadRecentProjects();
    void saveRecentProjects() const;
    void addRecentProject(const std::filesystem::path& path);
    void clearRecentProjects();

    Song& song_;
    AudioEngine& engine_;
    StretchCache& stretchCache_;
    SongHistory history_;
    std::vector<SampleBank> undoAudioStack_;
    std::vector<SampleBank> redoAudioStack_;
    SampleImporter importer_;

    std::optional<std::filesystem::path> currentProjectDir_;
    juce::String currentProjectName_;
    bool currentProjectIsAcidImport_ = false;
    bool isDirty_ = false;
    std::vector<std::filesystem::path> recentProjects_;

    enum MenuItemId
    {
        kMenuFileNew = 1001,
        kMenuFileOpen,
        kMenuFileSave,
        kMenuFileSaveAs,
        kMenuFileRename,
        kMenuFileExport,
        kMenuFileImportMidi,
        kMenuFileExportMidi,
        kMenuFileExportPortable,
        kMenuFileCollect,
        kMenuFileFindMissing,
        kMenuFileRecentBase = 1100,
        kMenuFileRecentClear = 1199,
        kMenuEditUndo = 2001,
        kMenuEditRedo,
        kMenuEditAddTrack,
        kMenuEditAddMidiTrack,
        kMenuEditAutoCrossfade,
        kMenuEditEnvelopeLock,
        kMenuEditRippleEdit,
        kMenuViewDock = 3001,
        kMenuViewFollow,
        kMenuViewVirtualKeyboard,
        kMenuViewWaveScaleBase = 3050, // 3050..3055 -> 0.5x .. 4.0x
        kMenuViewTransportBottom = 3060,
        kMenuViewTransportTop = 3061,
        kMenuViewTransportFloating = 3062,
        kMenuViewPanelBase = 3100,
        kMenuViewDockAllPanels = 3150,
        kMenuViewLayoutUserBase = 3300,
        kMenuViewLayoutSaveAs = 3400,
        kMenuViewLayoutUpdate = 3401,
        kMenuViewLayoutDeleteBase = 3500,
        kMenuSettingsAudio = 4001,
        kMenuSettingsMidi,
        kMenuSettingsTheme,
        kMenuSettingsFontSizeBase = 4100, // 4100..4106 -> 10..16 pt
        kMenuSettingsFontSizeDec = 4110,
        kMenuSettingsFontSizeInc = 4111,
        kMenuSettingsFontSizeReset = 4112,
        kMenuHelpShortcuts = 5001,
        kMenuHelpDocs = 5002,
        kMenuHelpReportBug = 5003,
        kMenuHelpCheckUpdates = 5004,
        kMenuHelpAbout = 5005
    };

    class UpdateBanner;
    class FloatingTransportWindow;
    void setTransportDockMode(TransportBar::DockMode mode,
                              std::optional<juce::Rectangle<int>> customFloatingBounds = std::nullopt);

#if !JUCE_MAC
    std::unique_ptr<juce::MenuBarComponent> menuBar_;
#endif

    LayoutManager layoutManager_;
    bool lastSessionSaved_ = false;
    std::unique_ptr<PatternView> patternView_;
    std::unique_ptr<TransportBar> transportBar_;
    TransportBar::DockMode transportDockMode_ = TransportBar::DockMode::Bottom;
    TransportBar::DockMode lastDockedTransportMode_ = TransportBar::DockMode::Bottom;
    juce::Rectangle<int> lastTransportFloatingBounds_;
    std::unique_ptr<FloatingTransportWindow> floatingTransportWindow_;
    std::unique_ptr<VirtualMidiKeyboardWindow> virtualKeyboardWindow_;

    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::TooltipWindow tooltipWindow_{nullptr, 400};
    ToastOverlay toastOverlay_;
    std::unique_ptr<UpdateBanner> updateBanner_;
    UpdateChecker updateChecker_;
};

} // namespace trami
