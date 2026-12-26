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
    p.gridRasterSteps = std::clamp(static_cast<int>(v.getProperty("gridRasterSteps", p.gridRasterSteps)), 0, 32);
    p.waveformScale = std::clamp(static_cast<double>(v.getProperty("waveformScale", p.waveformScale)), 0.5, 4.0);
    p.autoCrossfade = static_cast<bool>(v.getProperty("autoCrossfade", p.autoCrossfade));
    p.envelopeLock = static_cast<bool>(v.getProperty("envelopeLock", p.envelopeLock));
    p.rippleEdit = static_cast<bool>(v.getProperty("rippleEdit", p.rippleEdit));
    p.preCountEnabled = static_cast<bool>(v.getProperty("preCountEnabled", p.preCountEnabled));
    p.transportDockMode = std::clamp(static_cast<int>(v.getProperty("transportDockMode", p.transportDockMode)), 0, 2);
    {
        const int tx = static_cast<int>(v.getProperty("transportFloatX", 0));
        const int ty = static_cast<int>(v.getProperty("transportFloatY", 0));
        const int tw = static_cast<int>(v.getProperty("transportFloatW", 0));
        const int th = static_cast<int>(v.getProperty("transportFloatH", 0));
        if (tw > 200 && th >= 40)
            p.transportFloatingBounds = {tx, ty, tw, th};
    }
    p.lightTheme = static_cast<bool>(v.getProperty("lightTheme", p.lightTheme));
    p.baseFontSize = std::clamp(static_cast<float>(static_cast<double>(v.getProperty("baseFontSize", static_cast<double>(p.baseFontSize)))), 10.0f, 16.0f);
    p.multiCoreMidi = static_cast<bool>(v.getProperty("multiCoreMidi", p.multiCoreMidi));

    p.pianoSnap = static_cast<bool>(v.getProperty("pianoSnap", p.pianoSnap));
    p.pianoAudition = static_cast<bool>(v.getProperty("pianoAudition", p.pianoAudition));
    p.pianoGridId = std::clamp(static_cast<int>(v.getProperty("pianoGridId", p.pianoGridId)), 1, 4);
    p.pianoQuantizeModeId = std::clamp(static_cast<int>(v.getProperty("pianoQuantizeModeId", p.pianoQuantizeModeId)), 1, 3);
    p.pianoScaleRootId = std::clamp(static_cast<int>(v.getProperty("pianoScaleRootId", p.pianoScaleRootId)), 1, 12);
    p.pianoScaleId = std::clamp(static_cast<int>(v.getProperty("pianoScaleId", p.pianoScaleId)), 1, 9);
    p.pianoFold = static_cast<bool>(v.getProperty("pianoFold", p.pianoFold));

    p.explorerDirectory = v.getProperty("explorerDirectory", "").toString();
    if (const auto* favArr = v.getProperty("explorerFavorites", {}).getArray())
    {
        for (const auto& item : *favArr)
        {
            const auto s = item.toString().trim();
            if (s.isNotEmpty())
                p.explorerFavorites.addIfNotAlreadyThere(s);
        }
    }
    p.explorerAutoPreview = static_cast<bool>(v.getProperty("explorerAutoPreview", p.explorerAutoPreview));
    p.explorerSyncPreview = static_cast<bool>(v.getProperty("explorerSyncPreview", p.explorerSyncPreview));
    p.previewVolume = std::clamp(static_cast<float>(static_cast<double>(v.getProperty("previewVolume", static_cast<double>(p.previewVolume)))), 0.0f, 1.5f);
    p.explorerTreeWidth = std::clamp(static_cast<int>(v.getProperty("explorerTreeWidth", p.explorerTreeWidth)), 130, 600);
    p.exportFormatId = std::clamp(static_cast<int>(v.getProperty("exportFormatId", p.exportFormatId)), 1, 5);
    p.exportSampleRateId = static_cast<int>(v.getProperty("exportSampleRateId", p.exportSampleRateId));
    p.exportQualityId = static_cast<int>(v.getProperty("exportQualityId", p.exportQualityId));
    p.exportModeId = std::clamp(static_cast<int>(v.getProperty("exportModeId", p.exportModeId)), 1, 3);
    p.exportRangeId = std::clamp(static_cast<int>(v.getProperty("exportRangeId", p.exportRangeId)), 1, 2);
    p.exportOutputDir = v.getProperty("exportOutputDir", "").toString();
    p.skippedUpdateVersion = v.getProperty("skippedUpdateVersion", "").toString().trim();
    p.mmcEnabled = static_cast<bool>(v.getProperty("mmcEnabled", p.mmcEnabled));

    const auto bindingsVar = v.getProperty("midiRemoteBindings", {});
    auto parseBindingsArray = [](const juce::var& arrVar) {
        std::vector<MidiRemoteBinding> out;
        if (const auto* arr = arrVar.getArray())
        {
            for (const auto& item : *arr)
            {
                if (!item.isObject())
                    continue;
                const auto actionStr = item.getProperty("action", "").toString().toStdString();
                if (auto act = MidiRemoteMapper::actionFromId(actionStr))
                {
                    MidiRemoteBinding b;
                    b.action = *act;
                    b.statusType = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("statusType", 0xB0)), 0x80, 0xEF));
                    b.channel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("channel", 0)), 0, 16));
                    b.number = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("number", 0)), 0, 127));
                    out.push_back(b);
                }
            }
        }
        return out;
    };
    p.midiRemoteBindings = parseBindingsArray(bindingsVar);

    const auto profilesVar = v.getProperty("midiDeviceProfiles", {});
    if (const auto* profArr = profilesVar.getArray())
    {
        for (const auto& item : *profArr)
        {
            if (!item.isObject())
                continue;
            MidiDeviceProfile prof;
            prof.deviceId = item.getProperty("deviceId", "").toString().toStdString();
            prof.deviceName = item.getProperty("deviceName", "").toString().toStdString();
            if (prof.storageKey().empty())
                continue;
            prof.enableInstrument = static_cast<bool>(item.getProperty("enableInstrument", true));
            prof.enableController = static_cast<bool>(item.getProperty("enableController", true));
            prof.bindings = parseBindingsArray(item.getProperty("bindings", {}));
            p.midiDeviceProfiles.push_back(std::move(prof));
        }
    }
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
    obj->setProperty("transportDockMode", p.transportDockMode);
    if (!p.transportFloatingBounds.isEmpty())
    {
        obj->setProperty("transportFloatX", p.transportFloatingBounds.getX());
        obj->setProperty("transportFloatY", p.transportFloatingBounds.getY());
        obj->setProperty("transportFloatW", p.transportFloatingBounds.getWidth());
        obj->setProperty("transportFloatH", p.transportFloatingBounds.getHeight());
    }
    obj->setProperty("lightTheme", p.lightTheme);
    obj->setProperty("baseFontSize", static_cast<double>(p.baseFontSize));
    obj->setProperty("multiCoreMidi", p.multiCoreMidi);

    obj->setProperty("pianoSnap", p.pianoSnap);
    obj->setProperty("pianoAudition", p.pianoAudition);
    obj->setProperty("pianoGridId", p.pianoGridId);
    obj->setProperty("pianoQuantizeModeId", p.pianoQuantizeModeId);
    obj->setProperty("pianoScaleRootId", p.pianoScaleRootId);
    obj->setProperty("pianoScaleId", p.pianoScaleId);
    obj->setProperty("pianoFold", p.pianoFold);

    if (p.explorerDirectory.isNotEmpty())
        obj->setProperty("explorerDirectory", p.explorerDirectory);
    if (!p.explorerFavorites.isEmpty())
    {
        juce::Array<juce::var> favArr;
        for (const auto& f : p.explorerFavorites)
            favArr.add(f);
        obj->setProperty("explorerFavorites", favArr);
    }
    obj->setProperty("explorerAutoPreview", p.explorerAutoPreview);
    obj->setProperty("explorerSyncPreview", p.explorerSyncPreview);
    obj->setProperty("previewVolume", static_cast<double>(p.previewVolume));
    obj->setProperty("explorerTreeWidth", p.explorerTreeWidth);
    obj->setProperty("exportFormatId", p.exportFormatId);
    obj->setProperty("exportSampleRateId", p.exportSampleRateId);
    obj->setProperty("exportQualityId", p.exportQualityId);
    obj->setProperty("exportModeId", p.exportModeId);
    obj->setProperty("exportRangeId", p.exportRangeId);
    if (p.exportOutputDir.isNotEmpty())
        obj->setProperty("exportOutputDir", p.exportOutputDir);
    if (p.skippedUpdateVersion.isNotEmpty())
        obj->setProperty("skippedUpdateVersion", p.skippedUpdateVersion);
    obj->setProperty("mmcEnabled", p.mmcEnabled);

    auto serializeBindings = [](const std::vector<MidiRemoteBinding>& list) {
        juce::Array<juce::var> arr;
        for (const auto& b : list)
        {
            auto* bObj = new juce::DynamicObject();
            bObj->setProperty("action", juce::String(MidiRemoteMapper::actionId(b.action)));
            bObj->setProperty("statusType", static_cast<int>(b.statusType));
            bObj->setProperty("channel", static_cast<int>(b.channel));
            bObj->setProperty("number", static_cast<int>(b.number));
            arr.add(juce::var(bObj));
        }
        return arr;
    };
    obj->setProperty("midiRemoteBindings", serializeBindings(p.midiRemoteBindings));

    juce::Array<juce::var> profilesArr;
    for (const auto& prof : p.midiDeviceProfiles)
    {
        if (prof.storageKey().empty())
            continue;
        auto* pObj = new juce::DynamicObject();
        if (!prof.deviceId.empty())
            pObj->setProperty("deviceId", juce::String::fromUTF8(prof.deviceId.c_str()));
        pObj->setProperty("deviceName", juce::String::fromUTF8(prof.deviceName.c_str()));
        pObj->setProperty("enableInstrument", prof.enableInstrument);
        pObj->setProperty("enableController", prof.enableController);
        pObj->setProperty("bindings", serializeBindings(prof.bindings));
        profilesArr.add(juce::var(pObj));
    }
    obj->setProperty("midiDeviceProfiles", profilesArr);

    return prefsFile.replaceWithText(juce::JSON::toString(juce::var(obj), false));
}

juce::var LayoutManager::toVar(const ViewLayout& layout)
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty("name", layout.name);
    if (!layout.mainWindowBounds.isEmpty())
        obj->setProperty("mainWindowBounds", rectToVar(layout.mainWindowBounds));
    if (layout.mainWindowFullScreen)
        obj->setProperty("mainWindowFullScreen", true);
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
        if (state.floatingGroup > 0)
            pObj->setProperty("floatingGroup", state.floatingGroup);
        if (state.floatingActive)
            pObj->setProperty("floatingActive", true);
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
    layout.mainWindowFullScreen = static_cast<bool>(v.getProperty("mainWindowFullScreen", false));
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
            st.floatingGroup = static_cast<int>(prop.value.getProperty("floatingGroup", 0));
            st.floatingActive = static_cast<bool>(prop.value.getProperty("floatingActive", false));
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
