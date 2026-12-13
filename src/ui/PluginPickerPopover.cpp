#include "ui/PluginPickerPopover.h"

#include "ui/TramiLookAndFeel.h"

#include <algorithm>

namespace trami
{

PluginPickerPopover::PluginPickerPopover(PluginHost& pluginHost,
                                         Mode mode,
                                         const juce::String& title,
                                         const std::string& currentIdentifier,
                                         bool hasCurrentPlugin,
                                         std::vector<SharedHostOption> sharedHosts,
                                         Callbacks callbacks)
    : pluginHost_(pluginHost),
      mode_(mode),
      title_(title),
      currentIdentifier_(currentIdentifier),
      hasCurrentPlugin_(hasCurrentPlugin),
      sharedHosts_(std::move(sharedHosts)),
      callbacks_(std::move(callbacks))
{
    allPlugins_ = (mode_ == Mode::Instruments) ? pluginHost_.availableInstrumentPlugins()
                                               : pluginHost_.availableEffectPlugins();

    titleLabel_.setText(title_, juce::dontSendNotification);
    titleLabel_.setFont(Typography::bold(13.0f));
    titleLabel_.setColour(juce::Label::textColourId, Palette::ink());
    addAndMakeVisible(titleLabel_);

    searchBox_.setTextToShowWhenEmpty(
        mode_ == Mode::Instruments ? "Search instruments or vendors..." : "Search effects or vendors...",
        Palette::textDim);
    searchBox_.setFont(Typography::body(false));
    searchBox_.setColour(juce::TextEditor::backgroundColourId, Palette::background);
    searchBox_.setColour(juce::TextEditor::outlineColourId, Palette::gridLine);
    searchBox_.setColour(juce::TextEditor::focusedOutlineColourId, Palette::accent);
    searchBox_.setColour(juce::TextEditor::textColourId, Palette::ink());
    searchBox_.onTextChange = [this]() { rebuildFilteredList(); };
    searchBox_.onReturnKey = [this]()
    {
        const int sel = listBox_.getSelectedRow();
        if (sel >= 0 && sel < static_cast<int>(filtered_.size()))
            activateRow(sel);
        else if (!filtered_.empty())
            activateRow(0);
    };
    searchBox_.onEscapeKey = [this]() { dismissCallOut(); };
    addAndMakeVisible(searchBox_);

    auto setupFilterBtn = [this](juce::TextButton& btn, int filterId)
    {
        btn.setClickingTogglesState(false);
        btn.onClick = [this, filterId]()
        {
            formatFilter_ = filterId;
            auto style = [this](juce::TextButton& b, int id)
            {
                const bool active = (formatFilter_ == id);
                b.setColour(juce::TextButton::buttonColourId,
                            active ? Palette::accent.withAlpha(0.28f) : Palette::surface);
                b.setColour(juce::TextButton::textColourOffId,
                            active ? Palette::accent : Palette::textDim);
            };
            style(filterAllBtn_, 0);
            style(filterVst3Btn_, 1);
            style(filterAuBtn_, 2);
            rebuildFilteredList();
        };
        addAndMakeVisible(btn);
    };
    setupFilterBtn(filterAllBtn_, 0);
    setupFilterBtn(filterVst3Btn_, 1);
#if JUCE_MAC
    setupFilterBtn(filterAuBtn_, 2);
#else
    filterAuBtn_.setVisible(false);
#endif
    filterAllBtn_.setColour(juce::TextButton::buttonColourId, Palette::accent.withAlpha(0.28f));
    filterAllBtn_.setColour(juce::TextButton::textColourOffId, Palette::accent);
    filterVst3Btn_.setColour(juce::TextButton::buttonColourId, Palette::surface);
    filterVst3Btn_.setColour(juce::TextButton::textColourOffId, Palette::textDim);
    filterAuBtn_.setColour(juce::TextButton::buttonColourId, Palette::surface);
    filterAuBtn_.setColour(juce::TextButton::textColourOffId, Palette::textDim);

    openUiBtn_.setTooltip("Open native plugin editor window");
    openUiBtn_.onClick = [this]()
    {
        auto cb = callbacks_.onOpenCurrentUi;
        dismissCallOut();
        if (cb)
            cb();
    };
    addChildComponent(openUiBtn_);
    openUiBtn_.setVisible(hasCurrentPlugin_ && static_cast<bool>(callbacks_.onOpenCurrentUi));

    removeBtn_.setTooltip("Remove current plugin");
    removeBtn_.setColour(juce::TextButton::textColourOffId, Palette::danger);
    removeBtn_.onClick = [this]()
    {
        auto cb = callbacks_.onRemoveCurrent;
        dismissCallOut();
        if (cb)
            cb();
    };
    addChildComponent(removeBtn_);
    removeBtn_.setVisible(hasCurrentPlugin_ && static_cast<bool>(callbacks_.onRemoveCurrent));

    statusLabel_.setFont(Typography::small(false));
    statusLabel_.setColour(juce::Label::textColourId, Palette::textDim);
    statusLabel_.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(statusLabel_);

    scanBtn_.setTooltip("Rescan system folders for VST3 / AU plugins");
    scanBtn_.onClick = [this]() { toggleInlineScan(); };
    addAndMakeVisible(scanBtn_);

    listBox_.setModel(this);
    listBox_.setRowHeight(34);
    listBox_.setColour(juce::ListBox::backgroundColourId, Palette::background);
    listBox_.setColour(juce::ListBox::outlineColourId, Palette::gridLine);
    listBox_.setOutlineThickness(1);
    addAndMakeVisible(listBox_);

    rebuildFilteredList();
    updateStatusLabel();
    setSize(340, 390);

    // Deferred first-time scan: if no plugin cache exists yet, scan automatically on first open
    // and cache to disk so subsequent opens are instant until the user clicks Rescan.
    if (!pluginHost_.hasCachedPluginScan() && !pluginHost_.isScanning())
        toggleInlineScan();

    // Auto-focus the search box once shown inside the CallOutBox
    juce::Component::SafePointer<PluginPickerPopover> safeThis(this);
    juce::MessageManager::callAsync([safeThis]()
    {
        if (safeThis != nullptr)
            safeThis->searchBox_.grabKeyboardFocus();
    });
}

PluginPickerPopover::~PluginPickerPopover()
{
    stopTimer();
    if (inlineScanning_ && pluginHost_.isScanning())
        pluginHost_.finishPluginScan();
}

void PluginPickerPopover::updateStatusLabel()
{
    if (inlineScanning_)
        return;
    const int n = allPlugins_.size();
    const juce::String noun = (mode_ == Mode::Instruments) ? "instrument" : "effect";
    statusLabel_.setText(juce::String(n) + " " + noun + (n == 1 ? "" : "s") + " cached",
                         juce::dontSendNotification);
}

void PluginPickerPopover::toggleInlineScan()
{
    if (inlineScanning_ || pluginHost_.isScanning())
    {
        stopTimer();
        inlineScanning_ = false;
        pluginHost_.finishPluginScan();
        scanBtn_.setButtonText("Rescan");
        allPlugins_ = (mode_ == Mode::Instruments) ? pluginHost_.availableInstrumentPlugins()
                                                   : pluginHost_.availableEffectPlugins();
        rebuildFilteredList();
        updateStatusLabel();
        repaint();
        return;
    }

    inlineScanning_ = true;
    scanSkipped_ = 0;
    scanBtn_.setButtonText("Stop");
    statusLabel_.setText("Scanning VST3 / AU plugins...", juce::dontSendNotification);
    pluginHost_.beginDefaultPluginScan();
    startTimer(10);
    repaint();
}

void PluginPickerPopover::timerCallback()
{
    if (!inlineScanning_ || !pluginHost_.isScanning())
    {
        stopTimer();
        inlineScanning_ = false;
        scanBtn_.setButtonText("Rescan");
        updateStatusLabel();
        return;
    }

    juce::String status;
    int skipped = 0;
    const bool more = pluginHost_.scanNextPlugin(status, skipped);
    scanSkipped_ = skipped;

    const int pct = std::clamp(juce::roundToInt(pluginHost_.scanProgress() * 100.0f), 0, 100);
    if (status.isNotEmpty())
        statusLabel_.setText("(" + juce::String(pct) + "%) " + status, juce::dontSendNotification);

    if (!more)
    {
        stopTimer();
        inlineScanning_ = false;
        pluginHost_.finishPluginScan();
        scanBtn_.setButtonText("Rescan");
        allPlugins_ = (mode_ == Mode::Instruments) ? pluginHost_.availableInstrumentPlugins()
                                                   : pluginHost_.availableEffectPlugins();
        rebuildFilteredList();
        juce::String summary = juce::String(allPlugins_.size()) +
                               (mode_ == Mode::Instruments ? " instruments" : " effects") + " found";
        if (scanSkipped_ > 0)
            summary += " (" + juce::String(scanSkipped_) + " skipped)";
        statusLabel_.setText(summary, juce::dontSendNotification);
        repaint();
    }
}

void PluginPickerPopover::rebuildFilteredList()
{
    filtered_.clear();
    const juce::String query = searchBox_.getText().trim().toLowerCase();

    // Shared instrument hosts appear first when matching the query
    for (const auto& sh : sharedHosts_)
    {
        if (query.isEmpty() || sh.label.toLowerCase().contains(query) || juce::String("share").contains(query))
        {
            Entry e;
            e.isSharedHost = true;
            e.shared = sh;
            filtered_.push_back(std::move(e));
        }
    }

    for (const auto& desc : allPlugins_)
    {
        if (formatFilter_ == 1 && !desc.pluginFormatName.containsIgnoreCase("VST3"))
            continue;
        if (formatFilter_ == 2 && !desc.pluginFormatName.containsIgnoreCase("AudioUnit"))
            continue;

        if (query.isNotEmpty())
        {
            const bool matchName = desc.name.toLowerCase().contains(query);
            const bool matchVendor = desc.manufacturerName.toLowerCase().contains(query);
            const bool matchCat = desc.category.toLowerCase().contains(query);
            const bool matchFmt = desc.pluginFormatName.toLowerCase().contains(query);
            if (!matchName && !matchVendor && !matchCat && !matchFmt)
                continue;
        }

        Entry e;
        e.isSharedHost = false;
        e.desc = desc;
        filtered_.push_back(std::move(e));
    }

    listBox_.updateContent();
    if (!filtered_.empty())
        listBox_.selectRow(0);
    else
        listBox_.deselectAllRows();
    repaint();
}

void PluginPickerPopover::activateRow(int row)
{
    if (row < 0 || row >= static_cast<int>(filtered_.size()))
        return;

    const Entry chosen = filtered_[static_cast<std::size_t>(row)];
    auto onPlugin = callbacks_.onPluginChosen;
    auto onShare = callbacks_.onShareHostChosen;
    dismissCallOut();

    if (chosen.isSharedHost)
    {
        if (onShare)
            onShare(chosen.shared.trackIndex);
    }
    else
    {
        if (onPlugin)
            onPlugin(chosen.desc);
    }
}

void PluginPickerPopover::dismissCallOut()
{
    if (auto* callOut = findParentComponentOfClass<juce::CallOutBox>())
        callOut->dismiss();
}

bool PluginPickerPopover::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::downKey && !filtered_.empty())
    {
        const int next = std::min(static_cast<int>(filtered_.size()) - 1, listBox_.getSelectedRow() + 1);
        listBox_.selectRow(next);
        listBox_.scrollToEnsureRowIsOnscreen(next);
        return true;
    }
    if (key == juce::KeyPress::upKey && !filtered_.empty())
    {
        const int prev = std::max(0, listBox_.getSelectedRow() - 1);
        listBox_.selectRow(prev);
        listBox_.scrollToEnsureRowIsOnscreen(prev);
        return true;
    }
    if (key == juce::KeyPress::returnKey && !filtered_.empty())
    {
        const int sel = std::max(0, listBox_.getSelectedRow());
        activateRow(sel);
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        dismissCallOut();
        return true;
    }
    return false;
}

int PluginPickerPopover::getNumRows()
{
    return static_cast<int>(filtered_.size());
}

void PluginPickerPopover::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int>(filtered_.size()))
        return;

    const auto& entry = filtered_[static_cast<std::size_t>(rowNumber)];
    const bool isCurrent = entry.isSharedHost
                               ? entry.shared.active
                               : (!currentIdentifier_.empty() &&
                                  entry.desc.createIdentifierString().toStdString() == currentIdentifier_);

    if (rowIsSelected)
    {
        g.setColour(Palette::accent.withAlpha(0.22f));
        g.fillRect(0, 0, width, height);
    }
    else if (rowNumber % 2 == 1)
    {
        g.setColour(Palette::ink().withAlpha(0.025f));
        g.fillRect(0, 0, width, height);
    }

    if (entry.isSharedHost)
    {
        const juce::Colour teal(0xff2dd4bf);
        g.setColour(teal.withAlpha(0.18f));
        g.fillRoundedRectangle(6.0f, 5.0f, 38.0f, static_cast<float>(height - 10), 4.0f);
        g.setColour(teal);
        g.setFont(Typography::bold(9.5f));
        g.drawText("SHARE", 6, 5, 38, height - 10, juce::Justification::centred, false);

        g.setColour(isCurrent ? teal : Palette::ink());
        g.setFont(Typography::bold(12.0f));
        g.drawText(entry.shared.label, 52, 0, width - 60, height, juce::Justification::centredLeft, true);
        return;
    }

    // Optional cached thumbnail preview on the left
    const auto thumb = pluginHost_.pluginThumbnail(entry.desc.createIdentifierString().toStdString());
    int textLeft = 10;
    if (thumb.isValid())
    {
        const juce::Rectangle<float> tr(6.0f, 4.0f, 38.0f, static_cast<float>(height - 8));
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(thumb, tr, juce::RectanglePlacement::centred);
        g.setColour(Palette::ink().withAlpha(0.18f));
        g.drawRoundedRectangle(tr, 2.0f, 0.8f);
        textLeft = 50;
    }

    // Format badge on the right
    const juce::String fmt = entry.desc.pluginFormatName.containsIgnoreCase("AudioUnit") ? "AU" : "VST3";
    const int badgeW = 34;
    const juce::Rectangle<float> badgeRect(static_cast<float>(width - badgeW - 8),
                                           static_cast<float>((height - 16) / 2),
                                           static_cast<float>(badgeW), 16.0f);
    g.setColour(Palette::surface.brighter(0.08f));
    g.fillRoundedRectangle(badgeRect, 3.0f);
    g.setColour(Palette::textDim);
    g.setFont(Typography::micro(true));
    g.drawText(fmt, badgeRect.toNearestInt(), juce::Justification::centred, false);

    // Plugin name + vendor subtitle
    const int textW = std::max(40, width - textLeft - badgeW - 16);
    g.setColour(isCurrent ? Palette::accent : Palette::ink());
    g.setFont(Typography::bold(12.0f));
    g.drawText(entry.desc.name, textLeft, 3, textW, 16, juce::Justification::centredLeft, true);

    if (entry.desc.manufacturerName.isNotEmpty())
    {
        g.setColour(Palette::textDim);
        g.setFont(Typography::micro(false));
        g.drawText(entry.desc.manufacturerName, textLeft, 18, textW, 13, juce::Justification::centredLeft, true);
    }
}

void PluginPickerPopover::listBoxItemClicked(int rowNumber, const juce::MouseEvent&)
{
    activateRow(rowNumber);
}

void PluginPickerPopover::listBoxItemDoubleClicked(int rowNumber, const juce::MouseEvent&)
{
    activateRow(rowNumber);
}

void PluginPickerPopover::returnKeyPressed(int lastRowSelected)
{
    activateRow(lastRowSelected);
}

void PluginPickerPopover::paint(juce::Graphics& g)
{
    g.fillAll(Palette::panelBackground);
    if (filtered_.empty())
    {
        g.setColour(Palette::textDim);
        g.setFont(Typography::regular(12.0f));
        const juce::String msg = inlineScanning_
                                     ? "Scanning VST3 / AU plugins..."
                                     : (allPlugins_.isEmpty()
                                            ? "No plugins cached yet. Click Rescan below."
                                            : "No matching plugins");
        g.drawText(msg, listBox_.getBounds().reduced(12), juce::Justification::centred, true);
    }
}

void PluginPickerPopover::resized()
{
    auto area = getLocalBounds().reduced(10);

    // Header row: title + optional Open UI / Remove buttons
    auto header = area.removeFromTop(24);
    if (removeBtn_.isVisible())
    {
        removeBtn_.setBounds(header.removeFromRight(62));
        header.removeFromRight(4);
    }
    if (openUiBtn_.isVisible())
    {
        openUiBtn_.setBounds(header.removeFromRight(60));
        header.removeFromRight(6);
    }
    titleLabel_.setBounds(header);

    area.removeFromTop(6);

    // Search + format filters
    auto searchRow = area.removeFromTop(26);
#if JUCE_MAC
    filterAuBtn_.setBounds(searchRow.removeFromRight(32));
    searchRow.removeFromRight(3);
#endif
    filterVst3Btn_.setBounds(searchRow.removeFromRight(42));
    searchRow.removeFromRight(3);
    filterAllBtn_.setBounds(searchRow.removeFromRight(32));
    searchRow.removeFromRight(6);
    searchBox_.setBounds(searchRow);

    area.removeFromTop(8);

    // Footer row: status + Rescan button
    auto footer = area.removeFromBottom(24);
    scanBtn_.setBounds(footer.removeFromRight(66));
    footer.removeFromRight(6);
    statusLabel_.setBounds(footer);
    area.removeFromBottom(6);

    listBox_.setBounds(area);
}

} // namespace trami
