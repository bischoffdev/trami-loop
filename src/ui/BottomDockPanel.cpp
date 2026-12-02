#include "ui/BottomDockPanel.h"

#include "ui/TramiLookAndFeel.h"

namespace trami
{

class BottomDockPanel::DockTabButton final : public juce::Button
{
public:
    DockTabButton(const juce::String& name, const juce::String& tooltip)
        : juce::Button(name)
    {
        setTooltip(tooltip);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setActive(bool active)
    {
        if (active_ != active)
        {
            active_ = active;
            repaint();
        }
    }

    void setFloating(bool floating)
    {
        if (floating_ != floating)
        {
            floating_ = floating;
            repaint();
        }
    }

    std::function<void()> onDoubleClick;
    std::function<void(juce::Point<int>)> onRightClick;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onRightClick)
                onRightClick(localPointToGlobal(e.getPosition()));
            return;
        }
        juce::Button::mouseDown(e);
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (!e.mods.isPopupMenu() && onDoubleClick)
        {
            onDoubleClick();
            return;
        }
        juce::Button::mouseDoubleClick(e);
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool /*down*/) override
    {
        const auto b = getLocalBounds().toFloat();
        if (active_ && !floating_)
        {
            g.setColour(Palette::surface);
            g.fillRect(b);
            g.setColour(Palette::accent);
            g.fillRect(b.getX(), b.getY(), b.getWidth(), 2.5f);
        }
        else
        {
            g.setColour(highlighted ? Palette::panelHeader.brighter(0.08f) : Palette::panelBackground);
            g.fillRect(b);
        }

        g.setColour(Palette::gridLine);
        g.drawVerticalLine(getWidth() - 1, 0.0f, static_cast<float>(getHeight()));
        if (!active_ || floating_)
            g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));

        const bool isVisuallyActive = active_ && !floating_;
        g.setColour(isVisuallyActive
                        ? Palette::text
                        : (floating_ ? Palette::accent.withAlpha(highlighted ? 1.0f : 0.85f)
                                     : (highlighted ? Palette::text.withAlpha(0.85f) : Palette::textDim)));
        g.setFont(isVisuallyActive ? Typography::bold(11.5f) : Typography::regular(11.5f));
        const auto labelText = floating_ ? (getButtonText() + " " + juce::String::fromUTF8("\xe2\x86\x97"))
                                         : getButtonText();
        g.drawText(labelText, getLocalBounds(), juce::Justification::centred, false);
    }

private:
    bool active_ = false;
    bool floating_ = false;
};

class BottomDockPanel::FloatingPanelWindow final : public juce::DocumentWindow
{
public:
    FloatingPanelWindow(const juce::String& title,
                        std::function<void()> onClose,
                        std::function<bool(const juce::KeyPress&)> onKeyPressed,
                        std::function<bool(bool)> onKeyStateChanged)
        : DocumentWindow(title, Palette::background, DocumentWindow::minimiseButton | DocumentWindow::closeButton),
          onClose_(std::move(onClose)),
          onKeyPressed_(std::move(onKeyPressed)),
          onKeyStateChanged_(std::move(onKeyStateChanged))
    {
        setUsingNativeTitleBar(true);
        setResizable(true, true);
        setResizeLimits(420, 240, 3840, 2160);
        setWantsKeyboardFocus(true);
    }

    void closeButtonPressed() override
    {
        if (onClose_)
            onClose_();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() && (key.getKeyCode() == 'w' || key.getKeyCode() == 'W'))
        {
            closeButtonPressed();
            return true;
        }
        if (onKeyPressed_ && onKeyPressed_(key))
            return true;
        return DocumentWindow::keyPressed(key);
    }

    bool keyStateChanged(bool isKeyDown) override
    {
        if (onKeyStateChanged_ && onKeyStateChanged_(isKeyDown))
            return true;
        return DocumentWindow::keyStateChanged(isKeyDown);
    }

private:
    std::function<void()> onClose_;
    std::function<bool(const juce::KeyPress&)> onKeyPressed_;
    std::function<bool(bool)> onKeyStateChanged_;
};

juce::String BottomDockPanel::tabKey(Tab tab)
{
    switch (tab)
    {
        case Tab::Explorer:   return "explorer";
        case Tab::Properties: return "properties";
        case Tab::Wave:       return "wave";
        case Tab::Midi:       return "midi";
        case Tab::Mixer:      return "mixer";
        case Tab::Fx:         return "fx";
    }
    return "explorer";
}

juce::String BottomDockPanel::tabTitle(Tab tab)
{
    switch (tab)
    {
        case Tab::Explorer:   return "Explorer";
        case Tab::Properties: return "Properties";
        case Tab::Wave:       return "Wave Editor";
        case Tab::Midi:       return "MIDI Piano Roll";
        case Tab::Mixer:      return "Mixer";
        case Tab::Fx:         return "FX Rack";
    }
    return "Panel";
}

std::optional<BottomDockPanel::Tab> BottomDockPanel::tabFromKey(const juce::String& key)
{
    const auto k = key.trim().toLowerCase();
    if (k == "explorer")   return Tab::Explorer;
    if (k == "properties") return Tab::Properties;
    if (k == "wave")       return Tab::Wave;
    if (k == "midi")       return Tab::Midi;
    if (k == "mixer")      return Tab::Mixer;
    if (k == "fx")         return Tab::Fx;
    return std::nullopt;
}

juce::Rectangle<int> BottomDockPanel::clampBoundsToDisplays(const juce::Rectangle<int>& bounds,
                                                            juce::Point<int> fallbackSize)
{
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* primary = displays.getPrimaryDisplay();
    const juce::Rectangle<int> primaryArea =
        (primary != nullptr) ? primary->userArea : juce::Rectangle<int>(0, 0, 1280, 800);

    if (bounds.isEmpty() || bounds.getWidth() < 120 || bounds.getHeight() < 100)
    {
        const int w = std::min(fallbackSize.x, std::max(420, primaryArea.getWidth() - 40));
        const int h = std::min(fallbackSize.y, std::max(260, primaryArea.getHeight() - 60));
        return primaryArea.withSizeKeepingCentre(w, h);
    }

    for (const auto& d : displays.displays)
    {
        const auto inter = d.userArea.getIntersection(bounds);
        if (inter.getWidth() >= 80 && inter.getHeight() >= 50)
        {
            auto clamped = bounds;
            if (clamped.getY() < d.userArea.getY())
                clamped.setY(d.userArea.getY());
            return clamped;
        }
    }

    const int w = std::min(bounds.getWidth(), std::max(420, primaryArea.getWidth() - 40));
    const int h = std::min(bounds.getHeight(), std::max(260, primaryArea.getHeight() - 60));
    return primaryArea.withSizeKeepingCentre(w, h);
}

BottomDockPanel::BottomDockPanel(Song& song, AudioEngine& engine, StretchCache& stretchCache, PatternId patternId,
                                 SampleBrowserPanel::SampleImportedCallback onSampleImported,
                                 TrackPropertiesComponent::PropertiesChangedCallback onPropertiesChanged)
    : song_(song), patternId_(patternId)
{
    auto wireTab = [this](DockTabButton* btn, Tab tab)
    {
        btn->onClick = [this, tab]() { setActiveTab(tab); };
        btn->onDoubleClick = [this, tab]()
        {
            if (isTabDetached(tab))
                reattachTab(tab, true);
            else
                detachTab(tab);
        };
        btn->onRightClick = [this, tab](juce::Point<int> screenPos) { showTabContextMenu(tab, screenPos); };
        addAndMakeVisible(btn);
    };

    explorerTab_ = std::make_unique<DockTabButton>("Explorer", "Browse and audition audio files (double-click or right-click to detach)");
    wireTab(explorerTab_.get(), Tab::Explorer);

    propertiesTab_ = std::make_unique<DockTabButton>("Properties", "Edit selected track general settings & metadata (double-click or right-click to detach)");
    wireTab(propertiesTab_.get(), Tab::Properties);

    waveTab_ = std::make_unique<DockTabButton>("Wave", "Edit waveform (trim, volume, fades) & stretch transient markers (double-click or right-click to detach)");
    wireTab(waveTab_.get(), Tab::Wave);

    midiTab_ = std::make_unique<DockTabButton>("MIDI", "Piano Roll editor for MIDI clips & note velocities (double-click or right-click to detach)");
    wireTab(midiTab_.get(), Tab::Midi);

    mixerTab_ = std::make_unique<DockTabButton>("Mixer", "Side-by-side track channel strips & Master mixer (double-click or right-click to detach)");
    wireTab(mixerTab_.get(), Tab::Mixer);

    fxTab_ = std::make_unique<DockTabButton>("FX", "Track, Single Clip, and Master Bus VST3/AU FX chains (double-click or right-click to detach)");
    wireTab(fxTab_.get(), Tab::Fx);

    contextLabel_.setFont(Typography::regular(11.0f));
    contextLabel_.setColour(juce::Label::textColourId, Palette::textDim);
    contextLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(contextLabel_);

    detachButton_.setButtonText(juce::String::fromUTF8("\xe2\x86\x97"));
    detachButton_.setTooltip("Detach active panel to floating window");
    detachButton_.onClick = [this]()
    {
        if (!isTabDetached(activeTab_))
            detachTab(activeTab_);
    };
    addAndMakeVisible(detachButton_);

    collapseButton_.setTooltip("Collapse Bottom Dock (B)");
    collapseButton_.onClick = [this]()
    {
        if (onCollapseRequested)
            onCollapseRequested();
    };
    addAndMakeVisible(collapseButton_);

    // 1. Explorer
    explorer_ = std::make_unique<SampleBrowserPanel>(song_, engine, stretchCache, std::move(onSampleImported));
    addChildComponent(explorer_.get());

    // 2. Properties
    auto onProps = std::move(onPropertiesChanged);
    properties_ = std::make_unique<TrackPropertiesComponent>(song_, stretchCache, patternId_, 0, onProps);
    addChildComponent(properties_.get());

    // 3. Wave Editor (with Stretch markers)
    waveEditor_ = std::make_unique<WaveEditorPanel>(song_, engine, stretchCache, patternId_, onProps);
    addChildComponent(waveEditor_.get());

    // 4. MIDI Piano Roll
    pianoRoll_ = std::make_unique<PianoRollPanel>(song_, engine, patternId_, onProps);
    addChildComponent(pianoRoll_.get());

    // 5. Mixer
    mixer_ = std::make_unique<MixerPanel>(song_, engine, patternId_);
    addChildComponent(mixer_.get());

    // 6. FX Rack
    fxRack_ = std::make_unique<FxRackPanel>(song_, engine, patternId_);
    addChildComponent(fxRack_.get());

    setActiveTab(Tab::Explorer);
}

BottomDockPanel::~BottomDockPanel()
{
    closeAllFloatingWindowsForShutdown();
}

juce::Component* BottomDockPanel::panelForTab(Tab tab) const noexcept
{
    switch (tab)
    {
        case Tab::Explorer:   return explorer_.get();
        case Tab::Properties: return properties_.get();
        case Tab::Wave:       return waveEditor_.get();
        case Tab::Midi:       return pianoRoll_.get();
        case Tab::Mixer:      return mixer_.get();
        case Tab::Fx:         return fxRack_.get();
    }
    return nullptr;
}

BottomDockPanel::DockTabButton* BottomDockPanel::tabButtonForTab(Tab tab) const noexcept
{
    switch (tab)
    {
        case Tab::Explorer:   return explorerTab_.get();
        case Tab::Properties: return propertiesTab_.get();
        case Tab::Wave:       return waveTab_.get();
        case Tab::Midi:       return midiTab_.get();
        case Tab::Mixer:      return mixerTab_.get();
        case Tab::Fx:         return fxTab_.get();
    }
    return nullptr;
}

juce::Point<int> BottomDockPanel::defaultFloatingSizeForTab(Tab tab) const noexcept
{
    switch (tab)
    {
        case Tab::Explorer:   return {640, 420};
        case Tab::Properties: return {560, 340};
        case Tab::Wave:       return {860, 360};
        case Tab::Midi:       return {920, 460};
        case Tab::Mixer:      return {900, 380};
        case Tab::Fx:         return {720, 380};
    }
    return {760, 380};
}

bool BottomDockPanel::isTabDetached(Tab tab) const noexcept
{
    const auto idx = static_cast<std::size_t>(tab);
    return idx < floatingWindows_.size() && floatingWindows_[idx] != nullptr;
}

bool BottomDockPanel::hasAnyDetachedTabs() const noexcept
{
    for (const auto& w : floatingWindows_)
        if (w != nullptr)
            return true;
    return false;
}

bool BottomDockPanel::areAllTabsDetached() const noexcept
{
    for (const auto& w : floatingWindows_)
        if (w == nullptr)
            return false;
    return true;
}

void BottomDockPanel::detachTab(Tab tab, std::optional<juce::Rectangle<int>> customBounds)
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= floatingWindows_.size())
        return;

    auto* panel = panelForTab(tab);
    if (panel == nullptr)
        return;

    if (floatingWindows_[idx] != nullptr)
    {
        if (customBounds.has_value() && !customBounds->isEmpty())
            floatingWindows_[idx]->setBounds(clampBoundsToDisplays(*customBounds, defaultFloatingSizeForTab(tab)));
        floatingWindows_[idx]->setVisible(true);
        floatingWindows_[idx]->toFront(true);
        return;
    }

    removeChildComponent(panel);
    panel->setVisible(true);

    juce::Component::SafePointer<BottomDockPanel> safeThis(this);
    auto win = std::make_unique<FloatingPanelWindow>(
        "TramiLoop - " + tabTitle(tab),
        [safeThis, tab]()
        {
            juce::MessageManager::callAsync([safeThis, tab]()
            {
                if (safeThis != nullptr)
                    safeThis->reattachTab(tab, true);
            });
        },
        [safeThis](const juce::KeyPress& key) -> bool
        {
            if (safeThis != nullptr && safeThis->onForwardedKeyPressed)
                return safeThis->onForwardedKeyPressed(key);
            return false;
        },
        [safeThis](bool isKeyDown) -> bool
        {
            if (safeThis != nullptr && safeThis->onForwardedKeyStateChanged)
                return safeThis->onForwardedKeyStateChanged(isKeyDown);
            return false;
        });

    win->setContentNonOwned(panel, false);

    juce::Rectangle<int> desiredBounds;
    if (customBounds.has_value() && !customBounds->isEmpty())
        desiredBounds = *customBounds;
    else if (!lastFloatingBounds_[idx].isEmpty())
        desiredBounds = lastFloatingBounds_[idx];

    const auto clamped = clampBoundsToDisplays(desiredBounds, defaultFloatingSizeForTab(tab));
    win->setBounds(clamped);
    win->setVisible(true);
    win->toFront(true);

    floatingWindows_[idx] = std::move(win);

    // Refresh model so the newly floating panel renders up-to-date content immediately.
    if (tab == Tab::Properties)      properties_->refreshFromModel();
    else if (tab == Tab::Wave)       waveEditor_->refreshFromModel();
    else if (tab == Tab::Midi)       pianoRoll_->refreshFromModel();
    else if (tab == Tab::Mixer)      mixer_->refreshFromModel();
    else if (tab == Tab::Fx)         fxRack_->refreshFromModel();

    if (activeTab_ == tab)
    {
        for (int i = 0; i < kTabCount; ++i)
        {
            const auto candidate = static_cast<Tab>(i);
            if (!isTabDetached(candidate))
            {
                setActiveTab(candidate);
                break;
            }
        }
    }

    updateTabStyles();
    updateContextLabel();
    resized();
    repaint();

    if (areAllTabsDetached() && onAllTabsDetached)
        onAllTabsDetached();
    if (onDockStateChanged)
        onDockStateChanged();
}

void BottomDockPanel::reattachTab(Tab tab, bool makeActive)
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= floatingWindows_.size() || floatingWindows_[idx] == nullptr)
        return;

    auto* panel = panelForTab(tab);
    lastFloatingBounds_[idx] = floatingWindows_[idx]->getBounds();
    floatingWindows_[idx]->clearContentComponent();
    floatingWindows_[idx].reset();

    if (panel != nullptr)
        addChildComponent(panel);

    updateTabStyles();

    if (makeActive)
    {
        setActiveTab(tab);
        if (onRevealRequested)
            onRevealRequested();
    }
    else
    {
        if (panel != nullptr)
            panel->setVisible(activeTab_ == tab);
        resized();
        repaint();
    }

    if (onDockStateChanged)
        onDockStateChanged();
}

void BottomDockPanel::reattachAllTabs()
{
    bool anyReattached = false;
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto tab = static_cast<Tab>(i);
        if (isTabDetached(tab))
        {
            reattachTab(tab, false);
            anyReattached = true;
        }
    }
    if (anyReattached)
    {
        setActiveTab(activeTab_);
        if (onRevealRequested)
            onRevealRequested();
    }
}

juce::Rectangle<int> BottomDockPanel::floatingBoundsForTab(Tab tab) const
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= floatingWindows_.size())
        return {};
    if (floatingWindows_[idx] != nullptr)
        return floatingWindows_[idx]->getBounds();
    return lastFloatingBounds_[idx];
}

void BottomDockPanel::setLastFloatingBoundsForTab(Tab tab, const juce::Rectangle<int>& bounds)
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx < lastFloatingBounds_.size())
        lastFloatingBounds_[idx] = bounds;
}

void BottomDockPanel::closeAllFloatingWindowsForShutdown()
{
    for (std::size_t i = 0; i < floatingWindows_.size(); ++i)
    {
        if (floatingWindows_[i] != nullptr)
        {
            lastFloatingBounds_[i] = floatingWindows_[i]->getBounds();
            floatingWindows_[i]->clearContentComponent();
            floatingWindows_[i].reset();
        }
    }
}

void BottomDockPanel::showTabContextMenu(Tab tab, juce::Point<int> screenPos)
{
    juce::PopupMenu menu;
    const bool detached = isTabDetached(tab);
    const auto title = tabTitle(tab);

    if (detached)
    {
        menu.addItem(1, "Bring " + title + " to Front");
        menu.addItem(2, "Dock " + title + " Back");
    }
    else
    {
        menu.addItem(3, "Detach " + title + " to Window");
    }

    if (hasAnyDetachedTabs())
    {
        menu.addSeparator();
        menu.addItem(4, "Dock All Panels");
    }

    juce::Component::SafePointer<BottomDockPanel> safeThis(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPos.x, screenPos.y, 1, 1)),
        [safeThis, tab](int result)
        {
            if (safeThis == nullptr)
                return;
            if (result == 1)
                safeThis->setActiveTab(tab);
            else if (result == 2)
                safeThis->reattachTab(tab, true);
            else if (result == 3)
                safeThis->detachTab(tab);
            else if (result == 4)
                safeThis->reattachAllTabs();
        });
}

void BottomDockPanel::setActiveTab(Tab tab)
{
    if (isTabDetached(tab))
    {
        const auto idx = static_cast<std::size_t>(tab);
        if (tab == Tab::Properties)
            properties_->refreshFromModel();
        else if (tab == Tab::Wave)
            waveEditor_->refreshFromModel();
        else if (tab == Tab::Midi)
            pianoRoll_->refreshFromModel();
        else if (tab == Tab::Mixer)
            mixer_->refreshFromModel();
        else if (tab == Tab::Fx)
            fxRack_->refreshFromModel();

        if (floatingWindows_[idx] != nullptr)
        {
            floatingWindows_[idx]->setVisible(true);
            floatingWindows_[idx]->toFront(true);
            if (tab == Tab::Wave)
                waveEditor_->grabKeyboardFocus();
            else if (tab == Tab::Midi)
                pianoRoll_->grabKeyboardFocus();
        }
        return;
    }

    activeTab_ = tab;
    if (!isTabDetached(Tab::Explorer))   explorer_->setVisible(tab == Tab::Explorer);
    if (!isTabDetached(Tab::Properties)) properties_->setVisible(tab == Tab::Properties);
    if (!isTabDetached(Tab::Wave))       waveEditor_->setVisible(tab == Tab::Wave);
    if (!isTabDetached(Tab::Midi))       pianoRoll_->setVisible(tab == Tab::Midi);
    if (!isTabDetached(Tab::Mixer))      mixer_->setVisible(tab == Tab::Mixer);
    if (!isTabDetached(Tab::Fx))         fxRack_->setVisible(tab == Tab::Fx);

    if (tab == Tab::Properties)
        properties_->refreshFromModel();
    else if (tab == Tab::Wave)
    {
        waveEditor_->refreshFromModel();
        waveEditor_->grabKeyboardFocus();
    }
    else if (tab == Tab::Midi)
    {
        pianoRoll_->refreshFromModel();
        pianoRoll_->grabKeyboardFocus();
    }
    else if (tab == Tab::Mixer)
        mixer_->refreshFromModel();
    else if (tab == Tab::Fx)
        fxRack_->refreshFromModel();

    updateTabStyles();
    updateContextLabel();
    resized();
    repaint();
}

void BottomDockPanel::setPattern(PatternId patternId)
{
    patternId_ = patternId;
    selectedTrack_ = 0;
    properties_->setTrack(patternId_, 0);
    waveEditor_->setPattern(patternId_);
    pianoRoll_->setPattern(patternId_);
    mixer_->setPattern(patternId_);
    fxRack_->setPattern(patternId_);
    updateContextLabel();
}

void BottomDockPanel::refreshFromModel()
{
    properties_->refreshFromModel();
    waveEditor_->refreshFromModel();
    pianoRoll_->refreshFromModel();
    mixer_->refreshFromModel();
    fxRack_->refreshFromModel();
    updateContextLabel();
}

void BottomDockPanel::selectTrack(int trackIndex)
{
    std::unordered_set<int> sel;
    if (trackIndex >= 0)
        sel.insert(trackIndex);
    selectTracks(sel, trackIndex);
}

void BottomDockPanel::selectTracks(const std::unordered_set<int>& tracks, int primaryTrack)
{
    selectedTrack_ = primaryTrack;
    if (primaryTrack >= 0)
    {
        properties_->setTrack(patternId_, primaryTrack);
        waveEditor_->setTrack(patternId_, primaryTrack);
        fxRack_->notifyTrackSelected(primaryTrack);
    }
    mixer_->setSelectedTracks(tracks, primaryTrack);
    updateContextLabel();
}

void BottomDockPanel::selectClip(ClipId clipId, int trackIndex)
{
    if (trackIndex >= 0)
    {
        selectedTrack_ = trackIndex;
        properties_->setTrack(patternId_, trackIndex);
        mixer_->setSelectedTrack(trackIndex);
    }
    waveEditor_->setSelectedClip(clipId, trackIndex);
    fxRack_->notifyClipSelected(clipId, trackIndex);
    updateContextLabel();
}

void BottomDockPanel::showTrackProperties(int trackIndex)
{
    selectedTrack_ = trackIndex;
    properties_->setTrack(patternId_, trackIndex);
    mixer_->setSelectedTrack(trackIndex);
    setActiveTab(Tab::Properties);
}

void BottomDockPanel::showWaveEditorForClip(ClipId clipId, int trackIndex)
{
    if (trackIndex >= 0)
    {
        selectedTrack_ = trackIndex;
        properties_->setTrack(patternId_, trackIndex);
        mixer_->setSelectedTrack(trackIndex);
    }
    waveEditor_->setSelectedClip(clipId, trackIndex);
    setActiveTab(Tab::Wave);
}

void BottomDockPanel::showPianoRollForClip(ClipId clipId, int trackIndex)
{
    if (trackIndex >= 0)
    {
        selectedTrack_ = trackIndex;
        properties_->setTrack(patternId_, trackIndex);
        mixer_->setSelectedTrack(trackIndex);
    }
    pianoRoll_->setClip(clipId, trackIndex);
    setActiveTab(Tab::Midi);
}

void BottomDockPanel::showTrackFx(int trackIndex)
{
    selectedTrack_ = trackIndex;
    mixer_->setSelectedTrack(trackIndex);
    fxRack_->showTrackFx(trackIndex);
    setActiveTab(Tab::Fx);
}

void BottomDockPanel::showClipFx(ClipId clipId)
{
    fxRack_->showClipFx(clipId);
    setActiveTab(Tab::Fx);
}

void BottomDockPanel::showMasterFx()
{
    fxRack_->showMasterFx();
    setActiveTab(Tab::Fx);
}

void BottomDockPanel::setMasterMeterLevels(float l, float r, bool clipped)
{
    if (mixer_ != nullptr)
        mixer_->setMasterMeterLevels(l, r, clipped);
}

void BottomDockPanel::updateTabStyles()
{
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto tab = static_cast<Tab>(i);
        if (auto* btn = tabButtonForTab(tab))
        {
            const bool detached = isTabDetached(tab);
            btn->setFloating(detached);
            btn->setActive(!detached && activeTab_ == tab);
        }
    }
    detachButton_.setEnabled(!areAllTabsDetached() && !isTabDetached(activeTab_));
}

void BottomDockPanel::updateContextLabel()
{
    if (activeTab_ == Tab::Explorer)
    {
        contextLabel_.setText("Drag audio files onto tracks", juce::dontSendNotification);
    }
    else if (activeTab_ == Tab::Properties)
    {
        const int trk = properties_->currentTrackIndex();
        if (trk >= 0)
        {
            const std::string name = song_.patternTrackName(patternId_, trk);
            contextLabel_.setText("Track " + juce::String(trk + 1) + (name.empty() ? "" : (" · " + juce::String(name))),
                                  juce::dontSendNotification);
        }
        else
        {
            contextLabel_.setText("No track selected", juce::dontSendNotification);
        }
    }
    else if (activeTab_ == Tab::Wave)
    {
        contextLabel_.setText(waveEditor_->currentSummaryText(), juce::dontSendNotification);
    }
    else if (activeTab_ == Tab::Midi)
    {
        contextLabel_.setText("Double-click grid to add/delete notes | Drag right edge to resize", juce::dontSendNotification);
    }
    else if (activeTab_ == Tab::Mixer)
    {
        const auto* pat = song_.findPattern(patternId_);
        const int n = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
        const int selCount = static_cast<int>(mixer_->selectedTracks().size());
        const juce::String selPrefix = (selCount > 1)
            ? (juce::String(selCount) + " Tracks Selected · ")
            : "";
        contextLabel_.setText(selPrefix + juce::String(n) + (n == 1 ? " Track + Master" : " Tracks + Master"),
                              juce::dontSendNotification);
    }
    else if (activeTab_ == Tab::Fx)
    {
        contextLabel_.setText(fxRack_->currentSummaryText(), juce::dontSendNotification);
    }
}

void BottomDockPanel::paint(juce::Graphics& g)
{
    g.fillAll(Palette::surface);

    // Tab bar background
    g.setColour(Palette::panelBackground);
    g.fillRect(0, 0, getWidth(), kTabBarHeight);

    g.setColour(Palette::gridLine);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(kTabBarHeight - 1, 0.0f, static_cast<float>(getWidth()));
}

void BottomDockPanel::resized()
{
    auto topBar = juce::Rectangle<int>(0, 0, getWidth(), kTabBarHeight);

    constexpr int kTabW = 84;
    explorerTab_->setBounds(topBar.removeFromLeft(kTabW));
    propertiesTab_->setBounds(topBar.removeFromLeft(kTabW));
    waveTab_->setBounds(topBar.removeFromLeft(kTabW));
    midiTab_->setBounds(topBar.removeFromLeft(kTabW));
    mixerTab_->setBounds(topBar.removeFromLeft(kTabW));
    fxTab_->setBounds(topBar.removeFromLeft(kTabW));

    collapseButton_.setBounds(topBar.removeFromRight(28).reduced(3, 3));
    detachButton_.setBounds(topBar.removeFromRight(28).reduced(3, 3));
    topBar.removeFromRight(6);
    contextLabel_.setBounds(topBar.reduced(4, 2));

    auto content = getLocalBounds().withTrimmedTop(kTabBarHeight);
    if (!isTabDetached(Tab::Explorer))   explorer_->setBounds(content);
    if (!isTabDetached(Tab::Properties)) properties_->setBounds(content);
    if (!isTabDetached(Tab::Wave))       waveEditor_->setBounds(content);
    if (!isTabDetached(Tab::Midi))       pianoRoll_->setBounds(content);
    if (!isTabDetached(Tab::Mixer))      mixer_->setBounds(content);
    if (!isTabDetached(Tab::Fx))         fxRack_->setBounds(content);
}

} // namespace trami
