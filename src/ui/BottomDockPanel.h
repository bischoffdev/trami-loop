#pragma once

#include "engine/AudioEngine.h"
#include "engine/StretchCache.h"
#include "model/Ids.h"
#include "model/Song.h"
#include "ui/FxRackPanel.h"
#include "ui/MixerPanel.h"
#include "ui/PianoRollPanel.h"
#include "ui/SampleBrowserPanel.h"
#include "ui/TrackPropertiesDialog.h"
#include "ui/WaveEditorPanel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace trami
{

/// Multi-purpose bottom dock hosting Explorer, Properties, Mixer, and FX tabs
/// so all tools stay cleanly docked inside the main window instead of detached popups.
class BottomDockPanel : public juce::Component
{
public:
    enum class Tab
    {
        Explorer = 0,
        Properties = 1,
        Wave = 2,
        Midi = 3,
        Mixer = 4,
        Fx = 5
    };
    enum class DockZone
    {
        Bottom = 0,
        Left = 1,
        Right = 2,
        Floating = 3
    };
    static constexpr int kTabCount = 6;

    static juce::String tabKey(Tab tab);
    static juce::String tabTitle(Tab tab);
    static std::optional<Tab> tabFromKey(const juce::String& key);
    static juce::String zoneKey(DockZone zone);
    static DockZone zoneFromKey(const juce::String& key);
    static juce::Rectangle<int> clampBoundsToDisplays(const juce::Rectangle<int>& bounds,
                                                      juce::Point<int> fallbackSize);

    BottomDockPanel(Song& song, AudioEngine& engine, StretchCache& stretchCache, PatternId patternId,
                    SampleBrowserPanel::SampleImportedCallback onSampleImported,
                    TrackPropertiesComponent::PropertiesChangedCallback onPropertiesChanged);
    ~BottomDockPanel() override;

    static constexpr int kTabBarHeight = 28;

    void setCollapsed(bool collapsed);
    bool isCollapsed() const noexcept { return collapsed_; }

    /// Highlights a tab's button/container wherever it is currently docked or floating.
    void setTabHighlighted(Tab tab, bool highlighted);
    /// Reveals and activates a tab wherever it is currently docked or floating.
    void revealTab(Tab tab);
    juce::StringArray tabTitlesInZone(DockZone zone) const;

    void setActiveTab(Tab tab);
    Tab activeTab() const noexcept { return activeTab_; }
    std::optional<Tab> activeTabInZone(DockZone zone) const noexcept;

    DockZone tabZone(Tab tab) const noexcept;
    bool hasTabsInZone(DockZone zone) const noexcept;
    void setTabZone(Tab tab, DockZone zone,
                    std::optional<juce::Rectangle<int>> customFloatingBounds = std::nullopt,
                    bool makeActive = true);
    void resetAllTabsToBottom();

    juce::Component* leftDockComponent() noexcept;
    juce::Component* rightDockComponent() noexcept;

    bool isTabDetached(Tab tab) const noexcept;
    bool hasAnyDetachedTabs() const noexcept;
    bool areAllTabsDetached() const noexcept;
    void detachTab(Tab tab, std::optional<juce::Rectangle<int>> customBounds = std::nullopt);
    void detachTabToNewWindow(Tab tab, std::optional<juce::Rectangle<int>> customBounds = std::nullopt);
    void attachTabToFloatingGroup(Tab tab, int groupId,
                                  std::optional<juce::Rectangle<int>> customBounds = std::nullopt,
                                  bool makeActive = true);
    void reattachTab(Tab tab, bool makeActive = true);
    void reattachAllTabs();
    int floatingGroupForTab(Tab tab) const noexcept;
    bool isFloatingTabActive(Tab tab) const noexcept;
    juce::Rectangle<int> floatingBoundsForTab(Tab tab) const;
    void setLastFloatingBoundsForTab(Tab tab, const juce::Rectangle<int>& bounds);
    void closeAllFloatingWindowsForShutdown();

    void setPattern(PatternId patternId);
    void refreshFromModel();

    void selectTrack(int trackIndex);
    void selectTracks(const std::unordered_set<int>& tracks, int primaryTrack);
    void selectClip(ClipId clipId, int trackIndex);
    void selectClips(const std::unordered_set<ClipId>& clips, ClipId primaryClip, int trackIndex);

    void showTrackProperties(int trackIndex);
    void showWaveEditorForClip(ClipId clipId, int trackIndex);
    void showWaveEditorForExplorerFile(const juce::File& file, std::shared_ptr<const AudioData> audio);
    void showPianoRollForClip(ClipId clipId, int trackIndex);
    void showTrackFx(int trackIndex);
    void showClipFx(ClipId clipId);
    void showBusFx(int busIndex);
    void showMasterFx();

    void setMasterMeterLevels(float l, float r, bool clipped);

    SampleBrowserPanel& explorer() noexcept { return *explorer_; }
    TrackPropertiesComponent& properties() noexcept { return *properties_; }
    WaveEditorPanel& waveEditor() noexcept { return *waveEditor_; }
    PianoRollPanel& pianoRoll() noexcept { return *pianoRoll_; }
    MixerPanel& mixer() noexcept { return *mixer_; }
    FxRackPanel& fxRack() noexcept { return *fxRack_; }

    std::function<void()> onCollapseRequested;
    std::function<void()> onRevealRequested;
    std::function<void()> onLeftCollapseRequested;
    std::function<void()> onLeftRevealRequested;
    std::function<void()> onRightCollapseRequested;
    std::function<void()> onRightRevealRequested;
    std::function<void()> onAllTabsDetached;
    std::function<void()> onDockStateChanged;
    std::function<bool(const juce::KeyPress&)> onForwardedKeyPressed;
    std::function<bool(bool)> onForwardedKeyStateChanged;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class DockTabButton;
    class DockIconButton;
    class FloatingPanelWindow;
    class SideDockZone;
    class DropPreviewOverlay;

    struct DragDropTarget
    {
        enum class Kind
        {
            None,
            DockBottom,
            DockLeft,
            DockRight,
            MergeFloating,
            NewFloating
        };
        Kind kind = Kind::None;
        int targetFloatingGroupId = 0;
        juce::Rectangle<int> previewScreenBounds;
        juce::String label;
    };

    juce::Component* panelForTab(Tab tab) const noexcept;
    DockTabButton* tabButtonForTab(Tab tab) const noexcept;
    FloatingPanelWindow* findFloatingWindowByGroup(int groupId) const noexcept;
    FloatingPanelWindow* findFloatingWindowForTab(Tab tab) const noexcept;
    void removeEmptyFloatingWindows();
    void removeTabFromCurrentZone(Tab tab, bool recordLastDockedZone = true);
    juce::Point<int> defaultFloatingSizeForTab(Tab tab) const noexcept;
    void refreshPanelModel(Tab tab);
    void showTabContextMenu(Tab tab, juce::Point<int> screenPos);
    void beginTabDrag(Tab tab, juce::Point<int> screenPos);
    void updateTabDrag(juce::Point<int> screenPos);
    void finishTabDrag(juce::Point<int> screenPos);
    DragDropTarget resolveDropTarget(Tab draggedTab, juce::Point<int> screenPos) const;
    void updateTabStyles();
    void updateContextLabel();
    void syncSideDocks();

    Song& song_;
    PatternId patternId_;
    Tab activeTab_ = Tab::Explorer;
    bool collapsed_ = false;
    int selectedTrack_ = 0;

    std::unique_ptr<DockTabButton> explorerTab_;
    std::unique_ptr<DockTabButton> propertiesTab_;
    std::unique_ptr<DockTabButton> waveTab_;
    std::unique_ptr<DockTabButton> midiTab_;
    std::unique_ptr<DockTabButton> mixerTab_;
    std::unique_ptr<DockTabButton> fxTab_;
    juce::Label contextLabel_;
    std::unique_ptr<DockIconButton> detachButton_;
    std::unique_ptr<DockIconButton> collapseButton_;

    std::unique_ptr<SampleBrowserPanel> explorer_;
    std::unique_ptr<TrackPropertiesComponent> properties_;
    std::unique_ptr<WaveEditorPanel> waveEditor_;
    std::unique_ptr<PianoRollPanel> pianoRoll_;
    std::unique_ptr<MixerPanel> mixer_;
    std::unique_ptr<FxRackPanel> fxRack_;

    std::unique_ptr<SideDockZone> leftDock_;
    std::unique_ptr<SideDockZone> rightDock_;

    std::array<DockZone, kTabCount> tabZones_{
        DockZone::Bottom, DockZone::Bottom, DockZone::Bottom,
        DockZone::Bottom, DockZone::Bottom, DockZone::Bottom};
    std::array<DockZone, kTabCount> lastDockedZones_{
        DockZone::Bottom, DockZone::Bottom, DockZone::Bottom,
        DockZone::Bottom, DockZone::Bottom, DockZone::Bottom};
    std::array<int, kTabCount> floatingGroupIds_{0, 0, 0, 0, 0, 0};
    std::vector<std::unique_ptr<FloatingPanelWindow>> floatingWindows_;
    int nextFloatingGroupId_ = 1;
    std::array<juce::Rectangle<int>, kTabCount> lastFloatingBounds_{};

    std::optional<Tab> draggingTab_;
    std::unique_ptr<DropPreviewOverlay> dropPreviewOverlay_;
};

} // namespace trami
