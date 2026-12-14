#include "ui/MainContainer.h"
#include "BinaryData.h"
#include "io/AcidProjectReader.h"
#include "model/Version.h"
#include "ui/TramiLookAndFeel.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <set>

namespace trami
{

class MainContainer::UpdateBanner final : public juce::Component
{
public:
    UpdateBanner()
    {
        messageLabel_.setFont(Typography::bold(12.0f));
        messageLabel_.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(messageLabel_);

        downloadBtn_.setButtonText("Download");
        downloadBtn_.setTooltip("Open the TramiLoop download page in your browser");
        downloadBtn_.onClick = [this]()
        {
            if (releaseUrl_.isNotEmpty())
                juce::URL(releaseUrl_).launchInDefaultBrowser();
        };
        addAndMakeVisible(downloadBtn_);

        skipBtn_.setButtonText("Skip Version");
        skipBtn_.setTooltip("Don't notify again for this version");
        skipBtn_.onClick = [this]()
        {
            if (onSkip)
                onSkip(latestTag_);
        };
        addAndMakeVisible(skipBtn_);

        dismissBtn_.setButtonText("x");
        dismissBtn_.setTooltip("Dismiss notification");
        dismissBtn_.onClick = [this]()
        {
            if (onDismiss)
                onDismiss();
        };
        addAndMakeVisible(dismissBtn_);

        setVisible(false);
    }

    void showRelease(const juce::String& latestTag, const juce::String& currentVersion, const juce::String& releaseUrl)
    {
        latestTag_ = latestTag;
        releaseUrl_ = releaseUrl;
        const juce::String curTag = juce::String(normalizeVersionTag(currentVersion.toStdString()));
        messageLabel_.setText("New version available: TramiLoop " + latestTag + " (current: " + curTag + ")",
                              juce::dontSendNotification);
        setVisible(true);
        repaint();
    }

    std::function<void(const juce::String&)> onSkip;
    std::function<void()> onDismiss;

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds();
        g.setColour(Palette::accent.interpolatedWith(Palette::surface, 0.72f));
        g.fillRect(r);
        g.setColour(Palette::accent.withAlpha(0.55f));
        g.drawHorizontalLine(r.getBottom() - 1, 0.0f, static_cast<float>(r.getWidth()));

        // Subtle accent pill bar on the left edge
        g.setColour(Palette::accent);
        g.fillRect(0, 0, 3, r.getHeight());
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10, 4);
        messageLabel_.setColour(juce::Label::textColourId, Palette::ink());
        dismissBtn_.setBounds(area.removeFromRight(24));
        area.removeFromRight(6);
        skipBtn_.setBounds(area.removeFromRight(88));
        area.removeFromRight(6);
        downloadBtn_.setBounds(area.removeFromRight(84));
        area.removeFromRight(10);
        messageLabel_.setBounds(area);
    }

private:
    juce::Label messageLabel_;
    juce::TextButton downloadBtn_;
    juce::TextButton skipBtn_;
    juce::TextButton dismissBtn_;
    juce::String latestTag_;
    juce::String releaseUrl_;
};

MainContainer::MainContainer(Song& song, AudioEngine& engine, StretchCache& stretchCache)
    : song_(song), engine_(engine), stretchCache_(stretchCache)
{
    setWantsKeyboardFocus(true);

#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu(this);
#else
    menuBar_ = std::make_unique<juce::MenuBarComponent>(this);
    addAndMakeVisible(menuBar_.get());
#endif

    // Multitrack Song View (the single primary timeline view)
    patternView_ = std::make_unique<PatternView>(song_, engine_, stretchCache_);
    patternView_->setOnPushUndo([this]() { pushUndoState(); });
    patternView_->setOnOpenProject([this]() { openProjectDialog(); });
    patternView_->setOnOpenRecentMenu([this](juce::Rectangle<int> screenBounds) { showRecentProjectsPopup(screenBounds); });
    patternView_->setOnSaveProject([this]() { saveProjectDialog(false, {}, true); });
    patternView_->setOnSaveProjectAs([this]() { saveProjectDialog(true); });
    patternView_->setOnSongRenamed([this](const juce::String& newName)
    {
        currentProjectName_ = newName;
        markDirty(true);
    });
    patternView_->setOnOpenAudioSettings([this]() { showSettingsDialog(); });
    patternView_->setOnToggleVirtualKeyboard([this]() { toggleVirtualMidiKeyboard(); });
    patternView_->setOnDockStateChanged([this]() { menuItemsChanged(); });
    if (auto* dock = patternView_->dockPanel())
    {
        dock->onForwardedKeyPressed = [this](const juce::KeyPress& k) { return keyPressed(k); };
        dock->onForwardedKeyStateChanged = [this](bool isKeyDown) { return keyStateChanged(isKeyDown); };
    }
    addAndMakeVisible(patternView_.get());

    layoutManager_.load();
    loadRecentProjects();

    // Bottom Transport Bar
    transportBar_ = std::make_unique<TransportBar>(
        song_, engine_,
        [this]() {
            if (patternView_ != nullptr)
            {
                patternView_->republish();
                patternView_->repaintGrid();
            }
        },
        [this]() {
            if (patternView_ != nullptr)
                patternView_->toggleRecording();
        });

    patternView_->setOnLoopRegionChanged([this](int start, int end) {
        if (transportBar_ != nullptr)
            transportBar_->setLoopRange(start, end, false);
    });

    transportBar_->setOnLoopRangeChanged([this](int start, int end) {
        if (patternView_ != nullptr)
            patternView_->setLoopRegion(start, end);
    });

    patternView_->setOnShowToast([this](const juce::String& msg) { showToast(msg); });
    transportBar_->setOnShowToast([this](const juce::String& msg) { showToast(msg); });

    transportBar_->setOnSwingChanged([this](double /*newSwing*/) {
        if (patternView_ != nullptr)
        {
            patternView_->publishSnapshotQuick();
            patternView_->repaintGrid();
        }
    });

    transportBar_->setOnTimeSignatureChanged([this]() {
        if (patternView_ != nullptr)
            patternView_->onTimeSignatureChanged();
    });
    transportBar_->setOnOpenMidiSettings([this]() { showMidiSettingsDialog(); });
    transportBar_->setOnRemoteBindingsEdited([this]() { saveMidiRemotePreferences(); });

    engine_.onRemoteAction = [this](const MidiRemoteEvent& ev) {
        handleMidiRemoteEvent(ev);
    };
    engine_.onRemoteMappingChanged = [this]() {
        saveMidiRemotePreferences();
    };
    engine_.onAudioDeviceConfigChanged = [this]() {
        if (patternView_ != nullptr)
            patternView_->republish();
    };

    engine_.sequencer().setMasterVolume(song_.masterVolume());

    addAndMakeVisible(transportBar_.get());
    updateBanner_ = std::make_unique<UpdateBanner>();
    updateBanner_->onSkip = [this](const juce::String& skippedTag)
    {
        auto prefs = LayoutManager::loadPreferences();
        prefs.skippedUpdateVersion = skippedTag;
        LayoutManager::savePreferences(prefs);
        if (updateBanner_ != nullptr)
            updateBanner_->setVisible(false);
        resized();
    };
    updateBanner_->onDismiss = [this]()
    {
        if (updateBanner_ != nullptr)
            updateBanner_->setVisible(false);
        resized();
    };
    addChildComponent(updateBanner_.get());
    addAndMakeVisible(toastOverlay_);

    if (song_.patterns().empty())
        song_.addPattern("Unnamed Song", 1);

    patternView_->setPattern(song_.patterns().front().id);
    patternView_->fitZoomToProject(8, 32);
    transportBar_->setLoopRange(patternView_->loopStartStep(), patternView_->loopEndStep(), false);
    updateWindowTitle();
    menuItemsChanged();

    // Check GitHub Releases in the background shortly after startup
    juce::Component::SafePointer<MainContainer> safeThis(this);
    juce::Timer::callAfterDelay(2000, [safeThis]()
    {
        if (safeThis != nullptr)
            safeThis->checkForUpdates(false);
    });
}

MainContainer::~MainContainer()
{
    engine_.onRemoteAction = nullptr;
    engine_.onRemoteMappingChanged = nullptr;
    engine_.onAudioDeviceConfigChanged = nullptr;
    engine_.midiRemote().cancelLearn();
    if (!lastSessionSaved_)
        saveLastSessionLayout();
    if (patternView_ != nullptr && patternView_->dockPanel() != nullptr)
        patternView_->dockPanel()->closeAllFloatingWindowsForShutdown();
    virtualKeyboardWindow_.reset();
#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu(nullptr);
#else
    if (menuBar_ != nullptr)
        menuBar_->setModel(nullptr);
#endif
}

juce::StringArray MainContainer::getMenuBarNames()
{
    return {"File", "Edit", "View", "Settings", "Help"};
}

juce::PopupMenu MainContainer::getMenuForIndex(int topLevelMenuIndex, const juce::String& /*menuName*/)
{
    juce::PopupMenu menu;
#if JUCE_MAC
    const juce::String mod = "Cmd+";
#else
    const juce::String mod = "Ctrl+";
#endif

    if (topLevelMenuIndex == 0) // File
    {
        menu.addItem(kMenuFileNew, "New Project...\t" + mod + "N");
        menu.addItem(kMenuFileOpen, "Open Project...\t" + mod + "O");
        {
            juce::PopupMenu recentMenu;
            if (recentProjects_.empty())
            {
                recentMenu.addItem(-1, "(No Recent Projects)", false);
            }
            else
            {
                for (int i = 0; i < static_cast<int>(recentProjects_.size()) && i < 8; ++i)
                {
                    const auto& p = recentProjects_[static_cast<std::size_t>(i)];
                    const auto display = (p.filename() == "project.trami")
                                             ? p.parent_path().filename().string()
                                             : p.filename().string();
                    recentMenu.addItem(kMenuFileRecentBase + i, juce::String::fromUTF8(display.c_str()));
                }
                recentMenu.addSeparator();
                recentMenu.addItem(kMenuFileRecentClear, "Clear Recent");
            }
            menu.addSubMenu("Open Recent", recentMenu);
        }
        menu.addSeparator();
        menu.addItem(kMenuFileSave, "Save\t" + mod + "S");
        menu.addItem(kMenuFileSaveAs, "Save As...\t" + mod + "Shift+S");
        menu.addItem(kMenuFileRename, "Rename Project...");
        menu.addItem(kMenuFileCollect, "Collect All Samples and Save");
        menu.addItem(kMenuFileFindMissing, "Find Missing Samples...");
        menu.addSeparator();
        menu.addItem(kMenuFileExport, "Export...\t" + mod + "E");
    }
    else if (topLevelMenuIndex == 1) // Edit
    {
        menu.addItem(kMenuEditUndo, "Undo\t" + mod + "Z", history_.canUndo());
        menu.addItem(kMenuEditRedo, "Redo\t" + mod + "Shift+Z", history_.canRedo());
        menu.addSeparator();
        menu.addItem(kMenuEditAddTrack, "Add Audio Track");
        menu.addItem(kMenuEditAddMidiTrack, "Add MIDI Track");
    }
    else if (topLevelMenuIndex == 2) // View
    {
        const bool dockVisible = (patternView_ != nullptr && patternView_->isDockVisible());
        const bool followOn = (patternView_ != nullptr && patternView_->isFollowPlayheadEnabled());
        const bool vkbOpen = (virtualKeyboardWindow_ != nullptr && virtualKeyboardWindow_->isVisible());
        menu.addItem(kMenuViewDock, "Bottom Dock\tB", true, dockVisible);
        menu.addItem(kMenuViewFollow, "Follow Playhead\tF", true, followOn);
        menu.addSeparator();
        menu.addItem(kMenuViewVirtualKeyboard, "Virtual MIDI Keyboard\t" + mod + "K", true, vkbOpen);

        // Multi-zone Dockable Panels submenu
        juce::PopupMenu panelsMenu;
        auto* dock = (patternView_ != nullptr) ? patternView_->dockPanel() : nullptr;
        for (int i = 0; i < BottomDockPanel::kTabCount; ++i)
        {
            const auto tab = static_cast<BottomDockPanel::Tab>(i);
            const auto curZone = (dock != nullptr) ? dock->tabZone(tab) : BottomDockPanel::DockZone::Bottom;
            juce::PopupMenu panelSub;
            panelSub.addItem(kMenuViewPanelBase + i * 4 + 0, "Dock Bottom", dock != nullptr, curZone == BottomDockPanel::DockZone::Bottom);
            panelSub.addItem(kMenuViewPanelBase + i * 4 + 1, "Dock Left",   dock != nullptr, curZone == BottomDockPanel::DockZone::Left);
            panelSub.addItem(kMenuViewPanelBase + i * 4 + 2, "Dock Right",  dock != nullptr, curZone == BottomDockPanel::DockZone::Right);
            panelSub.addItem(kMenuViewPanelBase + i * 4 + 3, "Floating Window", dock != nullptr, curZone == BottomDockPanel::DockZone::Floating);
            panelsMenu.addSubMenu(BottomDockPanel::tabTitle(tab), panelSub);
        }
        panelsMenu.addSeparator();
        panelsMenu.addItem(kMenuViewDockAllPanels, "Reset All Panels to Bottom Dock", dock != nullptr);
        menu.addSubMenu("Panels", panelsMenu);

        // Stored User View Layouts submenu
        menu.addSeparator();
        juce::PopupMenu layoutsMenu;
        const auto activeName = layoutManager_.activeLayoutName();
        const auto& userLayouts = layoutManager_.userLayouts();
        if (!userLayouts.empty())
        {
            for (int i = 0; i < static_cast<int>(userLayouts.size()) && i < 90; ++i)
            {
                const bool isActive = activeName.equalsIgnoreCase(userLayouts[static_cast<std::size_t>(i)].name);
                layoutsMenu.addItem(kMenuViewLayoutUserBase + i, userLayouts[static_cast<std::size_t>(i)].name, true, isActive);
            }
            layoutsMenu.addSeparator();
        }

        layoutsMenu.addItem(kMenuViewLayoutSaveAs, "Save Current Layout As...");
        if (layoutManager_.isUserLayout(activeName))
            layoutsMenu.addItem(kMenuViewLayoutUpdate, "Update \"" + activeName + "\"");

        if (!userLayouts.empty())
        {
            juce::PopupMenu deleteMenu;
            for (int i = 0; i < static_cast<int>(userLayouts.size()) && i < 90; ++i)
                deleteMenu.addItem(kMenuViewLayoutDeleteBase + i, userLayouts[static_cast<std::size_t>(i)].name);
            layoutsMenu.addSubMenu("Delete Layout", deleteMenu);
        }

        menu.addSubMenu("Layouts", layoutsMenu);
    }
    else if (topLevelMenuIndex == 3) // Settings
    {
        menu.addItem(kMenuSettingsAudio, "Audio Settings...\t" + mod + ",");
        menu.addItem(kMenuSettingsMidi, "MIDI Settings...");
        menu.addSeparator();
        menu.addItem(kMenuSettingsTheme, "Light Theme", true, Palette::isLight());

        juce::PopupMenu fontMenu;
        const int curPt = juce::roundToInt(Typography::baseSize());
        static constexpr std::pair<int, const char*> kFontPresets[] = {
            {10, "Compact (10 pt)"},
            {11, "Small (11 pt)"},
            {12, "Default (12 pt)"},
            {13, "Medium (13 pt)"},
            {14, "Large (14 pt)"},
            {15, "Extra Large (15 pt)"},
            {16, "Maximum (16 pt)"}
        };
        for (const auto& [pt, label] : kFontPresets)
            fontMenu.addItem(kMenuSettingsFontSizeBase + (pt - 10), label, true, curPt == pt);
        fontMenu.addSeparator();
        fontMenu.addItem(kMenuSettingsFontSizeInc, "Increase Font Size", curPt < static_cast<int>(Typography::kMaxBaseSize));
        fontMenu.addItem(kMenuSettingsFontSizeDec, "Decrease Font Size", curPt > static_cast<int>(Typography::kMinBaseSize));
        fontMenu.addItem(kMenuSettingsFontSizeReset, "Reset to Default (12 pt)", curPt != static_cast<int>(Typography::kDefaultBaseSize));
        menu.addSubMenu("Base Font Size", fontMenu);
    }
    else if (topLevelMenuIndex == 4) // Help
    {
        menu.addItem(kMenuHelpShortcuts, "Keyboard Shortcuts...\t" + mod + "/");
        menu.addSeparator();
        menu.addItem(kMenuHelpCheckUpdates, "Check for Updates...");
        menu.addSeparator();
        menu.addItem(kMenuHelpAbout, "About TramiLoop...");
    }

    return menu;
}

void MainContainer::menuItemSelected(int menuItemID, int /*topLevelMenuIndex*/)
{
    switch (menuItemID)
    {
        case kMenuFileNew:       newProjectDialog(); break;
        case kMenuFileOpen:      openProjectDialog(); break;
        case kMenuFileSave:      saveProjectDialog(false, {}, true); break;
        case kMenuFileSaveAs:    saveProjectDialog(true); break;
        case kMenuFileRename:    renameProjectDialog(); break;
        case kMenuFileExport:    showExportDialog(); break;
        case kMenuFileCollect:   collectAllAndSave(); break;
        case kMenuFileFindMissing: findMissingSamplesDialog(); break;
        case kMenuEditUndo:      performUndo(); break;
        case kMenuEditRedo:      performRedo(); break;
        case kMenuEditAddTrack:
            if (patternView_ != nullptr)
                patternView_->addTrack();
            break;
        case kMenuEditAddMidiTrack:
            if (patternView_ != nullptr)
                patternView_->addMidiTrack();
            break;
        case kMenuViewDock:
            if (patternView_ != nullptr)
                patternView_->setDockVisible(!patternView_->isDockVisible());
            menuItemsChanged();
            break;
        case kMenuViewFollow:
            if (patternView_ != nullptr)
                patternView_->setFollowPlayhead(!patternView_->isFollowPlayheadEnabled());
            menuItemsChanged();
            break;
        case kMenuViewVirtualKeyboard:
            toggleVirtualMidiKeyboard();
            break;
        case kMenuViewDockAllPanels:
            if (patternView_ != nullptr && patternView_->dockPanel() != nullptr)
                patternView_->dockPanel()->resetAllTabsToBottom();
            menuItemsChanged();
            break;
        case kMenuViewLayoutSaveAs:
            saveCurrentLayoutAsDialog();
            break;
        case kMenuViewLayoutUpdate:
        {
            const auto activeName = layoutManager_.activeLayoutName();
            if (layoutManager_.isUserLayout(activeName))
            {
                layoutManager_.saveUserLayout(captureCurrentLayout(activeName));
                showToast("Updated layout: " + activeName);
                menuItemsChanged();
            }
            break;
        }
        case kMenuSettingsAudio: showSettingsDialog(); break;
        case kMenuSettingsMidi:  showMidiSettingsDialog(); break;
        case kMenuSettingsTheme: setLightTheme(!Palette::isLight()); break;
        case kMenuSettingsFontSizeInc: setBaseFontSize(Typography::baseSize() + 1.0f); break;
        case kMenuSettingsFontSizeDec: setBaseFontSize(Typography::baseSize() - 1.0f); break;
        case kMenuSettingsFontSizeReset: setBaseFontSize(Typography::kDefaultBaseSize); break;
        case kMenuHelpShortcuts: showKeyboardShortcutsDialog(); break;
        case kMenuHelpCheckUpdates: checkForUpdates(true); break;
        case kMenuHelpAbout: showAboutDialog(); break;
        case kMenuFileRecentClear: clearRecentProjects(); break;
        default:
        {
            if (menuItemID >= kMenuFileRecentBase && menuItemID < kMenuFileRecentBase + 16)
            {
                const int idx = menuItemID - kMenuFileRecentBase;
                if (idx >= 0 && idx < static_cast<int>(recentProjects_.size()))
                {
                    const auto pathToOpen = recentProjects_[static_cast<std::size_t>(idx)];
                    confirmDiscardUnsavedChanges("Open Recent Project", [this, pathToOpen]() {
                        openProjectFile(pathToOpen);
                    });
                }
            }
            else if (menuItemID >= kMenuSettingsFontSizeBase && menuItemID <= kMenuSettingsFontSizeBase + 6)
            {
                const int pt = 10 + (menuItemID - kMenuSettingsFontSizeBase);
                setBaseFontSize(static_cast<float>(pt));
            }
            else if (menuItemID >= kMenuViewPanelBase && menuItemID < kMenuViewPanelBase + BottomDockPanel::kTabCount * 4)
            {
                const int offset = menuItemID - kMenuViewPanelBase;
                const auto tab = static_cast<BottomDockPanel::Tab>(offset / 4);
                const auto zone = static_cast<BottomDockPanel::DockZone>(offset % 4);
                if (patternView_ != nullptr && patternView_->dockPanel() != nullptr)
                {
                    patternView_->dockPanel()->setTabZone(tab, zone, std::nullopt, true);
                    menuItemsChanged();
                }
            }
            else if (menuItemID >= kMenuViewLayoutUserBase && menuItemID < kMenuViewLayoutUserBase + 90)
            {
                const auto& userLayouts = layoutManager_.userLayouts();
                const int idx = menuItemID - kMenuViewLayoutUserBase;
                if (idx >= 0 && idx < static_cast<int>(userLayouts.size()))
                {
                    const auto layout = userLayouts[static_cast<std::size_t>(idx)];
                    applyLayout(layout, true);
                    layoutManager_.setActiveLayoutName(layout.name);
                    layoutManager_.save();
                    showToast("Layout: " + layout.name);
                    menuItemsChanged();
                }
            }
            else if (menuItemID >= kMenuViewLayoutDeleteBase && menuItemID < kMenuViewLayoutDeleteBase + 90)
            {
                const auto& userLayouts = layoutManager_.userLayouts();
                const int idx = menuItemID - kMenuViewLayoutDeleteBase;
                if (idx >= 0 && idx < static_cast<int>(userLayouts.size()))
                {
                    const auto name = userLayouts[static_cast<std::size_t>(idx)].name;
                    if (layoutManager_.deleteUserLayout(name))
                    {
                        showToast("Deleted layout: " + name);
                        menuItemsChanged();
                    }
                }
            }
            break;
        }
    }
}

ViewLayout MainContainer::captureCurrentLayout(const juce::String& name) const
{
    ViewLayout layout;
    layout.name = name;

    if (auto* topWin = findParentComponentOfClass<juce::DocumentWindow>())
    {
        layout.mainWindowFullScreen = topWin->isFullScreen();
        layout.mainWindowBounds = topWin->getBounds();
    }

    if (patternView_ != nullptr)
    {
        layout.dockVisible = patternView_->isDockVisible();
        layout.leftDockVisible = patternView_->isLeftDockVisible();
        layout.rightDockVisible = patternView_->isRightDockVisible();
        layout.dockHeight = patternView_->dockHeight();
        layout.leftDockWidth = patternView_->leftDockWidth();
        layout.rightDockWidth = patternView_->rightDockWidth();
        layout.trackHeaderWidth = patternView_->trackHeaderWidth();
        if (const auto* dock = patternView_->dockPanel())
        {
            layout.activeDockTab = BottomDockPanel::tabKey(dock->activeTab());
            if (auto lt = dock->activeTabInZone(BottomDockPanel::DockZone::Left))
                layout.activeLeftTab = BottomDockPanel::tabKey(*lt);
            if (auto rt = dock->activeTabInZone(BottomDockPanel::DockZone::Right))
                layout.activeRightTab = BottomDockPanel::tabKey(*rt);
            for (int i = 0; i < BottomDockPanel::kTabCount; ++i)
            {
                const auto tab = static_cast<BottomDockPanel::Tab>(i);
                const auto zone = dock->tabZone(tab);
                PanelLayoutState st;
                st.zone = BottomDockPanel::zoneKey(zone);
                st.detached = (zone == BottomDockPanel::DockZone::Floating);
                st.floatingBounds = dock->floatingBoundsForTab(tab);
                st.floatingGroup = dock->floatingGroupForTab(tab);
                st.floatingActive = dock->isFloatingTabActive(tab);
                layout.panels[BottomDockPanel::tabKey(tab)] = st;
            }
        }
    }

    if (virtualKeyboardWindow_ != nullptr)
    {
        layout.virtualKeyboardVisible = virtualKeyboardWindow_->isVisible();
        layout.virtualKeyboardBounds = virtualKeyboardWindow_->getBounds();
    }

    return layout;
}

void MainContainer::applyLayout(const ViewLayout& layout, bool applyMainWindowBounds)
{
    if (applyMainWindowBounds)
    {
        if (auto* topWin = findParentComponentOfClass<juce::DocumentWindow>())
        {
            if (layout.mainWindowFullScreen)
            {
                if (!topWin->isFullScreen())
                    topWin->setFullScreen(true);
            }
            else if (!layout.mainWindowBounds.isEmpty())
            {
                if (topWin->isFullScreen())
                    topWin->setFullScreen(false);
                const auto clamped = BottomDockPanel::clampBoundsToDisplays(layout.mainWindowBounds, {1200, 720});
                topWin->setBounds(clamped);
            }
        }
    }

    if (patternView_ != nullptr)
    {
        patternView_->setDockHeight(layout.dockHeight);
        patternView_->setLeftDockWidth(layout.leftDockWidth);
        patternView_->setRightDockWidth(layout.rightDockWidth);
        patternView_->setLeftDockVisible(layout.leftDockVisible);
        patternView_->setRightDockVisible(layout.rightDockVisible);
        patternView_->setTrackHeaderWidth(layout.trackHeaderWidth);

        if (auto* dock = patternView_->dockPanel())
        {
            // Apply target dock zone for every panel (preserving combined floating window groups)
            std::map<int, int> savedToLiveFloatingGroup;
            std::vector<BottomDockPanel::Tab> floatingTabsToActivate;
            for (int i = 0; i < BottomDockPanel::kTabCount; ++i)
            {
                const auto tab = static_cast<BottomDockPanel::Tab>(i);
                const auto key = BottomDockPanel::tabKey(tab);
                const auto it = layout.panels.find(key);
                BottomDockPanel::DockZone targetZone = BottomDockPanel::DockZone::Bottom;
                juce::Rectangle<int> savedBounds;
                int savedGroup = 0;
                bool savedFloatingActive = false;
                if (it != layout.panels.end())
                {
                    targetZone = it->second.zone.isNotEmpty()
                                     ? BottomDockPanel::zoneFromKey(it->second.zone)
                                     : (it->second.detached ? BottomDockPanel::DockZone::Floating
                                                            : BottomDockPanel::DockZone::Bottom);
                    savedBounds = it->second.floatingBounds;
                    savedGroup = it->second.floatingGroup;
                    savedFloatingActive = it->second.floatingActive;
                }

                if (!savedBounds.isEmpty())
                    dock->setLastFloatingBoundsForTab(tab, savedBounds);

                std::optional<juce::Rectangle<int>> optBounds;
                if (targetZone == BottomDockPanel::DockZone::Floating && !savedBounds.isEmpty())
                    optBounds = savedBounds;

                if (targetZone == BottomDockPanel::DockZone::Floating && savedGroup > 0)
                {
                    const auto grpIt = savedToLiveFloatingGroup.find(savedGroup);
                    const int liveGroup = (grpIt != savedToLiveFloatingGroup.end()) ? grpIt->second : 0;
                    dock->attachTabToFloatingGroup(tab, liveGroup, optBounds, false);
                    if (grpIt == savedToLiveFloatingGroup.end())
                        savedToLiveFloatingGroup[savedGroup] = dock->floatingGroupForTab(tab);
                }
                else
                {
                    dock->setTabZone(tab, targetZone, optBounds, false);
                }

                if (targetZone == BottomDockPanel::DockZone::Floating && savedFloatingActive)
                    floatingTabsToActivate.push_back(tab);
            }

            for (auto ft : floatingTabsToActivate)
            {
                if (dock->tabZone(ft) == BottomDockPanel::DockZone::Floating)
                    dock->setActiveTab(ft);
            }

            if (auto tab = BottomDockPanel::tabFromKey(layout.activeDockTab))
            {
                if (dock->tabZone(*tab) == BottomDockPanel::DockZone::Bottom)
                    dock->setActiveTab(*tab);
            }
            if (auto lt = BottomDockPanel::tabFromKey(layout.activeLeftTab))
            {
                if (dock->tabZone(*lt) == BottomDockPanel::DockZone::Left)
                    dock->setActiveTab(*lt);
            }
            if (auto rt = BottomDockPanel::tabFromKey(layout.activeRightTab))
            {
                if (dock->tabZone(*rt) == BottomDockPanel::DockZone::Right)
                    dock->setActiveTab(*rt);
            }
        }

        const bool hasBottom = (patternView_->dockPanel() != nullptr &&
                                patternView_->dockPanel()->hasTabsInZone(BottomDockPanel::DockZone::Bottom));
        patternView_->setDockVisible(layout.dockVisible && hasBottom);
        patternView_->resized();
    }

    if (layout.virtualKeyboardVisible)
    {
        if (virtualKeyboardWindow_ == nullptr || !virtualKeyboardWindow_->isVisible())
            toggleVirtualMidiKeyboard();
        if (virtualKeyboardWindow_ != nullptr && !layout.virtualKeyboardBounds.isEmpty())
        {
            const auto clamped = BottomDockPanel::clampBoundsToDisplays(layout.virtualKeyboardBounds, {640, 150});
            virtualKeyboardWindow_->setBounds(clamped);
        }
    }
    else if (virtualKeyboardWindow_ != nullptr && virtualKeyboardWindow_->isVisible())
    {
        virtualKeyboardWindow_->setVisible(false);
    }
    if (patternView_ != nullptr)
        patternView_->setVirtualKeyboardActive(virtualKeyboardWindow_ != nullptr && virtualKeyboardWindow_->isVisible());

    menuItemsChanged();
}

void MainContainer::saveCurrentLayoutAsDialog()
{
    auto* alert = new juce::AlertWindow("Save View Layout",
                                        "Enter a name for this window and panel layout:",
                                        juce::MessageBoxIconType::NoIcon, this);
    const auto defaultName = layoutManager_.isUserLayout(layoutManager_.activeLayoutName())
                                 ? layoutManager_.activeLayoutName()
                                 : juce::String("My Layout");
    alert->addTextEditor("layoutName", defaultName, "Layout Name:");
    alert->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainContainer> safeThis(this);
    alert->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, alert](int result)
    {
        if (result == 1 && safeThis != nullptr)
        {
            const auto name = alert->getTextEditorContents("layoutName").trim();
            if (name.isNotEmpty())
            {
                safeThis->layoutManager_.saveUserLayout(safeThis->captureCurrentLayout(name));
                safeThis->showToast("Saved layout: " + name);
                safeThis->menuItemsChanged();
            }
        }
    }), true);
}

void MainContainer::restoreLastSessionLayout()
{
    const auto prefs = LayoutManager::loadPreferences();
    engine_.pluginHost().setMultiCoreEnabled(prefs.multiCoreMidi);
    engine_.midiRemote().setMmcEnabled(prefs.mmcEnabled);
    engine_.midiRemote().setAllBindings(prefs.midiRemoteBindings);
    song_.setAutoCrossfadeEnabled(prefs.autoCrossfade);
    song_.setEnvelopeLockEnabled(prefs.envelopeLock);
    song_.setRippleEditEnabled(prefs.rippleEdit);

    if (transportBar_ != nullptr)
        transportBar_->setCountInEnabled(prefs.preCountEnabled);

    if (patternView_ != nullptr)
    {
        patternView_->setFollowPlayhead(prefs.followPlayhead);
        patternView_->setRasterSteps(prefs.gridRasterSteps);
        patternView_->setWaveformScale(prefs.waveformScale);
        patternView_->syncToolbarTogglesFromSong();

        if (auto* dock = patternView_->dockPanel())
        {
            dock->pianoRoll().applyToolPreferences(
                prefs.pianoSnap, prefs.pianoAudition, prefs.pianoGridId,
                prefs.pianoQuantizeModeId, prefs.pianoScaleRootId, prefs.pianoScaleId, prefs.pianoFold);
            dock->explorer().applyToolPreferences(
                prefs.explorerDirectory, prefs.explorerAutoPreview,
                prefs.explorerSyncPreview, prefs.explorerTreeWidth);
        }
    }

    if (const auto& last = layoutManager_.lastSession(); last.has_value())
    {
        ViewLayout toApply = *last;
        if (toApply.mainWindowBounds.isEmpty() && !toApply.mainWindowFullScreen)
        {
            if (auto active = layoutManager_.findLayoutByName(layoutManager_.activeLayoutName()))
            {
                toApply.mainWindowBounds = active->mainWindowBounds;
                toApply.mainWindowFullScreen = active->mainWindowFullScreen;
            }
        }
        applyLayout(toApply, true);
    }
}

void MainContainer::saveLastSessionLayout()
{
    lastSessionSaved_ = true;
    layoutManager_.saveLastSession(captureCurrentLayout("lastSession"));

    ToolPreferences prefs = LayoutManager::loadPreferences();
    prefs.lightTheme = Palette::isLight();
    prefs.baseFontSize = Typography::baseSize();
    prefs.multiCoreMidi = engine_.pluginHost().isMultiCoreEnabled();
    prefs.mmcEnabled = engine_.midiRemote().isMmcEnabled();
    prefs.midiRemoteBindings = engine_.midiRemote().allBindings();
    prefs.autoCrossfade = song_.autoCrossfadeEnabled();
    prefs.envelopeLock = song_.envelopeLockEnabled();
    prefs.rippleEdit = song_.rippleEditEnabled();
    if (transportBar_ != nullptr)
        prefs.preCountEnabled = transportBar_->isCountInEnabled();

    if (patternView_ != nullptr)
    {
        prefs.followPlayhead = patternView_->isFollowPlayheadEnabled();
        prefs.gridRasterSteps = patternView_->rasterSteps();
        prefs.waveformScale = patternView_->waveformScale();

        if (auto* dock = patternView_->dockPanel())
        {
            const auto& pr = dock->pianoRoll();
            prefs.pianoSnap = pr.isSnapEnabled();
            prefs.pianoAudition = pr.isAuditionEnabled();
            prefs.pianoGridId = pr.gridComboId();
            prefs.pianoQuantizeModeId = pr.quantizeModeId();
            prefs.pianoScaleRootId = pr.scaleRootId();
            prefs.pianoScaleId = pr.scaleId();
            prefs.pianoFold = pr.isFolded();

            const auto& exp = dock->explorer();
            prefs.explorerDirectory = exp.currentDirectoryPath();
            prefs.explorerAutoPreview = exp.isAutoPreviewEnabled();
            prefs.explorerSyncPreview = exp.isSyncPreviewEnabled();
            prefs.explorerTreeWidth = exp.treeWidth();
        }
    }
    LayoutManager::savePreferences(prefs);
}

void MainContainer::parentHierarchyChanged()
{
    updateWindowTitle();
    menuItemsChanged();
}

juce::String MainContainer::activeProjectDisplayName() const
{
    if (currentProjectName_.isNotEmpty())
        return currentProjectName_;
    if (currentProjectDir_.has_value())
    {
        const auto dirName = currentProjectDir_->filename().string();
        if (!dirName.empty())
            return juce::String::fromUTF8(dirName.c_str());
    }
    if (!song_.patterns().empty() && !song_.patterns().front().name.empty())
        return juce::String::fromUTF8(song_.patterns().front().name.c_str());
    return "Untitled Project";
}

void MainContainer::markDirty(bool dirty)
{
    if (isDirty_ != dirty)
    {
        isDirty_ = dirty;
        updateWindowTitle();
    }
}

void MainContainer::confirmDiscardUnsavedChanges(const juce::String& actionLabel, std::function<void()> onProceed)
{
    if (!isDirty_)
    {
        if (onProceed)
            onProceed();
        return;
    }

    juce::Component::SafePointer<MainContainer> safeThis(this);
    auto* alert = new juce::AlertWindow(
        "Unsaved Changes",
        "Save changes to \"" + activeProjectDisplayName() + "\" before " + actionLabel.toLowerCase() + "?",
        juce::MessageBoxIconType::WarningIcon, this);
    alert->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert->addButton("Don't Save", 2);
    alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    alert->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, onProceed = std::move(onProceed)](int result) mutable
    {
        if (safeThis == nullptr)
            return;
        if (result == 1)
        {
            safeThis->saveProjectDialog(false, std::move(onProceed));
        }
        else if (result == 2)
        {
            safeThis->markDirty(false);
            if (onProceed)
                onProceed();
        }
    }), true);
}

void MainContainer::loadRecentProjects()
{
    recentProjects_.clear();
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                          .getChildFile("TramiLoop")
                          .getChildFile("recent_projects.json");
    if (!file.existsAsFile())
        return;

    const auto parsed = juce::JSON::parse(file);
    if (!parsed.isArray())
        return;

    for (const auto& item : *parsed.getArray())
    {
        const auto str = item.toString().trim();
        if (str.isEmpty())
            continue;
        const std::filesystem::path p(str.toRawUTF8());
        std::error_code ec;
        if (std::filesystem::exists(p, ec))
            recentProjects_.push_back(p);
        if (recentProjects_.size() >= 8)
            break;
    }
}

void MainContainer::saveRecentProjects() const
{
    const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                          .getChildFile("TramiLoop")
                          .getChildFile("recent_projects.json");
    file.getParentDirectory().createDirectory();

    juce::Array<juce::var> arr;
    for (const auto& p : recentProjects_)
        arr.add(juce::String::fromUTF8(p.string().c_str()));
    file.replaceWithText(juce::JSON::toString(juce::var(arr), false));
}

void MainContainer::addRecentProject(const std::filesystem::path& path)
{
    if (path.empty())
        return;

    recentProjects_.erase(
        std::remove_if(recentProjects_.begin(), recentProjects_.end(),
                       [&](const std::filesystem::path& existing) { return existing == path; }),
        recentProjects_.end());
    recentProjects_.insert(recentProjects_.begin(), path);
    if (recentProjects_.size() > 8)
        recentProjects_.resize(8);
    saveRecentProjects();
    menuItemsChanged();
}

void MainContainer::clearRecentProjects()
{
    recentProjects_.clear();
    saveRecentProjects();
    menuItemsChanged();
    showToast("Cleared recent projects");
}

void MainContainer::showKeyboardShortcutsDialog()
{
    class ShortcutsPanel final : public juce::Component
    {
    public:
        ShortcutsPanel()
        {
#if JUCE_MAC
            const juce::String mod = "Cmd";
#else
            const juce::String mod = "Ctrl";
#endif
            editor_.setMultiLine(true);
            editor_.setReadOnly(true);
            editor_.setScrollbarsShown(true);
            editor_.setCaretVisible(false);
            editor_.setColour(juce::TextEditor::backgroundColourId, Palette::background);
            editor_.setColour(juce::TextEditor::textColourId, Palette::text);
            editor_.setColour(juce::TextEditor::outlineColourId, Palette::gridLine);
            editor_.setFont(Typography::body(false));

            const juce::String text =
                "TRANSPORT & PLAYBACK\n"
                "  Space                 Play / Stop\n"
                "  R                     Toggle Record (Audio or MIDI)\n"
                "  F                     Toggle Follow Playhead\n"
                "\n"
                "PROJECT & EDITING\n"
                "  " + mod + "+N                 New Project\n"
                "  " + mod + "+O                 Open Project\n"
                "  " + mod + "+S / " + mod + "+Shift+S   Save / Save As\n"
                "  " + mod + "+E                 Export Audio\n"
                "  " + mod + "+Z / " + mod + "+Shift+Z   Undo / Redo\n"
                "  " + mod + "+C / X / V / D     Copy / Cut / Paste / Duplicate\n"
                "  Delete / Backspace    Delete Selected Clips or Notes\n"
                "\n"
                "TIMELINE TOOLS\n"
                "  S                     Split Tool (when Virtual Keyboard is closed)\n"
                "  Drag in Ruler         Zoom Horizontally (up/down)\n"
                "  Double-click Knob/Fader  Reset to Default (0.0 dB / C)\n"
                "  Drag Track Header     Reorder Tracks\n"
                "\n"
                "PIANO ROLL & DRUM EDITOR\n"
                "  Double-click Grid     Add / Delete Note (Single-click paints in Drum Mode)\n"
                "  Shift + Drag Note     Bypass Grid Snap temporarily\n"
                "  Q                     Quantize Notes\n"
                "  Alt + Scroll          Vertical Zoom\n"
                "  " + mod + " + Scroll / Drag Ruler        Horizontal Zoom\n"
                "  Right-click Note      Context Menu (Select All on Note/Drum, Quantize)\n"
                "\n"
                "WINDOWS & VIEWS\n"
                "  B                     Toggle Bottom Dock\n"
                "  " + mod + "+K                 Toggle Virtual MIDI Keyboard\n"
                "  Double-click Dock Tab Detach / Reattach Floating Panel\n"
                "  " + mod + "+W (Floating)      Dock Panel Back into Main Window\n";

            editor_.setText(text, false);
            addAndMakeVisible(editor_);
            setSize(520, 440);
        }

        void resized() override { editor_.setBounds(getLocalBounds().reduced(10)); }

    private:
        juce::TextEditor editor_;
    };

    juce::DialogWindow::LaunchOptions opt;
    opt.dialogTitle = "TramiLoop Keyboard Shortcuts";
    opt.content.setOwned(new ShortcutsPanel());
    opt.dialogBackgroundColour = Palette::surface;
    opt.escapeKeyTriggersCloseButton = true;
    opt.useNativeTitleBar = true;
    opt.resizable = true;
    opt.launchAsync();
}

void MainContainer::showAboutDialog()
{
    class AboutPanel final : public juce::Component
    {
    public:
        AboutPanel()
            : icon_(juce::ImageCache::getFromMemory(BinaryData::icon128_png, BinaryData::icon128_pngSize)),
              websiteLink_("https://tramiloop.com", juce::URL("https://tramiloop.com")),
              githubLink_("github.com/bischoffdev/trami-loop", juce::URL("https://github.com/bischoffdev/trami-loop")),
              licenseLink_("View GNU AGPL v3.0 License", juce::URL("https://www.gnu.org/licenses/agpl-3.0.html"))
        {
            if (auto* app = juce::JUCEApplication::getInstance())
                versionStr_ = app->getApplicationVersion();

            auto styleLink = [](juce::HyperlinkButton& link)
            {
                link.setFont(Typography::small(true), false, juce::Justification::centredLeft);
                link.setColour(juce::HyperlinkButton::textColourId, Palette::accent);
            };
            styleLink(websiteLink_);
            styleLink(githubLink_);
            styleLink(licenseLink_);

            addAndMakeVisible(websiteLink_);
            addAndMakeVisible(githubLink_);
            addAndMakeVisible(licenseLink_);
            setSize(440, 296);
        }

        void paint(juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat();
            g.fillAll(Palette::background);

            // Header area
            if (icon_.isValid())
            {
                g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
                g.drawImage(icon_, juce::Rectangle<float>(24.0f, 22.0f, 64.0f, 64.0f),
                            juce::RectanglePlacement::centred);
            }

            const int tx = 104;
            g.setColour(Palette::ink());
            g.setFont(Typography::bold(22.0f));
            g.drawText("TramiLoop", tx, 22, 160, 28, juce::Justification::centredLeft, false);

            if (versionStr_.isNotEmpty())
            {
                const juce::String verText = "v" + versionStr_;
                g.setFont(Typography::small(true));
                const int pillW = std::max(50, static_cast<int>(verText.length()) * 7 + 14);
                const juce::Rectangle<float> pillRect(static_cast<float>(tx + 124), 26.0f, static_cast<float>(pillW), 20.0f);
                g.setColour(Palette::accent.withAlpha(0.22f));
                g.fillRoundedRectangle(pillRect, 5.0f);
                g.setColour(Palette::accent.withAlpha(0.65f));
                g.drawRoundedRectangle(pillRect, 5.0f, 1.0f);
                g.setColour(Palette::accent.brighter(Palette::isLight() ? -0.15f : 0.25f));
                g.drawText(verText, pillRect.toNearestInt(), juce::Justification::centred, false);
            }

            g.setColour(Palette::textDim);
            g.setFont(Typography::regular(12.5f));
            g.drawText("Multitrack Audio & MIDI Loop DAW", tx, 50, 310, 18, juce::Justification::centredLeft, false);

            g.setColour(Palette::text);
            g.setFont(Typography::bold(12.0f));
            g.drawText("by Benjamin Bischoff (bischoffdev)", tx, 70, 310, 18, juce::Justification::centredLeft, false);

            // Links section labels
            g.setColour(Palette::textDim);
            g.setFont(Typography::small(false));
            g.drawText("Website:", 24, 108, 72, 20, juce::Justification::centredLeft, false);
            g.drawText("GitHub:", 24, 130, 72, 20, juce::Justification::centredLeft, false);

            // License card
            const juce::Rectangle<float> card(24.0f, 162.0f, bounds.getWidth() - 48.0f, 110.0f);
            g.setColour(Palette::surface);
            g.fillRoundedRectangle(card, 7.0f);
            g.setColour(Palette::gridLine);
            g.drawRoundedRectangle(card, 7.0f, 1.0f);

            const int cx = 36;
            const int cw = static_cast<int>(card.getWidth()) - 24;
            g.setColour(Palette::ink());
            g.setFont(Typography::bold(12.0f));
            g.drawText("License", cx, 170, cw, 18, juce::Justification::centredLeft, false);

            g.setColour(Palette::text);
            g.setFont(Typography::small(false));
            g.drawFittedText("Licensed under the GNU Affero General Public License v3.0 (AGPL-3.0).\n"
                             "Built with JUCE (AGPLv3) and Rubber Band Library (GPLv2+).",
                             cx, 190, cw, 44, juce::Justification::topLeft, 3);
        }

        void resized() override
        {
            websiteLink_.setBounds(96, 108, 310, 20);
            githubLink_.setBounds(96, 130, 310, 20);
            licenseLink_.setBounds(36, 240, 220, 20);
        }

    private:
        juce::Image icon_;
        juce::String versionStr_;
        juce::HyperlinkButton websiteLink_;
        juce::HyperlinkButton githubLink_;
        juce::HyperlinkButton licenseLink_;
    };

    juce::DialogWindow::LaunchOptions opt;
    opt.dialogTitle = "About TramiLoop";
    opt.content.setOwned(new AboutPanel());
    opt.dialogBackgroundColour = Palette::background;
    opt.escapeKeyTriggersCloseButton = true;
    opt.useNativeTitleBar = true;
    opt.resizable = false;
    opt.launchAsync();
}

namespace
{
void retoneComponentColours(juce::Component& c)
{
    auto& props = c.getProperties();
    for (int i = 0; i < props.size(); ++i)
    {
        const auto name = props.getName(i).toString();
        if (name.startsWith("jcclr_"))
        {
            const auto argb = static_cast<juce::uint32>(static_cast<int>(props.getValueAt(i)));
            props.set(name, static_cast<int>(Palette::tone(juce::Colour(argb)).getARGB()));
        }
    }
    for (auto* child : c.getChildren())
        retoneComponentColours(*child);
}
void rescaleComponentFonts(juce::Component& c, float ratio)
{
    if (auto* lbl = dynamic_cast<juce::Label*>(&c))
    {
        auto f = lbl->getFont();
        lbl->setFont(f.withHeight(std::clamp(f.getHeight() * ratio, 8.0f, 36.0f)));
    }
    else if (auto* ed = dynamic_cast<juce::TextEditor*>(&c))
    {
        auto f = ed->getFont();
        ed->applyFontToAllText(f.withHeight(std::clamp(f.getHeight() * ratio, 8.0f, 36.0f)), true);
    }
    for (auto* child : c.getChildren())
        rescaleComponentFonts(*child, ratio);
}
} // namespace

void MainContainer::setBaseFontSize(float pt)
{
    const float clamped = std::clamp(pt, Typography::kMinBaseSize, Typography::kMaxBaseSize);
    const float prev = Typography::baseSize();
    if (std::abs(clamped - prev) < 0.01f)
        return;

    const float ratio = clamped / prev;
    Typography::setBaseSize(clamped);

    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent(i))
            rescaleComponentFonts(*top, ratio);
    for (int i = 0; i < desktop.getNumComponents(); ++i)
    {
        if (auto* top = desktop.getComponent(i))
        {
            top->sendLookAndFeelChange();
            top->resized();
            top->repaint();
        }
    }

    auto prefs = LayoutManager::loadPreferences();
    prefs.baseFontSize = clamped;
    LayoutManager::savePreferences(prefs);
    menuItemsChanged();
    showToast("Base font size: " + juce::String(juce::roundToInt(clamped)) + " pt");
}

void MainContainer::setLightTheme(bool light)
{
    if (Palette::isLight() == light)
        return;

    // Colours cached on widgets were created for the previous theme: re-map them (lightness
    // inversion is its own inverse), then refresh the shared look-and-feel and repaint everything.
    Palette::setTheme(light ? Palette::Theme::Light : Palette::Theme::Dark);
    if (auto* laf = dynamic_cast<TramiLookAndFeel*>(&getLookAndFeel()))
        laf->refreshColours();

    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent(i))
            retoneComponentColours(*top);
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent(i))
            top->sendLookAndFeelChange();

    auto prefs = LayoutManager::loadPreferences();
    prefs.lightTheme = light;
    LayoutManager::savePreferences(prefs);
    menuItemsChanged();
    showToast(light ? "Light theme" : "Dark theme");
}

void MainContainer::updateWindowTitle()
{
    const juce::String projName = activeProjectDisplayName();
    const juce::String dirtySuffix = isDirty_ ? " *" : "";
    const juce::String fullTitle = juce::String(JUCE_APPLICATION_NAME_STRING) +
                                   " v" + juce::String(JUCE_APPLICATION_VERSION_STRING) +
                                   " - " + projName + dirtySuffix;
    if (auto* docWin = findParentComponentOfClass<juce::DocumentWindow>())
        docWin->setName(fullTitle);
    if (patternView_ != nullptr && patternView_->dockPanel() != nullptr)
    {
        juce::File projDir;
        if (currentProjectDir_.has_value())
        {
            const auto u8 = currentProjectDir_->u8string();
            const std::string s(reinterpret_cast<const char*>(u8.data()), u8.size());
            projDir = juce::File(juce::String::fromUTF8(s.c_str(), static_cast<int>(s.size())));
        }
        patternView_->dockPanel()->explorer().setProjectDirectory(projDir);
    }
    repaint(0, 0, getWidth(), 44);
}

void MainContainer::pushUndoState()
{
    history_.pushState(song_);
    undoAudioStack_.push_back(stretchCache_.getRawBank());
    if (undoAudioStack_.size() > SongHistory::kMaxHistory)
        undoAudioStack_.erase(undoAudioStack_.begin());
    redoAudioStack_.clear();
    markDirty(true);
    menuItemsChanged();
}

void MainContainer::newProjectDialog()
{
    bool hasContent = !song_.samples().empty();
    for (const auto& pat : song_.patterns())
    {
        for (const auto& trk : pat.tracks)
        {
            if (!trk.clips.empty())
            {
                hasContent = true;
                break;
            }
        }
        if (hasContent)
            break;
    }
    for (int t = 0; t < song_.numArrangerTracks(); ++t)
    {
        if (const auto* trk = song_.arrangerTrack(t))
        {
            if (!trk->blocks.empty())
            {
                hasContent = true;
                break;
            }
        }
    }

    if (hasContent)
    {
        juce::AlertWindow::showOkCancelBox(
            juce::MessageBoxIconType::QuestionIcon,
            "New Project",
            "Are you sure you want to create a new project?\nAny unsaved changes will be lost.",
            "Choose Location...",
            "Cancel",
            this,
            juce::ModalCallbackFunction::create([this](int result) {
                if (result == 1)
                    promptNewProjectLocation();
            }));
    }
    else
    {
        promptNewProjectLocation();
    }
}

void MainContainer::promptNewProjectLocation()
{
    juce::File initialLoc;
    if (currentProjectDir_.has_value())
        initialLoc = juce::File(juce::String::fromUTF8(currentProjectDir_->string().c_str())).getParentDirectory();
    else
        initialLoc = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);

    initialLoc = initialLoc.getChildFile("NewProject.trami");

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Choose Location for New Project", initialLoc, "*.trami", true);

    fileChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& fc) {
            const auto result = fc.getResult();
            if (result != juce::File{})
            {
                const std::filesystem::path chosen(result.getFullPathName().toStdString());
                std::filesystem::path dir;
                if (std::filesystem::is_directory(chosen))
                {
                    dir = chosen;
                }
                else if (chosen.filename() == "project.trami")
                {
                    dir = chosen.parent_path();
                }
                else
                {
                    const auto stem = chosen.stem().string();
                    dir = chosen.parent_path() / stem;
                }

                createNewProjectAt(dir);
            }
        });
}

void MainContainer::createNewProjectAt(const std::filesystem::path& dir)
{
    if (engine_.recorder().state() != RecordState::Idle)
        engine_.recorder().stop();

    engine_.sequencer().requestPlaying(false);
    engine_.sequencer().requestRewind();
    engine_.pluginHost().clearAllChains();

    const auto prefs = LayoutManager::loadPreferences();
    song_ = Song{};
    song_.setAutoCrossfadeEnabled(prefs.autoCrossfade);
    song_.setEnvelopeLockEnabled(prefs.envelopeLock);
    song_.setRippleEditEnabled(prefs.rippleEdit);
    const auto songPattern = song_.addPattern(dir.stem().string().empty() ? "Unnamed Song" : dir.stem().string(), 1);

    stretchCache_.clear();
    currentProjectDir_ = dir;
    currentProjectName_ = juce::String::fromUTF8(dir.filename().string().c_str());
    currentProjectIsAcidImport_ = false;
    history_.clear();
    undoAudioStack_.clear();
    redoAudioStack_.clear();

    engine_.sequencer().setMasterVolume(song_.masterVolume());

    ProjectSerializer::saveProject(song_, stretchCache_, dir);
    markDirty(false);
    addRecentProject(ProjectSerializer::projectFilePath(dir));

    patternView_->setPattern(songPattern, true);
    updateAllViews();
    updateWindowTitle();
    patternView_->fitZoomToProject(8, 32);
    showToast("New Project Created: " + juce::String(dir.filename().string()));
}

void MainContainer::createNewProject()
{
    promptNewProjectLocation();
}

void MainContainer::saveProjectDialog(bool promptForNewLocation, std::function<void()> onSaved, bool confirmOverwrite)
{
    if (patternView_ != nullptr)
        song_.setLoopRange(patternView_->loopStartStep(), patternView_->loopEndStep());
    if (transportBar_ != nullptr)
        song_.setLoopEnabled(transportBar_->isLooping());

    if (!song_.patterns().empty())
    {
        if (auto* pat = song_.findPattern(song_.patterns().front().id))
            engine_.pluginHost().captureStatesIntoPattern(*pat);
    }

    if (!promptForNewLocation && !currentProjectIsAcidImport_ && currentProjectDir_.has_value())
    {
        auto doOverwriteSave = [this, onSaved = std::move(onSaved)]() mutable
        {
            if (!currentProjectDir_.has_value())
                return;
            if (ProjectSerializer::saveProject(song_, stretchCache_, *currentProjectDir_))
            {
                markDirty(false);
                addRecentProject(ProjectSerializer::projectFilePath(*currentProjectDir_));
                showToast("Project saved");
                if (onSaved)
                    onSaved();
            }
            else
            {
                showToast("Failed to save project", true);
            }
        };

        if (confirmOverwrite)
        {
            juce::Component::SafePointer<MainContainer> safeThis(this);
            const auto projName = activeProjectDisplayName();
            auto sharedSave = std::make_shared<std::function<void()>>(std::move(doOverwriteSave));
            juce::AlertWindow::showOkCancelBox(
                juce::MessageBoxIconType::QuestionIcon,
                "Overwrite Project",
                "Overwrite existing project \"" + projName + "\"?",
                "Overwrite",
                "Cancel",
                this,
                juce::ModalCallbackFunction::create([safeThis, sharedSave](int result)
                {
                    if (result == 1 && safeThis != nullptr && *sharedSave)
                        (*sharedSave)();
                }));
            return;
        }

        doOverwriteSave();
        return;
    }

    juce::File initialLoc;
    if (currentProjectDir_.has_value())
    {
        const juce::File baseDir(juce::String::fromUTF8(currentProjectDir_->string().c_str()));
        if (currentProjectIsAcidImport_)
        {
            juce::String defaultProjectName = currentProjectName_.isNotEmpty()
                ? currentProjectName_
                : (song_.patterns().empty() ? "MyProject" : juce::String(song_.patterns().front().name));
            defaultProjectName = juce::File::createLegalFileName(defaultProjectName);
            if (defaultProjectName.isEmpty())
                defaultProjectName = "MyProject";
            initialLoc = baseDir.getChildFile(defaultProjectName + ".trami");
        }
        else
        {
            initialLoc = baseDir;
        }
    }
    else
    {
        juce::File defaultDir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        juce::String defaultProjectName = song_.patterns().empty() ? "MyProject" : juce::String(song_.patterns().front().name);
        defaultProjectName = juce::File::createLegalFileName(defaultProjectName);
        if (defaultProjectName.isEmpty())
            defaultProjectName = "MyProject";
        initialLoc = defaultDir.getChildFile(defaultProjectName + ".trami");
    }

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Save TramiLoop project", initialLoc, "*.trami", true);

    fileChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, onSaved = std::move(onSaved)](const juce::FileChooser& fc) {
            const auto result = fc.getResult();
            if (result != juce::File{})
            {
                const std::filesystem::path chosen(result.getFullPathName().toStdString());
                std::filesystem::path dir;
                if (std::filesystem::is_directory(chosen))
                {
                    dir = chosen;
                }
                else if (chosen.filename() == "project.trami")
                {
                    dir = chosen.parent_path();
                }
                else
                {
                    const auto stem = chosen.stem().string();
                    dir = chosen.parent_path() / stem;
                }

                if (ProjectSerializer::saveProject(song_, stretchCache_, dir))
                {
                    currentProjectDir_ = dir;
                    currentProjectName_ = juce::String::fromUTF8(dir.filename().string().c_str());
                    currentProjectIsAcidImport_ = false;
                    markDirty(false);
                    addRecentProject(ProjectSerializer::projectFilePath(dir));
                    updateWindowTitle();
                    showToast("Project saved: " + juce::String(dir.filename().string()));
                    if (onSaved)
                        onSaved();
                }
                else
                {
                    showToast("Failed to save project", true);
                }
            }
        });
}

void MainContainer::renameProjectDialog()
{
    auto* aw = new juce::AlertWindow("Rename Project",
                                     "Enter a new name for this project (renames the project folder and .trami file):",
                                     juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor("name", activeProjectDisplayName(), "Project Name:");
    aw->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    if (auto* ed = aw->getTextEditor("name"))
        ed->selectAll();

    juce::Component::SafePointer<MainContainer> safeThis(this);
    aw->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, aw](int result)
    {
        if (result == 1 && safeThis != nullptr)
        {
            const juce::String rawName = aw->getTextEditorContents("name").trim();
            const juce::String cleanName = juce::File::createLegalFileName(rawName);
            if (cleanName.isNotEmpty())
            {
                if (safeThis->currentProjectDir_.has_value() && !safeThis->currentProjectIsAcidImport_)
                {
                    const auto oldDir = *safeThis->currentProjectDir_;
                    const auto oldFile = ProjectSerializer::resolveProjectFile(oldDir);
                    auto renamedDir = ProjectSerializer::renameProject(oldDir, cleanName.toStdString());
                    if (!renamedDir.has_value())
                    {
                        safeThis->showToast("Could not rename project (folder may already exist)", true);
                    }
                    else
                    {
                        safeThis->currentProjectDir_ = *renamedDir;
                        safeThis->currentProjectName_ = cleanName;
                        if (!safeThis->song_.patterns().empty())
                            safeThis->song_.renamePattern(safeThis->song_.patterns().front().id, cleanName.toStdString());

                        // Save updated pattern name into the renamed .trami file
                        ProjectSerializer::saveProject(safeThis->song_, safeThis->stretchCache_, *renamedDir);

                        // Update Recent Projects entry in place
                        std::erase_if(safeThis->recentProjects_, [&](const std::filesystem::path& p) {
                            return p == oldFile || p == oldDir || p == (oldDir / "project.trami");
                        });
                        safeThis->addRecentProject(ProjectSerializer::projectFilePath(*renamedDir));
                        if (safeThis->patternView_ != nullptr)
                            safeThis->patternView_->updateLengthSelector();
                        safeThis->updateWindowTitle();
                        safeThis->showToast("Renamed project to: " + cleanName);
                    }
                }
                else
                {
                    safeThis->currentProjectName_ = cleanName;
                    if (!safeThis->song_.patterns().empty())
                        safeThis->song_.renamePattern(safeThis->song_.patterns().front().id, cleanName.toStdString());
                    if (safeThis->patternView_ != nullptr)
                        safeThis->patternView_->updateLengthSelector();
                    safeThis->markDirty(true);
                    safeThis->showToast("Renamed song to: " + cleanName);
                }
            }
        }
        delete aw;
    }), false);
}

void MainContainer::openProjectDialog()
{
    confirmDiscardUnsavedChanges("Open Project", [this]() {
        juce::File initialLoc;
        if (currentProjectDir_.has_value())
            initialLoc = juce::File(juce::String::fromUTF8(currentProjectDir_->string().c_str())).getParentDirectory();
        else
            initialLoc = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);

        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Open project (*.trami, *.acd, *.acd-zip, *.acp, *.acp-zip)", initialLoc,
            "*.trami;*.acd;*.acd-zip;*.acp;*.acp-zip", true);

        fileChooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& fc) {
                const auto result = fc.getResult();
                if (result != juce::File{})
                    openProjectFile(std::filesystem::path(result.getFullPathName().toStdString()));
            });
    });
}

void MainContainer::openProjectFile(const std::filesystem::path& chosen)
{
    if (chosen.empty())
        return;

    // Check if chosen file is an ACID project (.acd or .acd-zip)
    if (AcidProjectReader::isAcidProject(chosen))
    {
        if (engine_.recorder().state() != RecordState::Idle)
            engine_.recorder().stop();
        engine_.sequencer().requestPlaying(false);
        engine_.sequencer().requestRewind();
        engine_.sequencer().stopPreview();

        std::filesystem::path extractedDir;
        if (auto loaded = AcidProjectReader::loadProject(chosen, stretchCache_, importer_, engine_.sampleRate(), &extractedDir))
        {
            song_ = std::move(*loaded);
            currentProjectDir_ = chosen.parent_path();
            currentProjectName_ = juce::String::fromUTF8(chosen.stem().string().c_str());
            currentProjectIsAcidImport_ = true;
            history_.clear();
            undoAudioStack_.clear();
            redoAudioStack_.clear();
            engine_.pluginHost().clearAllChains();
            engine_.sequencer().resetTrackMix();
            engine_.sequencer().setMasterVolume(song_.masterVolume());
            if (patternView_ != nullptr && !song_.patterns().empty())
                patternView_->setPattern(song_.patterns().front().id, true);
            updateAllViews();
            markDirty(false);
            addRecentProject(chosen);
            updateWindowTitle();
            if (patternView_ != nullptr)
                patternView_->fitZoomToProject(8, 32);
            int missingAudio = 0;
            if (!song_.patterns().empty())
            {
                const auto& pat = song_.patterns().front();
                for (const auto& trk : pat.tracks)
                {
                    if (const auto* s = song_.findSample(trk.sampleId))
                    {
                        if (s->missing || s->durationSeconds <= 0.0)
                            missingAudio++;
                    }
                }
            }
            if (missingAudio > 0)
                showToast("Opened project: " + juce::String(chosen.stem().string()) + " (" + juce::String(missingAudio) + " missing samples)");
            else
                showToast("Opened project: " + juce::String(chosen.stem().string()));
            return;
        }
        else
        {
            showToast("Failed to open project", true);
            return;
        }
    }

    std::filesystem::path projectPath;
    if (std::filesystem::is_directory(chosen))
    {
        projectPath = chosen;
    }
    else if (chosen.filename() == "project.trami")
    {
        projectPath = chosen.parent_path();
    }
    else
    {
        projectPath = chosen;
    }

    if (engine_.recorder().state() != RecordState::Idle)
        engine_.recorder().stop();
    engine_.sequencer().requestPlaying(false);
    engine_.sequencer().requestRewind();
    engine_.sequencer().stopPreview();

    if (auto loaded = ProjectSerializer::loadProject(projectPath, stretchCache_, importer_, engine_.sampleRate()))
    {
        song_ = std::move(*loaded);
        currentProjectDir_ = std::filesystem::is_directory(projectPath) ? projectPath : projectPath.parent_path();
        const auto projStem = (chosen.filename() == "project.trami")
                                  ? chosen.parent_path().filename().string()
                                  : chosen.stem().string();
        currentProjectName_ = juce::String::fromUTF8(projStem.c_str());
        currentProjectIsAcidImport_ = false;
        history_.clear();
        undoAudioStack_.clear();
        redoAudioStack_.clear();
        engine_.pluginHost().clearAllChains();
        engine_.sequencer().resetTrackMix();
        engine_.sequencer().setMasterVolume(song_.masterVolume());
        engine_.sequencer().setPdcEnabled(song_.pdcEnabled());
        if (transportBar_ != nullptr)
            transportBar_->setLooping(song_.loopEnabled());
        if (patternView_ != nullptr && !song_.patterns().empty())
            patternView_->setPattern(song_.patterns().front().id, true);
        if (patternView_ != nullptr && song_.loopEndStep() > song_.loopStartStep())
        {
            patternView_->setLoopRegion(song_.loopStartStep(), song_.loopEndStep());
            if (transportBar_ != nullptr)
                transportBar_->setLoopRange(patternView_->loopStartStep(), patternView_->loopEndStep(), false);
        }
        updateAllViews();
        markDirty(false);
        addRecentProject(chosen);
        updateWindowTitle();
        if (patternView_ != nullptr)
            patternView_->fitZoomToProject(8, 32);
        showToast("Project loaded: " + juce::String::fromUTF8(projStem.c_str()));
        int missingCount = 0;
        for (const auto& smp : song_.samples())
            if (smp.missing)
                ++missingCount;
        if (missingCount > 0)
        {
            juce::Component::SafePointer<MainContainer> safeThis(this);
            juce::AlertWindow::showOkCancelBox(
                juce::MessageBoxIconType::WarningIcon, "Missing Samples",
                juce::String(missingCount) + " audio file(s) could not be found.\nSearch a folder for them?",
                "Search Folder...", "Later", this,
                juce::ModalCallbackFunction::create([safeThis](int result) {
                    if (result == 1 && safeThis != nullptr)
                        safeThis->findMissingSamplesDialog();
                }));
        }
    }
    else
    {
        showToast("Failed to open project", true);
    }
}

void MainContainer::showRecentProjectsPopup(juce::Rectangle<int> anchorScreenBounds)
{
    loadRecentProjects();

    juce::PopupMenu m;
#if JUCE_MAC
    const juce::String openLabel = "Open Project...\tCmd+O";
#else
    const juce::String openLabel = "Open Project...\tCtrl+O";
#endif
    m.addItem(1, openLabel);
    m.addSeparator();

    if (recentProjects_.empty())
    {
        m.addItem(-1, "(No Recent Projects)", false);
    }
    else
    {
        m.addSectionHeader("Recent Projects");
        for (int i = 0; i < static_cast<int>(recentProjects_.size()) && i < 10; ++i)
        {
            const auto& p = recentProjects_[static_cast<std::size_t>(i)];
            const std::string name = (p.filename() == "project.trami")
                                         ? p.parent_path().filename().string()
                                         : p.stem().string();
            const std::string parentDir = p.parent_path().parent_path().filename().string();
            juce::String label = juce::String::fromUTF8(name.c_str());
            if (!parentDir.empty())
                label += "  (" + juce::String::fromUTF8(parentDir.c_str()) + ")";
            const bool isCurrent = currentProjectDir_.has_value() &&
                                   (p == *currentProjectDir_ || p.parent_path() == *currentProjectDir_);
            m.addItem(100 + i, label, true, isCurrent);
        }
        m.addSeparator();
        m.addItem(99, "Clear Recent Projects");
    }

    juce::Component::SafePointer<MainContainer> safeThis(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(anchorScreenBounds),
                    [safeThis](int res)
                    {
                        if (safeThis == nullptr || res <= 0)
                            return;
                        if (res == 1)
                        {
                            safeThis->openProjectDialog();
                        }
                        else if (res == 99)
                        {
                            safeThis->clearRecentProjects();
                        }
                        else if (res >= 100 && res < 100 + static_cast<int>(safeThis->recentProjects_.size()))
                        {
                            const auto pathToOpen = safeThis->recentProjects_[static_cast<std::size_t>(res - 100)];
                            safeThis->confirmDiscardUnsavedChanges("Open Recent Project", [safeThis, pathToOpen]()
                            {
                                if (safeThis != nullptr)
                                    safeThis->openProjectFile(pathToOpen);
                            });
                        }
                    });
}

void MainContainer::showSettingsDialog()
{
    class AudioSettingsPanel final : public juce::Component, private juce::Timer
    {
    public:
        AudioSettingsPanel(AudioEngine& engine, Song& song, std::function<void()> onPdcChanged)
            : engine_(engine),
              song_(song),
              onPdcChanged_(std::move(onPdcChanged)),
              selector_(engine.deviceManager(), 0, 32, 0, 2, false, false, true, false)
        {
            addAndMakeVisible(selector_);

            perfHeader_.setText("Real-Time DSP & Plugin Performance", juce::dontSendNotification);
            perfHeader_.setFont(Typography::label(true));
            perfHeader_.setColour(juce::Label::textColourId, Palette::text);
            addAndMakeVisible(perfHeader_);

            multiCoreToggle_.setButtonText("Multi-Core Instrument Processing (parallel VST3/AU synths across CPU cores)");
            multiCoreToggle_.setToggleState(engine_.pluginHost().isMultiCoreEnabled(), juce::dontSendNotification);
            multiCoreToggle_.setTooltip("Renders independent MIDI instrument tracks in parallel on real-time worker threads. "
                                        "Disable if a specific legacy plugin glitches when called from multiple threads.");
            multiCoreToggle_.onClick = [this]()
            {
                const bool on = multiCoreToggle_.getToggleState();
                engine_.pluginHost().setMultiCoreEnabled(on);
                auto prefs = LayoutManager::loadPreferences();
                prefs.multiCoreMidi = on;
                LayoutManager::savePreferences(prefs);
            };
            addAndMakeVisible(multiCoreToggle_);

            pdcToggle_.setButtonText("Automatic Plugin Delay Compensation (PDC)");
            pdcToggle_.setToggleState(song_.pdcEnabled(), juce::dontSendNotification);
            pdcToggle_.setTooltip("Aligns all tracks and buses to the highest plugin latency. "
                                  "Uncheck for zero-added-latency live MIDI keyboard playing through lookahead FX.");
            pdcToggle_.onClick = [this]()
            {
                const bool on = pdcToggle_.getToggleState();
                song_.setPdcEnabled(on);
                engine_.sequencer().setPdcEnabled(on);
                if (onPdcChanged_)
                    onPdcChanged_();
            };
            addAndMakeVisible(pdcToggle_);

            statusLabel_.setFont(Typography::small(true));
            statusLabel_.setColour(juce::Label::textColourId, Palette::accent);
            addAndMakeVisible(statusLabel_);

            tipLabel_.setText("Tip: Use 256-512 samples if heavy instruments or FX sound scratchy; use 64-128 samples for low-latency live playing.",
                              juce::dontSendNotification);
            tipLabel_.setFont(Typography::small(false));
            tipLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            addAndMakeVisible(tipLabel_);

            updateMetricsText();
            setSize(540, 560);
            startTimerHz(8);
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Palette::surface);
            const auto sepY = selector_.getBottom() + 6;
            g.setColour(Palette::gridLine);
            g.drawHorizontalLine(sepY, 14.0f, static_cast<float>(getWidth() - 14));
        }

        void resized() override
        {
            auto area = getLocalBounds();
            auto footer = area.removeFromBottom(142).reduced(16, 8);
            selector_.setBounds(area);

            footer.removeFromTop(4);
            perfHeader_.setBounds(footer.removeFromTop(20));
            footer.removeFromTop(4);
            multiCoreToggle_.setBounds(footer.removeFromTop(22));
            footer.removeFromTop(2);
            pdcToggle_.setBounds(footer.removeFromTop(22));
            footer.removeFromTop(6);
            statusLabel_.setBounds(footer.removeFromTop(18));
            footer.removeFromTop(2);
            tipLabel_.setBounds(footer.removeFromTop(28));
        }

    private:
        void timerCallback() override { updateMetricsText(); }

        void updateMetricsText()
        {
            auto* dev = engine_.deviceManager().getCurrentAudioDevice();
            const double sr = (dev != nullptr && dev->getCurrentSampleRate() > 0.0) ? dev->getCurrentSampleRate() : engine_.sampleRate();
            const int buf = (dev != nullptr) ? dev->getCurrentBufferSizeSamples() : 0;
            const double bufMs = (sr > 0.0) ? (static_cast<double>(buf) * 1000.0 / sr) : 0.0;
            const int inLat = engine_.inputLatencySamples();
            const int outLat = engine_.outputLatencySamples();
            const auto perf = engine_.performanceMetrics();
            const double rtMs = (sr > 0.0) ? (static_cast<double>(inLat + outLat + perf.pdcLatencySamples) * 1000.0 / sr) : 0.0;
            const int cpuPct = juce::roundToInt(perf.cpuLoad * 100.0f);

            juce::String text = juce::String(sr / 1000.0, 1) + " kHz   |   Buffer: " +
                                juce::String(buf) + " (" + juce::String(bufMs, 1) + " ms)   |   Round-Trip: " +
                                juce::String(rtMs, 1) + " ms";
            if (perf.pdcLatencySamples > 0)
                text += " (PDC " + juce::String(perf.pdcLatencySamples) + " smp)";
            text += "   |   DSP: " + juce::String(cpuPct) + "%";
            statusLabel_.setText(text, juce::dontSendNotification);
        }

        AudioEngine& engine_;
        Song& song_;
        std::function<void()> onPdcChanged_;
        juce::AudioDeviceSelectorComponent selector_;
        juce::Label perfHeader_;
        juce::ToggleButton multiCoreToggle_;
        juce::ToggleButton pdcToggle_;
        juce::Label statusLabel_;
        juce::Label tipLabel_;
    };

    auto* comp = new AudioSettingsPanel(engine_, song_, [this]()
    {
        if (patternView_ != nullptr)
        {
            patternView_->publishSnapshotQuick();
            if (auto* dock = patternView_->dockPanel())
                dock->refreshFromModel();
        }
        markDirty(true);
    });

    juce::DialogWindow::LaunchOptions opt;
    opt.dialogTitle = "Audio Settings";
    opt.content.setOwned(comp);
    opt.dialogBackgroundColour = Palette::surface;
    opt.escapeKeyTriggersCloseButton = true;
    opt.useNativeTitleBar = true;
    opt.resizable = false;
    opt.launchAsync();
}

void MainContainer::saveMidiRemotePreferences()
{
    auto prefs = LayoutManager::loadPreferences();
    prefs.mmcEnabled = engine_.midiRemote().isMmcEnabled();
    prefs.midiRemoteBindings = engine_.midiRemote().allBindings();
    LayoutManager::savePreferences(prefs);
}

void MainContainer::handleMidiRemoteEvent(const MidiRemoteEvent& ev)
{
    switch (ev.action)
    {
        case MidiRemoteAction::PlayToggle:
            if (transportBar_ != nullptr)
                transportBar_->triggerPlayToggle();
            break;
        case MidiRemoteAction::Play:
            if (transportBar_ != nullptr)
                transportBar_->triggerPlay();
            break;
        case MidiRemoteAction::Stop:
            if (transportBar_ != nullptr)
                transportBar_->triggerStop();
            break;
        case MidiRemoteAction::RecordToggle:
            if (transportBar_ != nullptr)
                transportBar_->triggerRecordToggle();
            break;
        case MidiRemoteAction::Rewind:
            if (transportBar_ != nullptr)
                transportBar_->triggerRewind();
            break;
        case MidiRemoteAction::LoopToggle:
            if (transportBar_ != nullptr)
                transportBar_->triggerLoopToggle();
            break;
        case MidiRemoteAction::MetronomeToggle:
            if (transportBar_ != nullptr)
                transportBar_->triggerMetronomeToggle();
            break;
        case MidiRemoteAction::CountInToggle:
            if (transportBar_ != nullptr)
                transportBar_->triggerCountInToggle();
            break;
        case MidiRemoteAction::Undo:
            performUndo();
            break;
        case MidiRemoteAction::Redo:
            performRedo();
            break;
        default:
            if (patternView_ != nullptr)
                patternView_->handleMidiRemoteAction(ev.action, ev.value);
            break;
    }
}

void MainContainer::showMidiSettingsDialog()
{
    class MidiSettingsPanel final : public juce::Component, private juce::Timer
    {
    public:
        MidiSettingsPanel(AudioEngine& engine, std::function<void()> onBindingsSaved)
            : engine_(engine), onBindingsSaved_(std::move(onBindingsSaved))
        {
            titleLabel_.setText("MIDI Input Devices", juce::dontSendNotification);
            titleLabel_.setFont(Typography::heading(true));
            titleLabel_.setColour(juce::Label::textColourId, Palette::text);
            addAndMakeVisible(titleLabel_);

            hintLabel_.setText("Enable MIDI keyboards/controllers to play armed MIDI tracks and trigger remote controls.",
                               juce::dontSendNotification);
            hintLabel_.setFont(Typography::small(false));
            hintLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            addAndMakeVisible(hintLabel_);

            refreshButton_.setButtonText("Refresh Devices");
            refreshButton_.onClick = [this]() { rebuildDeviceList(); };
            addAndMakeVisible(refreshButton_);

            deviceViewport_.setViewedComponent(&deviceListContainer_, false);
            deviceViewport_.setScrollBarsShown(true, false);
            addAndMakeVisible(deviceViewport_);

            mmcToggle_.setButtonText("Accept MMC Transport Controls (Universal MIDI Machine Control SysEx)");
            mmcToggle_.setToggleState(engine_.midiRemote().isMmcEnabled(), juce::dontSendNotification);
            mmcToggle_.onClick = [this]()
            {
                engine_.midiRemote().setMmcEnabled(mmcToggle_.getToggleState());
                if (onBindingsSaved_)
                    onBindingsSaved_();
            };
            addAndMakeVisible(mmcToggle_);

            remoteHeaderLabel_.setText("MIDI Remote Control & Learn", juce::dontSendNotification);
            remoteHeaderLabel_.setFont(Typography::heading(true));
            remoteHeaderLabel_.setColour(juce::Label::textColourId, Palette::text);
            addAndMakeVisible(remoteHeaderLabel_);

            remoteHintLabel_.setText("Click Learn and press a button, pad, knob, or fader on your MIDI controller (you can also right-click Transport buttons).",
                                     juce::dontSendNotification);
            remoteHintLabel_.setFont(Typography::small(false));
            remoteHintLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            addAndMakeVisible(remoteHintLabel_);

            clearAllBtn_.setButtonText("Clear All Mappings");
            clearAllBtn_.onClick = [this]()
            {
                engine_.midiRemote().cancelLearn();
                engine_.midiRemote().clearAllBindings();
                if (onBindingsSaved_)
                    onBindingsSaved_();
                syncRemoteRows();
            };
            addAndMakeVisible(clearAllBtn_);

            remoteViewport_.setViewedComponent(&remoteListContainer_, false);
            remoteViewport_.setScrollBarsShown(true, false);
            addAndMakeVisible(remoteViewport_);

            lastActivityCount_ = engine_.midiActivityCount();
            lastBindingRev_ = engine_.midiRemote().bindingRevision();
            rebuildDeviceList();
            buildRemoteRows();
            syncRemoteRows();
            setSize(560, 560);
            startTimerHz(20);
        }

        ~MidiSettingsPanel() override
        {
            stopTimer();
            engine_.midiRemote().cancelLearn();
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Palette::surface);

            // Live MIDI activity indicator badge in top-right
            const int ledR = 5;
            const float ledX = static_cast<float>(getWidth() - 118);
            const float ledY = 24.0f;
            const bool active = activityHoldTicks_ > 0;
            g.setColour(active ? juce::Colour(0xff22c55e) : Palette::panelHeader);
            g.fillEllipse(ledX - ledR, ledY - ledR, ledR * 2.0f, ledR * 2.0f);
            g.setColour(Palette::gridLine);
            g.drawEllipse(ledX - ledR, ledY - ledR, ledR * 2.0f, ledR * 2.0f, 1.0f);

            g.setFont(Typography::small(false));
            g.setColour(active ? Palette::text : Palette::textDim);
            g.drawText("MIDI In", static_cast<int>(ledX + 10), 15, 96, 18, juce::Justification::centredLeft);

            // Recessed frames around both viewports
            g.setColour(Palette::panelBackground);
            g.fillRoundedRectangle(deviceViewport_.getBounds().toFloat(), 4.0f);
            g.fillRoundedRectangle(remoteViewport_.getBounds().toFloat(), 4.0f);
            g.setColour(Palette::gridLine);
            g.drawRoundedRectangle(deviceViewport_.getBounds().toFloat(), 4.0f, 1.0f);
            g.drawRoundedRectangle(remoteViewport_.getBounds().toFloat(), 4.0f, 1.0f);

            if (deviceToggles_.empty())
            {
                g.setColour(Palette::textDim);
                g.setFont(Typography::body(false));
                g.drawText("No MIDI input devices detected. Connect a controller and click Refresh Devices.",
                           deviceViewport_.getBounds().reduced(12), juce::Justification::centred);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced(16);
            auto topRow = r.removeFromTop(22);
            titleLabel_.setBounds(topRow.withTrimmedRight(110));
            hintLabel_.setBounds(r.removeFromTop(18));
            r.removeFromTop(6);

            deviceViewport_.setBounds(r.removeFromTop(104));
            r.removeFromTop(6);

            auto devFooter = r.removeFromTop(24);
            refreshButton_.setBounds(devFooter.removeFromRight(124));
            mmcToggle_.setBounds(devFooter);

            r.removeFromTop(12);
            auto remHeaderRow = r.removeFromTop(24);
            clearAllBtn_.setBounds(remHeaderRow.removeFromRight(136));
            remoteHeaderLabel_.setBounds(remHeaderRow);
            remoteHintLabel_.setBounds(r.removeFromTop(18));
            r.removeFromTop(6);

            remoteViewport_.setBounds(r);
            layoutDeviceRows();
            layoutRemoteRows();
        }

    private:
        struct RemoteRow
        {
            MidiRemoteAction action = MidiRemoteAction::PlayToggle;
            std::unique_ptr<juce::Label> nameLabel;
            std::unique_ptr<juce::Label> bindingLabel;
            std::unique_ptr<juce::TextButton> learnButton;
            std::unique_ptr<juce::TextButton> clearButton;
        };

        void timerCallback() override
        {
            const auto count = engine_.midiActivityCount();
            if (count != lastActivityCount_)
            {
                lastActivityCount_ = count;
                activityHoldTicks_ = 6;
                repaint();
            }
            else if (activityHoldTicks_ > 0)
            {
                --activityHoldTicks_;
                if (activityHoldTicks_ == 0)
                    repaint();
            }

            const auto rev = engine_.midiRemote().bindingRevision();
            const auto learning = engine_.midiRemote().learningAction();
            if (rev != lastBindingRev_ || learning != lastLearning_)
            {
                lastBindingRev_ = rev;
                lastLearning_ = learning;
                syncRemoteRows();
            }
        }

        void rebuildDeviceList()
        {
            deviceToggles_.clear();
            deviceListContainer_.removeAllChildren();

            const auto devices = engine_.availableMidiInputs();
            for (const auto& info : devices)
            {
                auto toggle = std::make_unique<juce::ToggleButton>(info.name);
                toggle->setToggleState(engine_.isMidiInputEnabled(info.identifier), juce::dontSendNotification);
                const juce::String id = info.identifier;
                toggle->onClick = [this, id, btn = toggle.get()]() {
                    engine_.setMidiInputEnabled(id, btn->getToggleState());
                };
                deviceListContainer_.addAndMakeVisible(toggle.get());
                deviceToggles_.push_back(std::move(toggle));
            }
            layoutDeviceRows();
            repaint();
        }

        void layoutDeviceRows()
        {
            constexpr int kRowH = 26;
            const int w = std::max(200, deviceViewport_.getWidth() - 16);
            const int totalH = std::max(deviceViewport_.getHeight(), static_cast<int>(deviceToggles_.size()) * kRowH + 8);
            deviceListContainer_.setSize(w, totalH);
            int y = 4;
            for (auto& t : deviceToggles_)
            {
                t->setBounds(6, y, w - 12, kRowH - 2);
                y += kRowH;
            }
        }

        void buildRemoteRows()
        {
            remoteRows_.clear();
            remoteListContainer_.removeAllChildren();

            static constexpr MidiRemoteAction kShownActions[] = {
                MidiRemoteAction::RecordToggle,
                MidiRemoteAction::PlayToggle,
                MidiRemoteAction::Stop,
                MidiRemoteAction::Rewind,
                MidiRemoteAction::LoopToggle,
                MidiRemoteAction::MetronomeToggle,
                MidiRemoteAction::CountInToggle,
                MidiRemoteAction::Undo,
                MidiRemoteAction::Redo,
                MidiRemoteAction::PrevTrack,
                MidiRemoteAction::NextTrack,
                MidiRemoteAction::SelectedTrackMuteToggle,
                MidiRemoteAction::SelectedTrackSoloToggle,
                MidiRemoteAction::SelectedTrackArmToggle,
                MidiRemoteAction::SelectedTrackVolume,
                MidiRemoteAction::SelectedTrackPan,
                MidiRemoteAction::MasterVolume,
            };

            for (MidiRemoteAction act : kShownActions)
            {
                RemoteRow row;
                row.action = act;

                row.nameLabel = std::make_unique<juce::Label>();
                row.nameLabel->setText(juce::String::fromUTF8(MidiRemoteMapper::actionDisplayName(act)), juce::dontSendNotification);
                row.nameLabel->setFont(Typography::body(true));
                row.nameLabel->setColour(juce::Label::textColourId, Palette::text);
                remoteListContainer_.addAndMakeVisible(row.nameLabel.get());

                row.bindingLabel = std::make_unique<juce::Label>();
                row.bindingLabel->setFont(Typography::small(true));
                row.bindingLabel->setJustificationType(juce::Justification::centredRight);
                remoteListContainer_.addAndMakeVisible(row.bindingLabel.get());

                row.learnButton = std::make_unique<juce::TextButton>("Learn");
                row.learnButton->onClick = [this, act]()
                {
                    auto& rem = engine_.midiRemote();
                    if (rem.learningAction() == act)
                        rem.cancelLearn();
                    else
                        rem.armLearn(act);
                    syncRemoteRows();
                };
                remoteListContainer_.addAndMakeVisible(row.learnButton.get());

                row.clearButton = std::make_unique<juce::TextButton>("x");
                row.clearButton->setTooltip("Clear MIDI mapping");
                row.clearButton->onClick = [this, act]()
                {
                    engine_.midiRemote().clearBinding(act);
                    if (onBindingsSaved_)
                        onBindingsSaved_();
                    syncRemoteRows();
                };
                remoteListContainer_.addAndMakeVisible(row.clearButton.get());

                remoteRows_.push_back(std::move(row));
            }
        }

        void syncRemoteRows()
        {
            const auto learning = engine_.midiRemote().learningAction();
            for (auto& row : remoteRows_)
            {
                const bool isLearning = (learning == row.action);
                const auto binding = engine_.midiRemote().bindingFor(row.action);

                if (isLearning)
                {
                    row.bindingLabel->setText("Press controller...", juce::dontSendNotification);
                    row.bindingLabel->setColour(juce::Label::textColourId, Palette::accent);
                }
                else if (binding.has_value())
                {
                    row.bindingLabel->setText(juce::String::fromUTF8(MidiRemoteMapper::formatBindingLabel(*binding).c_str()),
                                              juce::dontSendNotification);
                    row.bindingLabel->setColour(juce::Label::textColourId, Palette::accent);
                }
                else
                {
                    row.bindingLabel->setText("Unassigned", juce::dontSendNotification);
                    row.bindingLabel->setColour(juce::Label::textColourId, Palette::textDim);
                }

                row.learnButton->setButtonText(isLearning ? "Cancel" : "Learn");
                row.learnButton->setToggleState(isLearning, juce::dontSendNotification);
                row.clearButton->setEnabled(binding.has_value());
            }
            clearAllBtn_.setEnabled(!engine_.midiRemote().allBindings().empty());
        }

        void layoutRemoteRows()
        {
            constexpr int kRowH = 30;
            const int w = std::max(280, remoteViewport_.getWidth() - 16);
            const int totalH = std::max(remoteViewport_.getHeight(), static_cast<int>(remoteRows_.size()) * kRowH + 8);
            remoteListContainer_.setSize(w, totalH);

            int y = 4;
            for (auto& row : remoteRows_)
            {
                auto r = juce::Rectangle<int>(8, y, w - 16, kRowH - 4);
                row.clearButton->setBounds(r.removeFromRight(24));
                r.removeFromRight(4);
                row.learnButton->setBounds(r.removeFromRight(68));
                r.removeFromRight(8);
                row.bindingLabel->setBounds(r.removeFromRight(145));
                r.removeFromRight(8);
                row.nameLabel->setBounds(r);
                y += kRowH;
            }
        }

        AudioEngine& engine_;
        std::function<void()> onBindingsSaved_;
        juce::Label titleLabel_;
        juce::Label hintLabel_;
        juce::TextButton refreshButton_;
        juce::ToggleButton mmcToggle_;
        juce::Viewport deviceViewport_;
        juce::Component deviceListContainer_;
        std::vector<std::unique_ptr<juce::ToggleButton>> deviceToggles_;

        juce::Label remoteHeaderLabel_;
        juce::Label remoteHintLabel_;
        juce::TextButton clearAllBtn_;
        juce::Viewport remoteViewport_;
        juce::Component remoteListContainer_;
        std::vector<RemoteRow> remoteRows_;

        std::uint64_t lastActivityCount_ = 0;
        std::uint64_t lastBindingRev_ = 0;
        std::optional<MidiRemoteAction> lastLearning_;
        int activityHoldTicks_ = 0;
    };

    auto* comp = new MidiSettingsPanel(engine_, [this]() { saveMidiRemotePreferences(); });
    juce::DialogWindow::LaunchOptions opt;
    opt.dialogTitle = "MIDI Settings & Remote Control";
    opt.content.setOwned(comp);
    opt.dialogBackgroundColour = Palette::surface;
    opt.escapeKeyTriggersCloseButton = true;
    opt.useNativeTitleBar = true;
    opt.resizable = false;
    opt.launchAsync();
}

void MainContainer::toggleVirtualMidiKeyboard()
{
    if (virtualKeyboardWindow_ != nullptr)
    {
        virtualKeyboardWindow_.reset();
        if (patternView_ != nullptr)
            patternView_->setVirtualKeyboardActive(false);
        menuItemsChanged();
        return;
    }

    virtualKeyboardWindow_ = std::make_unique<VirtualMidiKeyboardWindow>(
        engine_,
        [this]() {
            juce::MessageManager::callAsync([this]() {
                virtualKeyboardWindow_.reset();
                if (patternView_ != nullptr)
                    patternView_->setVirtualKeyboardActive(false);
                menuItemsChanged();
            });
        });
    if (patternView_ != nullptr)
    {
        patternView_->syncVirtualKeyboardTarget();
        patternView_->setVirtualKeyboardActive(true);
    }
    menuItemsChanged();
}

void MainContainer::findMissingSamplesDialog()
{
    int missing = 0;
    for (const auto& s : song_.samples())
        if (s.missing)
            ++missing;
    if (missing == 0)
    {
        showToast("No missing samples in this project");
        return;
    }

    juce::File initial = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    if (currentProjectDir_.has_value())
        initial = juce::File(juce::String::fromUTF8(currentProjectDir_->string().c_str())).getParentDirectory();

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Choose a folder to search for " + juce::String(missing) + " missing sample(s)", initial);
    fileChooser_->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
        [this, missing](const juce::FileChooser& fc) {
            const auto folder = fc.getResult();
            if (folder == juce::File{})
                return;
            const int found = ProjectSerializer::relinkMissingSamples(
                song_, stretchCache_, importer_, engine_.sampleRate(),
                std::filesystem::path(folder.getFullPathName().toStdString()));
            if (found > 0)
            {
                markDirty(true);
                updateAllViews();
            }
            showToast("Relinked " + juce::String(found) + " of " + juce::String(missing) + " missing samples",
                      found == 0);
        });
}

void MainContainer::collectAllAndSave()
{
    std::set<std::string> used;
    auto lower = [](const std::string& str) {
        return juce::String::fromUTF8(str.c_str()).toLowerCase().toStdString();
    };
    // Project-owned samples keep their names; reserve them first.
    for (const auto& s : song_.samples())
        if (s.sourcePath.empty())
            used.insert(lower(s.fileName));

    int collected = 0;
    std::vector<SampleId> ids;
    for (const auto& s : song_.samples())
        if (!s.sourcePath.empty() && !s.missing)
            ids.push_back(s.id);

    for (const auto id : ids)
    {
        Sample* s = song_.findSample(id);
        if (s == nullptr)
            continue;
        // Embedded audio is always written as WAV, so make the extension match.
        std::string stem = std::filesystem::path(s->fileName).stem().string();
        if (stem.empty())
            stem = s->name.empty() ? "Sample" : s->name;
        std::string candidate = stem + ".wav";
        for (int n = 2; used.count(lower(candidate)) > 0; ++n)
            candidate = stem + "_" + std::to_string(n) + ".wav";
        used.insert(lower(candidate));
        s->fileName = candidate;
        s->sourcePath.clear();
        ++collected;
    }

    markDirty(true);
    const bool needsLocation = !currentProjectDir_.has_value() || currentProjectIsAcidImport_;
    saveProjectDialog(needsLocation, [this, collected]() {
        showToast("Collected " + juce::String(collected) + " samples into the project folder");
    });
}

void MainContainer::showExportDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export Mixdown WAV",
        juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("mixdown.wav"), "*.wav", true);

    fileChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [this](const juce::FileChooser& fc) {
            const auto result = fc.getResult();
            if (result != juce::File{})
            {
                ExportOptions opt;
                opt.sampleRate = engine_.sampleRate();
                opt.bitsPerSample = 24;

                const std::filesystem::path dest(result.getFullPathName().toStdString());
                if (WavExporter::exportMixdown(song_, stretchCache_, opt, dest, nullptr, &engine_.pluginHost()))
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::MessageBoxIconType::InfoIcon, "Export Complete",
                        "Successfully exported WAV mixdown to:\n" + result.getFullPathName());
                }
            }
        });
}

void MainContainer::checkForUpdates(bool manualTrigger)
{
    const juce::String currentVersion = JUCE_APPLICATION_VERSION_STRING;
    if (manualTrigger)
        showToast("Checking for updates...");

    juce::Component::SafePointer<MainContainer> safeThis(this);
    updateChecker_.checkForUpdatesAsync(
        currentVersion, manualTrigger,
        [safeThis, currentVersion](const UpdateCheckResult& res)
        {
            if (safeThis == nullptr)
                return;

            if (res.status == UpdateCheckResult::Status::UpdateAvailable)
            {
                if (!res.manualTrigger)
                {
                    const auto prefs = LayoutManager::loadPreferences();
                    if (prefs.skippedUpdateVersion.isNotEmpty() &&
                        prefs.skippedUpdateVersion == res.latestTag)
                    {
                        return;
                    }
                }

                if (safeThis->updateBanner_ != nullptr)
                {
                    safeThis->updateBanner_->showRelease(res.latestTag, currentVersion, res.releaseUrl);
                    safeThis->resized();
                }
                if (res.manualTrigger)
                    safeThis->showToast("Update available: TramiLoop " + res.latestTag);
            }
            else if (res.status == UpdateCheckResult::Status::UpToDate)
            {
                if (res.manualTrigger)
                {
                    const juce::String curTag = juce::String(normalizeVersionTag(currentVersion.toStdString()));
                    safeThis->showToast("TramiLoop " + curTag + " is up to date");
                }
            }
            else if (res.manualTrigger)
            {
                safeThis->showToast("Could not check for updates", true);
            }
        });
}

void MainContainer::showToast(const juce::String& message, bool isError)
{
    toastOverlay_.show(message, isError);
}

namespace
{
struct MuteSoloSnapshot
{
    struct PatternState
    {
        PatternId id;
        std::vector<std::pair<bool, bool>> trackMS;
        std::vector<std::pair<bool, bool>> busMS;
    };
    std::vector<PatternState> patterns;
    std::vector<std::pair<bool, bool>> arrangerTrackMS;
};

MuteSoloSnapshot captureMuteSolo(Song& song)
{
    MuteSoloSnapshot snap;
    for (const auto& pat : song.patterns())
    {
        MuteSoloSnapshot::PatternState ps;
        ps.id = pat.id;
        ps.trackMS.reserve(pat.tracks.size());
        for (const auto& trk : pat.tracks)
            ps.trackMS.emplace_back(trk.muted, trk.solo);
        ps.busMS.reserve(pat.buses.size());
        for (const auto& bus : pat.buses)
            ps.busMS.emplace_back(bus.muted, bus.solo);
        snap.patterns.push_back(std::move(ps));
    }
    for (int i = 0; i < song.numArrangerTracks(); ++i)
    {
        if (const auto* trk = song.arrangerTrack(i))
            snap.arrangerTrackMS.emplace_back(trk->muted, trk->solo);
    }
    return snap;
}

void restoreMuteSolo(Song& song, const MuteSoloSnapshot& snap)
{
    for (const auto& ps : snap.patterns)
    {
        if (auto* pat = song.findPattern(ps.id))
        {
            const std::size_t n = std::min(pat->tracks.size(), ps.trackMS.size());
            for (std::size_t i = 0; i < n; ++i)
            {
                pat->tracks[i].muted = ps.trackMS[i].first;
                pat->tracks[i].solo = ps.trackMS[i].second;
            }
            const std::size_t nb = std::min(pat->buses.size(), ps.busMS.size());
            for (std::size_t i = 0; i < nb; ++i)
            {
                pat->buses[i].muted = ps.busMS[i].first;
                pat->buses[i].solo = ps.busMS[i].second;
            }
        }
    }
    const int arrCount = std::min(song.numArrangerTracks(), static_cast<int>(snap.arrangerTrackMS.size()));
    for (int i = 0; i < arrCount; ++i)
    {
        if (auto* trk = song.arrangerTrack(i))
        {
            trk->muted = snap.arrangerTrackMS[static_cast<std::size_t>(i)].first;
            trk->solo = snap.arrangerTrackMS[static_cast<std::size_t>(i)].second;
        }
    }
}
} // namespace

void MainContainer::performUndo()
{
    const float curPatZoomX = song_.patternZoomX();
    const float curPatZoomY = song_.patternZoomY();
    const float curArrZoomX = song_.arrangerZoomX();
    const float curArrZoomY = song_.arrangerZoomY();
    const auto muteSoloSnap = captureMuteSolo(song_);

    if (history_.undo(song_))
    {
        if (!undoAudioStack_.empty())
        {
            redoAudioStack_.push_back(stretchCache_.getRawBank());
            stretchCache_.restoreRawBank(std::move(undoAudioStack_.back()));
            undoAudioStack_.pop_back();
        }
        // Keep the user's current zoom level, mute/solo, and tool mode intact across undo
        song_.setPatternZoom(curPatZoomX, curPatZoomY);
        song_.setArrangerZoom(curArrZoomX, curArrZoomY);
        restoreMuteSolo(song_, muteSoloSnap);
        engine_.sequencer().setMasterVolume(song_.masterVolume());
        updateAllViews();
        showToast("Undo");
    }
}

void MainContainer::performRedo()
{
    const float curPatZoomX = song_.patternZoomX();
    const float curPatZoomY = song_.patternZoomY();
    const float curArrZoomX = song_.arrangerZoomX();
    const float curArrZoomY = song_.arrangerZoomY();
    const auto muteSoloSnap = captureMuteSolo(song_);

    if (history_.redo(song_))
    {
        if (!redoAudioStack_.empty())
        {
            undoAudioStack_.push_back(stretchCache_.getRawBank());
            stretchCache_.restoreRawBank(std::move(redoAudioStack_.back()));
            redoAudioStack_.pop_back();
        }
        // Keep the user's current zoom level, mute/solo, and tool mode intact across redo
        song_.setPatternZoom(curPatZoomX, curPatZoomY);
        song_.setArrangerZoom(curArrZoomX, curArrZoomY);
        restoreMuteSolo(song_, muteSoloSnap);
        engine_.sequencer().setMasterVolume(song_.masterVolume());
        updateAllViews();
        showToast("Redo");
    }
}

void MainContainer::updateAllViews()
{
    if (patternView_ != nullptr)
    {
        patternView_->setZoom(song_.patternZoomX(), song_.patternZoomY());
        if (!song_.patterns().empty())
            patternView_->setPattern(song_.patterns().front().id);
        patternView_->updateLengthSelector();
        patternView_->updateSampleSelector();
        patternView_->updateTrackHeaders();
        patternView_->republish();
    }

    if (transportBar_ != nullptr)
    {
        if (patternView_ != nullptr)
            transportBar_->setLoopRange(patternView_->loopStartStep(), patternView_->loopEndStep(), false);
        transportBar_->updateDisplay();
    }
    updateWindowTitle();
    menuItemsChanged();
}

bool MainContainer::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const bool isCmdOrCtrl = mods.isCommandDown() || mods.isCtrlDown();

    if (isCmdOrCtrl && key.isKeyCode('Z'))
    {
        if (mods.isShiftDown())
            performRedo();
        else
            performUndo();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('Y'))
    {
        performRedo();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('N'))
    {
        newProjectDialog();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('S'))
    {
        saveProjectDialog(mods.isShiftDown(), {}, !mods.isShiftDown());
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('O'))
    {
        openProjectDialog();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('E'))
    {
        showExportDialog();
        return true;
    }

    if (isCmdOrCtrl && (key.getKeyCode() == '/' || key.getTextCharacter() == '/'))
    {
        showKeyboardShortcutsDialog();
        return true;
    }

    if (isCmdOrCtrl && key.isKeyCode('K'))
    {
        toggleVirtualMidiKeyboard();
        return true;
    }

    if (isCmdOrCtrl && key.getTextCharacter() == ',')
    {
        showSettingsDialog();
        return true;
    }

    // When the floating Virtual MIDI Keyboard is open, forward bare musical-typing keys to it
    // (unless a TextEditor is focused or Cmd/Ctrl/Alt is held) so clicking Play/Record in the
    // main window never prevents playing notes or accidentally activates timeline tools like Split ('S').
    if (!isCmdOrCtrl && !mods.isAltDown() &&
        virtualKeyboardWindow_ != nullptr && virtualKeyboardWindow_->isVisible())
    {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (dynamic_cast<juce::TextEditor*>(focused) == nullptr)
        {
            if (virtualKeyboardWindow_->handleForwardedKeyPressed(key))
                return true;
        }
    }

    if (patternView_ != nullptr)
        return patternView_->keyPressed(key);

    return false;
}

bool MainContainer::keyStateChanged(bool isKeyDown)
{
    if (virtualKeyboardWindow_ != nullptr && virtualKeyboardWindow_->isVisible())
    {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (dynamic_cast<juce::TextEditor*>(focused) == nullptr)
        {
            if (virtualKeyboardWindow_->handleForwardedKeyStateChanged(isKeyDown))
                return true;
        }
    }
    return juce::Component::keyStateChanged(isKeyDown);
}

void MainContainer::paint(juce::Graphics& g)
{
    g.fillAll(Palette::background);
}

void MainContainer::resized()
{
#if JUCE_MAC
    constexpr int kMenuBarHeight = 0;
#else
    constexpr int kMenuBarHeight = 24;
#endif
    constexpr int kBottomBarHeight = 48;
    const int mainW = getWidth();

#if !JUCE_MAC
    if (menuBar_ != nullptr)
        menuBar_->setBounds(0, 0, mainW, kMenuBarHeight);
#endif

    // Bottom transport bar
    if (transportBar_ != nullptr)
        transportBar_->setBounds(0, getHeight() - kBottomBarHeight, mainW, kBottomBarHeight);

    // Optional GitHub update notification banner
    int contentY = kMenuBarHeight;
    if (updateBanner_ != nullptr && updateBanner_->isVisible())
    {
        constexpr int kUpdateBannerHeight = 34;
        updateBanner_->setBounds(0, contentY, mainW, kUpdateBannerHeight);
        contentY += kUpdateBannerHeight;
    }

    // Main workspace area (no redundant top bar — single clean workspace toolbar in PatternView)
    const int contentH = std::max(0, getHeight() - contentY - kBottomBarHeight);

    if (patternView_ != nullptr)
        patternView_->setBounds(0, contentY, mainW, contentH);

    // Toast notification overlay (floating above transport bar)
    const int toastW = std::clamp(320, 200, std::max(200, mainW - 40));
    constexpr int toastH = 34;
    toastOverlay_.setBounds((mainW - toastW) / 2, getHeight() - kBottomBarHeight - toastH - 10, toastW, toastH);
    toastOverlay_.toFront(true);
}

} // namespace trami
