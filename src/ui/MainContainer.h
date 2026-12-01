#pragma once

#include "engine/AudioEngine.h"
#include "engine/StretchCache.h"
#include "io/ProjectSerializer.h"
#include "io/SampleImporter.h"
#include "io/WavExporter.h"
#include "model/Song.h"
#include "model/UndoManager.h"
#include "ui/IconButton.h"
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
    void saveProjectDialog(bool promptForNewLocation = false);
    void openProjectDialog();
    void showExportDialog();
    void showSettingsDialog();
    void showMidiSettingsDialog();
    void toggleVirtualMidiKeyboard();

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
    juce::String activeProjectDisplayName() const;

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

    enum MenuItemId
    {
        kMenuFileNew = 1001,
        kMenuFileOpen,
        kMenuFileSave,
        kMenuFileSaveAs,
        kMenuFileExport,
        kMenuEditUndo = 2001,
        kMenuEditRedo,
        kMenuEditAddTrack,
        kMenuEditAddMidiTrack,
        kMenuViewDock = 3001,
        kMenuViewFollow,
        kMenuViewVirtualKeyboard,
        kMenuSettingsAudio = 4001,
        kMenuSettingsMidi
    };

#if !JUCE_MAC
    std::unique_ptr<juce::MenuBarComponent> menuBar_;
#endif

    std::unique_ptr<PatternView> patternView_;
    std::unique_ptr<TransportBar> transportBar_;
    std::unique_ptr<VirtualMidiKeyboardWindow> virtualKeyboardWindow_;

    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::TooltipWindow tooltipWindow_{this, 400};
    ToastOverlay toastOverlay_;
};

} // namespace trami
