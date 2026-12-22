#include "ui/TrackHeader.h"

#include "io/SampleImporter.h"

#include "ui/PatternGrid.h"
#include "ui/TramiLookAndFeel.h"

#include <algorithm>

namespace trami
{

class TrackColorPicker : public juce::Component
{
public:
    TrackColorPicker(std::uint32_t currentColor, std::function<void(std::uint32_t)> onPick)
        : currentColor_(currentColor), onPick_(std::move(onPick))
    {
        addAndMakeVisible(autoBtn_);
        autoBtn_.setButtonText("Reset to Auto Color");
        autoBtn_.onClick = [this]()
        {
            if (onPick_)
                onPick_(0);
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
        };
        setSize(kCols * (kSwatch + kGap) + kPad * 2 - kGap,
                kRows * (kSwatch + kGap) + kPad * 2 + 28);
    }

    void resized() override
    {
        autoBtn_.setBounds(kPad, getHeight() - kPad - 22, getWidth() - kPad * 2, 22);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::surface);
        for (int i = 0; i < 32; ++i)
        {
            const auto r = swatchRect(i).toFloat();
            const std::uint32_t col = Palette::kTrackColors[static_cast<std::size_t>(i)];
            g.setColour(juce::Colour(col));
            g.fillRoundedRectangle(r, 4.0f);

            if (col == currentColor_)
            {
                g.setColour(Palette::ink());
                g.drawRoundedRectangle(r.expanded(1.0f), 4.5f, 2.0f);
            }
            else if (i == hovered_)
            {
                g.setColour(Palette::ink().withAlpha(0.75f));
                g.drawRoundedRectangle(r, 4.0f, 1.5f);
            }
            else
            {
                g.setColour(juce::Colours::black.withAlpha(0.35f));
                g.drawRoundedRectangle(r, 4.0f, 1.0f);
            }
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int idx = hitSwatch(e.getPosition());
        if (idx != hovered_)
        {
            hovered_ = idx;
            setMouseCursor(idx >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        hovered_ = -1;
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int idx = hitSwatch(e.getPosition());
        if (idx >= 0 && idx < 32)
        {
            if (onPick_)
                onPick_(Palette::kTrackColors[static_cast<std::size_t>(idx)]);
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
        }
    }

private:
    static constexpr int kCols = 8;
    static constexpr int kRows = 4;
    static constexpr int kSwatch = 22;
    static constexpr int kGap = 5;
    static constexpr int kPad = 8;

    juce::Rectangle<int> swatchRect(int index) const
    {
        const int col = index % kCols;
        const int row = index / kCols;
        return {kPad + col * (kSwatch + kGap), kPad + row * (kSwatch + kGap), kSwatch, kSwatch};
    }

    int hitSwatch(juce::Point<int> pt) const
    {
        for (int i = 0; i < 32; ++i)
            if (swatchRect(i).contains(pt))
                return i;
        return -1;
    }

    std::uint32_t currentColor_ = 0;
    std::function<void(std::uint32_t)> onPick_;
    juce::TextButton autoBtn_;
    int hovered_ = -1;
};

class TrackFxButton : public juce::TextButton
{
public:
    explicit TrackFxButton(const juce::String& text) : juce::TextButton(text) {}
    std::function<void()> onBypassToggle;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if ((e.mods.isPopupMenu() || e.mods.isAltDown()) && onBypassToggle)
        {
            onBypassToggle();
            return;
        }
        juce::TextButton::mouseDown(e);
    }
};

class TrackInputButton : public juce::TextButton
{
public:
    explicit TrackInputButton(const juce::String& text) : juce::TextButton(text) {}
    std::function<void()> onQuickToggleStereo;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if ((e.mods.isPopupMenu() || e.mods.isAltDown()) && onQuickToggleStereo)
        {
            onQuickToggleStereo();
            return;
        }
        juce::TextButton::mouseDown(e);
    }
};

class TrackNameLabel : public juce::Label
{
public:
    TrackNameLabel(const juce::String& name, const juce::String& text)
        : juce::Label(name, text) {}

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (auto* parent = getParentComponent())
        {
            if (e.mods.isPopupMenu())
            {
                parent->mouseDown(e.getEventRelativeTo(parent));
                return;
            }
            parent->mouseDown(e.getEventRelativeTo(parent));
        }
        juce::Label::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (auto* parent = getParentComponent())
            parent->mouseDrag(e.getEventRelativeTo(parent));
        juce::Label::mouseDrag(e);
    }
};

namespace
{
juce::String formatVolumeDb(float gain)
{
    if (gain <= 0.0005f)
        return "-inf";
    const float db = 20.0f * std::log10(gain);
    if (std::abs(db) < 0.05f)
        return "0.0dB";
    return juce::String::formatted("%+.1fdB", db);
}

juce::String formatPanText(float pan)
{
    const int pct = juce::roundToInt(std::clamp(pan, -1.0f, 1.0f) * 100.0f);
    if (pct == 0)
        return "C";
    return (pct < 0 ? "L" : "R") + juce::String(std::abs(pct));
}

std::optional<float> parseVolumeInput(const juce::String& raw)
{
    const juce::String s = raw.trim().toLowerCase();
    if (s.isEmpty())
        return std::nullopt;
    if (s == "-inf" || s == "inf" || s == "mute" || s == "off")
        return 0.0f;
    if (s.endsWith("%"))
    {
        const double pct = s.dropLastCharacters(1).trim().getDoubleValue();
        return std::clamp(static_cast<float>(pct / 100.0), 0.0f, 2.0f);
    }
    juce::String cleaned = s;
    if (cleaned.endsWith("db"))
        cleaned = cleaned.dropLastCharacters(2).trim();
    const double db = cleaned.getDoubleValue();
    if (db <= -60.0)
        return 0.0f;
    return std::clamp(static_cast<float>(std::pow(10.0, db / 20.0)), 0.0f, 2.0f);
}

std::optional<float> parsePanInput(const juce::String& raw)
{
    const juce::String s = raw.trim().toUpperCase();
    if (s.isEmpty())
        return std::nullopt;
    if (s == "C" || s == "CENTER" || s == "0")
        return 0.0f;
    if (s.startsWith("L"))
    {
        const double v = s.substring(1).trim().getDoubleValue();
        const double norm = (v > 1.0) ? (v / 100.0) : v;
        return std::clamp(static_cast<float>(-std::abs(norm)), -1.0f, 1.0f);
    }
    if (s.startsWith("R"))
    {
        const double v = s.substring(1).trim().getDoubleValue();
        const double norm = (v > 1.0) ? (v / 100.0) : v;
        return std::clamp(static_cast<float>(std::abs(norm)), -1.0f, 1.0f);
    }
    const double v = s.getDoubleValue();
    if (std::abs(v) > 1.0)
        return std::clamp(static_cast<float>(v / 100.0), -1.0f, 1.0f);
    return std::clamp(static_cast<float>(v), -1.0f, 1.0f);
}
} // namespace

TrackHeaderList::TrackHeaderList(Song& song, PatternId patternId, MixChangedCallback onMixChanged)
    : song_(song), patternId_(patternId), onMixChanged_(std::move(onMixChanged))
{
    updateFromModel();
}

TrackHeaderList::~TrackHeaderList()
{
    stopTimer();
}

void TrackHeaderList::setTrackPeakProvider(TrackPeakProvider cb)
{
    trackPeakProvider_ = std::move(cb);
    if (trackPeakProvider_)
        startTimerHz(30);
    else
        stopTimer();
}

void TrackHeaderList::timerCallback()
{
    if (!trackPeakProvider_)
        return;
    const int n = static_cast<int>(controls_.size());
    if (static_cast<int>(peakL_.size()) != n)
    {
        peakL_.assign(static_cast<std::size_t>(n), 0.0f);
        peakR_.assign(static_cast<std::size_t>(n), 0.0f);
    }
    bool changed = false;
    for (int t = 0; t < n; ++t)
    {
        auto [curL, curR] = trackPeakProvider_(t);
        float nextL = std::max(curL, peakL_[static_cast<std::size_t>(t)] * 0.80f);
        float nextR = std::max(curR, peakR_[static_cast<std::size_t>(t)] * 0.80f);
        if (nextL < 0.001f) nextL = 0.0f;
        if (nextR < 0.001f) nextR = 0.0f;
        if (std::abs(nextL - peakL_[static_cast<std::size_t>(t)]) > 1e-5f ||
            std::abs(nextR - peakR_[static_cast<std::size_t>(t)]) > 1e-5f)
        {
            peakL_[static_cast<std::size_t>(t)] = nextL;
            peakR_[static_cast<std::size_t>(t)] = nextR;
            changed = true;
        }
    }
    if (changed)
        repaint();
}

void TrackHeaderList::setPattern(PatternId patternId)
{
    patternId_ = patternId;
    updateFromModel();
}

void TrackHeaderList::rebuildVisualRows()
{
    visualRows_.clear();
    if (const auto* pat = song_.findPattern(patternId_))
        visualRows_ = buildVisualTrackRows(*pat, trackHeight_, kFolderRowHeight);
}

int TrackHeaderList::totalTracksHeight() const
{
    if (const auto* pat = song_.findPattern(patternId_))
    {
        const auto rows = buildVisualTrackRows(*pat, trackHeight_, kFolderRowHeight);
        if (!rows.empty())
            return rows.back().topY + rows.back().heightPx;
    }
    return trackHeight_;
}

int TrackHeaderList::pointToVisualRow(juce::Point<int> pt) const
{
    if (pt.y < PatternGrid::kRulerHeight)
        return -1;
    const int relY = pt.y - PatternGrid::kRulerHeight;
    for (int i = 0; i < static_cast<int>(visualRows_.size()); ++i)
    {
        const auto& r = visualRows_[static_cast<std::size_t>(i)];
        if (relY >= r.topY && relY < r.topY + r.heightPx)
            return i;
    }
    return -1;
}

int TrackHeaderList::visualRowTopYForTrack(int track) const
{
    for (const auto& r : visualRows_)
    {
        if (!r.isFolder && r.trackIndex == track)
            return PatternGrid::kRulerHeight + r.topY;
    }
    return -1;
}

int TrackHeaderList::pointToTrack(juce::Point<int> pt) const
{
    const int rowIdx = pointToVisualRow(pt);
    if (rowIdx < 0 || rowIdx >= static_cast<int>(visualRows_.size()))
        return -1;
    const auto& r = visualRows_[static_cast<std::size_t>(rowIdx)];
    return r.isFolder ? -1 : r.trackIndex;
}

void TrackHeaderList::createEmptyFolder()
{
    if (onPushUndo_)
        onPushUndo_();
    const int newFolderId = song_.createTrackFolder(patternId_, "");
    updateFromModel();
    if (onFoldersChanged_)
        onFoldersChanged_();
    for (auto& fc : folderControls_)
    {
        if (fc.folderId == newFolderId && fc.nameLabel != nullptr)
        {
            fc.nameLabel->showEditor();
            break;
        }
    }
}

void TrackHeaderList::rebuildFolderControls()
{
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr)
    {
        folderControls_.clear();
        return;
    }

    // Check if folder IDs match existing controls
    bool same = (folderControls_.size() == pat->folders.size());
    if (same)
    {
        for (std::size_t i = 0; i < pat->folders.size(); ++i)
        {
            if (folderControls_[i].folderId != pat->folders[i].id)
            {
                same = false;
                break;
            }
        }
    }

    if (!same)
    {
        folderControls_.clear();
        folderControls_.reserve(pat->folders.size());
        for (const auto& f : pat->folders)
        {
            FolderControls fc;
            fc.folderId = f.id;
            const int fid = f.id;

            fc.nameLabel = std::make_unique<juce::Label>();
            fc.nameLabel->setFont(Typography::label(true));
            fc.nameLabel->setColour(juce::Label::textColourId, Palette::text);
            fc.nameLabel->setColour(juce::Label::backgroundWhenEditingColourId, Palette::surface);
            fc.nameLabel->setColour(juce::Label::textWhenEditingColourId, Palette::text);
            fc.nameLabel->setColour(juce::Label::outlineWhenEditingColourId, Palette::accent);
            fc.nameLabel->setEditable(false, true, false);
            fc.nameLabel->setInterceptsMouseClicks(true, false);
            fc.nameLabel->setTooltip("Double-click to rename folder");
            fc.nameLabel->onTextChange = [this, fid, lbl = fc.nameLabel.get()]()
            {
                if (onPushUndo_)
                    onPushUndo_();
                song_.renameTrackFolder(patternId_, fid, lbl->getText().trim().toStdString());
                updateFromModel();
                if (onFoldersChanged_)
                    onFoldersChanged_();
            };
            addAndMakeVisible(*fc.nameLabel);

            fc.muteButton = std::make_unique<DAWMuteButton>();
            fc.muteButton->setTooltip("Mute all tracks in folder");
            fc.muteButton->onClick = [this, fid, btn = fc.muteButton.get()]()
            {
                if (auto* p = song_.findPattern(patternId_))
                {
                    const bool wantMute = btn->getToggleState();
                    for (int t = 0; t < static_cast<int>(p->tracks.size()); ++t)
                    {
                        if (p->tracks[static_cast<std::size_t>(t)].folderId == fid)
                            p->tracks[static_cast<std::size_t>(t)].muted = wantMute;
                    }
                    updateFromModel();
                    if (onFoldersChanged_)
                        onFoldersChanged_();
                }
            };
            addAndMakeVisible(*fc.muteButton);

            fc.soloButton = std::make_unique<DAWSoloButton>();
            fc.soloButton->setTooltip("Solo all tracks in folder");
            fc.soloButton->onClick = [this, fid, btn = fc.soloButton.get()]()
            {
                if (auto* p = song_.findPattern(patternId_))
                {
                    const bool wantSolo = btn->getToggleState();
                    for (int t = 0; t < static_cast<int>(p->tracks.size()); ++t)
                    {
                        if (p->tracks[static_cast<std::size_t>(t)].folderId == fid)
                            p->tracks[static_cast<std::size_t>(t)].solo = wantSolo;
                    }
                    updateFromModel();
                    if (onFoldersChanged_)
                        onFoldersChanged_();
                }
            };
            addAndMakeVisible(*fc.soloButton);

            folderControls_.push_back(std::move(fc));
        }
    }

    // Sync folder labels and M/S states from model
    for (auto& fc : folderControls_)
    {
        const auto* f = pat->findFolder(fc.folderId);
        if (f == nullptr)
            continue;
        if (!fc.nameLabel->isBeingEdited())
            fc.nameLabel->setText(juce::String::fromUTF8(f->name.c_str()), juce::dontSendNotification);

        int childCount = 0;
        bool allMuted = true;
        bool allSolo = true;
        for (const auto& trk : pat->tracks)
        {
            if (trk.folderId == f->id)
            {
                ++childCount;
                if (!trk.muted) allMuted = false;
                if (!trk.solo)  allSolo = false;
            }
        }
        fc.muteButton->setToggleState(childCount > 0 && allMuted, juce::dontSendNotification);
        fc.soloButton->setToggleState(childCount > 0 && allSolo, juce::dontSendNotification);
    }
}

void TrackHeaderList::showColorPickerForFolder(int folderId, juce::Rectangle<int> anchorRect)
{
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr)
        return;
    const auto* f = pat->findFolder(folderId);
    if (f == nullptr)
        return;

    auto picker = std::make_unique<TrackColorPicker>(
        f->colorArgb,
        [this, folderId](std::uint32_t chosenArgb)
        {
            if (onPushUndo_)
                onPushUndo_();
            song_.setTrackFolderColor(patternId_, folderId, chosenArgb != 0 ? chosenArgb : 0xff3b82f6);
            if (onFoldersChanged_)
                onFoldersChanged_();
            repaint();
        });

    juce::CallOutBox::launchAsynchronously(std::move(picker), localAreaToGlobal(anchorRect), nullptr);
}

void TrackHeaderList::showFolderContextMenu(int folderId, juce::Point<int> screenPos)
{
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr)
        return;
    const auto* f = pat->findFolder(folderId);
    if (f == nullptr)
        return;

    bool hasChildTracks = false;
    for (const auto& trk : pat->tracks)
    {
        if (trk.folderId == folderId)
        {
            hasChildTracks = true;
            break;
        }
    }

    juce::PopupMenu m;
    m.addItem(1, "Rename Folder...");
    m.addItem(2, f->collapsed ? "Expand Folder" : "Collapse Folder");
    m.addItem(3, "Folder Color...");
    m.addItem(6, "Apply Folder Color to Tracks Inside", hasChildTracks);
    m.addItem(7, "Recolor Tracks Inside...", hasChildTracks);
    m.addSeparator();
    m.addItem(4, "Ungroup Folder (Keep Tracks)");
    m.addSeparator();
    m.addItem(5, "Delete Folder and Tracks...");

    juce::Component::SafePointer<TrackHeaderList> safeThis(this);
    m.showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPos.x, screenPos.y, 1, 1)),
        [safeThis, folderId](int result)
        {
            if (safeThis == nullptr || result == 0)
                return;
            if (result == 1)
            {
                for (auto& fc : safeThis->folderControls_)
                {
                    if (fc.folderId == folderId && fc.nameLabel != nullptr)
                    {
                        fc.nameLabel->showEditor();
                        break;
                    }
                }
            }
            else if (result == 2)
            {
                if (const auto* p = safeThis->song_.findPattern(safeThis->patternId_))
                {
                    if (const auto* fld = p->findFolder(folderId))
                    {
                        safeThis->song_.setTrackFolderCollapsed(safeThis->patternId_, folderId, !fld->collapsed);
                        safeThis->updateFromModel();
                        if (safeThis->onFoldersChanged_)
                            safeThis->onFoldersChanged_();
                    }
                }
            }
            else if (result == 3)
            {
                int rowY = PatternGrid::kRulerHeight;
                for (const auto& r : safeThis->visualRows_)
                    if (r.isFolder && r.folderId == folderId)
                        rowY = PatternGrid::kRulerHeight + r.topY;
                safeThis->showColorPickerForFolder(folderId, juce::Rectangle<int>(0, rowY, 16, kFolderRowHeight));
            }
            else if (result == 6)
            {
                if (const auto* p = safeThis->song_.findPattern(safeThis->patternId_))
                {
                    if (const auto* fld = p->findFolder(folderId))
                    {
                        const std::uint32_t col = (fld->colorArgb != 0) ? fld->colorArgb : 0xff3b82f6;
                        if (safeThis->onPushUndo_)
                            safeThis->onPushUndo_();
                        for (int t = 0; t < static_cast<int>(p->tracks.size()); ++t)
                        {
                            if (p->tracks[static_cast<std::size_t>(t)].folderId == folderId)
                                safeThis->song_.setPatternTrackColor(safeThis->patternId_, t, col);
                        }
                        if (safeThis->onTrackColorChanged_)
                            safeThis->onTrackColorChanged_();
                        safeThis->repaint();
                    }
                }
            }
            else if (result == 7)
            {
                if (const auto* p = safeThis->song_.findPattern(safeThis->patternId_))
                {
                    if (const auto* fld = p->findFolder(folderId))
                    {
                        int rowY = PatternGrid::kRulerHeight;
                        for (const auto& r : safeThis->visualRows_)
                            if (r.isFolder && r.folderId == folderId)
                                rowY = PatternGrid::kRulerHeight + r.topY;

                        auto picker = std::make_unique<TrackColorPicker>(
                            fld->colorArgb,
                            [safeThis, folderId](std::uint32_t chosenArgb)
                            {
                                if (safeThis == nullptr)
                                    return;
                                const auto* patNow = safeThis->song_.findPattern(safeThis->patternId_);
                                if (patNow == nullptr)
                                    return;
                                if (safeThis->onPushUndo_)
                                    safeThis->onPushUndo_();
                                for (int t = 0; t < static_cast<int>(patNow->tracks.size()); ++t)
                                {
                                    if (patNow->tracks[static_cast<std::size_t>(t)].folderId == folderId)
                                        safeThis->song_.setPatternTrackColor(safeThis->patternId_, t, chosenArgb);
                                }
                                if (safeThis->onTrackColorChanged_)
                                    safeThis->onTrackColorChanged_();
                                safeThis->repaint();
                            });

                        const auto anchorRect = juce::Rectangle<int>(0, rowY, 16, kFolderRowHeight);
                        juce::CallOutBox::launchAsynchronously(
                            std::move(picker), safeThis->localAreaToGlobal(anchorRect), nullptr);
                    }
                }
            }
            else if (result == 4)
            {
                if (safeThis->onPushUndo_)
                    safeThis->onPushUndo_();
                safeThis->song_.ungroupTrackFolder(safeThis->patternId_, folderId);
                safeThis->updateFromModel();
                if (safeThis->onFoldersChanged_)
                    safeThis->onFoldersChanged_();
            }
            else if (result == 5)
            {
                auto doDeleteFolder = [safeThis, folderId]()
                {
                    if (safeThis == nullptr)
                        return;
                    if (safeThis->onPushUndo_)
                        safeThis->onPushUndo_();
                    safeThis->song_.deleteTrackFolderWithTracks(safeThis->patternId_, folderId);
                    safeThis->selectedTracks_.clear();
                    if (safeThis->onSelectionVisualsChanged_)
                        safeThis->onSelectionVisualsChanged_(safeThis->selectedTracks_);
                    safeThis->updateFromModel();
                    if (safeThis->onFoldersChanged_)
                        safeThis->onFoldersChanged_();
                };

                int childCount = 0;
                if (const auto* p = safeThis->song_.findPattern(safeThis->patternId_))
                {
                    for (const auto& trk : p->tracks)
                        if (trk.folderId == folderId)
                            ++childCount;
                }
                if (childCount > 0)
                {
                    juce::AlertWindow::showOkCancelBox(
                        juce::MessageBoxIconType::WarningIcon,
                        "Delete Folder and Tracks",
                        "Delete this folder and all " + juce::String(childCount) +
                            (childCount == 1 ? " track inside it?" : " tracks inside it?"),
                        "Delete",
                        "Cancel",
                        safeThis.getComponent(),
                        juce::ModalCallbackFunction::create([doDeleteFolder](int res) {
                            if (res == 1)
                                doDeleteFolder();
                        }));
                }
                else
                {
                    doDeleteFolder();
                }
            }
        });
}

void TrackHeaderList::resolveReorderDrop(juce::Point<int> pt)
{
    dragDropIntoFolder_ = false;
    dragDropTargetFolderId_ = 0;
    dragDropInsertTrackIdx_ = -1;
    dragDropIndicatorY_ = -1;

    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr)
        return;

    const int relY = pt.y - PatternGrid::kRulerHeight;
    if (relY < 0 || visualRows_.empty())
    {
        dragDropTargetFolderId_ = 0;
        dragDropInsertTrackIdx_ = 0;
        dragDropIndicatorY_ = PatternGrid::kRulerHeight;
        return;
    }

    for (std::size_t i = 0; i < visualRows_.size(); ++i)
    {
        const auto& r = visualRows_[i];
        if (relY >= r.topY && relY < r.topY + r.heightPx)
        {
            if (r.isFolder)
            {
                // Top 6px of a folder row drops ABOVE the folder as a top-level track
                if (relY - r.topY < 6)
                {
                    int firstInFolder = static_cast<int>(pat->tracks.size());
                    for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
                    {
                        if (pat->tracks[static_cast<std::size_t>(t)].folderId == r.folderId)
                        {
                            firstInFolder = t;
                            break;
                        }
                    }
                    dragDropIntoFolder_ = false;
                    dragDropTargetFolderId_ = 0;
                    dragDropInsertTrackIdx_ = firstInFolder;
                    dragDropIndicatorY_ = PatternGrid::kRulerHeight + r.topY;
                }
                else
                {
                    // Dropping onto the folder row places the track INTO this folder!
                    dragDropIntoFolder_ = true;
                    dragDropTargetFolderId_ = r.folderId;
                    dragDropInsertTrackIdx_ = -1;
                    dragDropIndicatorY_ = PatternGrid::kRulerHeight + r.topY;
                }
                return;
            }
            else
            {
                const bool lowerHalf = (relY - r.topY) >= (r.heightPx / 2);
                dragDropIntoFolder_ = false;
                dragDropTargetFolderId_ = r.folderId;
                dragDropInsertTrackIdx_ = lowerHalf ? (r.trackIndex + 1) : r.trackIndex;
                dragDropIndicatorY_ = PatternGrid::kRulerHeight + (lowerHalf ? (r.topY + r.heightPx) : r.topY);
                return;
            }
        }
    }

    // Below the last visual row -> drop at end as a top-level track (pulls out of any folder!)
    const auto& last = visualRows_.back();
    dragDropIntoFolder_ = false;
    dragDropTargetFolderId_ = 0;
    dragDropInsertTrackIdx_ = static_cast<int>(pat->tracks.size());
    dragDropIndicatorY_ = PatternGrid::kRulerHeight + last.topY + last.heightPx;
}

std::vector<int> TrackHeaderList::targetTracksFor(int primaryTrack) const
{
    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
    if (selectedTracks_.size() > 1 && selectedTracks_.count(primaryTrack) > 0)
    {
        std::vector<int> result;
        result.reserve(selectedTracks_.size());
        for (int idx : selectedTracks_)
            if (idx >= 0 && idx < numTracks)
                result.push_back(idx);
        if (!result.empty())
            return result;
    }
    if (primaryTrack >= 0 && primaryTrack < numTracks)
        return {primaryTrack};
    return {};
}

void TrackHeaderList::showColorPickerForTrack(int track, juce::Rectangle<int> anchorRect)
{
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr || track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;

    const std::uint32_t curColor = pat->tracks[static_cast<std::size_t>(track)].colorArgb;
    auto picker = std::make_unique<TrackColorPicker>(
        curColor,
        [this, track](std::uint32_t chosenArgb)
        {
            if (onPushUndo_)
                onPushUndo_();
            for (int target : targetTracksFor(track))
                song_.setPatternTrackColor(patternId_, target, chosenArgb);
            if (onTrackColorChanged_)
                onTrackColorChanged_();
            repaint();
        });
    juce::CallOutBox::launchAsynchronously(std::move(picker), localAreaToGlobal(anchorRect), nullptr);
}

void TrackHeaderList::showInputMenuForTrack(int track, juce::Component* anchorComp)
{
    const auto* pat = song_.findPattern(patternId_);
    if (pat == nullptr || track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;

    const auto& trk = pat->tracks[static_cast<std::size_t>(track)];
    if (trk.isMidi())
    {
        juce::PopupMenu m;
        m.addSectionHeader("MIDI Input Channel");
        m.addItem(100, "All Channels (Omni)", true, trk.midiInputChannel == 0);
        for (int ch = 1; ch <= 16; ++ch)
            m.addItem(100 + ch, "Channel " + juce::String(ch), true, trk.midiInputChannel == ch);
        m.addSeparator();
        m.addItem(200, "Live Monitor Thru", true, trk.midiMonitor);

        auto opts = juce::PopupMenu::Options();
        opts = opts.withTargetComponent(anchorComp != nullptr ? anchorComp : static_cast<juce::Component*>(this));
        m.showMenuAsync(opts, [this, track](int res)
        {
            if (res == 0)
                return;
            auto* p = song_.findPattern(patternId_);
            if (p == nullptr || track < 0 || track >= static_cast<int>(p->tracks.size()))
                return;
            if (onPushUndo_)
                onPushUndo_();
            auto& cur = p->tracks[static_cast<std::size_t>(track)];
            if (res == 200)
                song_.setPatternTrackMidiInput(patternId_, track, cur.midiInputDeviceId, cur.midiInputChannel, !cur.midiMonitor);
            else if (res >= 100 && res <= 116)
                song_.setPatternTrackMidiInput(patternId_, track, cur.midiInputDeviceId, res - 100, cur.midiMonitor);
            if (onMixChanged_)
                onMixChanged_(track);
            updateFromModel();
        });
        return;
    }

    const juce::StringArray chNames = inputChannelNamesProvider_ ? inputChannelNamesProvider_() : juce::StringArray{};
    const juce::String devName = inputDeviceNameProvider_ ? inputDeviceNameProvider_() : juce::String{};

    juce::PopupMenu m;
    DAWInputSources::populateMenu(m, chNames, trk.inputChannel, trk.inputStereo, devName,
                                  static_cast<bool>(onOpenAudioSettings_));

    auto opts = juce::PopupMenu::Options();
    opts = opts.withTargetComponent(anchorComp != nullptr ? anchorComp : static_cast<juce::Component*>(this));

    m.showMenuAsync(opts, [this, track](int res)
    {
        if (res == DAWInputSources::kAudioSettingsId)
        {
            if (onOpenAudioSettings_)
                onOpenAudioSettings_();
            return;
        }
        int newCh = 0;
        bool newStereo = true;
        if (!DAWInputSources::decode(res, newCh, newStereo))
            return;
        auto* p = song_.findPattern(patternId_);
        if (p == nullptr || track < 0 || track >= static_cast<int>(p->tracks.size()))
            return;

        if (onPushUndo_)
            onPushUndo_();

        // Only change the source; never touch the arm state.
        for (int idx : targetTracksFor(track))
        {
            song_.setPatternTrackInput(patternId_, idx, newCh, newStereo);
            if (onMixChanged_)
                onMixChanged_(idx);
        }
        updateFromModel();
    });
}

void TrackHeaderList::updateFromModel()
{
    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;

    if (static_cast<int>(controls_.size()) != numTracks)
    {
        for (auto& oldC : controls_)
        {
            if (oldC.volumeSlider != nullptr)
                oldC.volumeSlider->setLookAndFeel(nullptr);
            if (oldC.panSlider != nullptr)
                oldC.panSlider->setLookAndFeel(nullptr);
        }
        controls_.clear();
        controls_.resize(static_cast<std::size_t>(numTracks));

        for (int t = 0; t < numTracks; ++t)
        {
            auto& c = controls_[static_cast<std::size_t>(t)];

            c.nameLabel = std::make_unique<TrackNameLabel>("lbl", "[empty]");
            c.nameLabel->setFont(Typography::bold(13.0f));
            c.nameLabel->setColour(juce::Label::textColourId, Palette::textDim.withAlpha(0.7f));
            c.nameLabel->setJustificationType(juce::Justification::centredLeft);
            c.nameLabel->setEditable(false, true, false);
            c.nameLabel->onTextChange = [this, t, lbl = c.nameLabel.get()] {
                if (lbl != nullptr)
                {
                    juce::String txt = lbl->getText().trim();
                    if (txt.startsWith(juce::String(t + 1) + ". "))
                        txt = txt.substring((juce::String(t + 1) + ". ").length()).trim();
                    if (onPushUndo_)
                        onPushUndo_();
                    song_.renamePatternTrack(patternId_, t, txt.toStdString());
                    if (onTrackRenamed_)
                        onTrackRenamed_(t, txt.toStdString());
                    updateFromModel();
                }
            };
            addAndMakeVisible(c.nameLabel.get());

            auto fxBtn = std::make_unique<TrackFxButton>("fx");
            fxBtn->setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
            fxBtn->setColour(juce::TextButton::textColourOffId, Palette::textDim);
            fxBtn->setTooltip("Track " + juce::String(t + 1) + " VST3/AU FX Rack (Right-click or Alt+click to bypass all FX)");
            fxBtn->onClick = [this, t]() {
                if (onTrackFx_)
                    onTrackFx_(t);
            };
            fxBtn->onBypassToggle = [this, t]() {
                if (onTrackFxBypass_)
                    onTrackFxBypass_(t);
            };
            c.fxButton = std::move(fxBtn);
            addAndMakeVisible(c.fxButton.get());

            c.midiOutChButton = std::make_unique<juce::TextButton>("Ch 1");
            c.midiOutChButton->setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
            c.midiOutChButton->setColour(juce::TextButton::textColourOffId, Palette::text);
            c.midiOutChButton->setTooltip("MIDI Output Channel sent to the track's instrument (click to choose Ch 1-16)");
            c.midiOutChButton->onClick = [this, t]() {
                const auto* p = song_.findPattern(patternId_);
                if (p == nullptr || t < 0 || t >= static_cast<int>(p->tracks.size()))
                    return;
                const int curCh = p->tracks[static_cast<std::size_t>(t)].midiOutputChannel;
                const int effCh = (curCh >= 1 && curCh <= 16) ? curCh : 1;
                juce::PopupMenu menu;
                menu.addSectionHeader("MIDI Output Channel");
                for (int ch = 1; ch <= 16; ++ch)
                    menu.addItem(ch, "Channel " + juce::String(ch), true, effCh == ch);
                auto* anchor = (t < static_cast<int>(controls_.size()))
                                   ? controls_[static_cast<std::size_t>(t)].midiOutChButton.get()
                                   : nullptr;
                menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(anchor),
                                   [this, t](int res) {
                                       if (res < 1 || res > 16)
                                           return;
                                       if (onPushUndo_)
                                           onPushUndo_();
                                       if (song_.setTrackMidiOutputChannel(patternId_, t, res))
                                       {
                                           updateFromModel();
                                           if (onTrackMidiRoutingChanged_)
                                               onTrackMidiRoutingChanged_(t);
                                       }
                                   });
            };
            addChildComponent(c.midiOutChButton.get());

            c.propsButton = std::make_unique<juce::TextButton>("P");
            c.propsButton->setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.10f));
            c.propsButton->setColour(juce::TextButton::textColourOffId, Palette::accent);
            c.propsButton->setTooltip("Track " + juce::String(t + 1) + " Properties (Stretch Markers / Key / Summary)");
            c.propsButton->onClick = [this, t]() {
                if (onTrackProperties_)
                    onTrackProperties_(t);
            };
            addAndMakeVisible(c.propsButton.get());

            c.typeButton = std::make_unique<juce::TextButton>("type");
            addAndMakeVisible(c.typeButton.get());

            c.instrumentChangeButton = std::make_unique<juce::TextButton>(juce::String::fromUTF8("\xe2\x96\xbe"));
            c.instrumentChangeButton->setConnectedEdges(juce::Button::ConnectedOnLeft);
            addChildComponent(c.instrumentChangeButton.get());

            c.deleteButton = std::make_unique<juce::TextButton>(juce::CharPointer_UTF8("\xc3\x97"));
            c.deleteButton->setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
            c.deleteButton->setColour(juce::TextButton::textColourOffId, Palette::textDim.withAlpha(0.5f));
            c.deleteButton->setColour(juce::TextButton::buttonOnColourId, Palette::danger.withAlpha(0.2f));
            c.deleteButton->setTooltip("Delete Track " + juce::String(t + 1));
            c.deleteButton->onClick = [this, t]() {
                const auto targets = targetTracksFor(t);
                if (targets.size() > 1 && onDeleteTracks_)
                    onDeleteTracks_(targets);
                else if (onDeleteTrack_)
                    onDeleteTrack_(t);
            };
            addAndMakeVisible(c.deleteButton.get());

            c.muteButton = std::make_unique<DAWMuteButton>();
            c.muteButton->setTooltip("Mute Track " + juce::String(t + 1) + " (applies to all selected tracks)");
            c.muteButton->onClick = [this, t]() {
                if (auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()) && t < static_cast<int>(controls_.size()))
                    {
                        const bool muted = controls_[static_cast<std::size_t>(t)].muteButton->getToggleState();
                        for (int idx : targetTracksFor(t))
                        {
                            p->tracks[static_cast<std::size_t>(idx)].muted = muted;
                            if (idx < static_cast<int>(controls_.size()))
                                controls_[static_cast<std::size_t>(idx)].muteButton->setToggleState(muted, juce::dontSendNotification);
                            if (onMixChanged_)
                                onMixChanged_(idx);
                        }
                    }
                }
            };
            addAndMakeVisible(c.muteButton.get());

            c.soloButton = std::make_unique<DAWSoloButton>();
            c.soloButton->setTooltip("Solo Track " + juce::String(t + 1) + " (applies to all selected tracks)");
            c.soloButton->onClick = [this, t]() {
                if (auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()) && t < static_cast<int>(controls_.size()))
                    {
                        const bool solo = controls_[static_cast<std::size_t>(t)].soloButton->getToggleState();
                        for (int idx : targetTracksFor(t))
                        {
                            p->tracks[static_cast<std::size_t>(idx)].solo = solo;
                            if (idx < static_cast<int>(controls_.size()))
                                controls_[static_cast<std::size_t>(idx)].soloButton->setToggleState(solo, juce::dontSendNotification);
                            if (onMixChanged_)
                                onMixChanged_(idx);
                        }
                    }
                }
            };
            addAndMakeVisible(c.soloButton.get());

            c.armButton = std::make_unique<DAWArmButton>();
            c.armButton->setTooltip("Arm Track " + juce::String(t + 1) + " for Recording (applies to all selected tracks)");
            c.armButton->onClick = [this, t]() {
                if (auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()) && t < static_cast<int>(controls_.size()))
                    {
                        const bool armed = controls_[static_cast<std::size_t>(t)].armButton->getToggleState();
                        for (int idx : targetTracksFor(t))
                        {
                            p->tracks[static_cast<std::size_t>(idx)].armed = armed;
                            if (idx < static_cast<int>(controls_.size()))
                                controls_[static_cast<std::size_t>(idx)].armButton->setToggleState(armed, juce::dontSendNotification);
                            if (onMixChanged_)
                                onMixChanged_(idx);
                        }
                        updateFromModel();
                    }
                }
            };
            addAndMakeVisible(c.armButton.get());

            auto inBtn = std::make_unique<DAWInputButton>();
            inBtn->onSelectInputChannel = [this, t]() {
                if (t < static_cast<int>(controls_.size()))
                    showInputMenuForTrack(t, controls_[static_cast<std::size_t>(t)].inputButton.get());
            };
            c.inputButton = std::move(inBtn);
            addAndMakeVisible(c.inputButton.get());

            c.volLabel = std::make_unique<juce::Label>("vol", "0.0dB");
            c.volLabel->setFont(Typography::bold(9.5f));
            c.volLabel->setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
            c.volLabel->setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
            c.volLabel->setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
            c.volLabel->setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
            c.volLabel->setColour(juce::Label::backgroundWhenEditingColourId, Palette::tone(0xff101015));
            c.volLabel->setColour(juce::Label::textWhenEditingColourId, Palette::ink());
            c.volLabel->setJustificationType(juce::Justification::centred);
            c.volLabel->setEditable(true, true, false);
            c.volLabel->setMouseCursor(juce::MouseCursor::IBeamCursor);
            c.volLabel->setTooltip("Track " + juce::String(t + 1) + " Volume (Click to type dB, e.g. -6, +3, 0, -inf, or 80%)");
            c.volLabel->onEditorShow = [lbl = c.volLabel.get()] {
                if (auto* ed = lbl->getCurrentTextEditor())
                {
                    ed->setFont(Typography::bold(9.5f));
                    ed->setJustification(juce::Justification::centred);
                    ed->selectAll();
                }
            };
            c.volLabel->onTextChange = [this, t]() {
                if (auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()) && t < static_cast<int>(controls_.size()))
                    {
                        const int mixIdx = p->resolveMixTrack(t);
                        auto& ctrl = controls_[static_cast<std::size_t>(t)];
                        if (auto parsed = parseVolumeInput(ctrl.volLabel->getText()))
                        {
                            p->tracks[static_cast<std::size_t>(mixIdx)].mix.volume = *parsed;
                            syncLinkedMixControls(*p, mixIdx, -1);
                            if (onMixChanged_)
                                onMixChanged_(mixIdx);
                        }
                        ctrl.volLabel->setText(formatVolumeDb(p->tracks[static_cast<std::size_t>(mixIdx)].mix.volume),
                                               juce::dontSendNotification);
                    }
                }
            };
            addAndMakeVisible(c.volLabel.get());

            c.volumeSlider = std::make_unique<DAWVolumeSlider>(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
            c.volumeSlider->setScrollWheelEnabled(false);
            c.volumeSlider->setRange(0.0, 2.0, 0.01);
            c.volumeSlider->setDoubleClickReturnValue(true, 1.0);
            c.volumeSlider->setValue(1.0, juce::dontSendNotification);
            c.volumeSlider->setTooltip("Track " + juce::String(t + 1) + " Volume (Double-click to reset; adjusts selected tracks relatively)");
            c.volumeSlider->onDragStart = [this, t]() {
                dragStartVols_.clear();
                if (const auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()))
                    {
                        const int anchorMixIdx = p->resolveMixTrack(t);
                        dragAnchorVol_ = p->tracks[static_cast<std::size_t>(anchorMixIdx)].mix.volume;
                        for (int idx : targetTracksFor(t))
                        {
                            const int mixIdx = p->resolveMixTrack(idx);
                            dragStartVols_[mixIdx] = p->tracks[static_cast<std::size_t>(mixIdx)].mix.volume;
                        }
                    }
                }
            };
            c.volumeSlider->onDragEnd = [this]() { dragStartVols_.clear(); };
            c.volumeSlider->onValueChange = [this, t]() {
                if (auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()) && t < static_cast<int>(controls_.size()))
                    {
                        const float vol = static_cast<float>(controls_[static_cast<std::size_t>(t)].volumeSlider->getValue());
                        std::vector<int> mixTargets;
                        for (int idx : targetTracksFor(t))
                        {
                            const int mixIdx = p->resolveMixTrack(idx);
                            if (std::find(mixTargets.begin(), mixTargets.end(), mixIdx) == mixTargets.end())
                                mixTargets.push_back(mixIdx);
                        }
                        if (mixTargets.size() > 1 && !dragStartVols_.empty())
                        {
                            const float delta = vol - dragAnchorVol_;
                            for (int mixIdx : mixTargets)
                            {
                                const float base = dragStartVols_.count(mixIdx) ? dragStartVols_[mixIdx]
                                                                                : p->tracks[static_cast<std::size_t>(mixIdx)].mix.volume;
                                const float nextV = std::clamp(base + delta, 0.0f, 2.0f);
                                p->tracks[static_cast<std::size_t>(mixIdx)].mix.volume = nextV;
                                syncLinkedMixControls(*p, mixIdx, t);
                                if (onMixChanged_)
                                    onMixChanged_(mixIdx);
                            }
                        }
                        else
                        {
                            for (int mixIdx : mixTargets)
                            {
                                p->tracks[static_cast<std::size_t>(mixIdx)].mix.volume = vol;
                                syncLinkedMixControls(*p, mixIdx, t);
                                if (onMixChanged_)
                                    onMixChanged_(mixIdx);
                            }
                        }
                    }
                }
            };
            addAndMakeVisible(c.volumeSlider.get());

            c.panLabel = std::make_unique<juce::Label>("pan", "C");
            c.panLabel->setFont(Typography::bold(9.5f));
            c.panLabel->setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
            c.panLabel->setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
            c.panLabel->setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
            c.panLabel->setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
            c.panLabel->setColour(juce::Label::backgroundWhenEditingColourId, Palette::tone(0xff101015));
            c.panLabel->setColour(juce::Label::textWhenEditingColourId, Palette::ink());
            c.panLabel->setJustificationType(juce::Justification::centred);
            c.panLabel->setEditable(true, true, false);
            c.panLabel->setMouseCursor(juce::MouseCursor::IBeamCursor);
            c.panLabel->setTooltip("Track " + juce::String(t + 1) + " Pan (Click to type, e.g. C, L50, R75, -25, +100)");
            c.panLabel->onEditorShow = [lbl = c.panLabel.get()] {
                if (auto* ed = lbl->getCurrentTextEditor())
                {
                    ed->setFont(Typography::bold(9.5f));
                    ed->setJustification(juce::Justification::centred);
                    ed->selectAll();
                }
            };
            c.panLabel->onTextChange = [this, t]() {
                if (auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()) && t < static_cast<int>(controls_.size()))
                    {
                        const int mixIdx = p->resolveMixTrack(t);
                        auto& ctrl = controls_[static_cast<std::size_t>(t)];
                        if (auto parsed = parsePanInput(ctrl.panLabel->getText()))
                        {
                            p->tracks[static_cast<std::size_t>(mixIdx)].mix.pan = *parsed;
                            syncLinkedMixControls(*p, mixIdx, -1);
                            if (onMixChanged_)
                                onMixChanged_(mixIdx);
                        }
                        ctrl.panLabel->setText(formatPanText(p->tracks[static_cast<std::size_t>(mixIdx)].mix.pan),
                                               juce::dontSendNotification);
                    }
                }
            };
            addAndMakeVisible(c.panLabel.get());

            c.panSlider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
            c.panSlider->setScrollWheelEnabled(false);
            c.panSlider->setRange(-1.0, 1.0, 0.01);
            c.panSlider->setDoubleClickReturnValue(true, 0.0);
            c.panSlider->setValue(0.0, juce::dontSendNotification);
            c.panSlider->setTooltip("Track " + juce::String(t + 1) + " Pan (Drag up/down or left/right; double-click to center)");
            c.panSlider->onDragStart = [this, t]() {
                dragStartPans_.clear();
                if (const auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()))
                    {
                        const int anchorMixIdx = p->resolveMixTrack(t);
                        dragAnchorPan_ = p->tracks[static_cast<std::size_t>(anchorMixIdx)].mix.pan;
                        for (int idx : targetTracksFor(t))
                        {
                            const int mixIdx = p->resolveMixTrack(idx);
                            dragStartPans_[mixIdx] = p->tracks[static_cast<std::size_t>(mixIdx)].mix.pan;
                        }
                    }
                }
            };
            c.panSlider->onDragEnd = [this]() { dragStartPans_.clear(); };
            c.panSlider->onValueChange = [this, t]() {
                if (auto* p = song_.findPattern(patternId_))
                {
                    if (t < static_cast<int>(p->tracks.size()) && t < static_cast<int>(controls_.size()))
                    {
                        const float pan = static_cast<float>(controls_[static_cast<std::size_t>(t)].panSlider->getValue());
                        std::vector<int> mixTargets;
                        for (int idx : targetTracksFor(t))
                        {
                            const int mixIdx = p->resolveMixTrack(idx);
                            if (std::find(mixTargets.begin(), mixTargets.end(), mixIdx) == mixTargets.end())
                                mixTargets.push_back(mixIdx);
                        }
                        if (mixTargets.size() > 1 && !dragStartPans_.empty())
                        {
                            const float delta = pan - dragAnchorPan_;
                            for (int mixIdx : mixTargets)
                            {
                                const float base = dragStartPans_.count(mixIdx) ? dragStartPans_[mixIdx]
                                                                                : p->tracks[static_cast<std::size_t>(mixIdx)].mix.pan;
                                const float nextP = std::clamp(base + delta, -1.0f, 1.0f);
                                p->tracks[static_cast<std::size_t>(mixIdx)].mix.pan = nextP;
                                syncLinkedMixControls(*p, mixIdx, t);
                                if (onMixChanged_)
                                    onMixChanged_(mixIdx);
                            }
                        }
                        else
                        {
                            for (int mixIdx : mixTargets)
                            {
                                p->tracks[static_cast<std::size_t>(mixIdx)].mix.pan = pan;
                                syncLinkedMixControls(*p, mixIdx, t);
                                if (onMixChanged_)
                                    onMixChanged_(mixIdx);
                            }
                        }
                    }
                }
            };
            addAndMakeVisible(c.panSlider.get());
        }
        resized();
    }

    if (pat != nullptr)
    {
        for (int t = 0; t < numTracks; ++t)
        {
            const auto& track = pat->tracks[static_cast<std::size_t>(t)];
            auto& c = controls_[static_cast<std::size_t>(t)];

            const int mixIdx = pat->resolveMixTrack(t);
            const bool isLinkedMix = (mixIdx != t);
            const auto& mixTrack = pat->tracks[static_cast<std::size_t>(mixIdx)];

            c.volumeSlider->setValue(mixTrack.mix.volume, juce::dontSendNotification);
            c.volLabel->setText(formatVolumeDb(mixTrack.mix.volume), juce::dontSendNotification);
            c.panSlider->setValue(mixTrack.mix.pan, juce::dontSendNotification);
            c.panLabel->setText(formatPanText(mixTrack.mix.pan), juce::dontSendNotification);

            if (isLinkedMix)
            {
                const juce::Colour linkOutline = juce::Colour(0xff14b8a6).withAlpha(0.75f);
                const juce::Colour linkText = juce::Colour(0xff5eead4);
                c.volLabel->setColour(juce::Label::outlineColourId, linkOutline);
                c.volLabel->setColour(juce::Label::textColourId, linkText);
                c.panLabel->setColour(juce::Label::outlineColourId, linkOutline);
                c.panLabel->setColour(juce::Label::textColourId, linkText);
                const juce::String hostLabel = "Track " + juce::String(mixIdx + 1);
                c.volumeSlider->setTooltip("Volume linked to " + hostLabel + " (shared instrument main channel)");
                c.volLabel->setTooltip("Volume linked to " + hostLabel + " (click to type dB for " + hostLabel + ")");
                c.panSlider->setTooltip("Pan linked to " + hostLabel + " (shared instrument main channel)");
                c.panLabel->setTooltip("Pan linked to " + hostLabel + " (click to type pan for " + hostLabel + ")");
            }
            else
            {
                c.volLabel->setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
                c.volLabel->setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
                c.panLabel->setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
                c.panLabel->setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
                c.volumeSlider->setTooltip("Track " + juce::String(t + 1) + " Volume (Double-click to reset; adjusts selected tracks relatively)");
                c.volLabel->setTooltip("Track " + juce::String(t + 1) + " Volume (Click to type dB, e.g. -6, +3, 0, -inf, or 80%)");
                c.panSlider->setTooltip("Track " + juce::String(t + 1) + " Pan (Drag up/down or left/right; double-click to center)");
                c.panLabel->setTooltip("Track " + juce::String(t + 1) + " Pan (Click to type, e.g. C, L50, R75, -25, +100)");
            }
            c.muteButton->setToggleState(track.muted, juce::dontSendNotification);
            c.soloButton->setToggleState(track.solo, juce::dontSendNotification);
            c.armButton->setToggleState(track.armed, juce::dontSendNotification);

            if (c.inputButton != nullptr)
            {
                if (track.isMidi())
                {
                    c.inputButton->setMidiInputState(track.midiInputChannel, track.armed);
                    c.inputButton->setTooltip(
                        "Track " + juce::String(t + 1) + " MIDI Input: " +
                        (track.midiInputChannel == 0 ? "All Channels (Omni)" : ("Channel " + juce::String(track.midiInputChannel))) +
                        (track.midiMonitor ? " (Monitor Thru On)" : " (Monitor Thru Off)") +
                        " - click to choose MIDI channel");
                }
                else
                {
                    const int availCh = inputChannelNamesProvider_ ? inputChannelNamesProvider_().size() : 2;
                    const bool effStereo = track.inputStereo && (availCh != 1);
                    const int effCh = (availCh == 1) ? 0 : track.inputChannel;
                    c.inputButton->setInputState(effCh, effStereo, track.armed);
                    c.inputButton->setTooltip(
                        "Track " + juce::String(t + 1) + " Recording Source: " +
                        (effStereo
                             ? ("Inputs " + juce::String(effCh + 1) + "+" + juce::String(effCh + 2) + " (Stereo)")
                             : ("Input " + juce::String(effCh + 1) + " (Mono)")) +
                        " - click to choose a different source (does not arm the track)");
                }
            }

            if (c.fxButton != nullptr)
            {
                const bool hasFx = !track.fxChain.empty();
                const bool allBypassed = hasFx && std::all_of(track.fxChain.begin(), track.fxChain.end(),
                                                              [](const PluginSlot& s) { return s.bypassed; });
                if (hasFx && !allBypassed)
                {
                    c.fxButton->setButtonText("fx");
                    c.fxButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff06b6d4).withAlpha(0.32f));
                    c.fxButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff22d3ee));
                }
                else if (allBypassed)
                {
                    c.fxButton->setButtonText("fx");
                    c.fxButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xffb45309).withAlpha(0.45f));
                    c.fxButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xfffbbf24));
                }
                else
                {
                    c.fxButton->setButtonText("fx");
                    c.fxButton->setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
                    c.fxButton->setColour(juce::TextButton::textColourOffId, Palette::textDim);
                }
                c.fxButton->setTooltip("Track " + juce::String(t + 1) + " VST3/AU FX Rack (" +
                                       juce::String(track.fxChain.size()) + " plugin" +
                                       (track.fxChain.size() == 1 ? "" : "s") +
                                       (allBypassed ? ", BYPASSED" : "") +
                                       ") - Right-click or Alt+click to bypass all");
            }

            if (track.isMidi())
            {
                const int sharedIdx = (track.instrumentTargetTrack >= 0 &&
                                       track.instrumentTargetTrack < static_cast<int>(pat->tracks.size()) &&
                                       track.instrumentTargetTrack != t &&
                                       pat->tracks[static_cast<std::size_t>(track.instrumentTargetTrack)].isMidi())
                                          ? track.instrumentTargetTrack
                                          : -1;
                const int effOutCh = (track.midiOutputChannel >= 1 && track.midiOutputChannel <= 16)
                                         ? track.midiOutputChannel
                                         : 1;

                if (c.midiOutChButton != nullptr)
                {
                    c.midiOutChButton->setButtonText("Ch " + juce::String(effOutCh));
                    const bool customCh = (effOutCh > 1);
                    c.midiOutChButton->setColour(juce::TextButton::buttonColourId,
                                                 customCh ? juce::Colour(0xff0ea5e9).withAlpha(0.28f)
                                                          : Palette::surface.brighter(0.08f));
                    c.midiOutChButton->setColour(juce::TextButton::textColourOffId,
                                                 customCh ? juce::Colour(0xff7dd3fc) : Palette::textDim);
                    c.midiOutChButton->setTooltip("Track " + juce::String(t + 1) +
                                                  " sends MIDI to its instrument on Channel " + juce::String(effOutCh) +
                                                  " (click to change Ch 1-16)");
                }

                const bool hasLoadedInst = (sharedIdx >= 0 || track.instrument.has_value());
                if (sharedIdx >= 0)
                {
                    const auto& hostTrk = pat->tracks[static_cast<std::size_t>(sharedIdx)];
                    const juce::String hostInst = hostTrk.instrument.has_value()
                                                      ? juce::String::fromUTF8(hostTrk.instrument->name.c_str())
                                                      : ("Track " + juce::String(sharedIdx + 1));
                    c.typeButton->setButtonText(juce::String::fromUTF8("\xe2\x86\x92 ") +
                                                "T" + juce::String(sharedIdx + 1) + ": " + hostInst);
                    c.typeButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff14b8a6).withAlpha(0.32f));
                    c.typeButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff5eead4));
                    c.typeButton->setConnectedEdges(juce::Button::ConnectedOnRight);
                    c.typeButton->setTooltip("Track " + juce::String(t + 1) + " shares instrument from Track " +
                                             juce::String(sharedIdx + 1) + " (" + hostInst + "), sending on MIDI Ch " +
                                             juce::String(effOutCh) +
                                             " - Click to open GUI, click " + juce::String::fromUTF8("\xe2\x96\xbe") + " to change instrument");
                    if (c.instrumentChangeButton != nullptr)
                    {
                        c.instrumentChangeButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff14b8a6).withAlpha(0.42f));
                        c.instrumentChangeButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xff5eead4));
                    }
                }
                else if (track.instrument.has_value())
                {
                    const juce::String instName = juce::String::fromUTF8(track.instrument->name.c_str());
                    c.typeButton->setButtonText(instName.isNotEmpty() ? instName : "Instrument");
                    c.typeButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff8b5cf6).withAlpha(0.36f));
                    c.typeButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xffddd6fe));
                    c.typeButton->setConnectedEdges(juce::Button::ConnectedOnRight);
                    c.typeButton->setTooltip("Track " + juce::String(t + 1) + " Instrument: " + instName +
                                             " (sending on MIDI Ch " + juce::String(effOutCh) + ")" +
                                             " - Click to open GUI, click " + juce::String::fromUTF8("\xe2\x96\xbe") + " to change or remove instrument");
                    if (c.instrumentChangeButton != nullptr)
                    {
                        c.instrumentChangeButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xff8b5cf6).withAlpha(0.48f));
                        c.instrumentChangeButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xffddd6fe));
                    }
                }
                else
                {
                    c.typeButton->setButtonText("+ Instrument");
                    c.typeButton->setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
                    c.typeButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xffa78bfa));
                    c.typeButton->setConnectedEdges(0);
                    c.typeButton->setTooltip("Track " + juce::String(t + 1) + " (MIDI): Click to choose a VST3/AU instrument");
                }
                c.typeButton->onClick = [this, t]() {
                    if (onTrackInstrument_)
                        onTrackInstrument_(t, juce::ModifierKeys::currentModifiers.isShiftDown());
                };
                if (c.instrumentChangeButton != nullptr)
                {
                    c.instrumentChangeButton->setTooltip("Change, share, or remove instrument on Track " + juce::String(t + 1));
                    c.instrumentChangeButton->onClick = [this, t]() {
                        if (onTrackInstrument_)
                            onTrackInstrument_(t, true);
                    };
                    c.instrumentChangeButton->setVisible(hasLoadedInst);
                }
            }
            else
            {
                c.typeButton->setConnectedEdges(0);
                if (c.instrumentChangeButton != nullptr)
                    c.instrumentChangeButton->setVisible(false);
                const SampleKind kind = song_.patternTrackKind(patternId_, t);
                if (kind == SampleKind::Loop)
                {
                    c.typeButton->setButtonText("LOOP");
                    c.typeButton->setColour(juce::TextButton::buttonColourId, juce::Colour(0xfff59e0b).withAlpha(0.28f));
                    c.typeButton->setColour(juce::TextButton::textColourOffId, juce::Colour(0xffffca28));
                    c.typeButton->setTooltip("Track " + juce::String(t + 1) + ": Loop (Time-Stretched to tempo). Click to cycle to 1-Shot / Disk.");
                }
                else
                {
                    c.typeButton->setButtonText("1-SHOT");
                    c.typeButton->setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
                    c.typeButton->setColour(juce::TextButton::textColourOffId, Palette::textDim.brighter(0.2f));
                    c.typeButton->setTooltip("Track " + juce::String(t + 1) + ": One-Shot (Natural pitch/duration). Click to switch to Loop.");
                }
                c.typeButton->onClick = [this, t, kind]() {
                    const SampleKind newKind = (kind == SampleKind::Loop) ? SampleKind::OneShot : SampleKind::Loop;
                    if (onTrackTypeChanged_)
                        onTrackTypeChanged_(t, newKind);
                };
            }

            SampleId sid = track.sampleId;
            if (!sid.isValid() && !track.clips.empty())
                sid = track.clips.front().sampleId;

            const Sample* samplePtr = song_.findSample(sid);
            const bool isMissing = (samplePtr != nullptr && samplePtr->missing);

            const std::string customName = song_.patternTrackName(patternId_, t);
            if (!customName.empty())
            {
                const juce::String suffix = isMissing ? " [MISSING]" : "";
                c.nameLabel->setText(juce::String(t + 1) + ". " + customName + suffix, juce::dontSendNotification);
                c.nameLabel->setColour(juce::Label::textColourId, isMissing ? Palette::danger : Palette::text);
                c.nameLabel->setTooltip("Track " + juce::String(t + 1) + ": " + customName +
                                        (isMissing ? " (Missing file: " + juce::String(samplePtr->fileName) + ")"
                                                   : " (Double-click to rename)"));
            }
            else if (samplePtr != nullptr)
            {
                const juce::String fn = samplePtr->fileName.empty() ? juce::String(samplePtr->name) : juce::String(samplePtr->fileName);
                const juce::String suffix = isMissing ? " [MISSING]" : "";
                c.nameLabel->setText(juce::String(t + 1) + ". " + fn + suffix, juce::dontSendNotification);
                c.nameLabel->setColour(juce::Label::textColourId, isMissing ? Palette::danger : Palette::text);
                c.nameLabel->setTooltip("Track " + juce::String(t + 1) + ": " + fn +
                                        (isMissing ? " (Missing audio file)" : " (Double-click to rename)"));
            }
            else
            {
                c.nameLabel->setText("[empty]", juce::dontSendNotification);
                c.nameLabel->setColour(juce::Label::textColourId, Palette::textDim.withAlpha(0.65f));
                c.nameLabel->setTooltip("Track " + juce::String(t + 1) + " [empty] (Double-click to rename)");
            }
        }
    }
    rebuildVisualRows();
    rebuildFolderControls();
    resized();
    repaint();
}

void TrackHeaderList::syncLinkedMixControls(const Pattern& pat, int hostIdx, int skipSliderTrack)
{
    if (hostIdx < 0 || hostIdx >= static_cast<int>(pat.tracks.size()))
        return;
    const float vol = pat.tracks[static_cast<std::size_t>(hostIdx)].mix.volume;
    const float pan = pat.tracks[static_cast<std::size_t>(hostIdx)].mix.pan;
    const int n = std::min(static_cast<int>(pat.tracks.size()), static_cast<int>(controls_.size()));
    for (int k = 0; k < n; ++k)
    {
        if (pat.resolveMixTrack(k) != hostIdx)
            continue;
        auto& ctrl = controls_[static_cast<std::size_t>(k)];
        if (k != skipSliderTrack)
        {
            if (ctrl.volumeSlider != nullptr)
                ctrl.volumeSlider->setValue(vol, juce::dontSendNotification);
            if (ctrl.panSlider != nullptr)
                ctrl.panSlider->setValue(pan, juce::dontSendNotification);
        }
        if (ctrl.volLabel != nullptr)
            ctrl.volLabel->setText(formatVolumeDb(vol), juce::dontSendNotification);
        if (ctrl.panLabel != nullptr)
            ctrl.panLabel->setText(formatPanText(pan), juce::dontSendNotification);
    }
}

void TrackHeaderList::setSelectedTrack(int track)
{
    selectedTracks_.clear();
    if (track >= 0)
    {
        selectedTracks_.insert(track);
        lastClickedTrack_ = track;
    }
    else
    {
        lastClickedTrack_ = -1;
    }
    if (onSelectionVisualsChanged_)
        onSelectionVisualsChanged_(selectedTracks_);
    repaint();
}

void TrackHeaderList::setSelectedTracks(const std::unordered_set<int>& tracks, int primaryTrack)
{
    selectedTracks_ = tracks;
    if (primaryTrack >= 0)
        lastClickedTrack_ = primaryTrack;
    else if (!selectedTracks_.empty())
        lastClickedTrack_ = *selectedTracks_.begin();
    else
        lastClickedTrack_ = -1;
    if (onSelectionVisualsChanged_)
        onSelectionVisualsChanged_(selectedTracks_);
    repaint();
}

int TrackHeaderList::firstSelectedTrack() const noexcept
{
    if (lastClickedTrack_ >= 0)
        return lastClickedTrack_;
    if (!selectedTracks_.empty())
        return *selectedTracks_.begin();
    return -1;
}

void TrackHeaderList::setTrackHeight(int height)
{
    const int clamped = std::max(kMinTrackHeight, height);
    if (trackHeight_ != clamped)
    {
        trackHeight_ = clamped;
        rebuildVisualRows();
        resized();
        repaint();
    }
}

void TrackHeaderList::paint(juce::Graphics& g)
{
    g.fillAll(Palette::tone(0xff26262b));

    // Header top area (matching brushed-metal ruler)
    {
        juce::ColourGradient rulerGrad(Palette::tone(0xff34343a), 0.0f, 0.0f,
                                       Palette::tone(0xff222226), 0.0f, static_cast<float>(PatternGrid::kRulerHeight), false);
        g.setGradientFill(rulerGrad);
        g.fillRect(0, 0, getWidth(), PatternGrid::kRulerHeight);
        g.setColour(Palette::tone(0xff141417));
        g.drawHorizontalLine(PatternGrid::kRulerHeight - 1, 0.0f, static_cast<float>(getWidth()));
    }

    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = pat != nullptr ? static_cast<int>(pat->tracks.size()) : 0;
    constexpr int kStripWidth = 14;

    // Matching modern luminous clip palette for the subtle left track accent bar
    static constexpr std::uint32_t kModernPalette[] = {
        0xff63d988, 0xffb4a2f0, 0xff72c4fa, 0xfff2bf66, 0xfff294ab,
        0xff6ad8cc, 0xff9d94f2, 0xffa2dc6d, 0xffefa274, 0xff85b8f8
    };
    constexpr std::size_t kPaletteCount = sizeof(kModernPalette) / sizeof(kModernPalette[0]);

    for (const auto& row : visualRows_)
    {
        const int y = PatternGrid::kRulerHeight + row.topY;

        if (row.isFolder)
        {
            const auto* folder = (pat != nullptr) ? pat->findFolder(row.folderId) : nullptr;
            if (folder == nullptr)
                continue;

            const juce::Colour fCol = (folder->colorArgb != 0) ? juce::Colour(folder->colorArgb) : Palette::accent;
            juce::ColourGradient rowGrad(Palette::tone(0xff2c303a).interpolatedWith(fCol, 0.14f), 0.0f, static_cast<float>(y),
                                         Palette::tone(0xff23262f).interpolatedWith(fCol, 0.08f), 0.0f, static_cast<float>(y + row.heightPx), false);
            g.setGradientFill(rowGrad);
            g.fillRect(0, y, getWidth(), row.heightPx);

            // Left folder color accent bar (matching track color bar width)
            g.setColour(fCol);
            g.fillRect(0, y, kStripWidth + 2, row.heightPx - 1);

            // Subtle top highlight & bottom border
            g.setColour(fCol.withAlpha(0.32f));
            g.drawHorizontalLine(y, 0.0f, static_cast<float>(getWidth()));
            g.setColour(Palette::tone(0xff141418));
            g.drawHorizontalLine(y + row.heightPx - 1, 0.0f, static_cast<float>(getWidth()));

            // Collapse/expand chevron (x = 22..34)
            {
                const float cx = 27.5f;
                const float cy = static_cast<float>(y) + static_cast<float>(row.heightPx) * 0.5f;
                juce::Path chev;
                if (folder->collapsed)
                {
                    chev.startNewSubPath(cx - 2.5f, cy - 4.0f);
                    chev.lineTo(cx + 2.5f, cy);
                    chev.lineTo(cx - 2.5f, cy + 4.0f);
                }
                else
                {
                    chev.startNewSubPath(cx - 4.0f, cy - 2.2f);
                    chev.lineTo(cx, cy + 2.5f);
                    chev.lineTo(cx + 4.0f, cy - 2.2f);
                }
                g.setColour(Palette::text);
                g.strokePath(chev, juce::PathStrokeType(1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
            }

            // Sleek vector folder icon (x = 39..53)
            {
                const float fx = 39.0f;
                const float fy = static_cast<float>(y) + static_cast<float>(row.heightPx) * 0.5f - 5.5f;
                juce::Path fp;
                fp.startNewSubPath(fx, fy + 2.0f);
                fp.lineTo(fx, fy + 10.5f);
                fp.lineTo(fx + 13.5f, fy + 10.5f);
                fp.lineTo(fx + 13.5f, fy + 2.5f);
                fp.lineTo(fx + 6.5f, fy + 2.5f);
                fp.lineTo(fx + 5.0f, fy + 0.5f);
                fp.lineTo(fx + 1.2f, fy + 0.5f);
                fp.closeSubPath();
                g.setColour(fCol.withAlpha(0.85f));
                g.fillPath(fp);
            }

            // Child track count pill
            int childCount = 0;
            for (const auto& trk : pat->tracks)
                if (trk.folderId == folder->id)
                    ++childCount;

            const auto pillRect = juce::Rectangle<float>(static_cast<float>(getWidth() - 80), static_cast<float>(y + 9), 22.0f, 18.0f);
            g.setColour(Palette::panelBackground.withAlpha(0.75f));
            g.fillRoundedRectangle(pillRect, 4.0f);
            g.setColour(fCol.withAlpha(0.45f));
            g.drawRoundedRectangle(pillRect, 4.0f, 0.9f);
            g.setColour(Palette::textDim);
            g.setFont(Typography::micro(true));
            g.drawText(juce::String(childCount), pillRect.toNearestInt(), juce::Justification::centred, false);

            // Highlight when dragging a track directly INTO this folder
            if (isReorderDrag_ && dragDropIntoFolder_ && dragDropTargetFolderId_ == folder->id)
            {
                g.setColour(Palette::accent.withAlpha(0.24f));
                g.fillRect(0, y, getWidth(), row.heightPx);
                g.setColour(Palette::accent);
                g.drawRect(1.0f, static_cast<float>(y + 1), static_cast<float>(getWidth() - 2), static_cast<float>(row.heightPx - 2), 2.0f);
            }
            continue;
        }

        const int t = row.trackIndex;
        if (t < 0 || t >= numTracks)
            continue;

        const int indent = (row.folderId > 0) ? kFolderIndent : 0;
        const bool isSelected = (selectedTracks_.count(t) > 0);
        // Sleek brushed dark-charcoal track row gradient (brighter when selected)
        const juce::Colour topRow = isSelected
                                        ? Palette::tone(0xff3e4652)
                                        : ((t % 2 == 0) ? Palette::tone(0xff36363c) : Palette::tone(0xff323238));
        const juce::Colour botRow = isSelected
                                        ? Palette::tone(0xff2f3640)
                                        : ((t % 2 == 0) ? Palette::tone(0xff2b2b30) : Palette::tone(0xff27272c));
        juce::ColourGradient rowGrad(topRow, 0.0f, static_cast<float>(y),
                                     botRow, 0.0f, static_cast<float>(y + trackHeight_), false);
        g.setGradientFill(rowGrad);
        g.fillRect(indent, y, getWidth() - indent, trackHeight_);

        // Folder tree gutter + vertical connector line for child tracks
        if (indent > 0)
        {
            const auto* parentFolder = pat->findFolder(row.folderId);
            const juce::Colour fCol = (parentFolder != nullptr && parentFolder->colorArgb != 0)
                                          ? juce::Colour(parentFolder->colorArgb)
                                          : Palette::accent;
            g.setColour(Palette::tone(0xff1d1f26));
            g.fillRect(0, y, indent, trackHeight_);
            g.setColour(fCol.withAlpha(0.75f));
            g.fillRect(3, y, 3, trackHeight_);
        }

        // Subtle top inner highlight
        g.setColour(isSelected ? Palette::accent.withAlpha(0.55f) : Palette::ink().withAlpha(0.06f));
        g.drawHorizontalLine(y, static_cast<float>(indent), static_cast<float>(getWidth()));

        // Clickable left color indicator bar
        juce::Colour badgeCol = Palette::accent.withAlpha(0.75f);
        const auto& track = pat->tracks[static_cast<std::size_t>(t)];
        SampleId sid = track.sampleId;
        if (!sid.isValid() && !track.clips.empty())
            sid = track.clips.front().sampleId;

        if (track.colorArgb != 0)
            badgeCol = juce::Colour(track.colorArgb);
        else if (const Sample* s = song_.findSample(sid))
            badgeCol = s->missing ? Palette::danger.withAlpha(0.85f)
                                  : juce::Colour(kModernPalette[(sid.value - 1) % kPaletteCount]);

        g.setColour(badgeCol);
        g.fillRect(indent, y, kStripWidth + 2, trackHeight_ - 1);

        if (isSelected)
        {
            g.setColour(Palette::accent.withAlpha(0.75f));
            g.drawRect(static_cast<float>(indent + kStripWidth + 2), static_cast<float>(y),
                       static_cast<float>(getWidth() - indent - kStripWidth - 3), static_cast<float>(trackHeight_ - 1), 1.2f);
        }

        // Horizontal separator between tracks
        g.setColour(Palette::tone(0xff16161a));
        g.drawHorizontalLine(y + trackHeight_ - 1, static_cast<float>(indent), static_cast<float>(getWidth()));

        // Per-Track Live Stereo / Mono Peak Meter bar along the bottom of the track header
        {
            const float meterX = static_cast<float>(indent + kStripWidth + 8);
            const float meterW = std::max(24.0f, static_cast<float>(getWidth() - indent - kStripWidth - 16));
            const float meterY = static_cast<float>(y + trackHeight_ - 12);
            const float chanH = 3.5f;
            const float gapH = 1.5f;
            const float troughH = chanH * 2.0f + gapH + 2.0f;

            // Dark recessed meter trough (highlighted with red recording border when track is armed)
            g.setColour(Palette::tone(0xff111115));
            g.fillRoundedRectangle(meterX, meterY - 1.0f, meterW, troughH, 2.0f);
            if (track.armed)
            {
                g.setColour(Palette::danger.withAlpha(0.45f));
                g.drawRoundedRectangle(meterX, meterY - 1.0f, meterW, troughH, 2.0f, 1.0f);
            }

            const float lvL = (t < static_cast<int>(peakL_.size())) ? peakL_[static_cast<std::size_t>(t)] : 0.0f;
            const float lvR = (t < static_cast<int>(peakR_.size())) ? peakR_[static_cast<std::size_t>(t)] : 0.0f;

            auto drawChannelMeter = [&](float cy, float chH, float level) {
                if (level <= 0.001f)
                    return;
                // Convert linear peak to perceptual dB scale (-48dB .. +3dB)
                const float db = 20.0f * std::log10(std::max(1e-5f, level));
                const float norm = std::clamp((db + 48.0f) / 51.0f, 0.0f, 1.0f);
                const float fillW = meterW * norm;
                if (fillW < 1.0f)
                    return;

                juce::ColourGradient grad(juce::Colour(0xff22c55e), meterX, cy,
                                          juce::Colour(0xffef4444), meterX + meterW, cy, false);
                grad.addColour(0.68, juce::Colour(0xff84cc16));
                grad.addColour(0.84, juce::Colour(0xfff59e0b));
                g.setGradientFill(grad);
                g.fillRect(meterX + 1.0f, cy, std::max(1.0f, fillW - 2.0f), chH);
            };

            if (track.armed && !track.inputStereo)
            {
                // Unified full-height Mono meter bar
                drawChannelMeter(meterY, chanH * 2.0f + gapH, std::max(lvL, lvR));
            }
            else
            {
                drawChannelMeter(meterY, chanH, lvL);
                drawChannelMeter(meterY + chanH + gapH, chanH, lvR);
            }
        }

        // File drag hover highlight
        if (!isReorderDrag_ && dragHoverTrack_ == t)
        {
            g.setColour(Palette::accent.withAlpha(0.22f));
            g.fillRect(indent, y, getWidth() - indent, trackHeight_);
            g.setColour(Palette::accent);
            g.drawRect(static_cast<float>(indent + 1), static_cast<float>(y + 1),
                       static_cast<float>(getWidth() - indent - 2), static_cast<float>(trackHeight_ - 2), 2.0f);
        }
    }

    // Reorder insertion line (indented when dropping inside a folder, full-width when dropping at top-level)
    if (isReorderDrag_ && !dragDropIntoFolder_ && dragDropIndicatorY_ >= PatternGrid::kRulerHeight)
    {
        const int lineX = (dragDropTargetFolderId_ > 0) ? kFolderIndent : 0;
        g.setColour(Palette::accent);
        g.fillRect(lineX, dragDropIndicatorY_ - 1, getWidth() - lineX, 3);
    }

    if (!isReorderDrag_ && dragHoverTrack_ >= numTracks)
    {
        const int y = PatternGrid::kRulerHeight + totalTracksHeight() + 4;
        const auto dropRect = juce::Rectangle<float>(14.0f, static_cast<float>(y), static_cast<float>(getWidth() - 22), 28.0f);
        g.setColour(Palette::accent.withAlpha(0.25f));
        g.fillRoundedRectangle(dropRect, 5.0f);
        g.setColour(Palette::accent);
        g.drawRoundedRectangle(dropRect, 5.0f, 1.5f);
    }

    // Right border dividing from PatternGrid
    g.setColour(Palette::tone(0xff141418));
    g.drawVerticalLine(getWidth() - 1, 0.0f, static_cast<float>(getHeight()));
}

void TrackHeaderList::resized()
{
    const auto* pat = song_.findPattern(patternId_);
    const int numTracks = static_cast<int>(controls_.size());
    constexpr int kStripWidth = 14;

    auto setTrackControlsVisible = [](TrackControls& c, bool vis)
    {
        if (c.nameLabel)       c.nameLabel->setVisible(vis);
        if (c.fxButton)        c.fxButton->setVisible(vis);
        if (c.midiOutChButton) c.midiOutChButton->setVisible(false);
        if (c.typeButton)      c.typeButton->setVisible(vis);
        if (c.instrumentChangeButton) c.instrumentChangeButton->setVisible(false);
        if (c.muteButton)   c.muteButton->setVisible(vis);
        if (c.soloButton)   c.soloButton->setVisible(vis);
        if (c.armButton)    c.armButton->setVisible(vis);
        if (c.inputButton)  c.inputButton->setVisible(vis);
        if (c.volLabel)     c.volLabel->setVisible(vis);
        if (c.volumeSlider) c.volumeSlider->setVisible(vis);
        if (c.panLabel)     c.panLabel->setVisible(vis);
        if (c.panSlider)    c.panSlider->setVisible(vis);
    };

    for (int t = 0; t < numTracks; ++t)
        setTrackControlsVisible(controls_[static_cast<std::size_t>(t)], false);

    for (auto& fc : folderControls_)
    {
        int rowY = -1;
        for (const auto& r : visualRows_)
        {
            if (r.isFolder && r.folderId == fc.folderId)
            {
                rowY = PatternGrid::kRulerHeight + r.topY;
                break;
            }
        }
        if (rowY < 0)
        {
            fc.nameLabel->setVisible(false);
            fc.muteButton->setVisible(false);
            fc.soloButton->setVisible(false);
            continue;
        }
        fc.nameLabel->setVisible(true);
        fc.muteButton->setVisible(true);
        fc.soloButton->setVisible(true);
        fc.nameLabel->setBounds(56, rowY + 7, std::max(40, getWidth() - 140), 22);
        fc.muteButton->setBounds(getWidth() - 52, rowY + 8, 22, 20);
        fc.soloButton->setBounds(getWidth() - 28, rowY + 8, 22, 20);
    }

    for (const auto& row : visualRows_)
    {
        if (row.isFolder)
            continue;
        const int t = row.trackIndex;
        if (t < 0 || t >= numTracks)
            continue;

        const int y = PatternGrid::kRulerHeight + row.topY;
        const int indent = (row.folderId > 0) ? kFolderIndent : 0;
        auto& c = controls_[static_cast<std::size_t>(t)];
        setTrackControlsVisible(c, true);
        const bool isArmed = (pat != nullptr && t < static_cast<int>(pat->tracks.size()) &&
                              pat->tracks[static_cast<std::size_t>(t)].armed);

        // Top row: Clean bold track name + FX + [Ch N] + Type/Instrument pill
        const bool isMidiRow = (pat != nullptr && t < static_cast<int>(pat->tracks.size()) &&
                                pat->tracks[static_cast<std::size_t>(t)].isMidi());
        const int nameX = indent + kStripWidth + 8;
        const int typeBtnW = isMidiRow ? std::clamp(getWidth() * 34 / 100, 92, 140) : 50;
        const int chBtnW = isMidiRow ? 36 : 0;
        const int chGap = isMidiRow ? 3 : 0;
        const int fxBtnW = 26;
        const int rightBtnsW = typeBtnW + chBtnW + chGap + fxBtnW + 14;
        const int nameW = std::max(40, getWidth() - nameX - rightBtnsW);
        c.nameLabel->setBounds(nameX, y + 3, nameW, 20);
        const bool hasLoadedMidiInst = isMidiRow && pat != nullptr &&
                                       (pat->tracks[static_cast<std::size_t>(t)].instrument.has_value() ||
                                        (pat->tracks[static_cast<std::size_t>(t)].instrumentTargetTrack >= 0 &&
                                         pat->tracks[static_cast<std::size_t>(t)].instrumentTargetTrack != t));
        int rx = getWidth() - 6;
        if (c.typeButton != nullptr)
        {
            rx -= typeBtnW;
            if (hasLoadedMidiInst && c.instrumentChangeButton != nullptr)
            {
                constexpr int kDropW = 18;
                c.typeButton->setBounds(rx, y + 3, std::max(32, typeBtnW - kDropW), 19);
                c.instrumentChangeButton->setVisible(true);
                c.instrumentChangeButton->setBounds(rx + std::max(32, typeBtnW - kDropW), y + 3, kDropW, 19);
            }
            else
            {
                c.typeButton->setBounds(rx, y + 3, typeBtnW, 19);
                if (c.instrumentChangeButton != nullptr)
                    c.instrumentChangeButton->setVisible(false);
            }
        }
        if (c.midiOutChButton != nullptr)
        {
            c.midiOutChButton->setVisible(isMidiRow);
            if (isMidiRow)
            {
                rx -= (chBtnW + chGap);
                c.midiOutChButton->setBounds(rx, y + 3, chBtnW, 19);
            }
        }
        if (c.fxButton != nullptr)
            c.fxButton->setBounds(rx - fxBtnW - 4, y + 3, fxBtnW, 19);
        if (c.propsButton != nullptr)
            c.propsButton->setVisible(false);
        if (c.deleteButton != nullptr)
            c.deleteButton->setVisible(false);

        // Middle row: [ M | S ] (•) [Input only when armed]  [=== Volume ===] [0.0dB]  (Pan) [ C ]
        const int btnY = y + 26;
        const int btnH = std::clamp(trackHeight_ - 44, 19, 22);

        c.muteButton->setBounds(indent + kStripWidth + 8, btnY, 22, btnH);
        c.soloButton->setBounds(indent + kStripWidth + 30, btnY, 22, btnH);
        c.armButton->setBounds(indent + kStripWidth + 55, btnY, 19, btnH);
        if (c.inputButton != nullptr)
        {
            c.inputButton->setVisible(isArmed);
            if (isArmed)
                c.inputButton->setBounds(indent + kStripWidth + 77, btnY, 84, btnH);
        }

        const int slidersX = indent + (isArmed ? (kStripWidth + 165) : (kStripWidth + 80));
        const int availW = std::max(40, getWidth() - slidersX - 8);

        c.volumeSlider->setVisible(true);
        c.volLabel->setVisible(true);

        constexpr int volReadoutW = 42;
        constexpr int panKnobSize = 24;
        constexpr int panReadoutW = 30;
        constexpr int gap = 4;

        if (availW >= 145)
        {
            const int volW = std::max(44, availW - volReadoutW - panKnobSize - panReadoutW - gap * 3);

            int curX = slidersX;
            c.volumeSlider->setBounds(curX, btnY, volW, btnH);
            curX += volW + gap;
            c.volLabel->setBounds(curX, btnY + 1, volReadoutW, btnH - 2);
            curX += volReadoutW + gap;

            c.panSlider->setVisible(true);
            c.panLabel->setVisible(true);
            c.panSlider->setBounds(curX, btnY + (btnH - panKnobSize) / 2, panKnobSize, panKnobSize);
            curX += panKnobSize + 3;
            c.panLabel->setBounds(curX, btnY + 1, panReadoutW, btnH - 2);
        }
        else
        {
            const int volW = std::max(40, availW - volReadoutW - gap);
            c.volumeSlider->setBounds(slidersX, btnY, volW, btnH);
            c.volLabel->setBounds(slidersX + volW + gap, btnY + 1, volReadoutW, btnH - 2);
            c.panLabel->setVisible(false);
            c.panSlider->setVisible(false);
        }
    }
}

void TrackHeaderList::mouseMove(const juce::MouseEvent& e)
{
    const int rowIdx = pointToVisualRow(e.getPosition());
    if (rowIdx >= 0 && rowIdx < static_cast<int>(visualRows_.size()))
    {
        const auto& r = visualRows_[static_cast<std::size_t>(rowIdx)];
        if (r.isFolder && e.x <= 56)
        {
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
            return;
        }
        const int indent = (r.folderId > 0) ? kFolderIndent : 0;
        if (!r.isFolder && e.x >= indent && e.x <= indent + 18)
        {
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
            return;
        }
    }
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

void TrackHeaderList::mouseDown(const juce::MouseEvent& e)
{
    const auto* pat = song_.findPattern(patternId_);
    const int rowIdx = pointToVisualRow(e.getPosition());

    // Handle Folder Header row click / right-click
    if (pat != nullptr && rowIdx >= 0 && rowIdx < static_cast<int>(visualRows_.size()) &&
        visualRows_[static_cast<std::size_t>(rowIdx)].isFolder)
    {
        const auto& row = visualRows_[static_cast<std::size_t>(rowIdx)];
        const int fid = row.folderId;
        const int rowY = PatternGrid::kRulerHeight + row.topY;

        if (e.mods.isPopupMenu())
        {
            showFolderContextMenu(fid, localPointToGlobal(e.getPosition()));
            return;
        }

        // Click left color bar -> pick folder color
        if (e.x <= 18)
        {
            showColorPickerForFolder(fid, juce::Rectangle<int>(0, rowY, 16, kFolderRowHeight));
            return;
        }

        // Click chevron or folder icon -> toggle collapse/expand
        if (const auto* f = pat->findFolder(fid))
        {
            song_.setTrackFolderCollapsed(patternId_, fid, !f->collapsed);
            updateFromModel();
            if (onFoldersChanged_)
                onFoldersChanged_();
        }
        return;
    }

    const int t = pointToTrack(e.getPosition());
    if (!pat || t < 0 || t >= static_cast<int>(pat->tracks.size()))
    {
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem(2, "Add Audio Track", static_cast<bool>(onAddTrack_));
            m.addItem(3, "Add MIDI Track", static_cast<bool>(onAddMidiTrack_));
            m.addSeparator();
            m.addItem(1, "Create Empty Folder...");
            const auto screenPt = localPointToGlobal(e.getPosition());
            m.showMenuAsync(
                juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPt.x, screenPt.y, 1, 1)),
                [this](int res) {
                    if (res == 1)
                        createEmptyFolder();
                    else if (res == 2 && onAddTrack_)
                        onAddTrack_();
                    else if (res == 3 && onAddMidiTrack_)
                        onAddMidiTrack_();
                });
            return;
        }
        if (onMarqueeStart)
            onMarqueeStart(e);
        return;
    }

    const auto& track = pat->tracks[static_cast<std::size_t>(t)];
    SampleId sid = track.sampleId;
    if (!sid.isValid() && !track.clips.empty())
        sid = track.clips.front().sampleId;

    const SampleKind kind = song_.patternTrackKind(patternId_, t);

    if (e.mods.isPopupMenu())
    {
        const TrackEnvelopeType visEnv = track.visibleEnvelope;
        const bool isMidiTrack = track.isMidi();
        const bool hasTrackFx = !track.fxChain.empty();
        const bool allTrackFxBypassed = hasTrackFx && std::all_of(track.fxChain.begin(), track.fxChain.end(),
                                                                  [](const PluginSlot& s) { return s.bypassed; });
        juce::PopupMenu m;
        if (isMidiTrack)
        {
            const bool isShared = (track.instrumentTargetTrack >= 0 &&
                                   track.instrumentTargetTrack < static_cast<int>(pat->tracks.size()) &&
                                   track.instrumentTargetTrack != t);
            const bool hasEffectiveInst = track.instrument.has_value() ||
                                          (isShared && pat->tracks[static_cast<std::size_t>(track.instrumentTargetTrack)].instrument.has_value());
            const juce::String instTitle = track.instrument.has_value()
                ? ("Change Instrument (" + juce::String::fromUTF8(track.instrument->name.c_str()) + ")...")
                : "Select Own Instrument (VST3 / AU)...";
            m.addItem(23, instTitle);
            m.addItem(24, isShared ? "Open Shared Instrument GUI" : "Open Instrument GUI", hasEffectiveInst);

            juce::PopupMenu outChMenu;
            outChMenu.addItem(200, "Original (Ch 1)", true, track.midiOutputChannel == 0);
            outChMenu.addSeparator();
            for (int ch = 1; ch <= 16; ++ch)
                outChMenu.addItem(200 + ch, "Channel " + juce::String(ch), true, track.midiOutputChannel == ch);
            m.addSubMenu("MIDI Output Channel", outChMenu);

            juce::PopupMenu routeMenu;
            routeMenu.addItem(300, "Own Instrument", true, !isShared);
            bool anyShareHost = false;
            for (int ot = 0; ot < static_cast<int>(pat->tracks.size()); ++ot)
            {
                if (ot == t)
                    continue;
                const auto& oTrk = pat->tracks[static_cast<std::size_t>(ot)];
                if (oTrk.isMidi() && oTrk.instrument.has_value() && oTrk.instrumentTargetTrack < 0)
                {
                    if (!anyShareHost)
                    {
                        routeMenu.addSeparator();
                        anyShareHost = true;
                    }
                    const juce::String hostLabel = "Share from Track " + juce::String(ot + 1) + " (" +
                                                   juce::String::fromUTF8(oTrk.instrument->name.c_str()) + ")";
                    routeMenu.addItem(301 + ot, hostLabel, true, track.instrumentTargetTrack == ot);
                }
            }
            m.addSubMenu("Instrument Routing", routeMenu);
            m.addSeparator();
        }
        m.addItem(21, "Track FX Chain (VST3 / AU)...");
        m.addItem(22, "Bypass All Track FX", hasTrackFx, allTrackFxBypassed);
        m.addItem(20, isMidiTrack ? "Track Properties (MIDI / Instrument)..." : "Track Properties (Stretch / Key / Summary)...");
        m.addItem(1, "Rename Track...");
        m.addSeparator();
        if (!isMidiTrack)
        {
            m.addItem(2, "Track Type: Loop (Time-Stretched)", true, kind == SampleKind::Loop);
            m.addItem(3, "Track Type: One-Shot (Natural Speed)", true, kind != SampleKind::Loop);
            m.addSeparator();
        }
        m.addItem(40, isMidiTrack ? "MIDI Input Channel..." : "Recording Source...");
        m.addItem(41, "Track Color...");
        m.addSeparator();
        juce::PopupMenu envMenu;
        envMenu.addItem(30, "Off (Hide Track Automation)", true, visEnv == TrackEnvelopeType::None);
        envMenu.addItem(31, "Volume Envelope", true, visEnv == TrackEnvelopeType::Volume);
        envMenu.addItem(32, "Pan Envelope", true, visEnv == TrackEnvelopeType::Pan);
        envMenu.addItem(33, "Aux FX Send Envelope", true, visEnv == TrackEnvelopeType::FxSend);
        m.addSubMenu("Track Envelope / Automation", envMenu);
        m.addSeparator();
        if (isMidiTrack && (track.instrument.has_value() || track.instrumentTargetTrack >= 0))
        {
            m.addItem(4, "Duplicate Track (Clone Instrument)");
            m.addItem(7, "Duplicate Track (Share Instrument)");
        }
        else
        {
            m.addItem(4, "Duplicate Track");
        }
        const auto targets = targetTracksFor(t);
        const bool multiSelected = targets.size() > 1;
        const int selCount = static_cast<int>(targets.size());
        const bool canMoveUp = !targets.empty() && targets.front() > 0;
        const bool canMoveDown = !targets.empty() && targets.back() < static_cast<int>(pat->tracks.size()) - 1;
        m.addItem(10, multiSelected ? ("Move " + juce::String(selCount) + " Tracks Up") : "Move Track Up", canMoveUp);
        m.addItem(11, multiSelected ? ("Move " + juce::String(selCount) + " Tracks Down") : "Move Track Down", canMoveDown);
        m.addSeparator();
        const juce::String createFolderTitle = multiSelected
            ? ("Create Folder from Selected Tracks (" + juce::String(selCount) + ")")
            : "Create Folder from Track";
        m.addItem(50, createFolderTitle);
        m.addItem(51, "Create Empty Folder");
        if (track.folderId > 0)
            m.addItem(52, "Remove from Folder");
        m.addSeparator();
        const bool canAddBus = static_cast<int>(pat->buses.size()) < kMaxBuses;
        m.addItem(60, multiSelected ? ("Add Bus for Selected Tracks (" + juce::String(selCount) + ")")
                                    : "Add Bus for Track",
                  canAddBus);
        {
            juce::PopupMenu routeMenu;
            bool allMaster = !targets.empty();
            for (int ti : targets)
                if (ti >= 0 && ti < static_cast<int>(pat->tracks.size()) && pat->tracks[static_cast<std::size_t>(ti)].outputBus >= 0)
                    allMaster = false;
            routeMenu.addItem(400, "Master", true, allMaster);
            for (int b = 0; b < static_cast<int>(pat->buses.size()); ++b)
            {
                const auto& bus = pat->buses[static_cast<std::size_t>(b)];
                const juce::String bName = bus.name.empty() ? ("Bus " + juce::String(b + 1))
                                                            : juce::String::fromUTF8(bus.name.c_str());
                bool allThisBus = !targets.empty();
                for (int ti : targets)
                    if (ti >= 0 && ti < static_cast<int>(pat->tracks.size()) && pat->tracks[static_cast<std::size_t>(ti)].outputBus != b)
                        allThisBus = false;
                routeMenu.addItem(401 + b, bName, true, allThisBus);
            }
            m.addSubMenu(multiSelected ? ("Route " + juce::String(selCount) + " Tracks Output to")
                                       : "Route Output to",
                         routeMenu);
        }
        m.addSeparator();
        m.addItem(5, multiSelected ? ("Delete " + juce::String(selCount) + " Tracks") : "Delete Track", pat->tracks.size() > 1);

        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                            juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                        [this, t](int result) {
                            if (result == 23 && onTrackInstrument_)
                            {
                                onTrackInstrument_(t, true);
                            }
                            else if (result == 24 && onTrackInstrument_)
                            {
                                onTrackInstrument_(t, false);
                            }
                            else if (result == 21 && onTrackFx_)
                            {
                                onTrackFx_(t);
                            }
                            else if (result == 22 && onTrackFxBypass_)
                            {
                                onTrackFxBypass_(t);
                            }
                            else if (result == 20 && onTrackProperties_)
                            {
                                onTrackProperties_(t);
                            }
                            else if (result == 1 && t < static_cast<int>(controls_.size()))
                            {
                                if (controls_[static_cast<std::size_t>(t)].nameLabel != nullptr)
                                    controls_[static_cast<std::size_t>(t)].nameLabel->showEditor();
                            }
                            else if (result == 2 && onTrackTypeChanged_)
                                onTrackTypeChanged_(t, SampleKind::Loop);
                            else if (result == 3 && onTrackTypeChanged_)
                                onTrackTypeChanged_(t, SampleKind::OneShot);
                            else if (result == 40)
                            {
                                showInputMenuForTrack(t, (t < static_cast<int>(controls_.size()))
                                                             ? controls_[static_cast<std::size_t>(t)].inputButton.get()
                                                             : nullptr);
                            }
                            else if (result == 41)
                            {
                                const int rowY = visualRowTopYForTrack(t);
                                showColorPickerForTrack(t, juce::Rectangle<int>(0, rowY >= 0 ? rowY : PatternGrid::kRulerHeight, 16, trackHeight_));
                            }
                            else if (result >= 30 && result <= 33)
                            {
                                if (auto* p = song_.findPattern(patternId_))
                                {
                                    if (t < static_cast<int>(p->tracks.size()))
                                    {
                                        if (onPushUndo_)
                                            onPushUndo_();
                                        auto& trk = p->tracks[static_cast<std::size_t>(t)];
                                        if (result == 30) trk.visibleEnvelope = TrackEnvelopeType::None;
                                        else if (result == 31)
                                        {
                                            trk.visibleEnvelope = TrackEnvelopeType::Volume;
                                            if (trk.volumeAutomation.empty())
                                                trk.volumeAutomation = {{0.0, trk.mix.volume, EnvelopeCurve::Linear},
                                                                        {static_cast<double>(p->lengthSteps()), trk.mix.volume, EnvelopeCurve::Linear}};
                                        }
                                        else if (result == 32)
                                        {
                                            trk.visibleEnvelope = TrackEnvelopeType::Pan;
                                            if (trk.panAutomation.empty())
                                                trk.panAutomation = {{0.0, trk.mix.pan, EnvelopeCurve::Linear},
                                                                     {static_cast<double>(p->lengthSteps()), trk.mix.pan, EnvelopeCurve::Linear}};
                                        }
                                        else if (result == 33)
                                        {
                                            trk.visibleEnvelope = TrackEnvelopeType::FxSend;
                                            if (trk.fxAutomation.empty())
                                                trk.fxAutomation = {{0.0, trk.fxSend, EnvelopeCurve::Linear},
                                                                    {static_cast<double>(p->lengthSteps()), trk.fxSend, EnvelopeCurve::Linear}};
                                        }
                                        if (onMixChanged_)
                                            onMixChanged_(t);
                                    }
                                }
                            }
                            else if (result == 4 && onDuplicateTrack_)
                                onDuplicateTrack_(t);
                            else if (result == 7 && onDuplicateTrackShared_)
                                onDuplicateTrackShared_(t);
                            else if (result >= 200 && result <= 216)
                            {
                                if (onPushUndo_)
                                    onPushUndo_();
                                if (song_.setTrackMidiOutputChannel(patternId_, t, result - 200))
                                {
                                    updateFromModel();
                                    if (onTrackMidiRoutingChanged_)
                                        onTrackMidiRoutingChanged_(t);
                                }
                            }
                            else if (result == 300)
                            {
                                if (onPushUndo_)
                                    onPushUndo_();
                                if (song_.setTrackInstrumentTarget(patternId_, t, -1))
                                {
                                    updateFromModel();
                                    if (onTrackMidiRoutingChanged_)
                                        onTrackMidiRoutingChanged_(t);
                                }
                            }
                            else if (result >= 301 && result < 301 + kTracksPerPattern)
                            {
                                if (onPushUndo_)
                                    onPushUndo_();
                                const int targetHost = result - 301;
                                if (song_.setTrackInstrumentTarget(patternId_, t, targetHost))
                                {
                                    updateFromModel();
                                    if (onTrackMidiRoutingChanged_)
                                        onTrackMidiRoutingChanged_(t);
                                }
                            }
                            else if (result == 10)
                            {
                                const auto moveTargets = targetTracksFor(t);
                                if (moveTargets.size() > 1 && onMoveTracks_)
                                    onMoveTracks_(moveTargets, -1, moveTargets.front() - 1);
                                else if (onMoveTrack_)
                                    onMoveTrack_(t, t - 1);
                            }
                            else if (result == 11)
                            {
                                const auto moveTargets = targetTracksFor(t);
                                if (moveTargets.size() > 1 && onMoveTracks_)
                                    onMoveTracks_(moveTargets, -1, moveTargets.back() + 2);
                                else if (onMoveTrack_)
                                    onMoveTrack_(t, t + 1);
                            }
                            else if (result == 50)
                            {
                                const auto targets = targetTracksFor(t);
                                if (!targets.empty())
                                {
                                    if (onPushUndo_)
                                        onPushUndo_();
                                    const int newFid = song_.createTrackFolder(patternId_, "", targets);
                                    updateFromModel();
                                    if (onFoldersChanged_)
                                        onFoldersChanged_();
                                    for (auto& fc : folderControls_)
                                    {
                                        if (fc.folderId == newFid && fc.nameLabel != nullptr)
                                        {
                                            fc.nameLabel->showEditor();
                                            break;
                                        }
                                    }
                                }
                            }
                            else if (result == 51)
                            {
                                createEmptyFolder();
                            }
                            else if (result == 52)
                            {
                                if (onPushUndo_)
                                    onPushUndo_();
                                for (int target : targetTracksFor(t))
                                    song_.setTrackFolder(patternId_, target, 0, target);
                                updateFromModel();
                                if (onFoldersChanged_)
                                    onFoldersChanged_();
                            }
                            else if (result == 60 && onCreateBusForTracks_)
                            {
                                onCreateBusForTracks_(targetTracksFor(t));
                            }
                            else if (result == 400 && onRouteTracksToBus_)
                            {
                                onRouteTracksToBus_(targetTracksFor(t), -1);
                            }
                            else if (result >= 401 && result < 401 + kMaxBuses && onRouteTracksToBus_)
                            {
                                onRouteTracksToBus_(targetTracksFor(t), result - 401);
                            }
                            else if (result == 5)
                            {
                                const auto delTargets = targetTracksFor(t);
                                if (delTargets.size() > 1 && onDeleteTracks_)
                                    onDeleteTracks_(delTargets);
                                else if (onDeleteTrack_)
                                    onDeleteTrack_(t);
                            }
                        });
        return;
    }

    const int y = visualRowTopYForTrack(t);
    const int indent = (track.folderId > 0) ? kFolderIndent : 0;
    // Clicking the left track color bar opens the 32-color picker
    if (e.x >= indent && e.x <= indent + 18)
    {
        if (selectedTracks_.count(t) == 0)
        {
            selectedTracks_.clear();
            selectedTracks_.insert(t);
            lastClickedTrack_ = t;
            if (onSelectionVisualsChanged_)
                onSelectionVisualsChanged_(selectedTracks_);
            repaint();
        }
        showColorPickerForTrack(t, juce::Rectangle<int>(indent, y >= 0 ? y : PatternGrid::kRulerHeight, 16, trackHeight_));
        return;
    }

    // Multi-track selection: Cmd/Ctrl toggles, Shift selects range, plain click selects single
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        if (selectedTracks_.count(t) > 0)
            selectedTracks_.erase(t);
        else
            selectedTracks_.insert(t);
        lastClickedTrack_ = t;
        repaint();
    }
    else if (e.mods.isShiftDown() && lastClickedTrack_ >= 0)
    {
        const int lo = std::min(lastClickedTrack_, t);
        const int hi = std::max(lastClickedTrack_, t);
        selectedTracks_.clear();
        for (int i = lo; i <= hi; ++i)
            selectedTracks_.insert(i);
        repaint();
    }
    else
    {
        selectedTracks_.clear();
        selectedTracks_.insert(t);
        lastClickedTrack_ = t;
        repaint();
    }

    if (onSelectionVisualsChanged_)
        onSelectionVisualsChanged_(selectedTracks_);
    if (onTracksSelected_)
        onTracksSelected_(selectedTracks_, t);
    if (onTrackSelected_)
        onTrackSelected_(t, sid);
}

void TrackHeaderList::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (onMouseWheel)
        onMouseWheel(e, wheel);
    else
        juce::Component::mouseWheelMove(e, wheel);
}

void TrackHeaderList::mouseDrag(const juce::MouseEvent& e)
{
    const int startT = pointToTrack(e.getMouseDownPosition());
    const auto* pat = song_.findPattern(patternId_);
    if (!pat || startT < 0 || startT >= static_cast<int>(pat->tracks.size()))
    {
        if (onMarqueeDrag)
            onMarqueeDrag(e);
        return;
    }

    if (e.mouseWasDraggedSinceMouseDown() && !e.mods.isPopupMenu())
    {
        const int t = startT;
        if (pat != nullptr && t >= 0 && t < static_cast<int>(pat->tracks.size()))
        {
            if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
            {
                if (!container->isDragAndDropActive())
                {
                    const int trackY = visualRowTopYForTrack(t);
                    if (trackY < 0)
                        return;
                    const auto trackBounds = juce::Rectangle<int>(0, trackY, getWidth(), trackHeight_);
                    auto dragImg = createComponentSnapshot(trackBounds, true, 1.0f);
                    {
                        juce::Graphics g(dragImg);
                        g.setColour(Palette::accent);
                        g.drawRect(dragImg.getBounds().toFloat(), 1.5f);
                        const auto dragTargets = targetTracksFor(t);
                        if (dragTargets.size() > 1)
                        {
                            const juce::String badge = juce::String(static_cast<int>(dragTargets.size())) + " tracks";
                            const auto badgeRect = juce::Rectangle<float>(static_cast<float>(dragImg.getWidth() - 74), 6.0f, 66.0f, 20.0f);
                            g.setColour(Palette::accent);
                            g.fillRoundedRectangle(badgeRect, 10.0f);
                            g.setColour(Palette::onColour(Palette::accent));
                            g.setFont(Typography::small(true));
                            g.drawText(badge, badgeRect.toNearestInt(), juce::Justification::centred, false);
                        }
                    }
                    const auto offset = trackBounds.getPosition() - e.getPosition();
                    container->startDragging(juce::var("pattern_track_drag:" + juce::String(t)),
                                             this,
                                             juce::ScaledImage(dragImg, 1.0),
                                             true,
                                             &offset);
                }
            }
        }
    }
}

void TrackHeaderList::mouseUp(const juce::MouseEvent& e)
{
    if (onMarqueeEnd)
        onMarqueeEnd(e);
}

bool TrackHeaderList::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        if (SampleImporter::isSupportedExtension(f))
            return true;
    }
    return false;
}

void TrackHeaderList::fileDragEnter(const juce::StringArray& files, int /*x*/, int y)
{
    juce::ignoreUnused(files);
    dragHoverTrack_ = pointToTrack({10, y});
    repaint();
}

void TrackHeaderList::fileDragMove(const juce::StringArray& files, int /*x*/, int y)
{
    juce::ignoreUnused(files);
    const int t = pointToTrack({10, y});
    if (t != dragHoverTrack_)
    {
        dragHoverTrack_ = t;
        repaint();
    }
}

void TrackHeaderList::fileDragExit(const juce::StringArray& /*files*/)
{
    dragHoverTrack_ = -1;
    repaint();
}

void TrackHeaderList::filesDropped(const juce::StringArray& files, int /*x*/, int y)
{
    dragHoverTrack_ = -1;
    repaint();
    if (files.isEmpty())
        return;

    const int t = pointToTrack({10, y});
    if (onFileDropped_)
    {
        for (int i = 0; i < files.size(); ++i)
            onFileDropped_(files[i], (i == 0) ? t : -1);
    }
}

bool TrackHeaderList::isInterestedInDragSource(const SourceDetails& dragSourceDetails)
{
    if (dragSourceDetails.description.isString())
    {
        const juce::String s = dragSourceDetails.description.toString();
        if (s.startsWith("pattern_track_drag:"))
            return true;
        return SampleImporter::isSupportedExtension(s);
    }
    return false;
}

void TrackHeaderList::itemDragEnter(const SourceDetails& dragSourceDetails)
{
    isReorderDrag_ = dragSourceDetails.description.toString().startsWith("pattern_track_drag:");
    if (isReorderDrag_)
        resolveReorderDrop(dragSourceDetails.localPosition);
    else
        dragHoverTrack_ = pointToTrack(dragSourceDetails.localPosition);
    repaint();
}

void TrackHeaderList::itemDragMove(const SourceDetails& dragSourceDetails)
{
    isReorderDrag_ = dragSourceDetails.description.toString().startsWith("pattern_track_drag:");
    if (isReorderDrag_)
    {
        resolveReorderDrop(dragSourceDetails.localPosition);
        repaint();
        return;
    }
    const int t = pointToTrack(dragSourceDetails.localPosition);
    if (t != dragHoverTrack_)
    {
        dragHoverTrack_ = t;
        repaint();
    }
}

void TrackHeaderList::itemDragExit(const SourceDetails& /*dragSourceDetails*/)
{
    dragHoverTrack_ = -1;
    isReorderDrag_ = false;
    dragDropIntoFolder_ = false;
    dragDropTargetFolderId_ = 0;
    dragDropInsertTrackIdx_ = -1;
    dragDropIndicatorY_ = -1;
    repaint();
}

void TrackHeaderList::itemDropped(const SourceDetails& dragSourceDetails)
{
    const bool wasReorder = isReorderDrag_;
    const int targetFolderId = dragDropTargetFolderId_;
    const int insertIdx = dragDropInsertTrackIdx_;

    dragHoverTrack_ = -1;
    isReorderDrag_ = false;
    dragDropIntoFolder_ = false;
    dragDropTargetFolderId_ = 0;
    dragDropInsertTrackIdx_ = -1;
    dragDropIndicatorY_ = -1;
    repaint();

    if (!dragSourceDetails.description.isString())
        return;

    const juce::String desc = dragSourceDetails.description.toString();
    if (wasReorder && desc.startsWith("pattern_track_drag:"))
    {
        const int fromTrack = desc.fromFirstOccurrenceOf("pattern_track_drag:", false, false).getIntValue();
        const auto* pat = song_.findPattern(patternId_);
        if (pat != nullptr && fromTrack >= 0 && fromTrack < static_cast<int>(pat->tracks.size()))
        {
            const auto targets = targetTracksFor(fromTrack);
            if (onPushUndo_)
                onPushUndo_();
            if (targetFolderId > 0)
                song_.setTrackFolderCollapsed(patternId_, targetFolderId, false);
            const auto newIndices = song_.movePatternTracks(patternId_, targets, targetFolderId, insertIdx);
            if (!newIndices.empty())
            {
                std::unordered_set<int> newSel(newIndices.begin(), newIndices.end());
                setSelectedTracks(newSel, newIndices.front());
                if (onTracksSelected_)
                    onTracksSelected_(selectedTracks_, newIndices.front());
            }
            updateFromModel();
            if (onFoldersChanged_)
                onFoldersChanged_();
        }
        return;
    }

    const juce::String filePath = desc;
    const int t = pointToTrack(dragSourceDetails.localPosition);
    if (onFileDropped_)
        onFileDropped_(filePath, t);
}

} // namespace trami
