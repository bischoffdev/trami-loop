#pragma once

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
};

struct ViewLayout
{
    juce::String name;
    juce::Rectangle<int> mainWindowBounds;
    bool dockVisible = true;
    int dockHeight = 250;
    int leftDockWidth = 270;
    int rightDockWidth = 270;
    juce::String activeDockTab = "explorer";
    juce::String activeLeftTab;
    juce::String activeRightTab;
    bool virtualKeyboardVisible = false;
    juce::Rectangle<int> virtualKeyboardBounds;
    std::map<juce::String, PanelLayoutState> panels;
};

/// Stores and recalls named workspace view configurations (main window bounds,
/// bottom dock state, and per-panel docked/floating state & screen positions)
/// in a user-level JSON file, along with built-in presets and last-session restore.
class LayoutManager
{
public:
    explicit LayoutManager(juce::File storageFile = defaultStorageFile());

    static juce::File defaultStorageFile();
    static std::vector<ViewLayout> builtInPresets();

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
