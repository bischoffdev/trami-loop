#include "ui/LayoutManager.h"

#include <algorithm>

namespace trami
{

namespace
{

juce::var rectToVar(const juce::Rectangle<int>& r)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("x", r.getX());
    obj->setProperty("y", r.getY());
    obj->setProperty("w", r.getWidth());
    obj->setProperty("h", r.getHeight());
    return juce::var(obj);
}

juce::Rectangle<int> varToRect(const juce::var& v)
{
    if (!v.isObject())
        return {};
    const int x = static_cast<int>(v.getProperty("x", 0));
    const int y = static_cast<int>(v.getProperty("y", 0));
    const int w = static_cast<int>(v.getProperty("w", 0));
    const int h = static_cast<int>(v.getProperty("h", 0));
    if (w <= 0 || h <= 0)
        return {};
    return {x, y, w, h};
}

juce::Rectangle<int> secondaryDisplayAreaOrEmpty()
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    for (const auto& d : displays.displays)
    {
        if (!d.isMain)
            return d.userArea;
    }
    return {};
}

} // namespace

LayoutManager::LayoutManager(juce::File storageFile)
    : storageFile_(std::move(storageFile))
{
}

juce::File LayoutManager::defaultStorageFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("TramiLoop")
        .getChildFile("layouts.json");
}

std::vector<ViewLayout> LayoutManager::builtInPresets()
{
    std::vector<ViewLayout> presets;
    const auto secondaryArea = secondaryDisplayAreaOrEmpty();

    // 1. Default (All Docked)
    {
        ViewLayout def;
        def.name = "Default (All Docked)";
        def.dockVisible = true;
        def.dockHeight = 250;
        def.activeDockTab = "explorer";
        presets.push_back(std::move(def));
    }

    // 2. Studio Layout (Explorer Left, Properties Right, Mixer Bottom)
    {
        ViewLayout studio;
        studio.name = "Studio Layout (Side Docks)";
        studio.dockVisible = true;
        studio.dockHeight = 240;
        studio.leftDockWidth = 260;
        studio.rightDockWidth = 270;
        studio.activeDockTab = "mixer";
        studio.activeLeftTab = "explorer";
        studio.activeRightTab = "properties";
        studio.panels["explorer"] = {"left", false, {}};
        studio.panels["properties"] = {"right", false, {}};
        presets.push_back(std::move(studio));
    }

    // 3. Dual Screen - Mixer Detached
    {
        ViewLayout mix;
        mix.name = "Dual Screen - Mixer";
        mix.dockVisible = true;
        mix.dockHeight = 240;
        mix.activeDockTab = "explorer";
        PanelLayoutState mixerState;
        mixerState.zone = "floating";
        mixerState.detached = true;
        if (!secondaryArea.isEmpty())
            mixerState.floatingBounds = secondaryArea.reduced(24);
        mix.panels["mixer"] = mixerState;
        presets.push_back(std::move(mix));
    }

    // 4. Dual Screen - MIDI & Mixer Detached
    {
        ViewLayout midiMix;
        midiMix.name = "Dual Screen - MIDI & Mixer";
        midiMix.dockVisible = false;
        midiMix.dockHeight = 240;
        midiMix.activeDockTab = "explorer";
        PanelLayoutState midiState;
        midiState.zone = "floating";
        midiState.detached = true;
        PanelLayoutState mixerState;
        mixerState.zone = "floating";
        mixerState.detached = true;
        if (!secondaryArea.isEmpty())
        {
            auto area = secondaryArea.reduced(18);
            const int topH = static_cast<int>(area.getHeight() * 0.56);
            midiState.floatingBounds = area.removeFromTop(topH).withTrimmedBottom(6);
            mixerState.floatingBounds = area.withTrimmedTop(6);
        }
        midiMix.panels["midi"] = midiState;
        midiMix.panels["mixer"] = mixerState;
        presets.push_back(std::move(midiMix));
    }

    // 5. Focus Timeline
    {
        ViewLayout focus;
        focus.name = "Focus Timeline";
        focus.dockVisible = false;
        focus.dockHeight = 240;
        focus.activeDockTab = "explorer";
        presets.push_back(std::move(focus));
    }

    return presets;
}

juce::var LayoutManager::toVar(const ViewLayout& layout)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("name", layout.name);
    if (!layout.mainWindowBounds.isEmpty())
        obj->setProperty("mainWindowBounds", rectToVar(layout.mainWindowBounds));
    obj->setProperty("dockVisible", layout.dockVisible);
    obj->setProperty("dockHeight", layout.dockHeight);
    obj->setProperty("leftDockWidth", layout.leftDockWidth);
    obj->setProperty("rightDockWidth", layout.rightDockWidth);
    obj->setProperty("activeDockTab", layout.activeDockTab);
    if (layout.activeLeftTab.isNotEmpty())
        obj->setProperty("activeLeftTab", layout.activeLeftTab);
    if (layout.activeRightTab.isNotEmpty())
        obj->setProperty("activeRightTab", layout.activeRightTab);
    obj->setProperty("virtualKeyboardVisible", layout.virtualKeyboardVisible);
    if (!layout.virtualKeyboardBounds.isEmpty())
        obj->setProperty("virtualKeyboardBounds", rectToVar(layout.virtualKeyboardBounds));

    auto* panelsObj = new juce::DynamicObject();
    for (const auto& [key, state] : layout.panels)
    {
        auto* pObj = new juce::DynamicObject();
        const auto zoneStr = state.zone.isNotEmpty() ? state.zone : (state.detached ? "floating" : "bottom");
        pObj->setProperty("zone", zoneStr);
        pObj->setProperty("detached", zoneStr == "floating");
        if (!state.floatingBounds.isEmpty())
            pObj->setProperty("floatingBounds", rectToVar(state.floatingBounds));
        panelsObj->setProperty(juce::Identifier(key), juce::var(pObj));
    }
    obj->setProperty("panels", juce::var(panelsObj));
    return juce::var(obj);
}

std::optional<ViewLayout> LayoutManager::fromVar(const juce::var& v)
{
    if (!v.isObject())
        return std::nullopt;

    ViewLayout layout;
    layout.name = v.getProperty("name", "").toString();
    layout.mainWindowBounds = varToRect(v.getProperty("mainWindowBounds", {}));
    layout.dockVisible = static_cast<bool>(v.getProperty("dockVisible", true));
    layout.dockHeight = std::clamp(static_cast<int>(v.getProperty("dockHeight", 250)), 140, 900);
    layout.leftDockWidth = std::clamp(static_cast<int>(v.getProperty("leftDockWidth", 270)), 200, 640);
    layout.rightDockWidth = std::clamp(static_cast<int>(v.getProperty("rightDockWidth", 270)), 200, 640);
    layout.activeDockTab = v.getProperty("activeDockTab", "explorer").toString();
    layout.activeLeftTab = v.getProperty("activeLeftTab", "").toString();
    layout.activeRightTab = v.getProperty("activeRightTab", "").toString();
    layout.virtualKeyboardVisible = static_cast<bool>(v.getProperty("virtualKeyboardVisible", false));
    layout.virtualKeyboardBounds = varToRect(v.getProperty("virtualKeyboardBounds", {}));

    const auto panelsVar = v.getProperty("panels", {});
    if (auto* panelsObj = panelsVar.getDynamicObject())
    {
        for (const auto& prop : panelsObj->getProperties())
        {
            PanelLayoutState st;
            const auto zoneProp = prop.value.getProperty("zone", "").toString();
            const bool detProp = static_cast<bool>(prop.value.getProperty("detached", false));
            st.zone = zoneProp.isNotEmpty() ? zoneProp : (detProp ? "floating" : "bottom");
            st.detached = (st.zone == "floating");
            st.floatingBounds = varToRect(prop.value.getProperty("floatingBounds", {}));
            layout.panels[prop.name.toString()] = st;
        }
    }

    return layout;
}

bool LayoutManager::load()
{
    userLayouts_.clear();
    lastSession_.reset();
    activeLayoutName_.clear();

    if (!storageFile_.existsAsFile())
        return false;

    const auto parsed = juce::JSON::parse(storageFile_);
    if (!parsed.isObject())
        return false;

    activeLayoutName_ = parsed.getProperty("lastActiveLayout", "").toString();

    if (const auto lastVar = parsed.getProperty("lastSession", {}); lastVar.isObject())
        lastSession_ = fromVar(lastVar);

    if (const auto arrVar = parsed.getProperty("layouts", {}); arrVar.isArray())
    {
        for (const auto& item : *arrVar.getArray())
        {
            if (auto layout = fromVar(item))
            {
                if (layout->name.trim().isNotEmpty())
                    userLayouts_.push_back(std::move(*layout));
            }
        }
    }

    return true;
}

bool LayoutManager::save() const
{
    if (storageFile_ == juce::File{})
        return false;

    storageFile_.getParentDirectory().createDirectory();

    auto* root = new juce::DynamicObject();
    root->setProperty("version", 1);
    root->setProperty("lastActiveLayout", activeLayoutName_);

    if (lastSession_.has_value())
        root->setProperty("lastSession", toVar(*lastSession_));

    juce::Array<juce::var> layoutsArr;
    for (const auto& l : userLayouts_)
        layoutsArr.add(toVar(l));
    root->setProperty("layouts", juce::var(layoutsArr));

    const auto jsonText = juce::JSON::toString(juce::var(root), false);
    return storageFile_.replaceWithText(jsonText);
}

void LayoutManager::saveLastSession(const ViewLayout& layout)
{
    lastSession_ = layout;
    save();
}

void LayoutManager::saveUserLayout(const ViewLayout& layout)
{
    const auto trimmedName = layout.name.trim();
    if (trimmedName.isEmpty())
        return;

    ViewLayout copy = layout;
    copy.name = trimmedName;

    auto it = std::find_if(userLayouts_.begin(), userLayouts_.end(),
                           [&](const ViewLayout& l) { return l.name.equalsIgnoreCase(trimmedName); });
    if (it != userLayouts_.end())
        *it = std::move(copy);
    else
        userLayouts_.push_back(std::move(copy));

    activeLayoutName_ = trimmedName;
    save();
}

bool LayoutManager::deleteUserLayout(const juce::String& name)
{
    const auto before = userLayouts_.size();
    userLayouts_.erase(
        std::remove_if(userLayouts_.begin(), userLayouts_.end(),
                       [&](const ViewLayout& l) { return l.name.equalsIgnoreCase(name); }),
        userLayouts_.end());

    if (userLayouts_.size() == before)
        return false;

    if (activeLayoutName_.equalsIgnoreCase(name))
        activeLayoutName_.clear();

    save();
    return true;
}

std::optional<ViewLayout> LayoutManager::findLayoutByName(const juce::String& name) const
{
    for (const auto& l : userLayouts_)
        if (l.name.equalsIgnoreCase(name))
            return l;

    for (const auto& p : builtInPresets())
        if (p.name.equalsIgnoreCase(name))
            return p;

    return std::nullopt;
}

bool LayoutManager::isUserLayout(const juce::String& name) const
{
    for (const auto& l : userLayouts_)
        if (l.name.equalsIgnoreCase(name))
            return true;
    return false;
}

} // namespace trami
