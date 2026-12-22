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

    void setExternalHighlight(bool h)
    {
        if (externalHighlight_ != h)
        {
            externalHighlight_ = h;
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
    std::function<void(juce::Point<int>)> onDragStart;
    std::function<void(juce::Point<int>)> onDragMove;
    std::function<void(juce::Point<int>)> onDragEnd;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onRightClick)
                onRightClick(localPointToGlobal(e.getPosition()));
            return;
        }
        isDragging_ = false;
        juce::Button::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;

        if (!isDragging_ && e.getDistanceFromDragStart() >= 8)
        {
            isDragging_ = true;
            setState(juce::Button::buttonNormal);
            if (onDragStart)
                onDragStart(e.getScreenPosition());
        }

        if (isDragging_)
        {
            if (onDragMove)
                onDragMove(e.getScreenPosition());
            return;
        }

        juce::Button::mouseDrag(e);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (isDragging_)
        {
            isDragging_ = false;
            setState(juce::Button::buttonNormal);
            if (onDragEnd)
                onDragEnd(e.getScreenPosition());
            return;
        }
        juce::Button::mouseUp(e);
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
        g.setFont(Typography::body(isVisuallyActive));
        const auto labelText = floating_ ? (getButtonText() + " " + juce::String::fromUTF8("\xe2\x86\x97"))
                                         : getButtonText();
        g.drawText(labelText, getLocalBounds(), juce::Justification::centred, false);

        if (externalHighlight_)
        {
            g.setColour(Palette::accent.withAlpha(0.28f));
            g.fillRect(b);
            g.setColour(Palette::accent);
            g.drawRect(b.reduced(1.0f), 2.0f);
        }
    }

private:
    bool active_ = false;
    bool floating_ = false;
    bool externalHighlight_ = false;
    bool isDragging_ = false;
};

class BottomDockPanel::DropPreviewOverlay final : public juce::Component
{
public:
    DropPreviewOverlay()
    {
        setOpaque(false);
        setInterceptsMouseClicks(false, false);
        setAlwaysOnTop(true);
        addToDesktop(juce::ComponentPeer::windowIsTemporary |
                     juce::ComponentPeer::windowIgnoresKeyPresses |
                     juce::ComponentPeer::windowIgnoresMouseClicks);
        setVisible(false);
    }

    ~DropPreviewOverlay() override
    {
        removeFromDesktop();
    }

    void updateTarget(const DragDropTarget& target)
    {
        if (target.kind == DragDropTarget::Kind::None || target.previewScreenBounds.isEmpty())
        {
            setVisible(false);
            return;
        }
        isFloatingPill_ = (target.kind == DragDropTarget::Kind::NewFloating);
        label_ = target.label;
        setBounds(target.previewScreenBounds);
        setVisible(true);
        toFront(false);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced(1.5f);
        if (isFloatingPill_)
        {
            g.setColour(Palette::panelBackground.withAlpha(0.95f));
            g.fillRoundedRectangle(b, 7.0f);
            g.setColour(Palette::accent);
            g.drawRoundedRectangle(b, 7.0f, 1.8f);
            g.setColour(Palette::text);
            g.setFont(Typography::small(true));
            g.drawText(label_, getLocalBounds().reduced(10, 2), juce::Justification::centred, true);
            return;
        }

        g.setColour(Palette::accent.withAlpha(0.18f));
        g.fillRoundedRectangle(b, 6.0f);
        g.setColour(Palette::accent.withAlpha(0.92f));
        g.drawRoundedRectangle(b, 6.0f, 2.5f);

        const auto font = Typography::bold(12.0f);
        const int pillW = std::min(getWidth() - 16,
                                   static_cast<int>(std::ceil(juce::GlyphArrangement::getStringWidth(font, label_))) + 28);
        const int pillH = 30;
        const auto pill = getLocalBounds().withSizeKeepingCentre(std::max(80, pillW), pillH).toFloat();
        g.setColour(Palette::panelBackground.withAlpha(0.94f));
        g.fillRoundedRectangle(pill, 6.0f);
        g.setColour(Palette::accent);
        g.drawRoundedRectangle(pill, 6.0f, 1.5f);
        g.setColour(Palette::text);
        g.setFont(font);
        g.drawText(label_, pill.toNearestInt().reduced(8, 2), juce::Justification::centred, true);
    }

private:
    bool isFloatingPill_ = false;
    juce::String label_;
};

class BottomDockPanel::FloatingPanelWindow final : public juce::DocumentWindow
{
public:
    FloatingPanelWindow(BottomDockPanel& owner,
                        int groupId,
                        std::function<void(int)> onCloseGroup,
                        std::function<bool(const juce::KeyPress&)> onKeyPressed,
                        std::function<bool(bool)> onKeyStateChanged)
        : DocumentWindow("TramiLoop", Palette::background, DocumentWindow::minimiseButton | DocumentWindow::closeButton),
          owner_(owner),
          groupId_(groupId),
          onCloseGroup_(std::move(onCloseGroup)),
          onKeyPressed_(std::move(onKeyPressed)),
          onKeyStateChanged_(std::move(onKeyStateChanged))
    {
        setUsingNativeTitleBar(true);
        setResizable(true, true);
        setResizeLimits(420, 240, 3840, 2160);
        setWantsKeyboardFocus(true);

        host_ = std::make_unique<HostComponent>(owner_, [this]() { closeButtonPressed(); },
                                                [this]() { updateWindowTitle(); });
        setContentNonOwned(host_.get(), false);
    }

    ~FloatingPanelWindow() override
    {
        detachAllPanels();
    }

    int groupId() const noexcept { return groupId_; }

    void addPanel(Tab tab, juce::Component* panel, bool makeActive)
    {
        if (host_ != nullptr)
        {
            host_->addPanel(tab, panel, makeActive);
            updateWindowTitle();
        }
    }

    void removePanel(Tab tab, juce::Component* panel)
    {
        if (host_ != nullptr)
        {
            host_->removePanel(tab, panel);
            updateWindowTitle();
        }
    }

    void setActiveTab(Tab tab)
    {
        if (host_ != nullptr)
        {
            host_->setActiveTab(tab);
            updateWindowTitle();
        }
    }

    void setTabHighlighted(Tab tab, bool on)
    {
        if (host_ != nullptr)
            host_->setTabHighlighted(tab, on);
    }

    bool containsTab(Tab tab) const noexcept
    {
        return host_ != nullptr && host_->containsTab(tab);
    }

    std::optional<Tab> activeTab() const noexcept
    {
        return host_ != nullptr ? host_->activeTab() : std::nullopt;
    }

    const std::vector<Tab>& tabs() const noexcept
    {
        static const std::vector<Tab> kEmpty;
        return host_ != nullptr ? host_->tabs() : kEmpty;
    }

    bool isEmpty() const noexcept
    {
        return host_ == nullptr || host_->isEmpty();
    }

    juce::String summaryLabel() const
    {
        if (host_ == nullptr || host_->tabs().empty())
            return "Floating Window";
        juce::StringArray names;
        for (auto t : host_->tabs())
            names.add(BottomDockPanel::tabTitle(t));
        return names.joinIntoString(" + ");
    }

    void detachAllPanels()
    {
        if (host_ != nullptr)
            host_->detachAllPanels();
        clearContentComponent();
        host_.reset();
    }

    void closeButtonPressed() override
    {
        if (onCloseGroup_)
            onCloseGroup_(groupId_);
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
    void updateWindowTitle()
    {
        if (host_ == nullptr || host_->tabs().empty())
        {
            setName("TramiLoop");
            return;
        }
        const auto& t = host_->tabs();
        if (t.size() == 1)
            setName("TramiLoop - " + BottomDockPanel::tabTitle(t[0]));
        else if (t.size() == 2)
            setName("TramiLoop - " + BottomDockPanel::tabTitle(t[0]) + " + " + BottomDockPanel::tabTitle(t[1]));
        else
        {
            const auto lead = host_->activeTab().value_or(t[0]);
            setName("TramiLoop - " + BottomDockPanel::tabTitle(lead) + " (+" + juce::String(static_cast<int>(t.size()) - 1) + ")");
        }
    }

    class HostComponent final : public juce::Component
    {
    public:
        HostComponent(BottomDockPanel& owner, std::function<void()> onDockAll, std::function<void()> onActiveChanged)
            : owner_(owner), onActiveChanged_(std::move(onActiveChanged))
        {
            dockBtn_.setButtonText("Dock Back");
            dockBtn_.setTooltip("Reattach panel(s) to the Dock (Cmd+W)");
            dockBtn_.onClick = std::move(onDockAll);
            addAndMakeVisible(dockBtn_);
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
            if (onActiveChanged_)
                onActiveChanged_();
            resized();
            repaint();
        }

        bool containsTab(Tab tab) const noexcept
        {
            return std::find(tabs_.begin(), tabs_.end(), tab) != tabs_.end();
        }

        std::optional<Tab> activeTab() const noexcept { return activeTab_; }
        const std::vector<Tab>& tabs() const noexcept { return tabs_; }
        bool isEmpty() const noexcept { return tabs_.empty(); }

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

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Palette::background);
            g.setColour(Palette::panelBackground);
            g.fillRect(0, 0, getWidth(), kTabBarHeight);
            g.setColour(Palette::gridLine);
            g.drawHorizontalLine(kTabBarHeight - 1, 0.0f, static_cast<float>(getWidth()));
        }

        void paintOverChildren(juce::Graphics& g) override
        {
            if (externalHighlight_)
            {
                g.setColour(Palette::accent);
                g.drawRect(getLocalBounds().toFloat().reduced(1.5f), 3.0f);
            }
        }

        void setTabHighlighted(Tab tab, bool on)
        {
            bool matched = false;
            for (std::size_t i = 0; i < tabs_.size() && i < tabButtons_.size(); ++i)
            {
                const bool isHit = on && (tabs_[i] == tab);
                tabButtons_[i]->setExternalHighlight(isHit);
                if (isHit)
                    matched = true;
            }
            if (externalHighlight_ != matched)
            {
                externalHighlight_ = matched;
                repaint();
            }
        }

        void resized() override
        {
            auto topBar = juce::Rectangle<int>(0, 0, getWidth(), kTabBarHeight);
            dockBtn_.setBounds(topBar.removeFromRight(80).reduced(4, 3));

            const int count = static_cast<int>(tabButtons_.size());
            if (count > 0)
            {
                const int tabW = std::min(120, std::max(64, topBar.getWidth() / count));
                for (int i = 0; i < count; ++i)
                    tabButtons_[static_cast<std::size_t>(i)]->setBounds(topBar.removeFromLeft(tabW));
            }

            const auto content = getLocalBounds().withTrimmedTop(kTabBarHeight);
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
                auto btn = std::make_unique<DockTabButton>(
                    tabTitle(tab),
                    "Drag tab to dock, combine, or tear off; double-click to dock back; right-click for menu");
                btn->setActive(activeTab_ == tab);
                btn->onClick = [this, tab]() { setActiveTab(tab); };
                btn->onDoubleClick = [this, tab]()
                {
                    juce::Component::SafePointer<BottomDockPanel> safeOwner(&owner_);
                    juce::MessageManager::callAsync([safeOwner, tab]()
                    {
                        if (safeOwner != nullptr)
                            safeOwner->reattachTab(tab, true);
                    });
                };
                btn->onRightClick = [this, tab](juce::Point<int> screenPos) { owner_.showTabContextMenu(tab, screenPos); };
                btn->onDragStart = [this, tab](juce::Point<int> screenPos) { owner_.beginTabDrag(tab, screenPos); };
                btn->onDragMove = [this](juce::Point<int> screenPos) { owner_.updateTabDrag(screenPos); };
                btn->onDragEnd = [this](juce::Point<int> screenPos) { owner_.finishTabDrag(screenPos); };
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
        std::function<void()> onActiveChanged_;
        std::vector<Tab> tabs_;
        std::vector<std::unique_ptr<DockTabButton>> tabButtons_;
        std::optional<Tab> activeTab_;
        juce::TextButton dockBtn_;
        bool externalHighlight_ = false;
    };

    BottomDockPanel& owner_;
    int groupId_ = 0;
    std::unique_ptr<HostComponent> host_;
    std::function<void(int)> onCloseGroup_;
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

    void paintOverChildren(juce::Graphics& g) override
    {
        if (externalHighlight_)
        {
            g.setColour(Palette::accent);
            g.drawRect(getLocalBounds().toFloat().reduced(1.5f), 3.0f);
        }
    }

    void setTabHighlighted(Tab tab, bool on)
    {
        bool matched = false;
        for (std::size_t i = 0; i < tabs_.size() && i < tabButtons_.size(); ++i)
        {
            const bool isHit = on && (tabs_[i] == tab);
            tabButtons_[i]->setExternalHighlight(isHit);
            if (isHit)
                matched = true;
        }
        if (externalHighlight_ != matched)
        {
            externalHighlight_ = matched;
            repaint();
        }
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
            auto btn = std::make_unique<DockTabButton>(
                tabTitle(tab),
                "Drag tab to dock, detach, or combine; right-click for menu; double-click to float");
            btn->setActive(activeTab_ == tab);
            btn->onClick = [this, tab]() { setActiveTab(tab); };
            btn->onDoubleClick = [this, tab]()
            {
                juce::Component::SafePointer<BottomDockPanel> safeOwner(&owner_);
                juce::MessageManager::callAsync([safeOwner, tab]()
                {
                    if (safeOwner != nullptr)
                        safeOwner->setTabZone(tab, DockZone::Floating);
                });
            };
            btn->onRightClick = [this, tab](juce::Point<int> screenPos) { owner_.showTabContextMenu(tab, screenPos); };
            btn->onDragStart = [this, tab](juce::Point<int> screenPos) { owner_.beginTabDrag(tab, screenPos); };
            btn->onDragMove = [this](juce::Point<int> screenPos) { owner_.updateTabDrag(screenPos); };
            btn->onDragEnd = [this](juce::Point<int> screenPos) { owner_.finishTabDrag(screenPos); };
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
    bool externalHighlight_ = false;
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
                else if (activeTab_ != tab)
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
        btn->onDragStart = [this, tab](juce::Point<int> screenPos) { beginTabDrag(tab, screenPos); };
        btn->onDragMove = [this](juce::Point<int> screenPos) { updateTabDrag(screenPos); };
        btn->onDragEnd = [this](juce::Point<int> screenPos) { finishTabDrag(screenPos); };
        addAndMakeVisible(btn);
    };

    explorerTab_ = std::make_unique<DockTabButton>("Explorer", "Browse and audition audio files (drag tab to dock/detach/combine)");
    wireTab(explorerTab_.get(), Tab::Explorer);

    propertiesTab_ = std::make_unique<DockTabButton>("Properties", "Edit selected track general settings & metadata (drag tab to dock/detach/combine)");
    wireTab(propertiesTab_.get(), Tab::Properties);

    waveTab_ = std::make_unique<DockTabButton>("Wave", "Edit waveform (trim, volume, fades) & stretch transient markers (drag tab to dock/detach/combine)");
    wireTab(waveTab_.get(), Tab::Wave);

    midiTab_ = std::make_unique<DockTabButton>("MIDI", "Piano Roll editor for MIDI clips & note velocities (drag tab to dock/detach/combine)");
    wireTab(midiTab_.get(), Tab::Midi);

    mixerTab_ = std::make_unique<DockTabButton>("Mixer", "Side-by-side track channel strips & Master mixer (drag tab to dock/detach/combine)");
    wireTab(mixerTab_.get(), Tab::Mixer);

    fxTab_ = std::make_unique<DockTabButton>("FX", "Track, Single Clip, and Master Bus VST3/AU FX chains (drag tab to dock/detach/combine)");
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
    explorer_->setOnOpenInWaveEditor([this](const juce::File& file, std::shared_ptr<const AudioData> audio)
    {
        showWaveEditorForExplorerFile(file, std::move(audio));
    });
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
    dropPreviewOverlay_.reset();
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

BottomDockPanel::FloatingPanelWindow* BottomDockPanel::findFloatingWindowByGroup(int groupId) const noexcept
{
    if (groupId <= 0)
        return nullptr;
    for (const auto& win : floatingWindows_)
    {
        if (win != nullptr && win->groupId() == groupId)
            return win.get();
    }
    return nullptr;
}

BottomDockPanel::FloatingPanelWindow* BottomDockPanel::findFloatingWindowForTab(Tab tab) const noexcept
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= floatingGroupIds_.size())
        return nullptr;
    return findFloatingWindowByGroup(floatingGroupIds_[idx]);
}

void BottomDockPanel::removeEmptyFloatingWindows()
{
    floatingWindows_.erase(
        std::remove_if(floatingWindows_.begin(), floatingWindows_.end(),
                       [](const std::unique_ptr<FloatingPanelWindow>& win)
                       { return win == nullptr || win->isEmpty(); }),
        floatingWindows_.end());
}

void BottomDockPanel::removeTabFromCurrentZone(Tab tab, bool recordLastDockedZone)
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= tabZones_.size())
        return;

    auto* panel = panelForTab(tab);
    const DockZone prevZone = tabZones_[idx];

    if (prevZone == DockZone::Bottom)
    {
        if (panel != nullptr)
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
    else if (prevZone == DockZone::Floating)
    {
        if (auto* win = findFloatingWindowForTab(tab))
        {
            lastFloatingBounds_[idx] = win->getBounds();
            win->removePanel(tab, panel);
        }
        floatingGroupIds_[idx] = 0;
        removeEmptyFloatingWindows();
    }

    if (recordLastDockedZone && prevZone != DockZone::Floating)
        lastDockedZones_[idx] = prevZone;
}

void BottomDockPanel::attachTabToFloatingGroup(Tab tab, int groupId,
                                               std::optional<juce::Rectangle<int>> customBounds,
                                               bool makeActive)
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= tabZones_.size())
        return;

    auto* panel = panelForTab(tab);
    if (panel == nullptr)
        return;

    const DockZone prevZone = tabZones_[idx];
    const int prevGroupId = floatingGroupIds_[idx];

    // If already in the requested floating group, just update bounds/active state
    if (prevZone == DockZone::Floating && groupId > 0 && prevGroupId == groupId)
    {
        if (auto* win = findFloatingWindowByGroup(groupId))
        {
            if (customBounds.has_value() && !customBounds->isEmpty())
                win->setBounds(clampBoundsToDisplays(*customBounds, defaultFloatingSizeForTab(tab)));
            if (makeActive)
            {
                win->setActiveTab(tab);
                win->setVisible(true);
                win->toFront(true);
            }
        }
        return;
    }

    // 1. Detach from previous zone
    removeTabFromCurrentZone(tab, true);

    tabZones_[idx] = DockZone::Floating;

    // 2. Attach to existing floating window or create a new one
    FloatingPanelWindow* targetWin = findFloatingWindowByGroup(groupId);
    if (targetWin != nullptr)
    {
        floatingGroupIds_[idx] = targetWin->groupId();
        panel->setVisible(true);
        targetWin->addPanel(tab, panel, makeActive);
        if (makeActive)
        {
            targetWin->setVisible(true);
            targetWin->toFront(true);
        }
        refreshPanelModel(tab);
    }
    else
    {
        const int assignedGroupId = (groupId > 0) ? groupId : nextFloatingGroupId_++;
        if (assignedGroupId >= nextFloatingGroupId_)
            nextFloatingGroupId_ = assignedGroupId + 1;

        floatingGroupIds_[idx] = assignedGroupId;
        panel->setVisible(true);

        juce::Component::SafePointer<BottomDockPanel> safeThis(this);
        auto win = std::make_unique<FloatingPanelWindow>(
            *this,
            assignedGroupId,
            [safeThis](int closedGroupId)
            {
                juce::MessageManager::callAsync([safeThis, closedGroupId]()
                {
                    if (safeThis == nullptr)
                        return;
                    auto* w = safeThis->findFloatingWindowByGroup(closedGroupId);
                    if (w == nullptr)
                        return;
                    const auto tabsCopy = w->tabs();
                    const auto prevActive = w->activeTab();
                    for (auto t : tabsCopy)
                    {
                        const auto targetZone = safeThis->lastDockedZones_[static_cast<std::size_t>(t)];
                        safeThis->setTabZone(t, targetZone == DockZone::Floating ? DockZone::Bottom : targetZone,
                                             std::nullopt, false);
                    }
                    if (prevActive.has_value())
                    {
                        safeThis->setActiveTab(*prevActive);
                        if (safeThis->tabZone(*prevActive) == DockZone::Bottom && safeThis->onRevealRequested)
                            safeThis->onRevealRequested();
                        else if (safeThis->tabZone(*prevActive) == DockZone::Left && safeThis->onLeftRevealRequested)
                            safeThis->onLeftRevealRequested();
                        else if (safeThis->tabZone(*prevActive) == DockZone::Right && safeThis->onRightRevealRequested)
                            safeThis->onRightRevealRequested();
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

        win->addPanel(tab, panel, true);

        juce::Rectangle<int> desiredBounds;
        if (customBounds.has_value() && !customBounds->isEmpty())
            desiredBounds = *customBounds;
        else if (!lastFloatingBounds_[idx].isEmpty())
            desiredBounds = lastFloatingBounds_[idx];

        const auto clamped = clampBoundsToDisplays(desiredBounds, defaultFloatingSizeForTab(tab));
        win->setBounds(clamped);
        win->setVisible(true);
        if (makeActive)
            win->toFront(true);
        floatingWindows_.push_back(std::move(win));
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

    if (zone == DockZone::Floating)
    {
        const int existingGroup = (tabZones_[idx] == DockZone::Floating) ? floatingGroupIds_[idx] : 0;
        attachTabToFloatingGroup(tab, existingGroup, customFloatingBounds, makeActive);
        return;
    }

    const DockZone prevZone = tabZones_[idx];
    if (prevZone == zone)
    {
        if (makeActive)
            setActiveTab(tab);
        return;
    }

    // 1. Detach from previous zone
    removeTabFromCurrentZone(tab, true);

    tabZones_[idx] = zone;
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

void BottomDockPanel::detachTabToNewWindow(Tab tab, std::optional<juce::Rectangle<int>> customBounds)
{
    attachTabToFloatingGroup(tab, 0, customBounds, true);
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

int BottomDockPanel::floatingGroupForTab(Tab tab) const noexcept
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= floatingGroupIds_.size() || tabZones_[idx] != DockZone::Floating)
        return 0;
    return floatingGroupIds_[idx];
}

bool BottomDockPanel::isFloatingTabActive(Tab tab) const noexcept
{
    if (auto* win = findFloatingWindowForTab(tab))
        return win->activeTab() == tab;
    return false;
}

juce::Rectangle<int> BottomDockPanel::floatingBoundsForTab(Tab tab) const
{
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= lastFloatingBounds_.size())
        return {};
    if (auto* win = findFloatingWindowForTab(tab))
        return win->getBounds();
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
    for (auto& win : floatingWindows_)
    {
        if (win != nullptr)
        {
            const auto bounds = win->getBounds();
            for (auto t : win->tabs())
                lastFloatingBounds_[static_cast<std::size_t>(t)] = bounds;
            win->detachAllPanels();
        }
    }
    floatingWindows_.clear();
    floatingGroupIds_.fill(0);
}

void BottomDockPanel::beginTabDrag(Tab tab, juce::Point<int> screenPos)
{
    draggingTab_ = tab;
    if (dropPreviewOverlay_ == nullptr)
        dropPreviewOverlay_ = std::make_unique<DropPreviewOverlay>();
    updateTabDrag(screenPos);
}

void BottomDockPanel::updateTabDrag(juce::Point<int> screenPos)
{
    if (!draggingTab_.has_value())
        return;
    const auto target = resolveDropTarget(*draggingTab_, screenPos);
    if (dropPreviewOverlay_ != nullptr)
        dropPreviewOverlay_->updateTarget(target);
}

void BottomDockPanel::finishTabDrag(juce::Point<int> screenPos)
{
    if (!draggingTab_.has_value())
        return;

    const Tab draggedTab = *draggingTab_;
    draggingTab_.reset();

    const auto target = resolveDropTarget(draggedTab, screenPos);
    if (dropPreviewOverlay_ != nullptr)
        dropPreviewOverlay_->setVisible(false);

    if (target.kind == DragDropTarget::Kind::None)
        return;

    juce::Component::SafePointer<BottomDockPanel> safeThis(this);
    juce::MessageManager::callAsync([safeThis, draggedTab, target, screenPos]()
    {
        if (safeThis == nullptr)
            return;

        switch (target.kind)
        {
            case DragDropTarget::Kind::DockBottom:
                safeThis->setTabZone(draggedTab, DockZone::Bottom, std::nullopt, true);
                break;
            case DragDropTarget::Kind::DockLeft:
                safeThis->setTabZone(draggedTab, DockZone::Left, std::nullopt, true);
                break;
            case DragDropTarget::Kind::DockRight:
                safeThis->setTabZone(draggedTab, DockZone::Right, std::nullopt, true);
                break;
            case DragDropTarget::Kind::MergeFloating:
                safeThis->attachTabToFloatingGroup(draggedTab, target.targetFloatingGroupId, std::nullopt, true);
                break;
            case DragDropTarget::Kind::NewFloating:
            {
                const auto defSize = safeThis->defaultFloatingSizeForTab(draggedTab);
                const auto prevBounds = safeThis->floatingBoundsForTab(draggedTab);
                const int w = !prevBounds.isEmpty() ? prevBounds.getWidth() : defSize.x;
                const int h = !prevBounds.isEmpty() ? prevBounds.getHeight() : defSize.y;
                const juce::Rectangle<int> dropBounds(screenPos.x - w / 2, screenPos.y - 20, w, h);

                auto* currentWin = safeThis->findFloatingWindowForTab(draggedTab);
                if (currentWin != nullptr && currentWin->tabs().size() == 1)
                {
                    currentWin->setBounds(clampBoundsToDisplays(dropBounds, defSize));
                    currentWin->toFront(true);
                    if (safeThis->onDockStateChanged)
                        safeThis->onDockStateChanged();
                }
                else
                {
                    safeThis->detachTabToNewWindow(draggedTab, dropBounds);
                }
                break;
            }
            case DragDropTarget::Kind::None:
                break;
        }
    });
}

BottomDockPanel::DragDropTarget BottomDockPanel::resolveDropTarget(Tab draggedTab, juce::Point<int> screenPos) const
{
    DragDropTarget result;
    const auto title = tabTitle(draggedTab);

    // 1. Check existing floating windows (combine into tabs!)
    for (auto it = floatingWindows_.rbegin(); it != floatingWindows_.rend(); ++it)
    {
        const auto* win = it->get();
        if (win == nullptr || !win->isVisible())
            continue;
        const auto winBounds = win->getScreenBounds();
        if (winBounds.contains(screenPos))
        {
            if (win->containsTab(draggedTab))
            {
                // Dropping back onto the same floating window cancels cleanly
                result.kind = DragDropTarget::Kind::None;
                return result;
            }
            result.kind = DragDropTarget::Kind::MergeFloating;
            result.targetFloatingGroupId = win->groupId();
            result.previewScreenBounds = winBounds;
            result.label = "+ Combine \"" + title + "\" as Tab";
            return result;
        }
    }

    // 2. Check main window dock zones (Left, Right, Bottom)
    const juce::Component* areaComp = (getParentComponent() != nullptr) ? getParentComponent() : getTopLevelComponent();
    if (areaComp != nullptr && areaComp->isShowing())
    {
        const auto mainBounds = areaComp->getScreenBounds();
        if (mainBounds.contains(screenPos))
        {
            const int leftZoneW = std::max(170, mainBounds.getWidth() * 20 / 100);
            const int rightZoneW = std::max(170, mainBounds.getWidth() * 20 / 100);
            const int bottomZoneH = std::max(160, mainBounds.getHeight() * 28 / 100);

            const bool overLeftDock = (leftDock_ != nullptr && leftDock_->isShowing() &&
                                       leftDock_->getScreenBounds().contains(screenPos));
            const bool overRightDock = (rightDock_ != nullptr && rightDock_->isShowing() &&
                                        rightDock_->getScreenBounds().contains(screenPos));
            const bool overBottomDock = (isShowing() && getScreenBounds().contains(screenPos));

            if (overLeftDock || screenPos.x <= mainBounds.getX() + leftZoneW)
            {
                if (tabZone(draggedTab) == DockZone::Left)
                    return result;
                result.kind = DragDropTarget::Kind::DockLeft;
                result.previewScreenBounds = mainBounds.withWidth(std::min(280, leftZoneW));
                result.label = "Dock \"" + title + "\" Left";
                return result;
            }
            if (overRightDock || screenPos.x >= mainBounds.getRight() - rightZoneW)
            {
                if (tabZone(draggedTab) == DockZone::Right)
                    return result;
                result.kind = DragDropTarget::Kind::DockRight;
                result.previewScreenBounds = mainBounds.withLeft(mainBounds.getRight() - std::min(280, rightZoneW));
                result.label = "Dock \"" + title + "\" Right";
                return result;
            }
            if (overBottomDock || screenPos.y >= mainBounds.getBottom() - bottomZoneH)
            {
                if (tabZone(draggedTab) == DockZone::Bottom)
                    return result;
                result.kind = DragDropTarget::Kind::DockBottom;
                result.previewScreenBounds = mainBounds.withTop(mainBounds.getBottom() - std::min(240, bottomZoneH));
                result.label = "Dock \"" + title + "\" Bottom";
                return result;
            }
        }
    }

    // 3. Anywhere else -> Detach / Tear Off into a Floating Window
    result.kind = DragDropTarget::Kind::NewFloating;
    if (auto* win = findFloatingWindowForTab(draggedTab))
    {
        if (win->tabs().size() > 1)
            result.label = "Tear Off \"" + title + "\" to New Window";
        else
            result.label = "Move \"" + title + "\" Window";
    }
    else
    {
        result.label = "Detach \"" + title + "\" to Floating Window";
    }
    result.previewScreenBounds = juce::Rectangle<int>(screenPos.x - 140, screenPos.y - 44, 280, 34);
    return result;
}

void BottomDockPanel::showTabContextMenu(Tab tab, juce::Point<int> screenPos)
{
    juce::PopupMenu menu;
    const auto zone = tabZone(tab);
    const auto title = tabTitle(tab);
    auto* curFloatingWin = findFloatingWindowForTab(tab);

    if (zone == DockZone::Floating)
    {
        menu.addItem(1, "Bring " + title + " to Front");
        if (curFloatingWin != nullptr && curFloatingWin->tabs().size() > 1)
            menu.addItem(2, "Pop Out \"" + title + "\" to Separate Window");
        menu.addSeparator();
    }

    menu.addItem(10, "Dock Bottom", true, zone == DockZone::Bottom);
    menu.addItem(11, "Dock Left", true, zone == DockZone::Left);
    menu.addItem(12, "Dock Right", true, zone == DockZone::Right);
    menu.addItem(13, "Detach to Floating Window", true, zone == DockZone::Floating && (curFloatingWin == nullptr || curFloatingWin->tabs().size() == 1));

    // Combine with any other open floating window
    std::vector<int> mergeGroupIds;
    for (const auto& win : floatingWindows_)
    {
        if (win != nullptr && !win->isEmpty() && !win->containsTab(tab))
            mergeGroupIds.push_back(win->groupId());
    }
    if (!mergeGroupIds.empty())
    {
        menu.addSeparator();
        constexpr int kMergeBase = 100;
        for (std::size_t i = 0; i < mergeGroupIds.size(); ++i)
        {
            if (auto* w = findFloatingWindowByGroup(mergeGroupIds[i]))
                menu.addItem(kMergeBase + static_cast<int>(i), "Combine with Floating: " + w->summaryLabel());
        }
    }

    menu.addSeparator();
    menu.addItem(20, "Reset All Panels to Bottom Dock");

    juce::Component::SafePointer<BottomDockPanel> safeThis(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPos.x, screenPos.y, 1, 1)),
        [safeThis, tab, mergeGroupIds](int result)
        {
            if (safeThis == nullptr)
                return;
            if (result == 1)       safeThis->setActiveTab(tab);
            else if (result == 2)  safeThis->detachTabToNewWindow(tab);
            else if (result == 10) safeThis->setTabZone(tab, DockZone::Bottom, std::nullopt, true);
            else if (result == 11) safeThis->setTabZone(tab, DockZone::Left, std::nullopt, true);
            else if (result == 12) safeThis->setTabZone(tab, DockZone::Right, std::nullopt, true);
            else if (result == 13) safeThis->detachTabToNewWindow(tab);
            else if (result == 20) safeThis->resetAllTabsToBottom();
            else if (result >= 100)
            {
                const auto idx = static_cast<std::size_t>(result - 100);
                if (idx < mergeGroupIds.size())
                    safeThis->attachTabToFloatingGroup(tab, mergeGroupIds[idx], std::nullopt, true);
            }
        });
}

void BottomDockPanel::setActiveTab(Tab tab)
{
    const auto zone = tabZone(tab);
    if (zone == DockZone::Floating)
    {
        refreshPanelModel(tab);
        if (auto* win = findFloatingWindowForTab(tab))
        {
            win->setActiveTab(tab);
            win->setVisible(true);
            win->toFront(true);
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

        if (const auto* pat = song_.findPattern(patternId_);
            pat != nullptr && primaryTrack < static_cast<int>(pat->tracks.size()) &&
            pat->tracks[static_cast<std::size_t>(primaryTrack)].isMidi())
        {
            pianoRoll_->setTrack(patternId_, primaryTrack);
        }
    }
    mixer_->setSelectedTracks(tracks, primaryTrack);
    updateContextLabel();
}

void BottomDockPanel::selectClip(ClipId clipId, int trackIndex)
{
    std::unordered_set<ClipId> sel;
    if (clipId.isValid())
        sel.insert(clipId);
    selectClips(sel, clipId, trackIndex);
}

void BottomDockPanel::selectClips(const std::unordered_set<ClipId>& clips, ClipId primaryClip, int trackIndex)
{
    if (trackIndex >= 0)
    {
        selectedTrack_ = trackIndex;
        properties_->setTrack(patternId_, trackIndex);
        mixer_->setSelectedTrack(trackIndex);
    }
    if (primaryClip.isValid())
    {
        waveEditor_->setSelectedClip(primaryClip, trackIndex);
        fxRack_->notifyClipSelected(primaryClip, trackIndex);
    }
    pianoRoll_->setSelectedClips(clips, primaryClip, trackIndex);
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

void BottomDockPanel::showWaveEditorForExplorerFile(const juce::File& file, std::shared_ptr<const AudioData> audio)
{
    if (!file.existsAsFile())
        return;
    waveEditor_->setExplorerFile(file, std::move(audio));
    setActiveTab(Tab::Wave);
    if (contextLabel_.isVisible())
        contextLabel_.setText(waveEditor_->currentSummaryText(), juce::dontSendNotification);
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

    // Reserve right-side Collapse & Detach buttons first so tabs never overlap them at narrow widths
    collapseButton_->setBounds(topBar.removeFromRight(26).reduced(2, 3));
    detachButton_->setBounds(topBar.removeFromRight(26).reduced(2, 3));

    int visibleTabs = 0;
    for (int i = 0; i < kTabCount; ++i)
    {
        const auto zone = tabZone(static_cast<Tab>(i));
        if (zone == DockZone::Bottom || zone == DockZone::Floating)
            ++visibleTabs;
    }
    const int tabW = (visibleTabs > 0) ? std::min(84, std::max(44, topBar.getWidth() / visibleTabs)) : 84;

    for (int i = 0; i < kTabCount; ++i)
    {
        const auto tab = static_cast<Tab>(i);
        if (auto* btn = tabButtonForTab(tab))
        {
            const auto zone = tabZone(tab);
            if (zone == DockZone::Bottom || zone == DockZone::Floating)
                btn->setBounds(topBar.removeFromLeft(tabW));
            else
                btn->setBounds({});
        }
    }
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

void BottomDockPanel::setTabHighlighted(Tab tab, bool highlighted)
{
    if (auto* btn = tabButtonForTab(tab))
        btn->setExternalHighlight(highlighted);
    if (leftDock_ != nullptr)
        leftDock_->setTabHighlighted(tab, highlighted);
    if (rightDock_ != nullptr)
        rightDock_->setTabHighlighted(tab, highlighted);
    for (auto& win : floatingWindows_)
    {
        if (win != nullptr)
            win->setTabHighlighted(tab, highlighted);
    }
}

void BottomDockPanel::revealTab(Tab tab)
{
    const auto zone = tabZone(tab);
    if (zone == DockZone::Bottom)
    {
        if (collapsed_ && onRevealRequested)
            onRevealRequested();
        setActiveTab(tab);
    }
    else if (zone == DockZone::Left)
    {
        if (leftDock_ != nullptr)
            leftDock_->setActiveTab(tab);
        if (onLeftRevealRequested)
            onLeftRevealRequested();
    }
    else if (zone == DockZone::Right)
    {
        if (rightDock_ != nullptr)
            rightDock_->setActiveTab(tab);
        if (onRightRevealRequested)
            onRightRevealRequested();
    }
    else if (zone == DockZone::Floating)
    {
        if (auto* win = findFloatingWindowForTab(tab))
        {
            win->setActiveTab(tab);
            win->toFront(true);
        }
    }
}

} // namespace trami
