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

juce::File LayoutManager::defaultPreferencesFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("TramiLoop")
        .getChildFile("preferences.json");
}

ToolPreferences LayoutManager::loadPreferences(juce::File prefsFile)
{
    ToolPreferences p;
    if (!prefsFile.existsAsFile())
        return p;

    const auto v = juce::JSON::parse(prefsFile);
    if (!v.isObject())
        return p;

    p.followPlayhead = static_cast<bool>(v.getProperty("followPlayhead", p.followPlayhead));
    p.gridRasterSteps = std::clamp(static_cast<int>(v.getProperty("gridRasterSteps", p.gridRasterSteps)), 1, 32);
    p.waveformScale = std::clamp(static_cast<double>(v.getProperty("waveformScale", p.waveformScale)), 0.5, 4.0);
    p.autoCrossfade = static_cast<bool>(v.getProperty("autoCrossfade", p.autoCrossfade));
    p.envelopeLock = static_cast<bool>(v.getProperty("envelopeLock", p.envelopeLock));
    p.rippleEdit = static_cast<bool>(v.getProperty("rippleEdit", p.rippleEdit));
    p.preCountEnabled = static_cast<bool>(v.getProperty("preCountEnabled", p.preCountEnabled));
    p.lightTheme = static_cast<bool>(v.getProperty("lightTheme", p.lightTheme));

    p.pianoSnap = static_cast<bool>(v.getProperty("pianoSnap", p.pianoSnap));
    p.pianoAudition = static_cast<bool>(v.getProperty("pianoAudition", p.pianoAudition));
    p.pianoGridId = std::clamp(static_cast<int>(v.getProperty("pianoGridId", p.pianoGridId)), 1, 4);
    p.pianoQuantizeModeId = std::clamp(static_cast<int>(v.getProperty("pianoQuantizeModeId", p.pianoQuantizeModeId)), 1, 3);
    p.pianoScaleRootId = std::clamp(static_cast<int>(v.getProperty("pianoScaleRootId", p.pianoScaleRootId)), 1, 12);
    p.pianoScaleId = std::clamp(static_cast<int>(v.getProperty("pianoScaleId", p.pianoScaleId)), 1, 9);
    p.pianoFold = static_cast<bool>(v.getProperty("pianoFold", p.pianoFold));

    p.explorerDirectory = v.getProperty("explorerDirectory", "").toString();
    p.explorerAutoPreview = static_cast<bool>(v.getProperty("explorerAutoPreview", p.explorerAutoPreview));
    p.explorerSyncPreview = static_cast<bool>(v.getProperty("explorerSyncPreview", p.explorerSyncPreview));
    p.explorerTreeWidth = std::clamp(static_cast<int>(v.getProperty("explorerTreeWidth", p.explorerTreeWidth)), 130, 600);
    return p;
}

bool LayoutManager::savePreferences(const ToolPreferences& p, juce::File prefsFile)
{
    if (prefsFile == juce::File{})
        return false;
    prefsFile.getParentDirectory().createDirectory();

    auto* obj = new juce::DynamicObject();
    obj->setProperty("version", 1);
    obj->setProperty("followPlayhead", p.followPlayhead);
    obj->setProperty("gridRasterSteps", p.gridRasterSteps);
    obj->setProperty("waveformScale", p.waveformScale);
    obj->setProperty("autoCrossfade", p.autoCrossfade);
    obj->setProperty("envelopeLock", p.envelopeLock);
    obj->setProperty("rippleEdit", p.rippleEdit);
    obj->setProperty("preCountEnabled", p.preCountEnabled);
    obj->setProperty("lightTheme", p.lightTheme);

    obj->setProperty("pianoSnap", p.pianoSnap);
    obj->setProperty("pianoAudition", p.pianoAudition);
    obj->setProperty("pianoGridId", p.pianoGridId);
    obj->setProperty("pianoQuantizeModeId", p.pianoQuantizeModeId);
    obj->setProperty("pianoScaleRootId", p.pianoScaleRootId);
    obj->setProperty("pianoScaleId", p.pianoScaleId);
    obj->setProperty("pianoFold", p.pianoFold);

    if (p.explorerDirectory.isNotEmpty())
        obj->setProperty("explorerDirectory", p.explorerDirectory);
    obj->setProperty("explorerAutoPreview", p.explorerAutoPreview);
    obj->setProperty("explorerSyncPreview", p.explorerSyncPreview);
    obj->setProperty("explorerTreeWidth", p.explorerTreeWidth);

    return prefsFile.replaceWithText(juce::JSON::toString(juce::var(obj), false));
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
    obj->setProperty("leftDockVisible", layout.leftDockVisible);
    obj->setProperty("rightDockVisible", layout.rightDockVisible);
    obj->setProperty("dockHeight", layout.dockHeight);
    obj->setProperty("leftDockWidth", layout.leftDockWidth);
    obj->setProperty("rightDockWidth", layout.rightDockWidth);
    obj->setProperty("trackHeaderWidth", layout.trackHeaderWidth);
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
    layout.leftDockVisible = static_cast<bool>(v.getProperty("leftDockVisible", true));
    layout.rightDockVisible = static_cast<bool>(v.getProperty("rightDockVisible", true));
    layout.dockHeight = std::clamp(static_cast<int>(v.getProperty("dockHeight", 250)), 140, 900);
    layout.leftDockWidth = std::clamp(static_cast<int>(v.getProperty("leftDockWidth", 270)), 200, 640);
    layout.rightDockWidth = std::clamp(static_cast<int>(v.getProperty("rightDockWidth", 270)), 200, 640);
    layout.trackHeaderWidth = std::clamp(static_cast<int>(v.getProperty("trackHeaderWidth", 400)), 280, 580);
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
