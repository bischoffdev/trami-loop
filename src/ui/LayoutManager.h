#pragma once

#include "engine/MidiRemoteMapper.h"

#include <juce_core/juce_core.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <optional>
#include <vector>

namespace trami
{

struct PanelLayoutState
{
    juce::String zone = "bottom"; ///< "bottom", "left", "right", or "floating"
    bool detached = false;        ///< Kept for backwards compatibility (true when zone == "floating")
    juce::Rectangle<int> floatingBounds;
    int floatingGroup = 0;        ///< Non-zero group ID when combined in a tabbed floating window
    bool floatingActive = false;  ///< True if this tab was active within its floating window
};

struct ViewLayout
{
    juce::String name;
    juce::Rectangle<int> mainWindowBounds;
    bool mainWindowFullScreen = false;
    bool dockVisible = true;
    bool leftDockVisible = true;
    bool rightDockVisible = true;
    int dockHeight = 250;
    int leftDockWidth = 270;
    int rightDockWidth = 270;
    int trackHeaderWidth = 400;
    juce::String activeDockTab = "explorer";
    juce::String activeLeftTab;
    juce::String activeRightTab;
    bool virtualKeyboardVisible = false;
    juce::Rectangle<int> virtualKeyboardBounds;
    std::map<juce::String, PanelLayoutState> panels;
};

struct ToolPreferences
{
    bool followPlayhead = true;
    int gridRasterSteps = 2;
    double waveformScale = 1.0;
    bool autoCrossfade = true;
    bool envelopeLock = true;
    bool rippleEdit = false;
    bool preCountEnabled = false;
    int transportDockMode = 0; // 0 = Bottom, 1 = TopBelowToolbar, 2 = Floating
    juce::Rectangle<int> transportFloatingBounds;
    bool lightTheme = false;
    float baseFontSize = 12.0f;
    bool multiCoreMidi = true;

    bool pianoSnap = true;
    bool pianoAudition = true;
    int pianoGridId = 3;
    int pianoQuantizeModeId = 1;
    int pianoScaleRootId = 1;
    int pianoScaleId = 1;
    bool pianoFold = false;

    juce::String explorerDirectory;
    juce::StringArray explorerFavorites;
    bool explorerAutoPreview = true;
    bool explorerSyncPreview = true;
    float previewVolume = 0.85f;
    int explorerTreeWidth = 230;

    int exportFormatId = 1;
    int exportSampleRateId = 44100;
    int exportQualityId = 24;
    int exportModeId = 1;
    int exportRangeId = 1;
    juce::String exportOutputDir;

    juce::String skippedUpdateVersion;

    bool mmcEnabled = true;
    std::vector<MidiRemoteBinding> midiRemoteBindings;
    std::vector<MidiDeviceProfile> midiDeviceProfiles;
};

/// Stores and recalls named workspace view configurations (main window bounds,
/// dock state, and per-panel docked/floating state & screen positions)
/// in a user-level JSON file, along with last-session restore.
class LayoutManager
{
public:
    explicit LayoutManager(juce::File storageFile = defaultStorageFile());

    static juce::File defaultStorageFile();
    static juce::File defaultPreferencesFile();

    static ToolPreferences loadPreferences(juce::File prefsFile = defaultPreferencesFile());
    static bool savePreferences(const ToolPreferences& prefs, juce::File prefsFile = defaultPreferencesFile());

    static juce::var toVar(const ViewLayout& layout);
    static std::optional<ViewLayout> fromVar(const juce::var& v);

    bool load();
    bool save() const;

    const std::vector<ViewLayout>& userLayouts() const noexcept { return userLayouts_; }
    const std::optional<ViewLayout>& lastSession() const noexcept { return lastSession_; }
    const juce::String& activeLayoutName() const noexcept { return activeLayoutName_; }
    void setActiveLayoutName(const juce::String& name) { activeLayoutName_ = name; }

    void saveLastSession(const ViewLayout& layout);
    void saveUserLayout(const ViewLayout& layout);
    bool deleteUserLayout(const juce::String& name);

    std::optional<ViewLayout> findLayoutByName(const juce::String& name) const;
    bool isUserLayout(const juce::String& name) const;

private:
    juce::File storageFile_;
    juce::String activeLayoutName_;
    std::optional<ViewLayout> lastSession_;
    std::vector<ViewLayout> userLayouts_;
};

} // namespace trami
