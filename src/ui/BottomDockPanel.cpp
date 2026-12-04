#include "ui/BottomDockPanel.h"

#include "ui/TramiLookAndFeel.h"

#include <algorithm>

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
                        juce::Component* hostedPanel,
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

        host_ = std::make_unique<HostComponent>(title, hostedPanel, [this]() { closeButtonPressed(); });
        setContentNonOwned(host_.get(), false);
    }

    ~FloatingPanelWindow() override
    {
        detachHostedPanel();
    }

    void detachHostedPanel()
    {
        if (host_ != nullptr)
            host_->detachPanel();
        clearContentComponent();
        host_.reset();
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
    class HostComponent final : public juce::Component
    {
    public:
        HostComponent(const juce::String& title, juce::Component* panel, std::function<void()> onDock)
            : panel_(panel)
        {
            titleLabel_.setText(title, juce::dontSendNotification);
            titleLabel_.setFont(Typography::bold(11.0f));
            titleLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            addAndMakeVisible(titleLabel_);

            dockBtn_.setButtonText("Dock Back");
            dockBtn_.setTooltip("Reattach this panel to the Bottom Dock (Cmd+W)");
            dockBtn_.onClick = std::move(onDock);
            addAndMakeVisible(dockBtn_);

            if (panel_ != nullptr)
                addAndMakeVisible(panel_);
        }

        void detachPanel()
        {
            if (panel_ != nullptr)
            {
                removeChildComponent(panel_);
                panel_ = nullptr;
            }
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Palette::background);
            g.setColour(Palette::panelBackground);
            g.fillRect(0, 0, getWidth(), kHeaderH);
            g.setColour(Palette::gridLine);
            g.drawHorizontalLine(kHeaderH - 1, 0.0f, static_cast<float>(getWidth()));
        }

        void resized() override
        {
            auto bar = getLocalBounds().removeFromTop(kHeaderH).reduced(8, 2);
            dockBtn_.setBounds(bar.removeFromRight(76));
            titleLabel_.setBounds(bar);
            if (panel_ != nullptr)
                panel_->setBounds(getLocalBounds().withTrimmedTop(kHeaderH));
        }

    private:
        static constexpr int kHeaderH = 26;
        juce::Component* panel_ = nullptr;
        juce::Label titleLabel_;
        juce::TextButton dockBtn_;
    };

    std::unique_ptr<HostComponent> host_;
    std::function<void()> onClose_;
    std::function<bool(const juce::KeyPress&)> onKeyPressed_;
    std::function<bool(bool)> onKeyStateChanged_;
};

class BottomDockPanel::DockIconButton final : public juce::Button
{
public:
    enum class Kind
    {
        ChevronDown,
        ChevronUp,
        ChevronLeft,
        ChevronRight,
        PopOut
    };

    DockIconButton(Kind kind, const juce::String& tooltip)
        : juce::Button("DockIcon"), kind_(kind)
    {
        setTooltip(tooltip);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setKind(Kind kind)
    {
        if (kind_ != kind)
        {
            kind_ = kind;
            repaint();
        }
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat().reduced(1.0f);
        if (highlighted || down)
        {
            g.setColour(down ? Palette::panelHeader.brighter(0.22f) : Palette::panelHeader.brighter(0.12f));
            g.fillRoundedRectangle(b, 4.0f);
        }

        const auto strokeCol = !isEnabled()
            ? Palette::textDim.withAlpha(0.32f)
            : (highlighted ? Palette::text : Palette::textDim.brighter(0.15f));
        g.setColour(strokeCol);

        const float cx = b.getCentreX();
        const float cy = b.getCentreY();
        const juce::PathStrokeType stroke(1.65f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded);

        if (kind_ == Kind::PopOut)
        {
            const float s = 4.2f;
            juce::Path box;
            box.startNewSubPath(cx - s + 2.5f, cy - s);
            box.lineTo(cx - s, cy - s);
            box.lineTo(cx - s, cy + s);
            box.lineTo(cx + s, cy + s);
            box.lineTo(cx + s, cy + s - 2.5f);
            g.strokePath(box, stroke);

            juce::Path arrow;
            arrow.startNewSubPath(cx - 1.0f, cy + 1.0f);
            arrow.lineTo(cx + s + 0.5f, cy - s - 0.5f);
            arrow.startNewSubPath(cx + 0.6f, cy - s - 0.5f);
            arrow.lineTo(cx + s + 0.5f, cy - s - 0.5f);
            arrow.lineTo(cx + s + 0.5f, cy - 0.6f);
            g.strokePath(arrow, stroke);
            return;
        }

        juce::Path p;
        const float r = 3.6f;
        if (kind_ == Kind::ChevronDown)
        {
            p.startNewSubPath(cx - r, cy - r * 0.45f);
            p.lineTo(cx, cy + r * 0.55f);
            p.lineTo(cx + r, cy - r * 0.45f);
        }
        else if (kind_ == Kind::ChevronUp)
        {
            p.startNewSubPath(cx - r, cy + r * 0.45f);
            p.lineTo(cx, cy - r * 0.55f);
            p.lineTo(cx + r, cy + r * 0.45f);
        }
        else if (kind_ == Kind::ChevronLeft)
        {
            p.startNewSubPath(cx + r * 0.45f, cy - r);
            p.lineTo(cx - r * 0.55f, cy);
            p.lineTo(cx + r * 0.45f, cy + r);
        }
        else if (kind_ == Kind::ChevronRight)
        {
            p.startNewSubPath(cx - r * 0.45f, cy - r);
            p.lineTo(cx + r * 0.55f, cy);
            p.lineTo(cx - r * 0.45f, cy + r);
        }
        g.strokePath(p, stroke);
    }

private:
    Kind kind_;
};

class BottomDockPanel::SideDockZone final : public juce::Component
{
public:
    SideDockZone(BottomDockPanel& owner, DockZone zone)
        : owner_(owner), zone_(zone)
    {
        detachBtn_ = std::make_unique<DockIconButton>(DockIconButton::Kind::PopOut,
                                                      "Detach active panel to floating window");
        detachBtn_->onClick = [this]()
        {
            if (activeTab_.has_value())
                owner_.setTabZone(*activeTab_, DockZone::Floating);
        };
        addAndMakeVisible(detachBtn_.get());

        collapseBtn_ = std::make_unique<DockIconButton>(
            zone_ == DockZone::Left ? DockIconButton::Kind::ChevronLeft : DockIconButton::Kind::ChevronRight,
            zone_ == DockZone::Left ? "Close Left Dock" : "Close Right Dock");
        collapseBtn_->onClick = [this]()
        {
            if (zone_ == DockZone::Left && owner_.onLeftCollapseRequested)
                owner_.onLeftCollapseRequested();
            else if (zone_ == DockZone::Right && owner_.onRightCollapseRequested)
                owner_.onRightCollapseRequested();
        };
        addAndMakeVisible(collapseBtn_.get());
    }

    ~SideDockZone() override
    {
        detachAllPanels();
    }

    void detachAllPanels()
    {
        for (auto tab : tabs_)
        {
            if (auto* p = owner_.panelForTab(tab))
                removeChildComponent(p);
        }
        tabs_.clear();
        tabButtons_.clear();
        activeTab_.reset();
    }

    void addPanel(Tab tab, juce::Component* panel, bool makeActive)
    {
        if (panel == nullptr)
            return;
        if (std::find(tabs_.begin(), tabs_.end(), tab) == tabs_.end())
        {
            tabs_.push_back(tab);
            addChildComponent(panel);
            rebuildTabButtons();
        }
        if (makeActive || !activeTab_.has_value())
            setActiveTab(tab);
        else
            panel->setVisible(activeTab_ == tab);
        resized();
        repaint();
    }

    void removePanel(Tab tab, juce::Component* panel)
    {
        const auto it = std::find(tabs_.begin(), tabs_.end(), tab);
        if (it == tabs_.end())
            return;
        if (panel != nullptr)
            removeChildComponent(panel);
        tabs_.erase(it);
        if (activeTab_ == tab)
        {
            if (!tabs_.empty())
                activeTab_ = tabs_.front();
            else
                activeTab_.reset();
        }
        rebuildTabButtons();
        updatePanelVisibility();
        resized();
        repaint();
    }

    void setActiveTab(Tab tab)
    {
        if (std::find(tabs_.begin(), tabs_.end(), tab) == tabs_.end())
            return;
        activeTab_ = tab;
        owner_.refreshPanelModel(tab);
        updatePanelVisibility();
        for (std::size_t i = 0; i < tabs_.size() && i < tabButtons_.size(); ++i)
            tabButtons_[i]->setActive(tabs_[i] == tab);
        resized();
        repaint();
    }

    std::optional<Tab> activeTab() const noexcept { return activeTab_; }
    bool isEmpty() const noexcept { return tabs_.empty(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::surface);
        g.setColour(Palette::panelBackground);
        g.fillRect(0, 0, getWidth(), kTabBarHeight);
        g.setColour(Palette::gridLine);
        g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
        g.drawHorizontalLine(kTabBarHeight - 1, 0.0f, static_cast<float>(getWidth()));
        if (zone_ == DockZone::Left)
            g.drawVerticalLine(getWidth() - 1, 0.0f, static_cast<float>(getHeight()));
        else
            g.drawVerticalLine(0, 0.0f, static_cast<float>(getHeight()));
    }

    void resized() override
    {
        auto topBar = juce::Rectangle<int>(0, 0, getWidth(), kTabBarHeight);
        collapseBtn_->setBounds(topBar.removeFromRight(24).reduced(2, 3));
        detachBtn_->setBounds(topBar.removeFromRight(24).reduced(2, 3));

        const int count = static_cast<int>(tabButtons_.size());
        if (count > 0)
        {
            const int tabW = std::min(92, std::max(46, topBar.getWidth() / count));
            for (int i = 0; i < count; ++i)
                tabButtons_[static_cast<std::size_t>(i)]->setBounds(topBar.removeFromLeft(tabW));
        }

        auto content = getLocalBounds().withTrimmedTop(kTabBarHeight);
        if (zone_ == DockZone::Left)
            content.removeFromRight(1);
        else
            content.removeFromLeft(1);

        for (auto tab : tabs_)
        {
            if (auto* p = owner_.panelForTab(tab))
                p->setBounds(content);
        }
    }

private:
    void rebuildTabButtons()
    {
        tabButtons_.clear();
        for (auto tab : tabs_)
        {
            auto btn = std::make_unique<DockTabButton>(tabTitle(tab), "Right-click to move dock zone, double-click to float");
            btn->setActive(activeTab_ == tab);
            btn->onClick = [this, tab]() { setActiveTab(tab); };
            btn->onDoubleClick = [this, tab]() { owner_.setTabZone(tab, DockZone::Floating); };
            btn->onRightClick = [this, tab](juce::Point<int> screenPos) { owner_.showTabContextMenu(tab, screenPos); };
            addAndMakeVisible(btn.get());
            tabButtons_.push_back(std::move(btn));
        }
    }

    void updatePanelVisibility()
    {
        for (auto tab : tabs_)
        {
            if (auto* p = owner_.panelForTab(tab))
                p->setVisible(activeTab_ == tab);
        }
    }

    BottomDockPanel& owner_;
    DockZone zone_;
    std::vector<Tab> tabs_;
    std::vector<std::unique_ptr<DockTabButton>> tabButtons_;
    std::optional<Tab> activeTab_;
    std::unique_ptr<DockIconButton> detachBtn_;
    std::unique_ptr<DockIconButton> collapseBtn_;
};

juce::String BottomDockPanel::zoneKey(DockZone zone)
{
    switch (zone)
    {
        case DockZone::Bottom:   return "bottom";
        case DockZone::Left:     return "left";
        case DockZone::Right:    return "right";
        case DockZone::Floating: return "floating";
    }
    return "bottom";
}

BottomDockPanel::DockZone BottomDockPanel::zoneFromKey(const juce::String& key)
{
    const auto k = key.trim().toLowerCase();
    if (k == "left")     return DockZone::Left;
    if (k == "right")    return DockZone::Right;
    if (k == "floating") return DockZone::Floating;
    return DockZone::Bottom;
}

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
        btn->onClick = [this, tab]()
        {
            if (tabZone(tab) == DockZone::Bottom)
            {
                if (collapsed_)
                {
                    setActiveTab(tab);
                    if (onRevealRequested)
                        onRevealRequested();
                }
                else if (activeTab_ == tab)
                {
                    if (onCollapseRequested)
                        onCollapseRequested();
                }
                else
                {
                    setActiveTab(tab);
                }
            }
            else
            {
                setActiveTab(tab);
            }
        };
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

    detachButton_ = std::make_unique<DockIconButton>(DockIconButton::Kind::PopOut,
                                                     "Detach active panel to floating window");
    detachButton_->onClick = [this]()
    {
        if (!isTabDetached(activeTab_))
            detachTab(activeTab_);
    };
    addAndMakeVisible(detachButton_.get());

    collapseButton_ = std::make_unique<DockIconButton>(DockIconButton::Kind::ChevronDown,
                                                       "Close Bottom Dock (B)");
    collapseButton_->onClick = [this]()
    {
        if (collapsed_)
        {
            if (onRevealRequested)
                onRevealRequested();
        }
        else if (onCollapseRequested)
        {
            onCollapseRequested();
        }
    };
    addAndMakeVisible(collapseButton_.get());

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

    leftDock_ = std::make_unique<SideDockZone>(*this, DockZone::Left);
    rightDock_ = std::make_unique<SideDockZone>(*this, DockZone::Right);

    setActiveTab(Tab::Explorer);
}

BottomDockPanel::~BottomDockPanel()
{
    closeAllFloatingWindowsForShutdown();
    if (leftDock_ != nullptr)
        leftDock_->detachAllPanels();
    if (rightDock_ != nullptr)
        rightDock_->detachAllPanels();
}

juce::Component* BottomDockPanel::leftDockComponent() noexcept { return leftDock_.get(); }
juce::Component* BottomDockPanel::rightDockComponent() noexcept { return rightDock_.get(); }

BottomDockPanel::DockZone BottomDockPanel::tabZone(Tab tab) const noexcept
{
    const auto idx = static_cast<std::size_t>(tab);
    return (idx < tabZones_.size()) ? tabZones_[idx] : DockZone::Bottom;
}

bool BottomDockPanel::hasTabsInZone(DockZone zone) const noexcept
{
    for (const auto z : tabZones_)
        if (z == zone)
            return true;
    return false;
}

std::optional<BottomDockPanel::Tab> BottomDockPanel::activeTabInZone(DockZone zone) const noexcept
{
    if (zone == DockZone::Left && leftDock_ != nullptr)
        return leftDock_->activeTab();
    if (zone == DockZone::Right && rightDock_ != nullptr)
        return rightDock_->activeTab();
    if (zone == DockZone::Bottom && hasTabsInZone(DockZone::Bottom))
        return activeTab_;
    return std::nullopt;
}

void BottomDockPanel::refreshPanelModel(Tab tab)
{
    if (tab == Tab::Properties)      properties_->refreshFromModel();
    else if (tab == Tab::Wave)       waveEditor_->refreshFromModel();
    else if (tab == Tab::Midi)       pianoRoll_->refreshFromModel();
    else if (tab == Tab::Mixer)      mixer_->refreshFromModel();
    else if (tab == Tab::Fx)         fxRack_->refreshFromModel();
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
    return tabZone(tab) == DockZone::Floating;
}

bool BottomDockPanel::hasAnyDetachedTabs() const noexcept
{
    return hasTabsInZone(DockZone::Floating);
}

bool BottomDockPanel::areAllTabsDetached() const noexcept
{
    return !hasTabsInZone(DockZone::Bottom);
}

void BottomDockPanel::setTabZone(Tab tab, DockZone zone,
                                 std::optional<juce::Rectangle<int>> customFloatingBounds,
                                 bool makeActive)
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= tabZones_.size())
        return;

    auto* panel = panelForTab(tab);
    if (panel == nullptr)
        return;

    const DockZone prevZone = tabZones_[idx];
    if (prevZone == zone)
    {
        if (zone == DockZone::Floating && floatingWindows_[idx] != nullptr)
        {
            if (customFloatingBounds.has_value() && !customFloatingBounds->isEmpty())
                floatingWindows_[idx]->setBounds(clampBoundsToDisplays(*customFloatingBounds, defaultFloatingSizeForTab(tab)));
            if (makeActive)
            {
                floatingWindows_[idx]->setVisible(true);
                floatingWindows_[idx]->toFront(true);
            }
        }
        else if (makeActive)
        {
            setActiveTab(tab);
        }
        return;
    }

    // 1. Detach from previous zone
    if (prevZone == DockZone::Bottom)
    {
        removeChildComponent(panel);
    }
    else if (prevZone == DockZone::Left && leftDock_ != nullptr)
    {
        leftDock_->removePanel(tab, panel);
    }
    else if (prevZone == DockZone::Right && rightDock_ != nullptr)
    {
        rightDock_->removePanel(tab, panel);
    }
    else if (prevZone == DockZone::Floating && floatingWindows_[idx] != nullptr)
    {
        lastFloatingBounds_[idx] = floatingWindows_[idx]->getBounds();
        floatingWindows_[idx]->detachHostedPanel();
        floatingWindows_[idx].reset();
    }

    if (prevZone != DockZone::Floating)
        lastDockedZones_[idx] = prevZone;

    tabZones_[idx] = zone;
    if (zone != DockZone::Floating)
        lastDockedZones_[idx] = zone;

    // 2. Attach to target zone
    if (zone == DockZone::Bottom)
    {
        addChildComponent(panel);
        if (makeActive || !hasTabsInZone(DockZone::Bottom) || tabZone(activeTab_) != DockZone::Bottom)
        {
            setActiveTab(tab);
            if (makeActive && onRevealRequested)
                onRevealRequested();
        }
        else
        {
            panel->setVisible(activeTab_ == tab);
        }
    }
    else if (zone == DockZone::Left && leftDock_ != nullptr)
    {
        leftDock_->addPanel(tab, panel, makeActive);
        if (makeActive && onLeftRevealRequested)
            onLeftRevealRequested();
    }
    else if (zone == DockZone::Right && rightDock_ != nullptr)
    {
        rightDock_->addPanel(tab, panel, makeActive);
        if (makeActive && onRightRevealRequested)
            onRightRevealRequested();
    }
    else if (zone == DockZone::Floating)
    {
        panel->setVisible(true);
        juce::Component::SafePointer<BottomDockPanel> safeThis(this);
        auto win = std::make_unique<FloatingPanelWindow>(
            "TramiLoop - " + tabTitle(tab),
            panel,
            [safeThis, tab]()
            {
                juce::MessageManager::callAsync([safeThis, tab]()
                {
                    if (safeThis != nullptr)
                    {
                        const auto targetZone = safeThis->lastDockedZones_[static_cast<std::size_t>(tab)];
                        safeThis->setTabZone(tab, targetZone == DockZone::Floating ? DockZone::Bottom : targetZone,
                                             std::nullopt, true);
                    }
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

        juce::Rectangle<int> desiredBounds;
        if (customFloatingBounds.has_value() && !customFloatingBounds->isEmpty())
            desiredBounds = *customFloatingBounds;
        else if (!lastFloatingBounds_[idx].isEmpty())
            desiredBounds = lastFloatingBounds_[idx];

        const auto clamped = clampBoundsToDisplays(desiredBounds, defaultFloatingSizeForTab(tab));
        win->setBounds(clamped);
        win->setVisible(true);
        win->toFront(true);
        floatingWindows_[idx] = std::move(win);
        refreshPanelModel(tab);
    }

    // If the active bottom tab moved out of Bottom, pick the next available Bottom tab
    if (prevZone == DockZone::Bottom && activeTab_ == tab)
    {
        for (int i = 0; i < kTabCount; ++i)
        {
            const auto candidate = static_cast<Tab>(i);
            if (tabZone(candidate) == DockZone::Bottom)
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

    if (!hasTabsInZone(DockZone::Bottom) && onAllTabsDetached)
        onAllTabsDetached();
    if (onDockStateChanged)
        onDockStateChanged();
}

void BottomDockPanel::resetAllTabsToBottom()
{
    for (int i = 0; i < kTabCount; ++i)
        setTabZone(static_cast<Tab>(i), DockZone::Bottom, std::nullopt, false);
    setActiveTab(Tab::Explorer);
    if (onRevealRequested)
        onRevealRequested();
}

void BottomDockPanel::detachTab(Tab tab, std::optional<juce::Rectangle<int>> customBounds)
{
    setTabZone(tab, DockZone::Floating, customBounds, true);
}

void BottomDockPanel::reattachTab(Tab tab, bool makeActive)
{
    const auto idx = static_cast<std::size_t>(tab);
    const DockZone target = (idx < lastDockedZones_.size() && lastDockedZones_[idx] != DockZone::Floating)
                                ? lastDockedZones_[idx]
                                : DockZone::Bottom;
    setTabZone(tab, target, std::nullopt, makeActive);
}

void BottomDockPanel::reattachAllTabs()
{
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto tab = static_cast<Tab>(i);
        if (isTabDetached(tab))
            reattachTab(tab, false);
    }
    if (hasTabsInZone(DockZone::Bottom))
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
            floatingWindows_[i]->detachHostedPanel();
            floatingWindows_[i].reset();
        }
    }
}

void BottomDockPanel::showTabContextMenu(Tab tab, juce::Point<int> screenPos)
{
    juce::PopupMenu menu;
    const auto zone = tabZone(tab);
    const auto title = tabTitle(tab);

    if (zone == DockZone::Floating)
    {
        menu.addItem(1, "Bring " + title + " to Front");
        menu.addSeparator();
    }

    menu.addItem(10, "Dock Bottom", true, zone == DockZone::Bottom);
    menu.addItem(11, "Dock Left", true, zone == DockZone::Left);
    menu.addItem(12, "Dock Right", true, zone == DockZone::Right);
    menu.addItem(13, "Detach to Floating Window", true, zone == DockZone::Floating);

    menu.addSeparator();
    menu.addItem(20, "Reset All Panels to Bottom Dock");

    juce::Component::SafePointer<BottomDockPanel> safeThis(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPos.x, screenPos.y, 1, 1)),
        [safeThis, tab](int result)
        {
            if (safeThis == nullptr)
                return;
            if (result == 1)       safeThis->setActiveTab(tab);
            else if (result == 10) safeThis->setTabZone(tab, DockZone::Bottom, std::nullopt, true);
            else if (result == 11) safeThis->setTabZone(tab, DockZone::Left, std::nullopt, true);
            else if (result == 12) safeThis->setTabZone(tab, DockZone::Right, std::nullopt, true);
            else if (result == 13) safeThis->setTabZone(tab, DockZone::Floating, std::nullopt, true);
            else if (result == 20) safeThis->resetAllTabsToBottom();
        });
}

void BottomDockPanel::setActiveTab(Tab tab)
{
    const auto zone = tabZone(tab);
    if (zone == DockZone::Floating)
    {
        const auto idx = static_cast<std::size_t>(tab);
        refreshPanelModel(tab);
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

    if (zone == DockZone::Left && leftDock_ != nullptr)
    {
        leftDock_->setActiveTab(tab);
        if (tab == Tab::Wave)      waveEditor_->grabKeyboardFocus();
        else if (tab == Tab::Midi) pianoRoll_->grabKeyboardFocus();
        return;
    }

    if (zone == DockZone::Right && rightDock_ != nullptr)
    {
        rightDock_->setActiveTab(tab);
        if (tab == Tab::Wave)      waveEditor_->grabKeyboardFocus();
        else if (tab == Tab::Midi) pianoRoll_->grabKeyboardFocus();
        return;
    }

    activeTab_ = tab;
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto t = static_cast<Tab>(i);
        if (tabZone(t) == DockZone::Bottom)
        {
            if (auto* p = panelForTab(t))
                p->setVisible(!collapsed_ && t == tab);
        }
    }

    refreshPanelModel(tab);
    if (tab == Tab::Wave)      waveEditor_->grabKeyboardFocus();
    else if (tab == Tab::Midi) pianoRoll_->grabKeyboardFocus();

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

void BottomDockPanel::showBusFx(int busIndex)
{
    fxRack_->showBusFx(busIndex);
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

void BottomDockPanel::setCollapsed(bool collapsed)
{
    if (collapsed_ == collapsed)
        return;
    collapsed_ = collapsed;
    if (collapseButton_ != nullptr)
    {
        collapseButton_->setKind(collapsed_ ? DockIconButton::Kind::ChevronUp
                                            : DockIconButton::Kind::ChevronDown);
        collapseButton_->setTooltip(collapsed_ ? "Open Bottom Dock (B)" : "Close Bottom Dock (B)");
    }
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto t = static_cast<Tab>(i);
        if (tabZone(t) == DockZone::Bottom)
        {
            if (auto* p = panelForTab(t))
                p->setVisible(!collapsed_ && t == activeTab_);
        }
    }
    updateTabStyles();
    resized();
    repaint();
}

juce::StringArray BottomDockPanel::tabTitlesInZone(DockZone zone) const
{
    juce::StringArray names;
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto t = static_cast<Tab>(i);
        if (tabZone(t) == zone)
            names.add(tabTitle(t));
    }
    return names;
}

void BottomDockPanel::updateTabStyles()
{
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto tab = static_cast<Tab>(i);
        if (auto* btn = tabButtonForTab(tab))
        {
            const auto zone = tabZone(tab);
            const bool showInBottomBar = (zone == DockZone::Bottom || zone == DockZone::Floating);
            btn->setVisible(showInBottomBar);
            btn->setFloating(zone == DockZone::Floating);
            btn->setActive(!collapsed_ && zone == DockZone::Bottom && activeTab_ == tab);
        }
    }
    detachButton_->setVisible(!collapsed_);
    detachButton_->setEnabled(!collapsed_ && hasTabsInZone(DockZone::Bottom) && tabZone(activeTab_) == DockZone::Bottom);
}

void BottomDockPanel::updateContextLabel()
{
    if (activeTab_ == Tab::Explorer)
    {
        contextLabel_.setText({}, juce::dontSendNotification);
    }
    else if (activeTab_ == Tab::Properties)
    {
        const int trk = properties_->currentTrackIndex();
        if (trk >= 0)
        {
            const std::string name = song_.patternTrackName(patternId_, trk);
            contextLabel_.setText("Track " + juce::String(trk + 1) + (name.empty() ? "" : (" | " + juce::String(name))),
                                  juce::dontSendNotification);
        }
        else
        {
            contextLabel_.setText({}, juce::dontSendNotification);
        }
    }
    else if (activeTab_ == Tab::Wave)
    {
        contextLabel_.setText(waveEditor_->currentSummaryText(), juce::dontSendNotification);
    }
    else if (activeTab_ == Tab::Midi)
    {
        contextLabel_.setText({}, juce::dontSendNotification);
    }
    else if (activeTab_ == Tab::Mixer)
    {
        const auto* pat = song_.findPattern(patternId_);
        const int n = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
        const int selCount = static_cast<int>(mixer_->selectedTracks().size());
        const juce::String selPrefix = (selCount > 1)
            ? (juce::String(selCount) + " Tracks Selected | ")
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
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto tab = static_cast<Tab>(i);
        if (auto* btn = tabButtonForTab(tab))
        {
            const auto zone = tabZone(tab);
            if (zone == DockZone::Bottom || zone == DockZone::Floating)
                btn->setBounds(topBar.removeFromLeft(kTabW));
            else
                btn->setBounds({});
        }
    }

    collapseButton_->setBounds(topBar.removeFromRight(26).reduced(2, 3));
    detachButton_->setBounds(topBar.removeFromRight(26).reduced(2, 3));
    topBar.removeFromRight(6);
    contextLabel_.setBounds(topBar.reduced(4, 2));

    auto content = getLocalBounds().withTrimmedTop(kTabBarHeight);
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto tab = static_cast<Tab>(i);
        if (tabZone(tab) == DockZone::Bottom)
        {
            if (auto* p = panelForTab(tab))
                p->setBounds(content);
        }
    }
}

} // namespace trami
