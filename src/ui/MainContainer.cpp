#include "ui/MainContainer.h"
#include "BinaryData.h"
#include "io/AcidProjectReader.h"
#include "io/MidiFileIO.h"
#include "model/Version.h"
#include "ui/TramiLookAndFeel.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <set>

namespace trami
{

class MainContainer::FloatingTransportWindow final : public juce::DocumentWindow
{
public:
    FloatingTransportWindow(std::function<void()> onClose, std::function<bool(const juce::KeyPress&)> onKey)
        : juce::DocumentWindow("TramiLoop - Transport", Palette::background,
                               juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
          onClose_(std::move(onClose)),
          onKey_(std::move(onKey))
    {
        setUsingNativeTitleBar(true);
        setAlwaysOnTop(true);
        setResizable(true, false);
        setResizeLimits(1060, TransportBar::kHeight, 2600, TransportBar::kHeight + 80);
        setWantsKeyboardFocus(false);
    }

    void closeButtonPressed() override
    {
        if (onClose_)
            onClose_();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (onKey_ && onKey_(key))
            return true;
        return juce::DocumentWindow::keyPressed(key);
    }

private:
    std::function<void()> onClose_;
    std::function<bool(const juce::KeyPress&)> onKey_;
};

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
    patternView_->setOnSaveProject([this]() { saveProjectDialog(false, {}, false); });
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
    transportBar_->setOnOpenAudioSettings([this]() { showSettingsDialog(); });
    transportBar_->setOnOpenMidiSettings([this]() { showMidiSettingsDialog(); });
    transportBar_->setOnRemoteBindingsEdited([this]() { saveMidiRemotePreferences(); });
    transportBar_->setOnDockModeRequested([this](TransportBar::DockMode mode) { setTransportDockMode(mode); });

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
    if (floatingTransportWindow_ != nullptr)
    {
        floatingTransportWindow_->clearContentComponent();
        floatingTransportWindow_.reset();
    }
    if (patternView_ != nullptr)
    {
        patternView_->setTopDockedTransportBar(nullptr, 0);
        if (patternView_->dockPanel() != nullptr)
            patternView_->dockPanel()->closeAllFloatingWindowsForShutdown();
    }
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
        menu.addItem(kMenuFileImportMidi, "Import MIDI File (.mid)...");
        menu.addSeparator();
        menu.addItem(kMenuFileExport, "Export Audio...\t" + mod + "E");
        menu.addItem(kMenuFileExportMidi, "Export MIDI File (.mid)...");
        menu.addItem(kMenuFileExportPortable, "Export Portable Project (.trami-zip)...");
    }
    else if (topLevelMenuIndex == 1) // Edit
    {
        menu.addItem(kMenuEditUndo, "Undo\t" + mod + "Z", history_.canUndo());
        menu.addItem(kMenuEditRedo, "Redo\t" + mod + "Shift+Z", history_.canRedo());
        menu.addSeparator();
        menu.addItem(kMenuEditAddTrack, "Add Audio Track");
        menu.addItem(kMenuEditAddMidiTrack, "Add MIDI Track");
        menu.addSeparator();
        menu.addItem(kMenuEditAutoCrossfade, "Auto-Crossfade", true, song_.autoCrossfadeEnabled());
        menu.addItem(kMenuEditEnvelopeLock, "Envelope Lock", true, song_.envelopeLockEnabled());
        menu.addItem(kMenuEditRippleEdit, "Ripple Edit", true, song_.rippleEditEnabled());
    }
    else if (topLevelMenuIndex == 2) // View
    {
        const bool dockVisible = (patternView_ != nullptr && patternView_->isDockVisible());
        const bool followOn = (patternView_ != nullptr && patternView_->isFollowPlayheadEnabled());
        const bool vkbOpen = (virtualKeyboardWindow_ != nullptr && virtualKeyboardWindow_->isVisible());
        menu.addItem(kMenuViewDock, "Bottom Dock\tB", true, dockVisible);
        menu.addItem(kMenuViewFollow, "Follow Playhead\tF", true, followOn);
        menu.addItem(kMenuViewVirtualKeyboard, "Virtual MIDI Keyboard\t" + mod + "K", true, vkbOpen);

        // Waveform Scale submenu
        {
            juce::PopupMenu waveMenu;
            const double curGain = (patternView_ != nullptr) ? static_cast<double>(patternView_->waveformScale()) : 1.0;
            static constexpr double kScales[] = {0.5, 1.0, 1.5, 2.0, 3.0, 4.0};
            for (int i = 0; i < static_cast<int>(std::size(kScales)); ++i)
            {
                const juce::String lbl = juce::String(kScales[i], 1) + "x" + (kScales[i] == 1.0 ? " (Default)" : "");
                waveMenu.addItem(kMenuViewWaveScaleBase + i, lbl, patternView_ != nullptr, std::abs(curGain - kScales[i]) < 0.08);
            }
            menu.addSubMenu("Waveform Scale", waveMenu);
        }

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

        menu.addSeparator();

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

        // Transport Bar position submenu
        juce::PopupMenu transportMenu;
        transportMenu.addItem(kMenuViewTransportBottom, "Dock at Bottom", true,
                              transportDockMode_ == TransportBar::DockMode::Bottom);
        transportMenu.addItem(kMenuViewTransportTop, "Dock Below Top Toolbar", true,
                              transportDockMode_ == TransportBar::DockMode::TopBelowToolbar);
        transportMenu.addSeparator();
        transportMenu.addItem(kMenuViewTransportFloating, "Detach to Floating Window", true,
                              transportDockMode_ == TransportBar::DockMode::Floating);
        menu.addSubMenu("Transport Bar", transportMenu);

        // Stored User View Layouts submenu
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
    }
    else if (topLevelMenuIndex == 4) // Help
    {
        menu.addItem(kMenuHelpShortcuts, "Keyboard Shortcuts...\t" + mod + "/");
        menu.addItem(kMenuHelpDocs, "User Guide & Website...");
        menu.addItem(kMenuHelpReportBug, "Report a Bug / Request a Feature...");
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
        case kMenuFileSave:      saveProjectDialog(false, {}, false); break;
        case kMenuFileSaveAs:    saveProjectDialog(true); break;
        case kMenuFileRename:    renameProjectDialog(); break;
        case kMenuFileExport:         showExportDialog(); break;
        case kMenuFileImportMidi:     importMidiFileDialog(); break;
        case kMenuFileExportMidi:     exportMidiFileDialog(); break;
        case kMenuFileExportPortable: exportPortableArchiveDialog(); break;
        case kMenuFileCollect:        collectAllAndSave(); break;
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
        case kMenuEditAutoCrossfade:
        {
            const bool on = !song_.autoCrossfadeEnabled();
            song_.setAutoCrossfadeEnabled(on);
            if (patternView_ != nullptr)
            {
                patternView_->syncToolbarTogglesFromSong();
                patternView_->repaintGrid();
            }
            showToast(on ? "Auto-Crossfade: ON" : "Auto-Crossfade: OFF");
            menuItemsChanged();
            break;
        }
        case kMenuEditEnvelopeLock:
        {
            const bool on = !song_.envelopeLockEnabled();
            song_.setEnvelopeLockEnabled(on);
            if (patternView_ != nullptr)
                patternView_->syncToolbarTogglesFromSong();
            showToast(on ? "Envelope Lock: ON" : "Envelope Lock: OFF");
            menuItemsChanged();
            break;
        }
        case kMenuEditRippleEdit:
        {
            const bool on = !song_.rippleEditEnabled();
            song_.setRippleEditEnabled(on);
            if (patternView_ != nullptr)
                patternView_->syncToolbarTogglesFromSong();
            showToast(on ? "Ripple Edit: ON" : "Ripple Edit: OFF");
            menuItemsChanged();
            break;
        }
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
        case kMenuViewTransportBottom:
            setTransportDockMode(TransportBar::DockMode::Bottom);
            break;
        case kMenuViewTransportTop:
            setTransportDockMode(TransportBar::DockMode::TopBelowToolbar);
            break;
        case kMenuViewTransportFloating:
            setTransportDockMode(TransportBar::DockMode::Floating);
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
        case kMenuHelpDocs:      juce::URL("https://tramiloop.com").launchInDefaultBrowser(); break;
        case kMenuHelpReportBug: juce::URL("https://github.com/bischoffdev/trami-loop/issues").launchInDefaultBrowser(); break;
        case kMenuHelpCheckUpdates: checkForUpdates(true); break;
        case kMenuHelpAbout: showAboutDialog(); break;
        case kMenuFileRecentClear: clearRecentProjects(); break;
        default:
        {
            if (menuItemID >= kMenuViewWaveScaleBase && menuItemID < kMenuViewWaveScaleBase + 6)
            {
                static constexpr float kScales[] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f};
                const float v = kScales[menuItemID - kMenuViewWaveScaleBase];
                if (patternView_ != nullptr)
                    patternView_->setWaveformScale(v);
                showToast("Waveform Scale: " + juce::String(v, 1) + "x");
                menuItemsChanged();
            }
            else if (menuItemID >= kMenuFileRecentBase && menuItemID < kMenuFileRecentBase + 16)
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
    engine_.setMidiDeviceProfiles(prefs.midiDeviceProfiles);
    song_.setAutoCrossfadeEnabled(prefs.autoCrossfade);
    song_.setEnvelopeLockEnabled(prefs.envelopeLock);
    song_.setRippleEditEnabled(prefs.rippleEdit);

    if (transportBar_ != nullptr)
    {
        transportBar_->setCountInEnabled(prefs.preCountEnabled);
        const auto savedMode = static_cast<TransportBar::DockMode>(std::clamp(prefs.transportDockMode, 0, 2));
        if (!prefs.transportFloatingBounds.isEmpty())
            lastTransportFloatingBounds_ = prefs.transportFloatingBounds;
        if (savedMode != TransportBar::DockMode::Bottom)
            setTransportDockMode(savedMode, prefs.transportFloatingBounds.isEmpty()
                                                ? std::nullopt
                                                : std::optional<juce::Rectangle<int>>(prefs.transportFloatingBounds));
    }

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
            dock->explorer().setFavoriteFolders(prefs.explorerFavorites);
            dock->explorer().setPreviewVolume(prefs.previewVolume);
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
    prefs.midiDeviceProfiles = engine_.midiDeviceProfiles();
    prefs.autoCrossfade = song_.autoCrossfadeEnabled();
    prefs.envelopeLock = song_.envelopeLockEnabled();
    prefs.rippleEdit = song_.rippleEditEnabled();
    if (transportBar_ != nullptr)
    {
        prefs.preCountEnabled = transportBar_->isCountInEnabled();
        prefs.transportDockMode = static_cast<int>(transportDockMode_);
        if (floatingTransportWindow_ != nullptr)
            lastTransportFloatingBounds_ = floatingTransportWindow_->getBounds();
        prefs.transportFloatingBounds = lastTransportFloatingBounds_;
    }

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
            prefs.explorerFavorites = exp.favoriteFolders();
            prefs.explorerAutoPreview = exp.isAutoPreviewEnabled();
            prefs.explorerSyncPreview = exp.isSyncPreviewEnabled();
            prefs.explorerTreeWidth = exp.treeWidth();
            prefs.previewVolume = exp.previewVolume();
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
        explicit AboutPanel(AudioEngine& engine)
            : engine_(engine),
              icon_(juce::ImageCache::getFromMemory(BinaryData::icon128_png, BinaryData::icon128_pngSize)),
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

            copySysInfoBtn_.setButtonText("Copy System Info");
            copySysInfoBtn_.setTooltip("Copy TramiLoop version, OS, and audio device settings for bug reports");
            copySysInfoBtn_.onClick = [this]()
            {
                juce::String info;
                info << "TramiLoop v" << versionStr_ << "\n";
                info << "OS: " << juce::SystemStats::getOperatingSystemName() << " ("
                     << (juce::SystemStats::isOperatingSystem64Bit() ? "64-bit" : "32-bit") << ")\n";
                info << "CPU: " << juce::SystemStats::getCpuModel() << " ("
                     << juce::SystemStats::getNumCpus() << " cores)\n";
                if (auto* dev = engine_.deviceManager().getCurrentAudioDevice())
                {
                    info << "Audio: " << dev->getName() << " @ " << engine_.sampleRate() << " Hz, "
                         << dev->getCurrentBufferSizeSamples() << " samples";
                }
                else
                {
                    info << "Audio: " << engine_.sampleRate() << " Hz";
                }
                juce::SystemClipboard::copyTextToClipboard(info);
                copySysInfoBtn_.setButtonText("Copied!");
            };
            addAndMakeVisible(copySysInfoBtn_);

            // Scrollable Changelog viewer (parsed from embedded CHANGELOG.md)
            changelogEditor_.setMultiLine(true, true);
            changelogEditor_.setReadOnly(true);
            changelogEditor_.setScrollbarsShown(true);
            changelogEditor_.setCaretVisible(false);
            changelogEditor_.setPopupMenuEnabled(true);
            changelogEditor_.setLineSpacing(1.38f);
            changelogEditor_.setIndents(12, 10);
            changelogEditor_.setColour(juce::TextEditor::backgroundColourId, Palette::surface);
            changelogEditor_.setColour(juce::TextEditor::outlineColourId, Palette::gridLine);
            changelogEditor_.setColour(juce::TextEditor::focusedOutlineColourId, Palette::gridLine);
            changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::text);
            populateFormattedChangelog();
            addAndMakeVisible(changelogEditor_);

            setSize(640, 600);
        }

        void paint(juce::Graphics& g) override
        {
            const auto bounds = getLocalBounds().toFloat();
            g.fillAll(Palette::background);

            // Header area
            if (icon_.isValid())
            {
                g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
                g.drawImage(icon_, juce::Rectangle<float>(24.0f, 20.0f, 60.0f, 60.0f),
                            juce::RectanglePlacement::centred);
            }

            const int tx = 100;
            g.setColour(Palette::ink());
            g.setFont(Typography::bold(22.0f));
            g.drawText("TramiLoop", tx, 20, 160, 28, juce::Justification::centredLeft, false);

            if (versionStr_.isNotEmpty())
            {
                const juce::String verText = "v" + versionStr_;
                g.setFont(Typography::small(true));
                const int pillW = std::max(50, static_cast<int>(verText.length()) * 7 + 14);
                const juce::Rectangle<float> pillRect(static_cast<float>(tx + 124), 24.0f, static_cast<float>(pillW), 20.0f);
                g.setColour(Palette::accent.withAlpha(0.22f));
                g.fillRoundedRectangle(pillRect, 5.0f);
                g.setColour(Palette::accent.withAlpha(0.65f));
                g.drawRoundedRectangle(pillRect, 5.0f, 1.0f);
                g.setColour(Palette::accent.brighter(Palette::isLight() ? -0.15f : 0.25f));
                g.drawText(verText, pillRect.toNearestInt(), juce::Justification::centred, false);
            }

            g.setColour(Palette::textDim);
            g.setFont(Typography::regular(12.5f));
            g.drawText("Multitrack Audio & MIDI Loop DAW", tx, 48, 360, 18, juce::Justification::centredLeft, false);

            g.setColour(Palette::text);
            g.setFont(Typography::bold(12.0f));
            g.drawText("by Benjamin Bischoff (bischoffdev)", tx, 67, 360, 18, juce::Justification::centredLeft, false);

            // Links section labels
            g.setColour(Palette::textDim);
            g.setFont(Typography::small(false));
            g.drawText("Website:", 24, 98, 72, 18, juce::Justification::centredLeft, false);
            g.drawText("GitHub:", 24, 118, 72, 18, juce::Justification::centredLeft, false);

            // License card
            const juce::Rectangle<float> card(24.0f, 146.0f, bounds.getWidth() - 48.0f, 88.0f);
            g.setColour(Palette::surface);
            g.fillRoundedRectangle(card, 7.0f);
            g.setColour(Palette::gridLine);
            g.drawRoundedRectangle(card, 7.0f, 1.0f);

            const int cx = 36;
            const int cw = static_cast<int>(card.getWidth()) - 24;
            g.setColour(Palette::ink());
            g.setFont(Typography::bold(12.0f));
            g.drawText("License", cx, 153, cw, 16, juce::Justification::centredLeft, false);

            g.setColour(Palette::text);
            g.setFont(Typography::small(false));
            g.drawFittedText("Licensed under the GNU Affero General Public License v3.0 (AGPL-3.0).\n"
                             "Built with JUCE (AGPLv3), Rubber Band Library (GPLv2+), and LAME (LGPLv2).",
                             cx, 171, cw, 34, juce::Justification::topLeft, 2);

            // Changelog section header
            g.setColour(Palette::ink());
            g.setFont(Typography::bold(13.0f));
            g.drawText("Changelog", 24, 246, static_cast<int>(bounds.getWidth()) - 48, 20,
                       juce::Justification::centredLeft, false);
        }

        void resized() override
        {
            const int w = getWidth();
            const int h = getHeight();
            websiteLink_.setBounds(96, 98, std::max(100, w - 120), 18);
            githubLink_.setBounds(96, 118, std::max(100, w - 120), 18);
            licenseLink_.setBounds(36, 208, 240, 18);
            copySysInfoBtn_.setBounds(w - 156, 244, 132, 22);
            changelogEditor_.setBounds(24, 270, std::max(120, w - 48), std::max(80, h - 290));
        }

    private:
        void populateFormattedChangelog()
        {
            const juce::String raw = juce::String::fromUTF8(BinaryData::CHANGELOG_md, BinaryData::CHANGELOG_mdSize);
            juce::StringArray lines;
            lines.addLines(raw);

            const auto verFont = Typography::bold(15.5f);
            const auto dateFont = Typography::regular(12.0f);
            const auto secFont = Typography::bold(11.5f);
            const auto bodyFont = Typography::regular(12.5f);
            const auto boldBodyFont = Typography::bold(12.5f);
            const auto sepFont = Typography::regular(9.0f);

            const juce::Colour addedCol(0xff34d399);
            const juce::Colour changedCol(0xff38bdf8);
            const juce::Colour fixedCol(0xfffbbf24);

            bool seenFirstVersion = false;
            bool seenSectionInVersion = false;

            for (const auto& rawLine : lines)
            {
                const int leadingSpaces = rawLine.length() - rawLine.trimStart().length();
                const juce::String line = rawLine.trim();
                if (line.isEmpty())
                    continue;
                if (line.startsWith("# ") && !seenFirstVersion)
                    continue;
                if (!seenFirstVersion && !line.startsWith("## "))
                    continue;

                if (line.startsWith("## "))
                {
                    if (seenFirstVersion)
                    {
                        changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::gridLine);
                        changelogEditor_.setFont(sepFont);
                        changelogEditor_.insertTextAtCaret(juce::String::fromUTF8("\n\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\n\n"));
                    }
                    seenFirstVersion = true;
                    seenSectionInVersion = false;

                    juce::String heading = line.substring(3).replace("[", "").replace("]", "");
                    const int dashPos = heading.indexOf(" - ");
                    if (dashPos > 0)
                    {
                        const juce::String ver = "v" + heading.substring(0, dashPos).trim();
                        const juce::String date = heading.substring(dashPos + 3).trim();
                        changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::accent);
                        changelogEditor_.setFont(verFont);
                        changelogEditor_.insertTextAtCaret(ver);
                        changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::textDim);
                        changelogEditor_.setFont(dateFont);
                        changelogEditor_.insertTextAtCaret(juce::String::fromUTF8("   \xc2\xb7   ") + date + "\n");
                    }
                    else
                    {
                        changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::accent);
                        changelogEditor_.setFont(verFont);
                        changelogEditor_.insertTextAtCaret(heading + "\n");
                    }
                }
                else if (line.startsWith("### "))
                {
                    if (seenSectionInVersion)
                    {
                        changelogEditor_.setFont(sepFont);
                        changelogEditor_.insertTextAtCaret("\n");
                    }
                    seenSectionInVersion = true;

                    const juce::String secName = line.substring(4).trim();
                    juce::Colour secCol = Palette::ink();
                    if (secName.equalsIgnoreCase("Added"))        secCol = addedCol;
                    else if (secName.equalsIgnoreCase("Changed")) secCol = changedCol;
                    else if (secName.equalsIgnoreCase("Fixed"))   secCol = fixedCol;

                    changelogEditor_.setColour(juce::TextEditor::textColourId, secCol);
                    changelogEditor_.setFont(secFont);
                    changelogEditor_.insertTextAtCaret(secName.toUpperCase() + "\n");
                }
                else if (line.startsWith("- "))
                {
                    juce::String item = line.substring(2);
                    const bool isSub = (leadingSpaces >= 2);
                    changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::textDim);
                    changelogEditor_.setFont(bodyFont);
                    changelogEditor_.insertTextAtCaret(isSub ? juce::String::fromUTF8("    \xe2\x97\xa6 ")
                                                             : juce::String::fromUTF8("  \xe2\x80\xa2 "));

                    // Render **bold** lead-in cleanly
                    if (item.startsWith("**"))
                    {
                        const int endBold = item.indexOf(2, "**");
                        if (endBold > 2)
                        {
                            changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::ink());
                            changelogEditor_.setFont(boldBodyFont);
                            changelogEditor_.insertTextAtCaret(item.substring(2, endBold));
                            item = item.substring(endBold + 2);
                        }
                    }

                    // Strip remaining inline markdown markers for clean display
                    item = item.replace("**", "").replace("`", "").replace("*", "");
                    changelogEditor_.setColour(juce::TextEditor::textColourId, Palette::text);
                    changelogEditor_.setFont(bodyFont);
                    changelogEditor_.insertTextAtCaret(item + "\n");
                }
            }

            changelogEditor_.setCaretPosition(0);
        }

        AudioEngine& engine_;
        juce::Image icon_;
        juce::String versionStr_;
        juce::TextEditor changelogEditor_;
        juce::TextButton copySysInfoBtn_;
        juce::HyperlinkButton websiteLink_;
        juce::HyperlinkButton githubLink_;
        juce::HyperlinkButton licenseLink_;
    };

    juce::DialogWindow::LaunchOptions opt;
    opt.dialogTitle = "About TramiLoop";
    opt.content.setOwned(new AboutPanel(engine_));
    opt.dialogBackgroundColour = Palette::background;
    opt.escapeKeyTriggersCloseButton = true;
    opt.useNativeTitleBar = true;
    opt.resizable = true;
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
            props.set(name, static_cast<int>(Palette::invertLightness(juce::Colour(argb)).getARGB()));
        }
    }
    if (auto* ed = dynamic_cast<juce::TextEditor*>(&c))
        ed->applyColourToAllText(ed->findColour(juce::TextEditor::textColourId), true);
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
    auto relayoutTree = [](auto& self, juce::Component& comp) -> void {
        comp.resized();
        for (int ci = 0; ci < comp.getNumChildComponents(); ++ci)
            if (auto* child = comp.getChildComponent(ci))
                self(self, *child);
    };
    for (int i = 0; i < desktop.getNumComponents(); ++i)
    {
        if (auto* top = desktop.getComponent(i))
        {
            top->sendLookAndFeelChange();
            relayoutTree(relayoutTree, *top);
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
    {
        if (auto* top = desktop.getComponent(i))
        {
            top->sendLookAndFeelChange();
            top->repaint();
        }
    }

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

    auto doCreateBlankProject = [this]()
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
        const auto songPattern = song_.addPattern("Unnamed Song", 1);

        stretchCache_.clear();
        currentProjectDir_.reset();
        currentProjectName_ = "Unnamed Song";
        currentProjectIsAcidImport_ = false;
        history_.clear();
        undoAudioStack_.clear();
        redoAudioStack_.clear();

        engine_.sequencer().setMasterVolume(song_.masterVolume());
        markDirty(false);

        patternView_->setPattern(songPattern, true);
        updateAllViews();
        updateWindowTitle();
        patternView_->fitZoomToProject(8, 32);
        showToast("New project created");
    };

    if (isDirty_ || hasContent)
    {
        confirmDiscardUnsavedChanges("New Project", std::move(doCreateBlankProject));
    }
    else
    {
        doCreateBlankProject();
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
            std::optional<std::string> prevPatternName;
            if (!song_.patterns().empty())
            {
                const auto& pat = song_.patterns().front();
                const std::string folderName = currentProjectDir_->filename().string();
                if (!folderName.empty() &&
                    (pat.name.empty() || pat.name == "Unnamed Song" || pat.name == "Untitled Project"))
                {
                    prevPatternName = pat.name;
                    song_.renamePattern(pat.id, folderName);
                }
            }
            if (ProjectSerializer::saveProject(song_, stretchCache_, *currentProjectDir_))
            {
                if (prevPatternName.has_value())
                {
                    currentProjectName_ = juce::String::fromUTF8(currentProjectDir_->filename().string().c_str());
                    if (patternView_ != nullptr)
                        patternView_->updateLengthSelector();
                    updateWindowTitle();
                }
                markDirty(false);
                addRecentProject(ProjectSerializer::projectFilePath(*currentProjectDir_));
                showToast("Project saved");
                if (onSaved)
                    onSaved();
            }
            else
            {
                if (prevPatternName.has_value() && !song_.patterns().empty())
                    song_.renamePattern(song_.patterns().front().id, *prevPatternName);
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

                const std::string savedName = dir.filename().string();
                std::optional<std::string> prevPatternName;
                if (!song_.patterns().empty() && !savedName.empty())
                {
                    const auto& pat = song_.patterns().front();
                    const bool shouldSyncSongName =
                        pat.name.empty() || pat.name == "Unnamed Song" || pat.name == "Untitled Project" ||
                        pat.name == currentProjectName_.toStdString();
                    if (shouldSyncSongName)
                    {
                        prevPatternName = pat.name;
                        song_.renamePattern(pat.id, savedName);
                    }
                }

                if (ProjectSerializer::saveProject(song_, stretchCache_, dir))
                {
                    currentProjectDir_ = dir;
                    currentProjectName_ = juce::String::fromUTF8(savedName.c_str());
                    currentProjectIsAcidImport_ = false;
                    if (patternView_ != nullptr)
                        patternView_->updateLengthSelector();
                    markDirty(false);
                    addRecentProject(ProjectSerializer::projectFilePath(dir));
                    updateWindowTitle();
                    showToast("Project saved: " + currentProjectName_);
                    if (onSaved)
                        onSaved();
                }
                else
                {
                    if (prevPatternName.has_value() && !song_.patterns().empty())
                        song_.renamePattern(song_.patterns().front().id, *prevPatternName);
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
            "Open project (*.trami, *.trami-zip, *.acd, *.acd-zip, *.acp, *.acp-zip)", initialLoc,
            "*.trami;*.trami-zip;*.acd;*.acd-zip;*.acp;*.acp-zip", true);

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

    if (MidiFileIO::isMidiFile(chosen))
    {
        importMidiFile(chosen, 0);
        return;
    }

    // Handle portable self-contained .trami-zip project archives
    {
        const auto ext = juce::String::fromUTF8(chosen.extension().string().c_str()).toLowerCase();
        if (ext == ".trami-zip")
        {
            if (engine_.recorder().state() != RecordState::Idle)
                engine_.recorder().stop();
            engine_.sequencer().requestPlaying(false);
            engine_.sequencer().requestRewind();
            engine_.sequencer().stopPreview();
            engine_.pluginHost().clearAllChains();

            const std::string stem = chosen.stem().string().empty() ? std::string("ImportedProject") : chosen.stem().string();
            std::filesystem::path extractDir = chosen.parent_path() / stem;
            std::error_code ec;
            int suffix = 2;
            while (std::filesystem::exists(extractDir, ec))
                extractDir = chosen.parent_path() / (stem + "_" + std::to_string(suffix++));

            stretchCache_.clear();
            auto imported = ProjectSerializer::importPortableArchive(
                chosen, extractDir, stretchCache_, importer_, engine_.sampleRate());
            if (!imported.has_value())
            {
                showToast("Could not open portable project archive", true);
                return;
            }

            song_ = std::move(imported->song);
            currentProjectDir_ = imported->extractedProjectDir;
            currentProjectName_ = juce::String::fromUTF8(imported->extractedProjectDir.filename().string().c_str());
            currentProjectIsAcidImport_ = false;
            history_.clear();
            undoAudioStack_.clear();
            redoAudioStack_.clear();
            markDirty(false);
            addRecentProject(ProjectSerializer::projectFilePath(*currentProjectDir_));

            if (!song_.patterns().empty())
            {
                const auto pid = song_.patterns().front().id;
                if (auto* pat = song_.findPattern(pid))
                    engine_.pluginHost().syncFromPattern(*pat);
                patternView_->setPattern(pid, true);
            }
            engine_.sequencer().setMasterVolume(song_.masterVolume());
            updateAllViews();
            updateWindowTitle();
            patternView_->fitZoomToProject(8, 32);
            showToast("Opened portable project: " + currentProjectName_);
            return;
        }
    }

    // Check if chosen file is an ACID project (.acd or .acd-zip)
    // Run asynchronously with a cancelable progress dialog so slow/partially unreadable
    // media (e.g. scratched CD-ROMs) never freeze the UI.
    if (AcidProjectReader::isAcidProject(chosen))
    {
        if (engine_.recorder().state() != RecordState::Idle)
            engine_.recorder().stop();
        engine_.sequencer().requestPlaying(false);
        engine_.sequencer().requestRewind();
        engine_.sequencer().stopPreview();

        struct AsyncAcidState
        {
            std::atomic<bool> cancel{false};
            std::atomic<bool> done{false};
            std::atomic<float> progress{0.0f};
            std::mutex statusMtx;
            std::string status = "Opening ACID project...";
            std::optional<Song> song;
            SampleBank rawBank;
            std::filesystem::path extractedDir;
        };

        auto state = std::make_shared<AsyncAcidState>();
        const double sr = engine_.sampleRate();

        // Spawn detached worker thread: if user cancels while OS optical-drive I/O is blocked,
        // the UI returns immediately without waiting for the kernel read timeout.
        std::thread([state, chosen, sr]() {
            StretchCache tempCache;
            SampleImporter tempImporter;
            auto loaded = AcidProjectReader::loadProject(
                chosen, tempCache, tempImporter, sr, &state->extractedDir,
                [state](float p, const std::string& msg) {
                    state->progress.store(p, std::memory_order_relaxed);
                    std::lock_guard<std::mutex> lk(state->statusMtx);
                    state->status = msg;
                },
                &state->cancel);
            if (!state->cancel.load(std::memory_order_acquire) && loaded.has_value())
            {
                state->rawBank = tempCache.getRawBank();
                state->song = std::move(*loaded);
            }
            state->done.store(true, std::memory_order_release);
        }).detach();

        class AcidProgressPanel final : public juce::Component, private juce::Timer
        {
        public:
            AcidProgressPanel(std::shared_ptr<AsyncAcidState> st,
                              juce::Component::SafePointer<MainContainer> owner,
                              std::filesystem::path projectPath)
                : state_(std::move(st)), owner_(owner), path_(std::move(projectPath))
            {
                titleLabel_.setText("Opening ACID Project: " + juce::String::fromUTF8(path_.filename().string().c_str()),
                                    juce::dontSendNotification);
                titleLabel_.setFont(Typography::heading(true));
                titleLabel_.setColour(juce::Label::textColourId, Palette::ink());
                addAndMakeVisible(titleLabel_);

                statusLabel_.setText("Reading project file...", juce::dontSendNotification);
                statusLabel_.setFont(Typography::body(false));
                statusLabel_.setColour(juce::Label::textColourId, Palette::textDim);
                addAndMakeVisible(statusLabel_);

                cancelBtn_.onClick = [this]() {
                    state_->cancel.store(true, std::memory_order_release);
                    stopTimer();
                    if (owner_ != nullptr)
                        owner_->showToast("ACID project import cancelled");
                    if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                        dw->exitModalState(0);
                };
                addAndMakeVisible(cancelBtn_);

                setSize(Typography::scaledPx(420), Typography::scaledPx(140));
                startTimerHz(20);
            }

            void paint(juce::Graphics& g) override
            {
                g.fillAll(Palette::panelBackground);
                auto bar = barRect_.toFloat();
                g.setColour(Palette::background);
                g.fillRoundedRectangle(bar, 4.0f);
                g.setColour(Palette::gridLine);
                g.drawRoundedRectangle(bar, 4.0f, 1.0f);
                const float p = std::clamp(state_->progress.load(std::memory_order_relaxed), 0.0f, 1.0f);
                if (p > 0.0f)
                {
                    g.setColour(Palette::accent);
                    g.fillRoundedRectangle(bar.withWidth(std::max(8.0f, bar.getWidth() * p)), 4.0f);
                }
            }

            void resized() override
            {
                auto r = getLocalBounds().reduced(16);
                titleLabel_.setBounds(r.removeFromTop(Typography::scaledPx(24)));
                r.removeFromTop(6);
                statusLabel_.setBounds(r.removeFromTop(Typography::scaledPx(22)));
                r.removeFromTop(10);
                barRect_ = r.removeFromTop(12);
                auto bot = r.removeFromBottom(Typography::scaledPx(28));
                cancelBtn_.setBounds(bot.removeFromRight(Typography::scaledPx(88)));
            }

        private:
            void timerCallback() override
            {
                {
                    std::lock_guard<std::mutex> lk(state_->statusMtx);
                    statusLabel_.setText(juce::String::fromUTF8(state_->status.c_str()), juce::dontSendNotification);
                }
                repaint();

                if (!state_->done.load(std::memory_order_acquire))
                    return;

                stopTimer();
                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState(1);

                if (owner_ == nullptr || state_->cancel.load(std::memory_order_acquire))
                    return;

                if (state_->song.has_value())
                {
                    owner_->stretchCache_.clear();
                    for (const auto& [sid, audioPtr] : state_->rawBank)
                        if (audioPtr != nullptr)
                            owner_->stretchCache_.setRawAudio(sid, audioPtr);

                    owner_->song_ = std::move(*state_->song);
                    owner_->currentProjectDir_ = path_.parent_path();
                    owner_->currentProjectName_ = juce::String::fromUTF8(path_.stem().string().c_str());
                    owner_->currentProjectIsAcidImport_ = true;
                    owner_->history_.clear();
                    owner_->undoAudioStack_.clear();
                    owner_->redoAudioStack_.clear();
                    owner_->engine_.pluginHost().clearAllChains();
                    owner_->engine_.sequencer().resetTrackMix();
                    owner_->engine_.sequencer().setMasterVolume(owner_->song_.masterVolume());
                    if (owner_->patternView_ != nullptr && !owner_->song_.patterns().empty())
                        owner_->patternView_->setPattern(owner_->song_.patterns().front().id, true);
                    owner_->updateAllViews();
                    owner_->markDirty(false);
                    owner_->addRecentProject(path_);
                    owner_->updateWindowTitle();
                    if (owner_->patternView_ != nullptr)
                        owner_->patternView_->fitZoomToProject(8, 32);

                    int missingAudio = 0;
                    if (!owner_->song_.patterns().empty())
                    {
                        const auto& pat = owner_->song_.patterns().front();
                        for (const auto& trk : pat.tracks)
                        {
                            if (const auto* s = owner_->song_.findSample(trk.sampleId))
                                if (s->missing || s->durationSeconds <= 0.0)
                                    ++missingAudio;
                        }
                    }
                    if (missingAudio > 0)
                        owner_->showToast("Opened project: " + juce::String::fromUTF8(path_.stem().string().c_str()) +
                                          " (" + juce::String(missingAudio) + " missing/unreadable samples)");
                    else
                        owner_->showToast("Opened project: " + juce::String::fromUTF8(path_.stem().string().c_str()));
                }
                else
                {
                    owner_->showToast("Failed to open ACID project (file unreadable or corrupted)", true);
                }
            }

            std::shared_ptr<AsyncAcidState> state_;
            juce::Component::SafePointer<MainContainer> owner_;
            std::filesystem::path path_;
            juce::Label titleLabel_;
            juce::Label statusLabel_;
            juce::TextButton cancelBtn_{"Cancel"};
            juce::Rectangle<int> barRect_;
        };

        juce::DialogWindow::LaunchOptions opt;
        opt.content.setOwned(new AcidProgressPanel(state, juce::Component::SafePointer<MainContainer>(this), chosen));
        opt.dialogTitle = "Opening ACID Project";
        opt.dialogBackgroundColour = Palette::panelBackground;
        opt.escapeKeyTriggersCloseButton = false;
        opt.useNativeTitleBar = true;
        opt.resizable = false;
        opt.launchAsync();
        return;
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
    opt.resizable = true;
    opt.launchAsync();
}

void MainContainer::saveMidiRemotePreferences()
{
    auto prefs = LayoutManager::loadPreferences();
    prefs.mmcEnabled = engine_.midiRemote().isMmcEnabled();
    prefs.midiRemoteBindings = engine_.midiRemote().allBindings();
    prefs.midiDeviceProfiles = engine_.midiDeviceProfiles();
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

            hintLabel_.setText("Choose per-device roles: Notes (play instruments) and Control (DAW remote/MMC). Uncheck Notes on controller-only ports.",
                               juce::dontSendNotification);
            hintLabel_.setFont(Typography::small(false));
            hintLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            addAndMakeVisible(hintLabel_);

            refreshButton_.setButtonText("Refresh Devices");
            refreshButton_.onClick = [this]()
            {
                rebuildDeviceList();
                rebuildProfileSelector();
            };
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

            profileLabel_.setText("Profile:", juce::dontSendNotification);
            profileLabel_.setFont(Typography::small(true));
            profileLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            profileLabel_.setJustificationType(juce::Justification::centredRight);
            addAndMakeVisible(profileLabel_);

            profileCombo_.setTooltip("Select which MIDI keyboard/controller profile to edit and save learned mappings for");
            profileCombo_.onChange = [this]()
            {
                activeMapper().cancelLearn();
                const int idx = profileCombo_.getSelectedId() - 1;
                if (idx >= 0 && idx < static_cast<int>(profileEntries_.size()))
                {
                    selectedProfileKey_ = profileEntries_[static_cast<std::size_t>(idx)].key;
                    selectedProfileDisplayName_ = profileEntries_[static_cast<std::size_t>(idx)].displayName;
                }
                else
                {
                    selectedProfileKey_.clear();
                    selectedProfileDisplayName_.clear();
                }
                syncRemoteRows();
            };
            addAndMakeVisible(profileCombo_);

            deleteProfileBtn_.setButtonText("Delete Profile");
            deleteProfileBtn_.setTooltip("Remove the saved mapping profile for this keyboard/controller");
            deleteProfileBtn_.onClick = [this]()
            {
                if (selectedProfileKey_.isEmpty())
                    return;
                activeMapper().cancelLearn();
                engine_.deleteMidiDeviceProfile(selectedProfileKey_);
                selectedProfileKey_.clear();
                selectedProfileDisplayName_.clear();
                if (onBindingsSaved_)
                    onBindingsSaved_();
                rebuildDeviceList();
                rebuildProfileSelector();
                syncRemoteRows();
            };
            addAndMakeVisible(deleteProfileBtn_);

            remoteHintLabel_.setText("Mapped buttons/pads are automatically blocked from triggering instrument sounds. Profiles save per keyboard.",
                                     juce::dontSendNotification);
            remoteHintLabel_.setFont(Typography::small(false));
            remoteHintLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            addAndMakeVisible(remoteHintLabel_);

            clearAllBtn_.setButtonText("Clear Mappings");
            clearAllBtn_.onClick = [this]()
            {
                activeMapper().cancelLearn();
                activeMapper().clearAllBindings();
                if (onBindingsSaved_)
                    onBindingsSaved_();
                syncRemoteRows();
            };
            addAndMakeVisible(clearAllBtn_);

            remoteViewport_.setViewedComponent(&remoteListContainer_, false);
            remoteViewport_.setScrollBarsShown(true, false);
            addAndMakeVisible(remoteViewport_);

            lastActivityCount_ = engine_.midiActivityCount();
            lastBindingRev_ = engine_.totalRemoteBindingRevision();
            lastDevicesRev_ = engine_.midiDevicesRevision();
            rebuildDeviceList();
            rebuildProfileSelector();
            buildRemoteRows();
            syncRemoteRows();
            setSize(std::clamp(Typography::scaledPx(640), 580, 820),
                    std::clamp(Typography::scaledPx(600), 560, 780));
            startTimerHz(20);
        }

        ~MidiSettingsPanel() override
        {
            stopTimer();
            engine_.midiRemote().cancelLearn();
            for (const auto& entry : profileEntries_)
                if (entry.key.isNotEmpty())
                    engine_.midiRemoteForDevice(entry.key, entry.displayName).cancelLearn();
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

            if (deviceRows_.empty())
            {
                g.setColour(Palette::textDim);
                g.setFont(Typography::body(false));
                g.drawText("No MIDI input devices detected. Connect a controller — devices appear automatically.",
                           deviceViewport_.getBounds().reduced(12), juce::Justification::centred);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced(16);
            auto topRow = r.removeFromTop(Typography::scaledPx(24));
            titleLabel_.setBounds(topRow.withTrimmedRight(110));
            hintLabel_.setBounds(r.removeFromTop(Typography::scaledPx(20)));
            r.removeFromTop(6);

            deviceViewport_.setBounds(r.removeFromTop(Typography::scaledPx(116)));
            r.removeFromTop(6);

            auto devFooter = r.removeFromTop(Typography::scaledPx(26));
            refreshButton_.setBounds(devFooter.removeFromRight(Typography::scaledPx(132)));
            mmcToggle_.setBounds(devFooter);

            r.removeFromTop(12);
            auto remHeaderRow = r.removeFromTop(Typography::scaledPx(26));
            clearAllBtn_.setBounds(remHeaderRow.removeFromRight(Typography::scaledPx(120)));
            remHeaderRow.removeFromRight(6);
            deleteProfileBtn_.setBounds(remHeaderRow.removeFromRight(Typography::scaledPx(112)));
            remoteHeaderLabel_.setBounds(remHeaderRow);

            r.removeFromTop(6);
            auto profileRow = r.removeFromTop(Typography::scaledPx(26));
            profileLabel_.setBounds(profileRow.removeFromLeft(Typography::scaledPx(58)));
            profileRow.removeFromLeft(6);
            profileCombo_.setBounds(profileRow);

            r.removeFromTop(4);
            remoteHintLabel_.setBounds(r.removeFromTop(Typography::scaledPx(20)));
            r.removeFromTop(6);

            remoteViewport_.setBounds(r);
            layoutDeviceRows();
            layoutRemoteRows();
        }

    private:
        struct DeviceRow
        {
            juce::String identifier;
            juce::String name;
            std::unique_ptr<juce::ToggleButton> enableToggle;
            std::unique_ptr<juce::ToggleButton> notesToggle;
            std::unique_ptr<juce::ToggleButton> controlToggle;
        };

        struct RemoteRow
        {
            MidiRemoteAction action = MidiRemoteAction::PlayToggle;
            std::unique_ptr<juce::Label> nameLabel;
            std::unique_ptr<juce::Label> bindingLabel;
            std::unique_ptr<juce::TextButton> learnButton;
            std::unique_ptr<juce::TextButton> clearButton;
        };

        struct ProfileEntry
        {
            juce::String key;
            juce::String displayName;
        };

        MidiRemoteMapper& activeMapper()
        {
            return engine_.midiRemoteForDevice(selectedProfileKey_, selectedProfileDisplayName_);
        }

        void timerCallback() override
        {
            const auto devRev = engine_.midiDevicesRevision();
            if (devRev != lastDevicesRev_)
            {
                lastDevicesRev_ = devRev;
                rebuildDeviceList();
                rebuildProfileSelector();
                syncRemoteRows();
            }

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

            const auto rev = engine_.totalRemoteBindingRevision();
            const auto learning = activeMapper().learningAction();
            if (rev != lastBindingRev_ || learning != lastLearning_)
            {
                lastBindingRev_ = rev;
                lastLearning_ = learning;
                syncRemoteRows();
            }
        }

        void rebuildDeviceList()
        {
            deviceRows_.clear();
            deviceListContainer_.removeAllChildren();

            const auto devices = engine_.availableMidiInputs();
            std::unordered_map<std::string, int> nameTotals;
            for (const auto& info : devices)
                ++nameTotals[info.name.toStdString()];
            std::unordered_map<std::string, int> nameSeen;

            for (const auto& info : devices)
            {
                DeviceRow row;
                row.identifier = info.identifier;
                row.name = info.name;

                const std::string rawName = info.name.toStdString();
                const int occurrence = ++nameSeen[rawName];
                const juce::String displayLabel = (nameTotals[rawName] > 1)
                    ? (info.name + " (#" + juce::String(occurrence) + ")")
                    : info.name;

                const bool enabled = engine_.isMidiInputEnabled(info.identifier);
                const auto prof = engine_.midiDeviceProfile(info.identifier, info.name);

                row.enableToggle = std::make_unique<juce::ToggleButton>(displayLabel);
                row.enableToggle->setToggleState(enabled, juce::dontSendNotification);
                row.notesToggle = std::make_unique<juce::ToggleButton>("Notes");
                row.notesToggle->setTooltip("Route MIDI notes & expression from this device to armed MIDI instrument tracks");
                row.notesToggle->setToggleState(prof.enableInstrument, juce::dontSendNotification);
                row.notesToggle->setEnabled(enabled);

                row.controlToggle = std::make_unique<juce::ToggleButton>("Control");
                row.controlToggle->setTooltip("Allow this device to trigger learned DAW remote controls & MMC transport");
                row.controlToggle->setToggleState(prof.enableController, juce::dontSendNotification);
                row.controlToggle->setEnabled(enabled);

                const juce::String id = info.identifier;
                const juce::String devName = info.name;
                auto* enBtn = row.enableToggle.get();
                auto* notesBtn = row.notesToggle.get();
                auto* ctrlBtn = row.controlToggle.get();

                enBtn->onClick = [this, id, enBtn, notesBtn, ctrlBtn]() {
                    const bool on = enBtn->getToggleState();
                    engine_.setMidiInputEnabled(id, on);
                    notesBtn->setEnabled(on);
                    ctrlBtn->setEnabled(on);
                };
                auto saveRoles = [this, id, devName, notesBtn, ctrlBtn]() {
                    engine_.setMidiDeviceRoles(id, devName, notesBtn->getToggleState(), ctrlBtn->getToggleState());
                    if (onBindingsSaved_)
                        onBindingsSaved_();
                };
                notesBtn->onClick = saveRoles;
                ctrlBtn->onClick = saveRoles;

                deviceListContainer_.addAndMakeVisible(enBtn);
                deviceListContainer_.addAndMakeVisible(notesBtn);
                deviceListContainer_.addAndMakeVisible(ctrlBtn);
                deviceRows_.push_back(std::move(row));
            }
            layoutDeviceRows();
            repaint();
        }

        void rebuildProfileSelector()
        {
            profileCombo_.clear(juce::dontSendNotification);
            profileEntries_.clear();

            profileEntries_.push_back({juce::String(), juce::String()}); // Global
            profileCombo_.addItem("All Devices (Global)", 1);

            const auto devices = engine_.availableMidiInputs();
            std::unordered_map<std::string, int> nameTotals;
            for (const auto& info : devices)
                ++nameTotals[info.name.toStdString()];
            std::unordered_map<std::string, int> nameSeen;

            std::unordered_set<std::string> seenKeys;
            int id = 2;
            for (const auto& info : devices)
            {
                const std::string key = info.identifier.isNotEmpty()
                    ? info.identifier.toStdString()
                    : info.name.toStdString();
                if (key.empty() || !seenKeys.insert(key).second)
                    continue;
                const std::string rawName = info.name.toStdString();
                const int occurrence = ++nameSeen[rawName];
                const juce::String label = (nameTotals[rawName] > 1)
                    ? (info.name + " (#" + juce::String(occurrence) + ")")
                    : info.name;
                profileEntries_.push_back({juce::String::fromUTF8(key.c_str()), info.name});
                profileCombo_.addItem(label, id++);
            }

            for (const auto& prof : engine_.midiDeviceProfiles())
            {
                const std::string key = prof.storageKey();
                if (key.empty() || !seenKeys.insert(key).second)
                    continue;
                const juce::String jKey = juce::String::fromUTF8(key.c_str());
                const juce::String jName = !prof.deviceName.empty()
                    ? juce::String::fromUTF8(prof.deviceName.c_str())
                    : jKey;
                profileEntries_.push_back({jKey, jName});
                profileCombo_.addItem(jName + " (saved)", id++);
            }

            int selectIdx = 0;
            for (std::size_t i = 0; i < profileEntries_.size(); ++i)
            {
                if (profileEntries_[i].key == selectedProfileKey_)
                {
                    selectIdx = static_cast<int>(i);
                    selectedProfileDisplayName_ = profileEntries_[i].displayName;
                    break;
                }
            }
            profileCombo_.setSelectedId(selectIdx + 1, juce::dontSendNotification);
        }

        void layoutDeviceRows()
        {
            const int rowH = std::max(26, Typography::scaledPx(28));
            const int w = std::max(240, deviceViewport_.getWidth() - 16);
            const int totalH = std::max(deviceViewport_.getHeight(), static_cast<int>(deviceRows_.size()) * rowH + 8);
            deviceListContainer_.setSize(w, totalH);
            int y = 4;
            const int ctrlW = Typography::scaledPx(78);
            const int notesW = Typography::scaledPx(70);
            for (auto& row : deviceRows_)
            {
                auto r = juce::Rectangle<int>(6, y, w - 12, rowH - 2);
                row.controlToggle->setBounds(r.removeFromRight(ctrlW));
                r.removeFromRight(4);
                row.notesToggle->setBounds(r.removeFromRight(notesW));
                r.removeFromRight(6);
                row.enableToggle->setBounds(r);
                y += rowH;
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
                    auto& rem = activeMapper();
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
                    activeMapper().clearBinding(act);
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
            auto& rem = activeMapper();
            const auto learning = rem.learningAction();
            for (auto& row : remoteRows_)
            {
                const bool isLearning = (learning == row.action);
                const auto binding = rem.bindingFor(row.action);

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
            clearAllBtn_.setEnabled(!rem.allBindings().empty());
            deleteProfileBtn_.setEnabled(selectedProfileKey_.isNotEmpty());
        }

        void layoutRemoteRows()
        {
            const int rowH = std::max(30, Typography::scaledPx(32));
            const int w = std::max(280, remoteViewport_.getWidth() - 16);
            const int totalH = std::max(remoteViewport_.getHeight(), static_cast<int>(remoteRows_.size()) * rowH + 8);
            remoteListContainer_.setSize(w, totalH);

            int y = 4;
            for (auto& row : remoteRows_)
            {
                auto r = juce::Rectangle<int>(8, y, w - 16, rowH - 4);
                row.clearButton->setBounds(r.removeFromRight(Typography::scaledPx(26)));
                r.removeFromRight(4);
                row.learnButton->setBounds(r.removeFromRight(Typography::scaledPx(72)));
                r.removeFromRight(8);
                row.bindingLabel->setBounds(r.removeFromRight(Typography::scaledPx(155)));
                r.removeFromRight(8);
                row.nameLabel->setBounds(r);
                y += rowH;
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
        std::vector<DeviceRow> deviceRows_;

        juce::Label remoteHeaderLabel_;
        juce::Label profileLabel_;
        juce::ComboBox profileCombo_;
        juce::TextButton deleteProfileBtn_;
        juce::String selectedProfileKey_;
        juce::String selectedProfileDisplayName_;
        std::vector<ProfileEntry> profileEntries_;
        juce::Label remoteHintLabel_;
        juce::TextButton clearAllBtn_;
        juce::Viewport remoteViewport_;
        juce::Component remoteListContainer_;
        std::vector<RemoteRow> remoteRows_;

        std::uint64_t lastActivityCount_ = 0;
        std::uint64_t lastBindingRev_ = 0;
        std::uint64_t lastDevicesRev_ = 0;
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
    opt.resizable = true;
    opt.launchAsync();
}

void MainContainer::toggleVirtualMidiKeyboard()
{
    if (virtualKeyboardWindow_ != nullptr)
    {
        const bool show = !virtualKeyboardWindow_->isVisible();
        if (!show)
        {
            virtualKeyboardWindow_->releaseAllNotes();
            virtualKeyboardWindow_->setVisible(false);
            grabKeyboardFocus();
        }
        else
        {
            virtualKeyboardWindow_->setVisible(true);
            virtualKeyboardWindow_->focusKeyboard();
            if (patternView_ != nullptr)
                patternView_->syncVirtualKeyboardTarget();
        }
        if (patternView_ != nullptr)
            patternView_->setVirtualKeyboardActive(show);
        menuItemsChanged();
        return;
    }

    juce::Component::SafePointer<MainContainer> safeThis(this);
    virtualKeyboardWindow_ = std::make_unique<VirtualMidiKeyboardWindow>(
        engine_,
        [safeThis]() {
            juce::MessageManager::callAsync([safeThis]() {
                if (safeThis == nullptr)
                    return;
                if (safeThis->virtualKeyboardWindow_ != nullptr)
                {
                    safeThis->virtualKeyboardWindow_->releaseAllNotes();
                    safeThis->virtualKeyboardWindow_->setVisible(false);
                }
                if (safeThis->patternView_ != nullptr)
                    safeThis->patternView_->setVirtualKeyboardActive(false);
                safeThis->grabKeyboardFocus();
                safeThis->menuItemsChanged();
            });
        });
    virtualKeyboardWindow_->setOnUnhandledKey([safeThis](const juce::KeyPress& key) -> bool {
        if (safeThis != nullptr)
            return safeThis->keyPressed(key);
        return false;
    });
    if (patternView_ != nullptr)
    {
        patternView_->syncVirtualKeyboardTarget();
        patternView_->setVirtualKeyboardActive(true);
    }
    menuItemsChanged();
}

void MainContainer::importMidiFileDialog()
{
    juce::File initial = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    if (currentProjectDir_.has_value())
        initial = juce::File(juce::String::fromUTF8(currentProjectDir_->string().c_str())).getParentDirectory();

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Import Standard MIDI File (*.mid, *.midi)", initial, "*.mid;*.midi", true);
    fileChooser_->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& fc) {
            const auto file = fc.getResult();
            if (file != juce::File{})
                importMidiFile(std::filesystem::path(file.getFullPathName().toStdString()), 0);
        });
}

void MainContainer::importMidiFile(const std::filesystem::path& path, int startStep)
{
    auto imported = MidiFileIO::importMidiFile(path);
    if (!imported.has_value() || imported->tracks.empty())
    {
        showToast("No MIDI notes found in " + juce::String::fromUTF8(path.filename().string().c_str()), true);
        return;
    }

    if (song_.patterns().empty())
        song_.addPattern("Unnamed Song", 4);
    const PatternId pid = song_.patterns().front().id;
    const Pattern* patBefore = song_.findPattern(pid);
    const bool projectWasEmpty = (patBefore == nullptr || patBefore->tracks.empty());

    pushUndoState();

    // Adopt imported BPM & time signature if importing into an empty project
    if (projectWasEmpty)
    {
        if (imported->bpm.has_value())
            song_.setBpm(*imported->bpm);
        if (imported->timeSignature.has_value())
            song_.setTimeSignature(imported->timeSignature->first, imported->timeSignature->second);
    }

    const int clampedStart = std::max(0, startStep);
    double maxEndStep = 0.0;
    int addedCount = 0;

    for (const auto& mt : imported->tracks)
    {
        const int newTrack = song_.addMidiTrackToPattern(pid, mt.name);
        if (newTrack < 0)
            continue;
        if (mt.channel >= 1 && mt.channel <= 16)
        {
            song_.setPatternTrackMidiInput(pid, newTrack, "", mt.channel, true);
            song_.setTrackMidiOutputChannel(pid, newTrack, mt.channel);
        }
        if (mt.isDrumTrack)
            song_.setPatternTrackDrumMode(pid, newTrack, true);
        if (auto clipId = song_.placeMidiClip(pid, newTrack, clampedStart, mt.lengthSteps))
        {
            if (Clip* clip = song_.findClip(pid, *clipId))
            {
                clip->midiNotes = mt.notes;
                clip->midiCC = mt.ccEvents;
            }
            maxEndStep = std::max(maxEndStep, static_cast<double>(clampedStart) + mt.lengthSteps);
            ++addedCount;
        }
    }

    const int spb = song_.stepsPerBar();
    const int neededBars = std::max(1, static_cast<int>(std::ceil((maxEndStep - 1e-4) / static_cast<double>(spb))));
    if (const auto* pat = song_.findPattern(pid); pat != nullptr && neededBars > pat->lengthBars)
        song_.setPatternLength(pid, neededBars);

    markDirty(true);
    updateAllViews();
    if (patternView_ != nullptr && projectWasEmpty)
        patternView_->fitZoomToProject(8, 32);
    showToast("Imported " + juce::String(addedCount) + (addedCount == 1 ? " MIDI track" : " MIDI tracks"));
}

void MainContainer::exportMidiFileDialog()
{
    if (song_.patterns().empty())
    {
        showToast("Nothing to export", true);
        return;
    }

    const PatternId pid = song_.patterns().front().id;
    bool hasMidiNotes = false;
    if (const auto* pat = song_.findPattern(pid))
    {
        for (const auto& trk : pat->tracks)
        {
            if (!trk.isMidi())
                continue;
            for (const auto& cl : trk.clips)
                if (!cl.midiNotes.empty() || !cl.midiCC.empty())
                    hasMidiNotes = true;
        }
    }
    if (!hasMidiNotes)
    {
        showToast("No MIDI clips to export", true);
        return;
    }

    juce::File initial = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    if (currentProjectDir_.has_value())
        initial = juce::File(juce::String::fromUTF8(currentProjectDir_->string().c_str()));
    initial = initial.getChildFile(activeProjectDisplayName() + ".mid");

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export Standard MIDI File (*.mid)", initial, "*.mid", true);
    juce::Component::SafePointer<MainContainer> safeThis(this);
    fileChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
            juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis, pid](const juce::FileChooser& fc) {
            if (safeThis == nullptr)
                return;
            auto dest = fc.getResult();
            if (dest == juce::File{})
                return;
            if (!dest.hasFileExtension(".mid;.midi"))
                dest = dest.withFileExtension(".mid");

            const bool ok = MidiFileIO::exportMidiFile(
                safeThis->song_, pid, std::filesystem::path(dest.getFullPathName().toStdString()));
            if (ok)
            {
                juce::AlertWindow::showOkCancelBox(
                    juce::MessageBoxIconType::InfoIcon,
                    "MIDI Export Complete",
                    "Exported:\n" + dest.getFullPathName(),
                    "Open Folder", "Close", safeThis.getComponent(),
                    juce::ModalCallbackFunction::create([dest](int res) {
                        if (res == 1 && dest.exists())
                            dest.revealToUser();
                    }));
            }
            else
            {
                safeThis->showToast("Failed to export MIDI file", true);
            }
        });
}

void MainContainer::exportPortableArchiveDialog()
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

    juce::File initial = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    if (currentProjectDir_.has_value())
        initial = juce::File(juce::String::fromUTF8(currentProjectDir_->string().c_str())).getParentDirectory();
    initial = initial.getChildFile(activeProjectDisplayName() + ".trami-zip");

    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Export Portable Project Archive (*.trami-zip)", initial, "*.trami-zip", true);
    juce::Component::SafePointer<MainContainer> safeThis(this);
    fileChooser_->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
            juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis](const juce::FileChooser& fc) {
            if (safeThis == nullptr)
                return;
            auto dest = fc.getResult();
            if (dest == juce::File{})
                return;
            if (!dest.hasFileExtension(".trami-zip"))
                dest = dest.withFileExtension(".trami-zip");

            const bool ok = ProjectSerializer::exportPortableArchive(
                safeThis->song_, safeThis->stretchCache_,
                std::filesystem::path(dest.getFullPathName().toStdString()));
            if (ok)
            {
                juce::AlertWindow::showOkCancelBox(
                    juce::MessageBoxIconType::InfoIcon,
                    "Portable Project Exported",
                    "All project data and audio samples bundled into:\n" + dest.getFullPathName(),
                    "Open Folder", "Close", safeThis.getComponent(),
                    juce::ModalCallbackFunction::create([dest](int res) {
                        if (res == 1 && dest.exists())
                            dest.revealToUser();
                    }));
            }
            else
            {
                safeThis->showToast("Failed to export portable project archive", true);
            }
        });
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
    class ExportAudioDialogContent final : public juce::Component
    {
    public:
        ExportAudioDialogContent(MainContainer& owner, const Song& song, StretchCache& stretchCache,
                                 AudioEngine& engine, const juce::File& initialDir,
                                 const juce::String& initialName, int loopStartStep, int loopEndStep)
            : owner_(owner), song_(song), stretchCache_(stretchCache), engine_(engine),
              outputDir_(initialDir), loopStartStep_(loopStartStep), loopEndStep_(loopEndStep),
              progressBar_(progressVal_)
        {
            auto styleLabel = [](juce::Label& lbl, bool bold = false, bool dim = false)
            {
                lbl.setFont(bold ? Typography::body(true) : Typography::label(false));
                lbl.setColour(juce::Label::textColourId, dim ? Palette::textDim : Palette::text);
                lbl.setJustificationType(juce::Justification::centredLeft);
            };

            styleLabel(destHeader_, true);
            styleLabel(nameLabel_, false, true);
            styleLabel(folderLabel_, false, true);
            styleLabel(contentHeader_, true);
            styleLabel(modeLabel_, false, true);
            styleLabel(rangeLabel_, false, true);
            styleLabel(formatHeader_, true);
            styleLabel(formatLabel_, false, true);
            styleLabel(rateLabel_, false, true);
            styleLabel(qualityLabel_, false, true);

            summaryLabel_.setFont(Typography::small(false));
            summaryLabel_.setColour(juce::Label::textColourId, Palette::accent);
            summaryLabel_.setJustificationType(juce::Justification::centredLeft);

            statusLabel_.setFont(Typography::small(false));
            statusLabel_.setColour(juce::Label::textColourId, Palette::textDim);
            statusLabel_.setJustificationType(juce::Justification::centredLeft);

            addAndMakeVisible(destHeader_);
            addAndMakeVisible(nameLabel_);
            addAndMakeVisible(folderLabel_);
            addAndMakeVisible(contentHeader_);
            addAndMakeVisible(modeLabel_);
            addAndMakeVisible(rangeLabel_);
            addAndMakeVisible(formatHeader_);
            addAndMakeVisible(formatLabel_);
            addAndMakeVisible(rateLabel_);
            addAndMakeVisible(qualityLabel_);
            addAndMakeVisible(summaryLabel_);
            addAndMakeVisible(statusLabel_);

            nameEditor_.setText(initialName.isNotEmpty() ? initialName : "mixdown", false);
            nameEditor_.setFont(Typography::body(false));
            nameEditor_.onTextChange = [this]() { updateSummary(); };
            addAndMakeVisible(nameEditor_);

            folderPathLabel_.setFont(Typography::body(false));
            folderPathLabel_.setColour(juce::Label::textColourId, Palette::text);
            folderPathLabel_.setColour(juce::Label::backgroundColourId, Palette::background);
            folderPathLabel_.setColour(juce::Label::outlineColourId, Palette::gridLine);
            folderPathLabel_.setText(outputDir_.getFullPathName(), juce::dontSendNotification);
            addAndMakeVisible(folderPathLabel_);

            browseButton_.onClick = [this]()
            {
                dirChooser_ = std::make_unique<juce::FileChooser>(
                    "Choose Export Destination Folder", outputDir_, "*", true);
                dirChooser_->launchAsync(
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                    [this](const juce::FileChooser& fc)
                    {
                        const auto chosen = fc.getResult();
                        if (chosen.isDirectory())
                        {
                            outputDir_ = chosen;
                            folderPathLabel_.setText(outputDir_.getFullPathName(), juce::dontSendNotification);
                            updateSummary();
                        }
                    });
            };
            addAndMakeVisible(browseButton_);

            // Export Mode
            modeCombo_.addItem("Master Mix (Single File)", 1);
            modeCombo_.addItem("Individual Tracks (Stems)", 2);
            modeCombo_.addItem("Folders Merged + Ungrouped Tracks", 3);
            modeCombo_.setSelectedId(1, juce::dontSendNotification);
            modeCombo_.onChange = [this]() { updateSummary(); };
            addAndMakeVisible(modeCombo_);

            // Range
            const int spb = std::max(1, song_.stepsPerBar());
            const int totalBars = song_.patterns().empty() ? std::max(1, song_.lengthBars())
                                                           : std::max(1, song_.patterns().front().lengthBars);
            const double beatsPerBar = static_cast<double>(spb) / static_cast<double>(std::max(1, song_.stepsPerBeat()));
            const double secPerBar = (60.0 / std::max(20.0, song_.bpm())) * beatsPerBar;
            auto fmtDur = [](double sec) -> juce::String
            {
                const int m = static_cast<int>(sec) / 60;
                const double s = sec - static_cast<double>(m * 60);
                return juce::String::formatted("%d:%04.1f", m, s);
            };
            rangeCombo_.addItem("Entire Song (" + juce::String(totalBars) + " bars, " + fmtDur(totalBars * secPerBar) + ")", 1);
            const bool hasLoop = (loopEndStep_ > loopStartStep_);
            if (hasLoop)
            {
                const double loopBars = static_cast<double>(loopEndStep_ - loopStartStep_) / static_cast<double>(spb);
                const int bStart = loopStartStep_ / spb + 1;
                const int bEnd = (loopEndStep_ + spb - 1) / spb + 1;
                rangeCombo_.addItem("Loop Region (Bar " + juce::String(bStart) + " - " + juce::String(bEnd) +
                                        ", " + fmtDur(loopBars * secPerBar) + ")",
                                    2);
            }
            else
            {
                rangeCombo_.addItem("Loop Region (No loop set)", 2);
                rangeCombo_.setItemEnabled(2, false);
            }
            rangeCombo_.setSelectedId(1, juce::dontSendNotification);
            rangeCombo_.onChange = [this]() { updateSummary(); };
            addAndMakeVisible(rangeCombo_);

            // Format
            formatCombo_.addItem("WAV (Uncompressed PCM)", 1);
            formatCombo_.addItem("MP3 (LAME Compressed)", 5);
            formatCombo_.addItem("FLAC (Lossless Compressed)", 2);
            formatCombo_.addItem("AIFF (Uncompressed PCM)", 3);
            formatCombo_.addItem("Ogg Vorbis (Compressed)", 4);
            formatCombo_.setSelectedId(1, juce::dontSendNotification);
            formatCombo_.onChange = [this]()
            {
                rebuildQualityOptions();
                updateSummary();
            };
            addAndMakeVisible(formatCombo_);

            // Sample Rate
            rateCombo_.addItem("44.1 kHz", 44100);
            rateCombo_.addItem("48 kHz", 48000);
            rateCombo_.addItem("88.2 kHz", 88200);
            rateCombo_.addItem("96 kHz", 96000);
            const int engSr = static_cast<int>(std::llround(engine_.sampleRate()));
            rateCombo_.setSelectedId((engSr == 44100 || engSr == 48000 || engSr == 88200 || engSr == 96000) ? engSr : 44100,
                                     juce::dontSendNotification);
            addAndMakeVisible(rateCombo_);

            addAndMakeVisible(qualityCombo_);
            rebuildQualityOptions();

            progressBar_.setPercentageDisplay(true);
            progressBar_.setVisible(false);
            addAndMakeVisible(progressBar_);

            exportButton_.setColour(juce::TextButton::buttonColourId, Palette::accent);
            exportButton_.setColour(juce::TextButton::textColourOffId, Palette::onColour(Palette::accent));
            exportButton_.onClick = [this]() { startExport(); };
            addAndMakeVisible(exportButton_);

            cancelButton_.onClick = [this]()
            {
                if (exporting_)
                {
                    cancelFlag_->store(true, std::memory_order_release);
                    statusLabel_.setText("Canceling export...", juce::dontSendNotification);
                }
                else if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                {
                    dw->exitModalState(0);
                }
            };
            addAndMakeVisible(cancelButton_);

            nameEditor_.onReturnKey = [this]() { startExport(); };

            // Optional Metadata Tags (Title / Artist / Album)
            metaHeader_.setFont(Typography::bold(12.0f));
            metaHeader_.setColour(juce::Label::textColourId, Palette::accent);
            addAndMakeVisible(metaHeader_);
            for (auto* ed : {&metaTitleEditor_, &metaArtistEditor_, &metaAlbumEditor_})
            {
                ed->setFont(Typography::small(false));
                ed->setColour(juce::TextEditor::backgroundColourId, Palette::background);
                ed->setColour(juce::TextEditor::textColourId, Palette::text);
                ed->setColour(juce::TextEditor::outlineColourId, Palette::gridLine);
                ed->onReturnKey = [this]() { startExport(); };
                addAndMakeVisible(ed);
            }
            metaTitleEditor_.setTextToShowWhenEmpty("Title (optional)", Palette::textDim.withAlpha(0.55f));
            metaArtistEditor_.setTextToShowWhenEmpty("Artist (optional)", Palette::textDim.withAlpha(0.55f));
            metaAlbumEditor_.setTextToShowWhenEmpty("Album (optional)", Palette::textDim.withAlpha(0.55f));
            metaTitleEditor_.setText(nameEditor_.getText(), juce::dontSendNotification);

            // Restore last-used Export Audio preferences
            {
                const auto savedPrefs = LayoutManager::loadPreferences();
                if (savedPrefs.exportOutputDir.isNotEmpty())
                {
                    const juce::File savedDir(savedPrefs.exportOutputDir);
                    if (savedDir.isDirectory())
                    {
                        outputDir_ = savedDir;
                        folderPathLabel_.setText(outputDir_.getFullPathName(), juce::dontSendNotification);
                    }
                }
                if (modeCombo_.indexOfItemId(savedPrefs.exportModeId) >= 0)
                    modeCombo_.setSelectedId(savedPrefs.exportModeId, juce::dontSendNotification);
                if (savedPrefs.exportRangeId == 2 && rangeCombo_.isItemEnabled(2))
                    rangeCombo_.setSelectedId(2, juce::dontSendNotification);
                if (formatCombo_.indexOfItemId(savedPrefs.exportFormatId) >= 0)
                {
                    formatCombo_.setSelectedId(savedPrefs.exportFormatId, juce::dontSendNotification);
                    rebuildQualityOptions();
                }
                if (rateCombo_.indexOfItemId(savedPrefs.exportSampleRateId) >= 0)
                    rateCombo_.setSelectedId(savedPrefs.exportSampleRateId, juce::dontSendNotification);
                if (qualityCombo_.indexOfItemId(savedPrefs.exportQualityId) >= 0)
                    qualityCombo_.setSelectedId(savedPrefs.exportQualityId, juce::dontSendNotification);
            }

            updateSummary();
            setSize(Typography::scaledPx(560), Typography::scaledPx(525));
        }

        ~ExportAudioDialogContent() override
        {
            cancelFlag_->store(true, std::memory_order_release);
        }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(Palette::surface);
            g.setColour(Palette::gridLine.withAlpha(0.6f));
            for (int y : dividerYs_)
                g.drawHorizontalLine(y, 16.0f, static_cast<float>(getWidth() - 16));
        }

        void resized() override
        {
            dividerYs_.clear();
            auto area = getLocalBounds().reduced(18, 14);
            const int rowH = std::max(26, Typography::scaledPx(28));
            const int hdrH = std::max(20, Typography::scaledPx(22));
            const int lblW = Typography::scaledPx(125);
            const int gap = 8;

            auto layoutRow = [&](juce::Label& lbl, juce::Component& ctrl)
            {
                auto r = area.removeFromTop(rowH);
                lbl.setBounds(r.removeFromLeft(lblW));
                r.removeFromLeft(8);
                ctrl.setBounds(r);
                area.removeFromTop(gap);
            };

            // Section 1: Destination
            destHeader_.setBounds(area.removeFromTop(hdrH));
            area.removeFromTop(4);
            layoutRow(nameLabel_, nameEditor_);
            {
                auto r = area.removeFromTop(rowH);
                folderLabel_.setBounds(r.removeFromLeft(lblW));
                r.removeFromLeft(8);
                browseButton_.setBounds(r.removeFromRight(Typography::scaledPx(86)));
                r.removeFromRight(6);
                folderPathLabel_.setBounds(r);
                area.removeFromTop(gap);
            }

            dividerYs_.push_back(area.getY() + 2);
            area.removeFromTop(10);

            // Section 2: Export Content
            contentHeader_.setBounds(area.removeFromTop(hdrH));
            area.removeFromTop(4);
            layoutRow(modeLabel_, modeCombo_);
            layoutRow(rangeLabel_, rangeCombo_);

            dividerYs_.push_back(area.getY() + 2);
            area.removeFromTop(10);

            // Section 3: Audio Format
            formatHeader_.setBounds(area.removeFromTop(hdrH));
            area.removeFromTop(4);
            layoutRow(formatLabel_, formatCombo_);
            {
                auto r = area.removeFromTop(rowH);
                rateLabel_.setBounds(r.removeFromLeft(lblW));
                r.removeFromLeft(8);
                const int halfW = (r.getWidth() - 12) / 2;
                rateCombo_.setBounds(r.removeFromLeft(halfW));
                r.removeFromLeft(12);
                qualityLabel_.setBounds(r.removeFromLeft(Typography::scaledPx(68)));
                qualityCombo_.setBounds(r);
                area.removeFromTop(gap);
            }

            dividerYs_.push_back(area.getY() + 2);
            area.removeFromTop(10);

            // Section 4: Metadata Tags (ID3 / Vorbis / FLAC / RIFF)
            metaHeader_.setBounds(area.removeFromTop(hdrH));
            area.removeFromTop(4);
            {
                auto r = area.removeFromTop(rowH);
                const int thirdW = (r.getWidth() - 12) / 3;
                metaTitleEditor_.setBounds(r.removeFromLeft(thirdW));
                r.removeFromLeft(6);
                metaArtistEditor_.setBounds(r.removeFromLeft(thirdW));
                r.removeFromLeft(6);
                metaAlbumEditor_.setBounds(r);
                area.removeFromTop(gap);
            }

            // Summary & Progress
            summaryLabel_.setBounds(area.removeFromTop(hdrH));
            area.removeFromTop(4);
            statusLabel_.setBounds(area.removeFromTop(hdrH - 2));
            area.removeFromTop(4);
            progressBar_.setBounds(area.removeFromTop(18));

            // Bottom buttons
            auto btnRow = getLocalBounds().reduced(18, 12).removeFromBottom(rowH);
            exportButton_.setBounds(btnRow.removeFromRight(Typography::scaledPx(110)));
            btnRow.removeFromRight(8);
            cancelButton_.setBounds(btnRow.removeFromRight(Typography::scaledPx(90)));
        }

    private:
        ExportFormat selectedFormat() const noexcept
        {
            switch (formatCombo_.getSelectedId())
            {
                case 2: return ExportFormat::Flac;
                case 3: return ExportFormat::Aiff;
                case 4: return ExportFormat::OggVorbis;
                case 5: return ExportFormat::Mp3;
                default: return ExportFormat::Wav;
            }
        }

        ExportMode selectedMode() const noexcept
        {
            switch (modeCombo_.getSelectedId())
            {
                case 2: return ExportMode::IndividualTracks;
                case 3: return ExportMode::FolderGroups;
                default: return ExportMode::MasterMix;
            }
        }

        void rebuildQualityOptions()
        {
            qualityCombo_.clear(juce::dontSendNotification);
            const auto fmt = selectedFormat();
            if (fmt == ExportFormat::Mp3)
            {
                qualityLabel_.setText("Bitrate:", juce::dontSendNotification);
                qualityCombo_.addItem("128 kbps", 128);
                qualityCombo_.addItem("192 kbps", 192);
                qualityCombo_.addItem("256 kbps", 256);
                qualityCombo_.addItem("320 kbps (High)", 320);
                qualityCombo_.setSelectedId(320, juce::dontSendNotification);
            }
            else if (fmt == ExportFormat::OggVorbis)
            {
                qualityLabel_.setText("Quality:", juce::dontSendNotification);
                qualityCombo_.addItem("Standard (~192 kbps)", 6);
                qualityCombo_.addItem("High (~256 kbps)", 8);
                qualityCombo_.addItem("Maximum (~320 kbps)", 10);
                qualityCombo_.setSelectedId(8, juce::dontSendNotification);
            }
            else if (fmt == ExportFormat::Wav)
            {
                qualityLabel_.setText("Bit Depth:", juce::dontSendNotification);
                qualityCombo_.addItem("16-bit PCM", 16);
                qualityCombo_.addItem("24-bit PCM", 24);
                qualityCombo_.addItem("32-bit Float", 32);
                qualityCombo_.setSelectedId(24, juce::dontSendNotification);
            }
            else
            {
                qualityLabel_.setText("Bit Depth:", juce::dontSendNotification);
                qualityCombo_.addItem("16-bit", 16);
                qualityCombo_.addItem("24-bit", 24);
                qualityCombo_.setSelectedId(24, juce::dontSendNotification);
            }
        }

        void updateSummary()
        {
            const juce::String base = nameEditor_.getText().trim().isNotEmpty() ? nameEditor_.getText().trim() : "mixdown";
            const juce::String ext = juce::String::fromUTF8(WavExporter::fileExtension(selectedFormat()).c_str());
            const auto mode = selectedMode();

            if (mode == ExportMode::MasterMix || song_.patterns().empty())
            {
                summaryLabel_.setText("Will write: " + base + ext, juce::dontSendNotification);
                return;
            }

            const auto& pat = song_.patterns().front();
            const bool anySolo = std::any_of(pat.tracks.begin(), pat.tracks.end(), [](const PatternTrack& t) { return t.solo; });
            auto isAudible = [&](const PatternTrack& t) { return !t.muted && (!anySolo || t.solo); };

            if (mode == ExportMode::IndividualTracks)
            {
                int count = 0;
                for (const auto& t : pat.tracks)
                    if (isAudible(t))
                        ++count;
                summaryLabel_.setText("Will write " + juce::String(count) + " individual track stem" +
                                          (count == 1 ? "" : "s") + " (" + base + " - 01 ... " + ext + ")",
                                      juce::dontSendNotification);
            }
            else
            {
                int folderFiles = 0;
                int ungroupedFiles = 0;
                std::unordered_set<int> handledFolders;
                for (const auto& f : pat.folders)
                {
                    bool any = false;
                    for (const auto& t : pat.tracks)
                        if (t.folderId == f.id && isAudible(t))
                            any = true;
                    if (any)
                    {
                        handledFolders.insert(f.id);
                        ++folderFiles;
                    }
                }
                for (const auto& t : pat.tracks)
                {
                    if ((t.folderId == 0 || handledFolders.count(t.folderId) == 0) && isAudible(t))
                        ++ungroupedFiles;
                }
                const int total = folderFiles + ungroupedFiles;
                summaryLabel_.setText("Will write " + juce::String(total) + " file" + (total == 1 ? "" : "s") +
                                          " (" + juce::String(folderFiles) + " merged folder" + (folderFiles == 1 ? "" : "s") +
                                          ", " + juce::String(ungroupedFiles) + " ungrouped track" + (ungroupedFiles == 1 ? "" : "s") + ")",
                                      juce::dontSendNotification);
            }
        }

        std::vector<juce::File> plannedOutputFiles(const ExportOptions& opt, const juce::String& base) const
        {
            std::vector<juce::File> files;
            auto sanitize = [](const juce::String& raw, const juce::String& fb)
            {
                auto clean = juce::File::createLegalFileName(raw).trim();
                return clean.isNotEmpty() ? clean : fb;
            };
            const juce::String cleanBase = sanitize(base, "mixdown");
            const juce::String ext = juce::String::fromUTF8(WavExporter::fileExtension(opt.format).c_str());

            if (opt.mode == ExportMode::MasterMix || song_.patterns().empty())
            {
                files.push_back(outputDir_.getChildFile(cleanBase + ext));
                return files;
            }

            const auto& pat = song_.patterns().front();
            const bool anySolo = std::any_of(pat.tracks.begin(), pat.tracks.end(), [](const PatternTrack& t) { return t.solo; });
            auto isAudible = [&](const PatternTrack& t) { return !t.muted && (!anySolo || t.solo); };

            if (opt.mode == ExportMode::IndividualTracks)
            {
                for (int t = 0; t < static_cast<int>(pat.tracks.size()); ++t)
                {
                    const auto& trk = pat.tracks[static_cast<std::size_t>(t)];
                    if (!isAudible(trk))
                        continue;
                    const juce::String num = juce::String::formatted("%02d ", t + 1);
                    const juce::String tName = sanitize(juce::String::fromUTF8(trk.name.c_str()), "Track " + juce::String(t + 1));
                    files.push_back(outputDir_.getChildFile(cleanBase + " - " + num + tName + ext));
                }
            }
            else if (opt.mode == ExportMode::FolderGroups)
            {
                std::unordered_set<int> handledFolders;
                for (const auto& f : pat.folders)
                {
                    bool any = false;
                    for (const auto& t : pat.tracks)
                        if (t.folderId == f.id && isAudible(t))
                            any = true;
                    if (any)
                    {
                        handledFolders.insert(f.id);
                        const juce::String fName = sanitize(juce::String::fromUTF8(f.name.c_str()), "Folder " + juce::String(f.id));
                        files.push_back(outputDir_.getChildFile(cleanBase + " - " + fName + ext));
                    }
                }
                for (int t = 0; t < static_cast<int>(pat.tracks.size()); ++t)
                {
                    const auto& trk = pat.tracks[static_cast<std::size_t>(t)];
                    if ((trk.folderId != 0 && handledFolders.count(trk.folderId) > 0) || !isAudible(trk))
                        continue;
                    const juce::String num = juce::String::formatted("%02d ", t + 1);
                    const juce::String tName = sanitize(juce::String::fromUTF8(trk.name.c_str()), "Track " + juce::String(t + 1));
                    files.push_back(outputDir_.getChildFile(cleanBase + " - " + num + tName + ext));
                }
            }
            return files;
        }

        void startExport()
        {
            if (exporting_)
                return;

            ExportOptions opt;
            opt.format = selectedFormat();
            opt.sampleRate = static_cast<double>(std::max(8000, rateCombo_.getSelectedId()));
            if (opt.format == ExportFormat::Mp3)
            {
                opt.bitsPerSample = 16;
                opt.mp3BitrateKbps = std::clamp(qualityCombo_.getSelectedId(), 64, 320);
            }
            else if (opt.format == ExportFormat::OggVorbis)
            {
                opt.bitsPerSample = 16;
                opt.qualityOptionIndex = std::clamp(qualityCombo_.getSelectedId(), 0, 10);
            }
            else
            {
                opt.bitsPerSample = qualityCombo_.getSelectedId() > 0 ? qualityCombo_.getSelectedId() : 24;
                opt.qualityOptionIndex = 5;
            }
            opt.range = (rangeCombo_.getSelectedId() == 2) ? ExportRange::LoopRegion : ExportRange::FullSong;
            opt.loopStartStep = loopStartStep_;
            opt.loopEndStep = loopEndStep_;
            opt.mode = selectedMode();
            opt.title = metaTitleEditor_.getText().trim().toStdString();
            opt.artist = metaArtistEditor_.getText().trim().toStdString();
            opt.album = metaAlbumEditor_.getText().trim().toStdString();

            // Persist chosen Export Audio settings for next time
            {
                auto p = LayoutManager::loadPreferences();
                p.exportFormatId = formatCombo_.getSelectedId();
                p.exportSampleRateId = rateCombo_.getSelectedId();
                p.exportQualityId = qualityCombo_.getSelectedId();
                p.exportModeId = modeCombo_.getSelectedId();
                p.exportRangeId = rangeCombo_.getSelectedId();
                p.exportOutputDir = outputDir_.getFullPathName();
                LayoutManager::savePreferences(p);
            }

            const juce::String baseJ = nameEditor_.getText().trim().isNotEmpty() ? nameEditor_.getText().trim() : "mixdown";
            const auto planned = plannedOutputFiles(opt, baseJ);
            std::vector<juce::File> existing;
            for (const auto& f : planned)
                if (f.existsAsFile())
                    existing.push_back(f);

            if (!existing.empty())
            {
                const juce::String title = (existing.size() == 1) ? "Overwrite Existing File?" : "Overwrite Existing Files?";
                const juce::String msg = (existing.size() == 1)
                    ? ("The file already exists:\n" + existing.front().getFileName() + "\n\nDo you want to overwrite it?")
                    : (juce::String(static_cast<int>(existing.size())) + " export files already exist in:\n" +
                       outputDir_.getFullPathName() + "\n(e.g. " + existing.front().getFileName() + ")\n\nDo you want to overwrite them?");

                juce::Component::SafePointer<ExportAudioDialogContent> safeThis(this);
                const std::filesystem::path destDir(outputDir_.getFullPathName().toStdString());
                const std::string baseName = baseJ.toStdString();
                juce::AlertWindow::showOkCancelBox(
                    juce::MessageBoxIconType::WarningIcon, title, msg, "Overwrite", "Cancel", this,
                    juce::ModalCallbackFunction::create([safeThis, opt, destDir, baseName](int result)
                    {
                        if (result == 1 && safeThis != nullptr)
                            safeThis->beginExportRun(opt, destDir, baseName);
                    }));
                return;
            }

            beginExportRun(opt, std::filesystem::path(outputDir_.getFullPathName().toStdString()), baseJ.toStdString());
        }

        void beginExportRun(const ExportOptions& opt, const std::filesystem::path& destDir, const std::string& baseName)
        {
            if (exporting_)
                return;

            // Suspend live audio output & prepare hosted plugins exclusively for offline bounce at opt.sampleRate
            engine_.beginOfflineExport(opt.sampleRate, 512);

            exporting_ = true;
            cancelFlag_->store(false, std::memory_order_release);
            progressVal_ = 0.0;
            progressBar_.setVisible(true);
            exportButton_.setEnabled(false);
            nameEditor_.setEnabled(false);
            browseButton_.setEnabled(false);
            modeCombo_.setEnabled(false);
            rangeCombo_.setEnabled(false);
            formatCombo_.setEnabled(false);
            rateCombo_.setEnabled(false);
            qualityCombo_.setEnabled(false);
            statusLabel_.setText("Preparing export...", juce::dontSendNotification);

            Song songCopy = song_;
            auto cancelFlag = cancelFlag_;
            juce::Component::SafePointer<ExportAudioDialogContent> safeThis(this);
            juce::Component::SafePointer<MainContainer> safeOwner(&owner_);

            std::thread([safeThis, safeOwner, songCopy = std::move(songCopy), opt, destDir, baseName,
                         cancelFlag, &sc = stretchCache_, &ph = engine_.pluginHost()]() mutable
            {
                std::vector<std::filesystem::path> written;
                const bool ok = WavExporter::exportAudio(
                    songCopy, sc, opt, destDir, baseName,
                    [safeThis](float p)
                    {
                        juce::MessageManager::callAsync([safeThis, p]()
                        {
                            if (safeThis != nullptr)
                                safeThis->progressVal_ = static_cast<double>(std::clamp(p, 0.0f, 1.0f));
                        });
                    },
                    [safeThis](const std::string& msg)
                    {
                        const juce::String jMsg = juce::String::fromUTF8(msg.c_str());
                        juce::MessageManager::callAsync([safeThis, jMsg]()
                        {
                            if (safeThis != nullptr)
                                safeThis->statusLabel_.setText(jMsg, juce::dontSendNotification);
                        });
                    },
                    &ph, cancelFlag.get(), &written);

                const bool wasCanceled = cancelFlag->load(std::memory_order_acquire);
                juce::MessageManager::callAsync([safeThis, safeOwner, ok, wasCanceled, written = std::move(written), destDir]()
                {
                    if (safeOwner != nullptr)
                        safeOwner->engine_.endOfflineExport();
                    if (safeThis != nullptr)
                    {
                        safeThis->exporting_ = false;
                        if (auto* dw = safeThis->findParentComponentOfClass<juce::DialogWindow>())
                            dw->exitModalState(ok ? 1 : 0);
                    }
                    if (safeOwner != nullptr)
                    {
                        if (wasCanceled)
                        {
                            safeOwner->showToast("Export canceled");
                        }
                        else if (ok)
                        {
                            const juce::String msg = (written.size() == 1)
                                ? ("Exported:\n" + juce::String::fromUTF8(written.front().string().c_str()))
                                : ("Exported " + juce::String(static_cast<int>(written.size())) + " files to:\n" +
                                   juce::String::fromUTF8(destDir.string().c_str()));
                            const juce::File revealTarget = (written.size() == 1)
                                ? juce::File(juce::String::fromUTF8(written.front().string().c_str()))
                                : juce::File(juce::String::fromUTF8(destDir.string().c_str()));
                            juce::AlertWindow::showOkCancelBox(
                                juce::MessageBoxIconType::InfoIcon, "Export Complete", msg,
                                "Open Folder", "Close", safeOwner.getComponent(),
                                juce::ModalCallbackFunction::create([revealTarget](int res) {
                                    if (res == 1 && revealTarget.exists())
                                        revealTarget.revealToUser();
                                }));
                        }
                        else
                        {
                            juce::AlertWindow::showMessageBoxAsync(
                                juce::MessageBoxIconType::WarningIcon, "Export Failed",
                                "Could not export audio. Check that at least one track is unmuted and the destination folder is writable.");
                        }
                    }
                });
            }).detach();
        }

        MainContainer& owner_;
        const Song& song_;
        StretchCache& stretchCache_;
        AudioEngine& engine_;
        juce::File outputDir_;
        int loopStartStep_ = 0;
        int loopEndStep_ = 0;

        juce::Label destHeader_{"DestHdr", "Destination"};
        juce::Label nameLabel_{"NameLbl", "File Name / Prefix:"};
        juce::TextEditor nameEditor_;
        juce::Label folderLabel_{"DirLbl", "Output Folder:"};
        juce::Label folderPathLabel_;
        juce::TextButton browseButton_{"Browse..."};
        std::unique_ptr<juce::FileChooser> dirChooser_;
        juce::Label metaHeader_{"MetaHdr", "Metadata Tags (ID3 / FLAC / OGG / WAV)"};
        juce::TextEditor metaTitleEditor_;
        juce::TextEditor metaArtistEditor_;
        juce::TextEditor metaAlbumEditor_;

        juce::Label contentHeader_{"ContHdr", "Export Content"};
        juce::Label modeLabel_{"ModeLbl", "Export Mode:"};
        juce::ComboBox modeCombo_;
        juce::Label rangeLabel_{"RangeLbl", "Time Range:"};
        juce::ComboBox rangeCombo_;

        juce::Label formatHeader_{"FmtHdr", "Audio Format"};
        juce::Label formatLabel_{"FmtLbl", "Format:"};
        juce::ComboBox formatCombo_;
        juce::Label rateLabel_{"RateLbl", "Sample Rate:"};
        juce::ComboBox rateCombo_;
        juce::Label qualityLabel_{"QualLbl", "Bit Depth:"};
        juce::ComboBox qualityCombo_;

        juce::Label summaryLabel_;
        juce::Label statusLabel_;
        double progressVal_ = 0.0;
        juce::ProgressBar progressBar_;
        juce::TextButton exportButton_{"Export"};
        juce::TextButton cancelButton_{"Cancel"};

        std::vector<int> dividerYs_;
        bool exporting_ = false;
        std::shared_ptr<std::atomic<bool>> cancelFlag_ = std::make_shared<std::atomic<bool>>(false);
    };

    juce::File initialDir = currentProjectDir_.has_value()
                                ? juce::File(juce::String::fromUTF8(currentProjectDir_->string().c_str()))
                                : juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    if (!initialDir.isDirectory())
        initialDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);

    const int lStart = (patternView_ != nullptr) ? patternView_->loopStartStep() : 0;
    const int lEnd = (patternView_ != nullptr) ? patternView_->loopEndStep() : 0;

    auto* content = new ExportAudioDialogContent(*this, song_, stretchCache_, engine_,
                                                 initialDir, activeProjectDisplayName(), lStart, lEnd);
    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(content);
    opts.dialogTitle = "Export Audio";
    opts.dialogBackgroundColour = Palette::surface;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = false;
    opts.launchAsync();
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
        saveProjectDialog(mods.isShiftDown(), {}, false);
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

    // Bare 'B' toggles the Bottom Dock (as advertised in View menu & Shortcuts dialog)
    if (!isCmdOrCtrl && !mods.isAltDown() && !mods.isShiftDown() &&
        (key.isKeyCode('B') || key.getTextCharacter() == 'b' || key.getTextCharacter() == 'B'))
    {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (dynamic_cast<juce::TextEditor*>(focused) == nullptr && patternView_ != nullptr)
        {
            // If Virtual MIDI Keyboard is open, 'B' is a musical key — let the keyboard have it first
            if (!(virtualKeyboardWindow_ != nullptr && virtualKeyboardWindow_->isVisible()))
            {
                patternView_->setDockVisible(!patternView_->isDockVisible());
                menuItemsChanged();
                return true;
            }
        }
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

void MainContainer::setTransportDockMode(TransportBar::DockMode mode,
                                         std::optional<juce::Rectangle<int>> customFloatingBounds)
{
    if (transportBar_ == nullptr)
        return;

    // Save current floating bounds if leaving floating mode
    if (floatingTransportWindow_ != nullptr)
    {
        lastTransportFloatingBounds_ = floatingTransportWindow_->getBounds();
        floatingTransportWindow_->clearContentComponent();
        floatingTransportWindow_.reset();
    }

    // Detach from PatternView top dock if previously attached there
    if (patternView_ != nullptr)
        patternView_->setTopDockedTransportBar(nullptr, 0);

    // Detach from MainContainer if previously attached there
    if (transportBar_->getParentComponent() == this)
        removeChildComponent(transportBar_.get());

    transportDockMode_ = mode;
    if (mode != TransportBar::DockMode::Floating)
        lastDockedTransportMode_ = mode;

    transportBar_->setDockMode(mode);

    if (mode == TransportBar::DockMode::Bottom)
    {
        addAndMakeVisible(transportBar_.get());
    }
    else if (mode == TransportBar::DockMode::TopBelowToolbar)
    {
        if (patternView_ != nullptr)
            patternView_->setTopDockedTransportBar(transportBar_.get(), TransportBar::kHeight);
        else
            addAndMakeVisible(transportBar_.get());
    }
    else if (mode == TransportBar::DockMode::Floating)
    {
        juce::Component::SafePointer<MainContainer> safeThis(this);
        floatingTransportWindow_ = std::make_unique<FloatingTransportWindow>(
            [safeThis]()
            {
                if (safeThis != nullptr)
                {
                    const auto target = safeThis->lastDockedTransportMode_;
                    juce::MessageManager::callAsync([safeThis, target]() {
                        if (safeThis != nullptr)
                            safeThis->setTransportDockMode(target);
                    });
                }
            },
            [safeThis](const juce::KeyPress& key) -> bool
            {
                if (safeThis != nullptr)
                    return safeThis->keyPressed(key);
                return false;
            });

        floatingTransportWindow_->setContentNonOwned(transportBar_.get(), false);
        transportBar_->setVisible(true);

        juce::Rectangle<int> bounds;
        if (customFloatingBounds.has_value() && !customFloatingBounds->isEmpty())
        {
            bounds = *customFloatingBounds;
        }
        else if (!lastTransportFloatingBounds_.isEmpty())
        {
            bounds = lastTransportFloatingBounds_;
        }
        else
        {
            const auto mainScreen = getScreenBounds();
            const int fw = std::clamp(mainScreen.getWidth() > 0 ? mainScreen.getWidth() - 80 : 1120, 980, 1400);
            const int fx = mainScreen.getCentreX() - fw / 2;
            const int fy = std::max(40, mainScreen.getY() + 60);
            bounds = {fx, fy, fw, TransportBar::kHeight + 28};
        }

        // Clamp to available display area; leave resize maxHeight generous so macOS native titlebar isn't clipped
        const auto area = juce::Desktop::getInstance().getDisplays().getTotalBounds(true);
        const int clampedW = std::clamp(bounds.getWidth(), 1080, std::max(1080, area.getWidth()));
        const int clampedX = std::clamp(bounds.getX(), area.getX(), std::max(area.getX(), area.getRight() - clampedW));
        const int clampedY = std::clamp(bounds.getY(), area.getY(), std::max(area.getY(), area.getBottom() - 120));
        floatingTransportWindow_->setTopLeftPosition(clampedX, clampedY);
        floatingTransportWindow_->setContentComponentSize(clampedW, TransportBar::kHeight);
        floatingTransportWindow_->setVisible(true);
        floatingTransportWindow_->setContentComponentSize(clampedW, TransportBar::kHeight);
        floatingTransportWindow_->toFront(true);
    }

    menuItemsChanged();
    resized();
}

void MainContainer::resized()
{
#if JUCE_MAC
    constexpr int kMenuBarHeight = 0;
#else
    const int kMenuBarHeight = std::max(26, Typography::scaledPx(26));
#endif
    const int bottomBarHeight = (transportDockMode_ == TransportBar::DockMode::Bottom) ? TransportBar::kHeight : 0;
    const int mainW = getWidth();

#if !JUCE_MAC
    if (menuBar_ != nullptr)
        menuBar_->setBounds(0, 0, mainW, kMenuBarHeight);
#endif

    // Bottom transport bar (only when docked at bottom)
    if (transportBar_ != nullptr && transportDockMode_ == TransportBar::DockMode::Bottom)
        transportBar_->setBounds(0, getHeight() - bottomBarHeight, mainW, bottomBarHeight);

    // Optional GitHub update notification banner
    int contentY = kMenuBarHeight;
    if (updateBanner_ != nullptr && updateBanner_->isVisible())
    {
        constexpr int kUpdateBannerHeight = 34;
        updateBanner_->setBounds(0, contentY, mainW, kUpdateBannerHeight);
        contentY += kUpdateBannerHeight;
    }

    // Main workspace area (no redundant top bar — single clean workspace toolbar in PatternView)
    const int contentH = std::max(0, getHeight() - contentY - bottomBarHeight);

    if (patternView_ != nullptr)
        patternView_->setBounds(0, contentY, mainW, contentH);

    // Toast notification overlay (floating above bottom edge / transport bar)
    const int toastW = std::clamp(320, 200, std::max(200, mainW - 40));
    constexpr int toastH = 34;
    toastOverlay_.setBounds((mainW - toastW) / 2, getHeight() - bottomBarHeight - toastH - 10, toastW, toastH);
    toastOverlay_.toFront(true);
}

} // namespace trami
