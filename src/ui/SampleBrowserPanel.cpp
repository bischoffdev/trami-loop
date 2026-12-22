#include "ui/SampleBrowserPanel.h"

#include "engine/TimeStretcher.h"
#include "model/Timing.h"
#include "ui/TramiLookAndFeel.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace trami
{

// ============================================================================
// Resizable vertical splitter between Folder Tree and Audio File List
// ============================================================================
class SampleBrowserPanel::FolderTreeSplitter final : public juce::Component
{
public:
    FolderTreeSplitter()
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        setRepaintsOnMouseActivity(true);
    }

    std::function<void()> onDragStart;
    std::function<void(int dx)> onDragDelta;

    void paint(juce::Graphics& g) override
    {
        const bool active = isMouseOverOrDragging();
        g.fillAll(active ? Palette::accent.withAlpha(0.22f) : Palette::gridLine.withAlpha(0.65f));
        const int cx = getWidth() / 2;
        g.setColour(active ? Palette::accent : Palette::textDim.withAlpha(0.35f));
        g.drawVerticalLine(cx, 6.0f, static_cast<float>(getHeight() - 6));
    }

    void mouseDown(const juce::MouseEvent&) override
    {
        if (onDragStart)
            onDragStart();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (onDragDelta)
            onDragDelta(e.getDistanceFromDragStartX());
    }
};

// ============================================================================
// Sonic Foundry ACID-style multi-column audio file list (flows top-to-bottom,
// then left-to-right across columns with horizontal scrolling)
// ============================================================================
class SampleBrowserPanel::AudioFileListView final : public juce::Component
{
public:
    AudioFileListView()
    {
        setWantsKeyboardFocus(true);
    }

    std::function<void(const juce::File&)> onFileSelected;
    std::function<void(const juce::File&)> onFileDoubleClicked;
    std::function<void(const juce::File&, juce::Point<int> screenPos)> onFileContextMenu;
    std::function<void(const juce::File&)> onFileDragStart;

    std::function<void()> onGoUpRequested;

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (auto* vp = findParentComponentOfClass<juce::Viewport>())
        {
            const float delta = (std::abs(wheel.deltaX) > 0.001f) ? wheel.deltaX : wheel.deltaY;
            const int stepPx = juce::roundToInt(-delta * 180.0f);
            if (stepPx != 0)
            {
                vp->setViewPosition(std::max(0, vp->getViewPositionX() + stepPx), vp->getViewPositionY());
                return;
            }
        }
        juce::Component::mouseWheelMove(e, wheel);
    }

    void setFiles(std::vector<juce::File> files, int folderCount = 0)
    {
        files_ = std::move(files);
        folderCount_ = std::clamp(folderCount, 0, static_cast<int>(files_.size()));
        selectedIndex_ = -1;
        hoveredIndex_ = -1;
        updateLayoutSize();
        repaint();
    }

    void setViewportSize(int viewW, int viewH)
    {
        if (viewW_ != viewW || viewH_ != viewH)
        {
            viewW_ = std::max(1, viewW);
            viewH_ = std::max(1, viewH);
            updateLayoutSize();
            repaint();
        }
    }

    juce::File selectedFile() const
    {
        if (selectedIndex_ >= 0 && selectedIndex_ < static_cast<int>(files_.size()))
            return files_[static_cast<std::size_t>(selectedIndex_)];
        return {};
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::background);

        if (files_.empty())
        {
            g.setColour(Palette::textDim.withAlpha(0.65f));
            g.setFont(Typography::regular(12.0f));
            g.drawText("No audio files in this folder (.wav, .aiff, .flac, .mp3, .ogg, .cda)",
                       getLocalBounds().withWidth(std::max(viewW_, getWidth())).reduced(12),
                       juce::Justification::centred, false);
            return;
        }

        const int rowsPerCol = std::max(1, rowsPerColumn());
        const int rowH = rowHeight();
        const int colW = colWidth();
        const auto clip = g.getClipBounds();

        for (int i = 0; i < static_cast<int>(files_.size()); ++i)
        {
            const int col = i / rowsPerCol;
            const int row = i % rowsPerCol;
            const juce::Rectangle<int> cell(kPadX + col * colW, kPadY + row * rowH,
                                            colW - 6, rowH);
            if (!cell.intersects(clip))
                continue;

            const bool isSelected = (i == selectedIndex_);
            const bool isHovered = (i == hoveredIndex_);

            if (isSelected)
            {
                g.setColour(Palette::accent.withAlpha(0.28f));
                g.fillRoundedRectangle(cell.toFloat(), 3.0f);
                g.setColour(Palette::accent.withAlpha(0.85f));
                g.drawRoundedRectangle(cell.toFloat().reduced(0.5f), 3.0f, 1.0f);
            }
            else if (isHovered)
            {
                g.setColour(Palette::ink().withAlpha(0.07f));
                g.fillRoundedRectangle(cell.toFloat(), 3.0f);
            }

            const auto& entry = files_[static_cast<std::size_t>(i)];
            const bool isDir = (i < folderCount_);

            // Draw folder icon for subfolders or classic ACID-inspired audio-file speaker icon
            if (isDir)
                drawFolderIcon(g, cell.getX() + 4, cell.getCentreY(), isSelected);
            else
                drawAudioFileIcon(g, cell.getX() + 4, cell.getCentreY(), isSelected);

            g.setColour(isSelected ? Palette::onColour(Palette::accent) : (isDir ? juce::Colour(0xfffde68a) : Palette::text));
            g.setFont(Typography::body(isSelected || isDir));
            g.drawText(entry.getFileName(),
                       cell.withTrimmedLeft(22).withTrimmedRight(4),
                       juce::Justification::centredLeft, true);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int idx = hitTestIndex(e.getPosition());
        if (idx != hoveredIndex_)
        {
            hoveredIndex_ = idx;
            repaint();
        }
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoveredIndex_ != -1)
        {
            hoveredIndex_ = -1;
            repaint();
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        dragStarted_ = false;
        const int idx = hitTestIndex(e.getPosition());
        if (idx >= 0 && idx < static_cast<int>(files_.size()))
        {
            selectIndex(idx);
            if (e.mods.isPopupMenu() && onFileContextMenu)
                onFileContextMenu(files_[static_cast<std::size_t>(idx)], e.getScreenPosition());
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!dragStarted_ && e.getDistanceFromDragStart() > 6)
        {
            const auto file = selectedFile();
            if (file.existsAsFile() && onFileDragStart)
            {
                dragStarted_ = true;
                onFileDragStart(file);
            }
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const int idx = hitTestIndex(e.getPosition());
        if (idx >= 0 && idx < static_cast<int>(files_.size()))
        {
            const juce::File chosen = files_[static_cast<std::size_t>(idx)];
            selectIndex(idx);
            if (onFileDoubleClicked)
                onFileDoubleClicked(chosen);
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::backspaceKey ||
            (key == juce::KeyPress::upKey && key.getModifiers().isAltDown()))
        {
            if (onGoUpRequested)
                onGoUpRequested();
            return true;
        }

        if (files_.empty())
            return false;

        const int rowsPerCol = std::max(1, rowsPerColumn());
        const int count = static_cast<int>(files_.size());
        int next = selectedIndex_;

        if (key == juce::KeyPress::downKey)
            next = (selectedIndex_ < 0) ? 0 : std::min(count - 1, selectedIndex_ + 1);
        else if (key == juce::KeyPress::upKey)
            next = (selectedIndex_ < 0) ? 0 : std::max(0, selectedIndex_ - 1);
        else if (key == juce::KeyPress::rightKey)
            next = (selectedIndex_ < 0) ? 0 : std::min(count - 1, selectedIndex_ + rowsPerCol);
        else if (key == juce::KeyPress::leftKey)
            next = (selectedIndex_ < 0) ? 0 : std::max(0, selectedIndex_ - rowsPerCol);
        else if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey)
        {
            if (selectedIndex_ >= 0 && selectedIndex_ < count && onFileDoubleClicked)
            {
                const juce::File chosen = files_[static_cast<std::size_t>(selectedIndex_)];
                onFileDoubleClicked(chosen);
            }
            return true;
        }
        else if (!key.getModifiers().isCommandDown() && !key.getModifiers().isCtrlDown() &&
                 !key.getModifiers().isAltDown() && key.getTextCharacter() >= 32)
        {
            // Type-ahead jump to next file/folder starting with typed character
            const juce::String ch = juce::String::charToString(key.getTextCharacter()).toLowerCase();
            const int startIdx = (selectedIndex_ >= 0) ? ((selectedIndex_ + 1) % count) : 0;
            for (int offset = 0; offset < count; ++offset)
            {
                const int idx = (startIdx + offset) % count;
                if (files_[static_cast<std::size_t>(idx)].getFileName().toLowerCase().startsWith(ch))
                {
                    next = idx;
                    break;
                }
            }
            if (next == selectedIndex_)
                return false;
        }
        else
        {
            return false;
        }

        if (next != selectedIndex_)
        {
            selectIndex(next);
            scrollSelectionIntoView();
        }
        return true;
    }

private:
    static int rowHeight() noexcept { return std::max(22, Typography::scaledPx(24)); }
    static int colWidth() noexcept { return std::max(220, Typography::scaledPx(240)); }
    static constexpr int kPadX = 6;
    static constexpr int kPadY = 4;

    int rowsPerColumn() const
    {
        return std::max(1, (viewH_ - kPadY * 2) / rowHeight());
    }

    void updateLayoutSize()
    {
        const int rowsPerCol = rowsPerColumn();
        const int numCols = files_.empty() ? 1 : (static_cast<int>(files_.size()) + rowsPerCol - 1) / rowsPerCol;
        const int contentW = std::max(viewW_, kPadX * 2 + numCols * colWidth());
        const int contentH = std::max(viewH_, kPadY * 2 + rowsPerCol * rowHeight());
        setSize(contentW, contentH);
    }

    int hitTestIndex(juce::Point<int> pt) const
    {
        if (files_.empty() || pt.x < kPadX || pt.y < kPadY)
            return -1;

        const int rowsPerCol = rowsPerColumn();
        const int col = (pt.x - kPadX) / colWidth();
        const int row = (pt.y - kPadY) / rowHeight();
        if (row < 0 || row >= rowsPerCol || col < 0)
            return -1;

        const int idx = col * rowsPerCol + row;
        return (idx >= 0 && idx < static_cast<int>(files_.size())) ? idx : -1;
    }

    void selectIndex(int idx)
    {
        selectedIndex_ = idx;
        repaint();
        if (idx >= 0 && idx < static_cast<int>(files_.size()) && onFileSelected)
        {
            const juce::File chosen = files_[static_cast<std::size_t>(idx)];
            onFileSelected(chosen);
        }
    }

    void scrollSelectionIntoView()
    {
        if (selectedIndex_ < 0)
            return;
        auto* vp = findParentComponentOfClass<juce::Viewport>();
        if (vp == nullptr)
            return;

        const int rowsPerCol = rowsPerColumn();
        const int col = selectedIndex_ / rowsPerCol;
        const int xL = kPadX + col * colWidth();
        const int xR = xL + colWidth();
        const int curX = vp->getViewPositionX();
        const int visW = vp->getViewWidth();

        if (xL < curX)
            vp->setViewPosition(xL, vp->getViewPositionY());
        else if (xR > curX + visW)
            vp->setViewPosition(std::max(0, xR - visW), vp->getViewPositionY());
    }

    static void drawFolderIcon(juce::Graphics& g, int x, int cy, bool selected)
    {
        const float fx = static_cast<float>(x);
        const float fy = static_cast<float>(cy - 5);

        // Folder tab
        g.setColour(selected ? Palette::accent : juce::Colour(0xffd97706));
        g.fillRoundedRectangle(fx, fy - 1.0f, 6.0f, 3.0f, 1.0f);

        // Folder body
        g.setColour(selected ? Palette::accent.brighter(0.25f) : juce::Colour(0xfff59e0b));
        g.fillRoundedRectangle(fx, fy + 1.0f, 13.0f, 9.0f, 1.5f);
        g.setColour(juce::Colours::black.withAlpha(0.3f));
        g.drawRoundedRectangle(fx, fy + 1.0f, 13.0f, 9.0f, 1.5f, 0.8f);
    }

    static void drawAudioFileIcon(juce::Graphics& g, int x, int cy, bool selected)
    {
        // Mini document + speaker cone icon (reminiscent of ACID Explorer)
        const float fx = static_cast<float>(x);
        const float fy = static_cast<float>(cy - 6);

        // Document page outline
        g.setColour(selected ? Palette::tone(0xffcbd5e1) : Palette::tone(0xff64748b));
        g.drawRect(fx + 3.0f, fy, 10.0f, 12.0f, 1.0f);

        // Speaker triangle on left overlapping page
        juce::Path speaker;
        speaker.startNewSubPath(fx, static_cast<float>(cy - 2));
        speaker.lineTo(fx + 3.0f, static_cast<float>(cy - 2));
        speaker.lineTo(fx + 6.5f, static_cast<float>(cy - 5));
        speaker.lineTo(fx + 6.5f, static_cast<float>(cy + 5));
        speaker.lineTo(fx + 3.0f, static_cast<float>(cy + 2));
        speaker.lineTo(fx, static_cast<float>(cy + 2));
        speaker.closeSubPath();

        g.setColour(selected ? Palette::accent : juce::Colour(0xffeab308));
        g.fillPath(speaker);

        // Tiny sound wave bars inside document
        g.setColour(selected ? Palette::onColour(Palette::accent).withAlpha(0.85f) : Palette::accent.withAlpha(0.75f));
        g.drawVerticalLine(x + 9, static_cast<float>(cy - 2), static_cast<float>(cy + 2));
        g.drawVerticalLine(x + 11, static_cast<float>(cy - 4), static_cast<float>(cy + 4));
    }

    std::vector<juce::File> files_;
    int folderCount_ = 0;
    int selectedIndex_ = -1;
    int hoveredIndex_ = -1;
    int viewW_ = 400;
    int viewH_ = 140;
    bool dragStarted_ = false;
};

// ============================================================================
// Lazy-loaded hierarchical Folder Tree items (left pane)
// ============================================================================
class SampleBrowserPanel::FolderTreeItem final : public juce::TreeViewItem
{
public:
    FolderTreeItem(SampleBrowserPanel& owner, juce::File dir, juce::String displayName = {}, bool isCd = false)
        : owner_(owner), dir_(std::move(dir)), displayName_(std::move(displayName)), isCd_(isCd)
    {
    }

    ~FolderTreeItem() override
    {
        alive_->store(false, std::memory_order_release);
    }

    const juce::File& directory() const noexcept { return dir_; }

    bool mightContainSubItems() override { return true; }

    juce::String getUniqueName() const override { return dir_.getFullPathName(); }

    int getItemHeight() const override { return std::max(22, Typography::scaledPx(24)); }

    void itemOpennessChanged(bool isNowOpen) override
    {
        if (isNowOpen && !childrenLoaded_ && !childrenLoading_)
            loadChildrenAsync();
    }

    void itemSelectionChanged(bool isNowSelected) override
    {
        if (isNowSelected && !owner_.suppressTreeSelection_)
            owner_.populateFilesForDirectory(dir_);
    }

    void itemDoubleClicked(const juce::MouseEvent&) override
    {
        setOpen(!isOpen());
    }

    void paintItem(juce::Graphics& g, int width, int height) override
    {
        const bool selected = isSelected();
        if (selected)
        {
            g.setColour(Palette::accent.withAlpha(0.28f));
            g.fillRoundedRectangle(1.0f, 1.0f, static_cast<float>(width - 2), static_cast<float>(height - 2), 3.0f);
            g.setColour(Palette::accent.withAlpha(0.8f));
            g.drawRoundedRectangle(1.0f, 1.0f, static_cast<float>(width - 2), static_cast<float>(height - 2), 3.0f, 1.0f);
        }

        // Folder or CD icon
        const float ix = 4.0f;
        const float cy = static_cast<float>(height) * 0.5f;
        if (isCd_)
        {
            g.setColour(selected ? Palette::onColour(Palette::accent) : juce::Colour(0xff93c5fd));
            g.drawEllipse(ix + 1.0f, cy - 5.5f, 11.0f, 11.0f, 1.3f);
            g.drawEllipse(ix + 4.8f, cy - 1.7f, 3.4f, 3.4f, 1.0f);
        }
        else
        {
            const juce::Colour folderCol = selected ? Palette::onColour(Palette::accent) : juce::Colour(0xffe5b84b);
            g.setColour(folderCol.withAlpha(0.9f));
            g.fillRoundedRectangle(ix, cy - 4.0f, 12.0f, 8.5f, 1.5f);
            g.fillRoundedRectangle(ix, cy - 5.8f, 5.5f, 3.0f, 1.0f);
        }

        const juce::String label = displayName_.isNotEmpty()
                                       ? displayName_
                                       : (dir_.getFileName().isNotEmpty() ? dir_.getFileName() : dir_.getFullPathName());
        g.setColour(selected ? Palette::onColour(Palette::accent) : Palette::text);
        g.setFont(Typography::body(selected));
        g.drawText(label, 21, 0, std::max(1, width - 25), height, juce::Justification::centredLeft, true);
    }

    void ensureChildrenLoaded()
    {
        if (!childrenLoaded_ && !childrenLoading_)
            loadChildrenSyncFast();
    }

private:
    static std::vector<juce::File> scanSubDirectories(const juce::File& dir)
    {
        std::vector<juce::File> subDirs;
        std::error_code ec;
        const std::filesystem::path rootPath(dir.getFullPathName().toStdString());
        for (const auto& entry :
             std::filesystem::directory_iterator(rootPath, std::filesystem::directory_options::skip_permission_denied, ec))
        {
            if (ec)
            {
                ec.clear();
                continue;
            }
            std::error_code entryEc;
            if (!entry.is_directory(entryEc) || entryEc)
                continue;
            const auto nameStr = entry.path().filename().string();
            if (nameStr.empty() || nameStr[0] == '.')
                continue;
            subDirs.emplace_back(juce::String::fromUTF8(entry.path().string().c_str()));
        }
        std::sort(subDirs.begin(), subDirs.end(),
                  [](const juce::File& a, const juce::File& b)
                  {
                      return a.getFileName().compareNatural(b.getFileName()) < 0;
                  });
        return subDirs;
    }

    void applySubDirectories(std::vector<juce::File> subDirs)
    {
        childrenLoading_ = false;
        childrenLoaded_ = true;
        clearSubItems();
        for (auto& d : subDirs)
            addSubItem(new FolderTreeItem(owner_, std::move(d)));
    }

    void loadChildrenSyncFast()
    {
        applySubDirectories(scanSubDirectories(dir_));
    }

    void loadChildrenAsync()
    {
        childrenLoading_ = true;
        const juce::File targetDir = dir_;
        const std::uint64_t treeGen = owner_.treeGeneration_.load(std::memory_order_acquire);
        auto alive = alive_;
        juce::Component::SafePointer<SampleBrowserPanel> safeOwner(&owner_);

        std::thread([this, targetDir, treeGen, alive, safeOwner]() mutable
        {
            auto subDirs = scanSubDirectories(targetDir);
            juce::MessageManager::callAsync([this, treeGen, alive, safeOwner, subDirs = std::move(subDirs)]() mutable
            {
                if (safeOwner == nullptr || !alive->load(std::memory_order_acquire))
                    return;
                if (treeGen != safeOwner->treeGeneration_.load(std::memory_order_acquire))
                    return;
                applySubDirectories(std::move(subDirs));
            });
        }).detach();
    }

    SampleBrowserPanel& owner_;
    juce::File dir_;
    juce::String displayName_;
    bool isCd_ = false;
    bool childrenLoaded_ = false;
    bool childrenLoading_ = false;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
};

class SampleBrowserPanel::FolderTreeRootItem final : public juce::TreeViewItem
{
public:
    bool mightContainSubItems() override { return true; }
};

// ============================================================================
// SampleBrowserPanel
// ============================================================================
SampleBrowserPanel::SampleBrowserPanel(Song& song, AudioEngine& engine, StretchCache& stretchCache,
                                       SampleImportedCallback onImported)
    : song_(song), engine_(engine), stretchCache_(stretchCache), onImported_(std::move(onImported))
{
    auto root = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                    .getChildFile("TramiLoop")
                    .getChildFile("Samples");
    root.createDirectory();
    if (!root.isDirectory())
        root = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    const juce::File demoRoot("/tmp/TramiLoop Samples");
    if (demoRoot.isDirectory())
        root = demoRoot;
    currentDirectory_ = root;

    // Left pane: real hierarchical lazy-loaded folder tree
    folderTree_ = std::make_unique<juce::TreeView>();
    folderTree_->setRootItemVisible(false);
    folderTree_->setIndentSize(14);
    folderTree_->setDefaultOpenness(false);
    folderTree_->setColour(juce::TreeView::backgroundColourId, Palette::background);
    folderTree_->setColour(juce::TreeView::linesColourId, Palette::gridLine);
    folderTree_->setColour(juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack);
    rebuildFolderTreeRoots();
    addAndMakeVisible(folderTree_.get());

    // Splitter between folder tree and file list
    paneSplitter_ = std::make_unique<FolderTreeSplitter>();
    auto startW = std::make_shared<int>(treeWidth_);
    paneSplitter_->onDragStart = [this, startW]() { *startW = treeWidth_; };
    paneSplitter_->onDragDelta = [this, startW](int dx)
    {
        const int maxW = std::max(140, getWidth() - 240);
        treeWidth_ = std::clamp(*startW + dx, 130, maxW);
        resized();
    };
    addAndMakeVisible(paneSplitter_.get());

    // Right pane: Multi-column audio file list
    fileListView_ = std::make_unique<AudioFileListView>();
    fileListView_->onFileSelected = [this](const juce::File& file) { onAudioFileSelected(file); };
    fileListView_->onFileDoubleClicked = [this](const juce::File& file) { onAudioFileDoubleClicked(file); };
    fileListView_->onFileContextMenu = [this](const juce::File& file, juce::Point<int> screenPos)
    {
        if (file.isDirectory() || !file.existsAsFile() ||
            !importer_.isSupportedFormat(file.getFullPathName().toStdString()))
            return;

        juce::PopupMenu m;
        m.addItem(1, "Open in Wave Editor (Slice)");
        m.addSeparator();
        m.addItem(2, "Add as Loop Track");
        m.addItem(3, "Add as One-Shot Track");

        m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({screenPos.x, screenPos.y, 1, 1}),
                        [this, file](int res)
                        {
                            if (res == 1 && onOpenInWaveEditor_)
                            {
                                const auto pathStr = file.getFullPathName().toStdString();
                                auto preloaded = (selectedAudioPath_ == pathStr) ? selectedAudio_ : nullptr;
                                onOpenInWaveEditor_(file, std::move(preloaded));
                            }
                            else if (res == 2)
                            {
                                if (onAddToNewTrack_)
                                    onAddToNewTrack_(file.getFullPathName(), SampleKind::Loop);
                                else
                                    importCurrentSelection(SampleKind::Loop, 1);
                            }
                            else if (res == 3)
                            {
                                if (onAddToNewTrack_)
                                    onAddToNewTrack_(file.getFullPathName(), SampleKind::OneShot);
                                else
                                    importCurrentSelection(SampleKind::OneShot, 1);
                            }
                        });
    };
    fileListView_->onFileDragStart = [this](const juce::File& file) { startSampleDrag(file); };
    fileListView_->onGoUpRequested = [this]()
    {
        if (currentDirectory_.exists())
        {
            const auto parent = currentDirectory_.getParentDirectory();
            if (parent.isDirectory() && parent != currentDirectory_)
                selectDirectory(parent);
        }
    };

    fileListViewport_ = std::make_unique<juce::Viewport>();
    fileListViewport_->setViewedComponent(fileListView_.get(), false);
    fileListViewport_->setScrollBarsShown(false, true, false, true);
    addAndMakeVisible(fileListViewport_.get());

    // Top bar controls
    refreshDrives();
    driveSelector_.setTooltip("Choose Drive or Folder (e.g. CD/DVD, USB, External Drives)");
    driveSelector_.onChange = [this]()
    {
        const int selectedId = driveSelector_.getSelectedId();
        if (selectedId == 9999)
        {
            folderChooser_ = std::make_unique<juce::FileChooser>(
                "Choose Directory or External Drive",
                currentDirectory_.exists() ? currentDirectory_ : juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                "*", true);

            auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
            folderChooser_->launchAsync(flags, [this](const juce::FileChooser& fc)
            {
                const auto chosen = fc.getResult();
                if (chosen.exists())
                    selectDirectory(chosen);
            });
            return;
        }

        if (selectedId > 0 && selectedId <= static_cast<int>(driveList_.size()))
        {
            const auto& dir = driveList_[static_cast<std::size_t>(selectedId - 1)];
            selectDirectory(dir);
        }
    };
    addAndMakeVisible(driveSelector_);

    upFolderButton_.setTooltip("Up one directory level");
    upFolderButton_.onClick = [this]()
    {
        const auto current = currentDirectory_.exists()
                                 ? currentDirectory_
                                 : juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        const auto parent = current.getParentDirectory();
        if (parent != current && parent.exists())
            selectDirectory(parent);
    };
    addAndMakeVisible(upFolderButton_);

    browseFolderButton_.setTooltip("Browse custom directory or drive...");
    browseFolderButton_.onClick = [this]()
    {
        folderChooser_ = std::make_unique<juce::FileChooser>(
            "Choose Directory or External Drive",
            currentDirectory_.exists() ? currentDirectory_ : juce::File::getSpecialLocation(juce::File::userHomeDirectory),
            "*", true);

        auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories;
        folderChooser_->launchAsync(flags, [this](const juce::FileChooser& fc)
        {
            const auto chosen = fc.getResult();
            if (chosen.exists())
                selectDirectory(chosen);
        });
    };
    addAndMakeVisible(browseFolderButton_);

    pinFolderButton_.setTooltip("Pin / unpin current folder as a Favorite in the folder tree");
    pinFolderButton_.onClick = [this]() { togglePinCurrentFolder(); };
    addAndMakeVisible(pinFolderButton_);

    pathLabel_.setFont(Typography::regular(11.0f));
    pathLabel_.setColour(juce::Label::textColourId, Palette::textDim);
    pathLabel_.setText(root.getFullPathName(), juce::dontSendNotification);
    addAndMakeVisible(pathLabel_);

    // Bottom audition strip controls
    fileNameLabel_.setFont(Typography::bold(12.0f));
    fileNameLabel_.setColour(juce::Label::textColourId, Palette::text);
    fileNameLabel_.setText("No file selected", juce::dontSendNotification);
    addAndMakeVisible(fileNameLabel_);

    fileDetailsLabel_.setFont(Typography::small(false));
    fileDetailsLabel_.setColour(juce::Label::textColourId, Palette::textDim);
    fileDetailsLabel_.setText("Drag audio files onto any track above", juce::dontSendNotification);
    addAndMakeVisible(fileDetailsLabel_);

    autoPreviewToggle_.setColour(juce::ToggleButton::textColourId, Palette::textDim);
    autoPreviewToggle_.setTooltip("Automatically play samples on selection");
    addAndMakeVisible(autoPreviewToggle_);

    syncPreviewToggle_.setColour(juce::ToggleButton::textColourId, Palette::accent);
    syncPreviewToggle_.setToggleState(true, juce::dontSendNotification);
    syncPreviewToggle_.setTooltip("In-Sync Auditioning: Time-stretch loops to project BPM, conform to project Key, and beat-sync preview when playing");
    addAndMakeVisible(syncPreviewToggle_);

    previewVolLabel_.setFont(Typography::small(true));
    previewVolLabel_.setColour(juce::Label::textColourId, Palette::textDim);
    previewVolLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(previewVolLabel_);

    previewVolumeSlider_.setRange(0.0, 1.5, 0.01);
    previewVolumeSlider_.setValue(engine_.sequencer().previewGain(), juce::dontSendNotification);
    previewVolumeSlider_.setDoubleClickReturnValue(true, 0.85);
    previewVolumeSlider_.setTooltip("Preview / Audition Volume (double-click to reset)");
    previewVolumeSlider_.onValueChange = [this]()
    {
        engine_.sequencer().setPreviewGain(static_cast<float>(previewVolumeSlider_.getValue()));
    };
    addAndMakeVisible(previewVolumeSlider_);

    previewButton_.setTooltip("Preview selected sample (Space)");
    previewButton_.onClick = [this]() { previewCurrentSelection(); };
    addAndMakeVisible(previewButton_);

    chopButton_.setTooltip("Open selected file in Wave Editor to zoom, preview a section, create a track, or drag a slice onto the timeline");
    chopButton_.setEnabled(false);
    chopButton_.onClick = [this]()
    {
        if (selectedFile_.existsAsFile() && onOpenInWaveEditor_)
        {
            const auto pathStr = selectedFile_.getFullPathName().toStdString();
            auto preloaded = (selectedAudioPath_ == pathStr) ? selectedAudio_ : nullptr;
            onOpenInWaveEditor_(selectedFile_, std::move(preloaded));
        }
    };
    addAndMakeVisible(chopButton_);

    addLoopButton_.setTooltip("Add as Loop to New Track");
    addLoopButton_.onClick = [this]()
    {
        if (selectedFile_.existsAsFile() && importer_.isSupportedFormat(selectedFile_.getFullPathName().toStdString()))
        {
            if (onAddToNewTrack_)
                onAddToNewTrack_(selectedFile_.getFullPathName(), SampleKind::Loop);
            else
                importCurrentSelection(SampleKind::Loop);
        }
    };
    addAndMakeVisible(addLoopButton_);

    addOneShotButton_.setTooltip("Add as One-Shot to New Track");
    addOneShotButton_.onClick = [this]()
    {
        if (selectedFile_.existsAsFile() && importer_.isSupportedFormat(selectedFile_.getFullPathName().toStdString()))
        {
            if (onAddToNewTrack_)
                onAddToNewTrack_(selectedFile_.getFullPathName(), SampleKind::OneShot);
            else
                importCurrentSelection(SampleKind::OneShot);
        }
    };
    addAndMakeVisible(addOneShotButton_);

    // Quick-filter search box for the current folder
    searchBox_.setTextToShowWhenEmpty("Filter files...", Palette::textDim.withAlpha(0.55f));
    searchBox_.setFont(Typography::small(false));
    searchBox_.setColour(juce::TextEditor::backgroundColourId, Palette::tone(0xff14161a));
    searchBox_.setColour(juce::TextEditor::outlineColourId, Palette::gridLine);
    searchBox_.setColour(juce::TextEditor::focusedOutlineColourId, Palette::accent);
    searchBox_.setColour(juce::TextEditor::textColourId, Palette::text);
    searchBox_.setTooltip("Filter files & folders in the current directory (Esc to clear)");
    searchBox_.onTextChange = [this]() { applyFileFilter(); };
    searchBox_.onEscapeKey = [this]() { searchBox_.clear(); };
    addAndMakeVisible(searchBox_);

    previewWorkerThread_ = std::thread([this]() { previewWorkerLoop(); });
    populateFilesForDirectory(root);
    startTimerHz(20);
}

SampleBrowserPanel::~SampleBrowserPanel()
{
    stopTimer();
    treeGeneration_.fetch_add(1, std::memory_order_acq_rel);
    dirScanGeneration_.fetch_add(1, std::memory_order_acq_rel);
    previewGeneration_.fetch_add(1, std::memory_order_acq_rel);
    {
        std::lock_guard<std::mutex> lk(previewMutex_);
        stopPreviewWorker_ = true;
        pendingPreviewJob_.reset();
    }
    previewCv_.notify_all();
    if (previewWorkerThread_.joinable())
        previewWorkerThread_.join();
    if (folderTree_ != nullptr)
        folderTree_->setRootItem(nullptr);
    folderTreeRoot_.reset();
}

void SampleBrowserPanel::previewWorkerLoop()
{
    SampleImporter workerImporter;
    for (;;)
    {
        PreviewLoadJob job;
        {
            std::unique_lock<std::mutex> lk(previewMutex_);
            previewCv_.wait(lk, [this]() { return stopPreviewWorker_ || pendingPreviewJob_.has_value(); });
            if (stopPreviewWorker_)
                return;
            job = std::move(*pendingPreviewJob_);
            pendingPreviewJob_.reset();
        }

        if (job.generation != previewGeneration_.load(std::memory_order_acquire))
            continue;

        const auto filePath = job.file.getFullPathName().toStdString();
        auto acidMeta = AcidChunkReader::readFromFile(filePath);
        std::shared_ptr<const AudioData> audioPtr;
        try
        {
            if (auto audioOpt = workerImporter.loadAudioData(filePath, job.sampleRate))
                audioPtr = std::make_shared<const AudioData>(std::move(*audioOpt));
        }
        catch (...)
        {
            audioPtr.reset();
        }

        if (job.generation != previewGeneration_.load(std::memory_order_acquire))
            continue;

        juce::Component::SafePointer<SampleBrowserPanel> safeThis(this);
        juce::MessageManager::callAsync(
            [safeThis, gen = job.generation, file = job.file, audioPtr = std::move(audioPtr),
             acidMeta = std::move(acidMeta), autoPlay = job.autoPlay]() mutable
            {
                if (safeThis != nullptr)
                    safeThis->applyLoadedPreview(gen, file, std::move(audioPtr), std::move(acidMeta), autoPlay);
            });
    }
}

void SampleBrowserPanel::applyLoadedPreview(std::uint64_t gen, const juce::File& file,
                                            std::shared_ptr<const AudioData> audio,
                                            std::optional<AcidMetadata> acidMeta,
                                            bool autoPlay)
{
    if (gen != previewGeneration_.load(std::memory_order_acquire))
        return;

    previewLoading_ = false;
    selectedAcidMeta_ = std::move(acidMeta);

    if (audio != nullptr && audio->numFrames() > 0)
    {
        selectedAudio_ = std::move(audio);
        selectedAudioPath_ = file.getFullPathName().toStdString();
        previewDuration_ = static_cast<double>(selectedAudio_->numFrames()) / engine_.sampleRate();
        juce::String acidInfo;
        if (selectedAcidMeta_.has_value() && selectedAcidMeta_->isAcidized)
        {
            if (selectedAcidMeta_->isOneShot || selectedAcidMeta_->isDiskBased)
            {
                acidInfo = " | One-Shot";
            }
            else
            {
                const double trueBpm = (selectedAcidMeta_->numBeats > 0 && previewDuration_ > 0.0)
                    ? ((static_cast<double>(selectedAcidMeta_->numBeats) * 60.0) / previewDuration_)
                    : selectedAcidMeta_->tempo;
                acidInfo = " | Loop (" + juce::String(selectedAcidMeta_->numBeats) + "b, " +
                           juce::String(trueBpm, 1) + " BPM";
                if (selectedAcidMeta_->rootNote >= 0)
                    acidInfo += juce::String(", ") + Sample::pitchClassName(selectedAcidMeta_->rootNote);
                acidInfo += ")";
            }
        }
        fileDetailsLabel_.setText(
            juce::String(previewDuration_, 2) + "s | " +
            juce::String(static_cast<int>(engine_.sampleRate())) + " Hz | " +
            (selectedAudio_->numChannels() == 2 ? "Stereo" : "Mono") +
            acidInfo,
            juce::dontSendNotification);

        if (autoPlay)
            previewCurrentSelection(0.0, true);
    }
    else
    {
        selectedAudio_.reset();
        selectedAudioPath_.clear();
        previewDuration_ = 0.0;
        fileDetailsLabel_.setText("Could not load audio details", juce::dontSendNotification);
    }
    repaint();
}

void SampleBrowserPanel::rebuildFolderTreeRoots()
{
    if (folderTree_ == nullptr)
        return;

    treeGeneration_.fetch_add(1, std::memory_order_acq_rel);
    folderTree_->setRootItem(nullptr);
    folderTreeRoot_ = std::make_unique<FolderTreeRootItem>();

    // Active project root folder (when a project is open or saved)
    if (projectDirectory_.isDirectory())
    {
        const juce::String projName = projectDirectory_.getFileName().isNotEmpty()
                                          ? projectDirectory_.getFileName()
                                          : projectDirectory_.getFullPathName();
        folderTreeRoot_->addSubItem(new FolderTreeItem(*this, projectDirectory_, "Project (" + projName + ")"));
    }

    // User-pinned Favorite folders
    for (const auto& favPath : favoriteFolders_)
    {
        const juce::File favDir(favPath);
        if (favDir.isDirectory())
        {
            const juce::String favName = favDir.getFileName().isNotEmpty() ? favDir.getFileName() : favDir.getFullPathName();
            folderTreeRoot_->addSubItem(new FolderTreeItem(*this, favDir, "* " + favName));
        }
    }

    // Optional demo samples root
    const juce::File demoRoot("/tmp/TramiLoop Samples");
    if (demoRoot.isDirectory())
        folderTreeRoot_->addSubItem(new FolderTreeItem(*this, demoRoot, "TramiLoop Samples"));

    // User Home folder (lazy-loaded: never reads Desktop/Documents/Downloads until expanded)
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    if (home.isDirectory())
        folderTreeRoot_->addSubItem(new FolderTreeItem(*this, home, "Home (" + home.getFileName() + ")"));

    // Mounted drives & volumes (includes Audio CDs on both macOS /Volumes and Windows CD drives)
    juce::Array<juce::File> roots;
    juce::File::findFileSystemRoots(roots);
#if JUCE_MAC
    const juce::File volumesDir("/Volumes");
    if (volumesDir.isDirectory())
    {
        for (const auto& entry : juce::RangedDirectoryIterator(volumesDir, false, "*", juce::File::findDirectories))
        {
            const auto vol = entry.getFile();
            if (!vol.isHidden() && !vol.getFileName().startsWithChar('.') &&
                vol.getLinkedTarget().getFullPathName() != "/")
            {
                const bool isCd = vol.isOnCDRomDrive();
                const juce::String label = vol.getFileName() + (isCd ? " (Audio CD)" : "");
                folderTreeRoot_->addSubItem(new FolderTreeItem(*this, vol, label, isCd));
            }
        }
    }
    for (const auto& root : roots)
    {
        if (root.getFullPathName() == "/")
            folderTreeRoot_->addSubItem(new FolderTreeItem(*this, root, "Macintosh HD (/)"));
        else
            folderTreeRoot_->addSubItem(new FolderTreeItem(*this, root, root.getFullPathName(), root.isOnCDRomDrive()));
    }
#else
    for (const auto& root : roots)
    {
        juce::String label = root.getFullPathName();
        const juce::String vol = root.getVolumeLabel();
        if (vol.isNotEmpty())
            label += " [" + vol + "]";
        const bool isCd = root.isOnCDRomDrive();
        if (isCd)
            label += " (CD/DVD)";
        folderTreeRoot_->addSubItem(new FolderTreeItem(*this, root, label, isCd));
    }
#endif

    folderTree_->setRootItem(folderTreeRoot_.get());
}

void SampleBrowserPanel::revealDirectoryInTree(const juce::File& targetDir)
{
    if (folderTree_ == nullptr || folderTreeRoot_ == nullptr || !targetDir.isDirectory())
        return;

    const juce::String targetPath = targetDir.getFullPathName();

    // Detect macOS CloudStorage / hidden ~/Library paths (e.g. Google Drive, OneDrive, iCloud)
    // so we never synchronously walk Home -> Library (which is hidden and triggers slow FileProvider IPC)
    const bool isCloudOrHiddenPath =
        targetPath.contains("/Library/CloudStorage/") ||
        targetPath.contains("/Library/Mobile Documents/") ||
        targetPath.contains("/.");

    // Pick the deepest matching top-level root (e.g. a previously added Cloud root, Home over /, or /Volumes/MyCD over /)
    FolderTreeItem* bestRoot = nullptr;
    int bestLen = -1;
    for (int i = 0; i < folderTreeRoot_->getNumSubItems(); ++i)
    {
        auto* item = dynamic_cast<FolderTreeItem*>(folderTreeRoot_->getSubItem(i));
        if (item == nullptr)
            continue;
        const auto& rootDir = item->directory();
        if (rootDir == targetDir || targetDir.isAChildOf(rootDir))
        {
            const int len = rootDir.getFullPathName().length();
            if (len > bestLen)
            {
                bestLen = len;
                bestRoot = item;
            }
        }
    }

    // If the target is inside CloudStorage/hidden Library and only matched a broad ancestor (like Home or /),
    // add targetDir directly as a top-level root item so it never resets to Home or blocks the UI thread!
    const auto homeDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    if (bestRoot == nullptr ||
        (isCloudOrHiddenPath &&
         (bestRoot->directory() == homeDir || bestRoot->directory().getFullPathName() == "/")))
    {
        bestRoot = new FolderTreeItem(*this, targetDir);
        folderTreeRoot_->addSubItem(bestRoot);
        const bool prevSuppress = suppressTreeSelection_;
        suppressTreeSelection_ = true;
        bestRoot->setOpen(true); // loads children asynchronously
        bestRoot->setSelected(true, true, juce::dontSendNotification);
        folderTree_->scrollToKeepItemVisible(bestRoot);
        suppressTreeSelection_ = prevSuppress;
        return;
    }

    // Build path chain from bestRoot down to targetDir
    std::vector<juce::File> chain;
    for (juce::File cur = targetDir; cur != bestRoot->directory();)
    {
        chain.push_back(cur);
        const juce::File parent = cur.getParentDirectory();
        if (parent == cur)
            break;
        cur = parent;
    }
    std::reverse(chain.begin(), chain.end());

    const bool prevSuppress = suppressTreeSelection_;
    suppressTreeSelection_ = true;

    FolderTreeItem* currentNode = bestRoot;
    for (const auto& stepDir : chain)
    {
        currentNode->setOpen(true);
        currentNode->ensureChildrenLoaded();

        FolderTreeItem* matchedChild = nullptr;
        for (int i = 0; i < currentNode->getNumSubItems(); ++i)
        {
            auto* child = dynamic_cast<FolderTreeItem*>(currentNode->getSubItem(i));
            if (child != nullptr && child->directory() == stepDir)
            {
                matchedChild = child;
                break;
            }
        }
        if (matchedChild == nullptr)
        {
            // Target sits under a hidden or non-enumerable parent: pin it directly as a root instead of resetting to Home
            auto* customRoot = new FolderTreeItem(*this, targetDir);
            folderTreeRoot_->addSubItem(customRoot);
            customRoot->setOpen(true);
            currentNode = customRoot;
            break;
        }
        currentNode = matchedChild;
    }

    currentNode->setSelected(true, true, juce::dontSendNotification);
    folderTree_->scrollToKeepItemVisible(currentNode);

    suppressTreeSelection_ = prevSuppress;
}

void SampleBrowserPanel::populateFilesForDirectory(juce::File dir)
{
    if (!dir.isDirectory())
        return;

    currentDirectory_ = dir;
    pathLabel_.setText(dir.getFullPathName(), juce::dontSendNotification);
    updatePinButtonState();

    selectedFile_ = juce::File{};
    selectedAudio_.reset();
    selectedAcidMeta_.reset();
    previewDuration_ = 0.0;
    previewProgress_ = 0.0;
    fileListView_->setFiles({});
    fileListViewport_->setViewPosition(0, 0);
    fileNameLabel_.setText(dir.getFileName().isNotEmpty() ? dir.getFileName() : dir.getFullPathName(),
                           juce::dontSendNotification);
    fileDetailsLabel_.setText("Scanning folder...", juce::dontSendNotification);
    repaint();

    // Scan directory asynchronously off the UI thread so slow cloud drives (Google Drive / iCloud / OneDrive)
    // and optical CD-ROM drives never freeze the UI or cause a spinning beachball.
    const std::uint64_t gen = dirScanGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1;
    juce::Component::SafePointer<SampleBrowserPanel> safeThis(this);

    std::thread([safeThis, gen, dir]() mutable
    {
        std::vector<juce::File> subDirs;
        std::vector<juce::File> audioFiles;
        std::error_code ec;
        const std::filesystem::path dirPath(dir.getFullPathName().toStdString());
        for (const auto& entry :
             std::filesystem::directory_iterator(dirPath, std::filesystem::directory_options::skip_permission_denied, ec))
        {
            if (ec)
            {
                ec.clear();
                continue;
            }
            const auto nameStr = entry.path().filename().string();
            if (nameStr.empty() || nameStr[0] == '.')
                continue;
            std::error_code entryEc;
            if (entry.is_directory(entryEc))
            {
                if (!entryEc)
                    subDirs.emplace_back(juce::String::fromUTF8(entry.path().string().c_str()));
                continue;
            }
            if (!entryEc && SampleImporter::isSupportedExtension(entry.path()))
                audioFiles.emplace_back(juce::String::fromUTF8(entry.path().string().c_str()));
        }

        auto naturalSort = [](const juce::File& a, const juce::File& b)
        {
            return a.getFileName().compareNatural(b.getFileName()) < 0;
        };
        std::sort(subDirs.begin(), subDirs.end(), naturalSort);
        std::sort(audioFiles.begin(), audioFiles.end(), naturalSort);

        const int folderCount = static_cast<int>(subDirs.size());
        const int audioCount = static_cast<int>(audioFiles.size());
        std::vector<juce::File> combined;
        combined.reserve(subDirs.size() + audioFiles.size());
        for (auto& d : subDirs)
            combined.push_back(std::move(d));
        for (auto& f : audioFiles)
            combined.push_back(std::move(f));

        juce::MessageManager::callAsync([safeThis, gen, dir, combined = std::move(combined), folderCount, audioCount]() mutable
        {
            if (safeThis == nullptr || gen != safeThis->dirScanGeneration_.load(std::memory_order_acquire))
                return;

            safeThis->allDirectoryFiles_ = std::move(combined);
            safeThis->allDirectoryFolderCount_ = folderCount;
            safeThis->applyFileFilter();
            juce::String summary;
            if (folderCount > 0 && audioCount > 0)
                summary = juce::String(folderCount) + " folder" + (folderCount == 1 ? "" : "s") + ", " +
                          juce::String(audioCount) + " audio file" + (audioCount == 1 ? "" : "s");
            else if (audioCount > 0)
                summary = juce::String(audioCount) + " audio file" + (audioCount == 1 ? "" : "s") +
                          " - click to preview or drag onto a track";
            else if (folderCount > 0)
                summary = juce::String(folderCount) + " folder" + (folderCount == 1 ? "" : "s") +
                          " - double-click to open";
            else
                summary = "No subfolders or supported audio files in this folder";
            safeThis->fileDetailsLabel_.setText(summary, juce::dontSendNotification);
            safeThis->repaint();
        });
    }).detach();
}

void SampleBrowserPanel::onAudioFileSelected(juce::File file)
{
    selectedFile_ = file;
    if (file.isDirectory())
    {
        selectedAudio_.reset();
        selectedAcidMeta_.reset();
        previewDuration_ = 0.0;
        previewProgress_ = 0.0;
        pathLabel_.setText(file.getFullPathName(), juce::dontSendNotification);
        fileNameLabel_.setText(file.getFileName(), juce::dontSendNotification);
        fileDetailsLabel_.setText("Folder - double-click or press Enter to open", juce::dontSendNotification);
        repaint();
        return;
    }
    if (file.existsAsFile() && importer_.isSupportedFormat(file.getFullPathName().toStdString()))
    {
        const auto filePath = file.getFullPathName().toStdString();
        pathLabel_.setText(file.getFullPathName(), juce::dontSendNotification);
        fileNameLabel_.setText(file.getFileName(), juce::dontSendNotification);
        chopButton_.setEnabled(true);

        if (selectedAudio_ != nullptr && selectedAudioPath_ == filePath)
        {
            previewLoading_ = false;
            if (autoPreviewToggle_.getToggleState())
                previewCurrentSelection(0.0, true);
        }
        else
        {
            // Non-blocking background decode so huge files / long CD tracks never freeze the UI
            selectedAudio_.reset();
            selectedAudioPath_.clear();
            selectedAcidMeta_.reset();
            previewDuration_ = 0.0;
            previewLoading_ = true;
            fileDetailsLabel_.setText("Loading preview...", juce::dontSendNotification);

            const std::uint64_t gen = previewGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1;
            {
                std::lock_guard<std::mutex> lk(previewMutex_);
                pendingPreviewJob_ = PreviewLoadJob{gen, file, engine_.sampleRate(), autoPreviewToggle_.getToggleState()};
            }
            previewCv_.notify_one();
        }
    }
    else
    {
        chopButton_.setEnabled(false);
    }

    if (engine_.sequencer().isPreviewActive())
    {
        previewButton_.setIcon(IconButton::Icon::Stop);
        previewButton_.setLabel("Stop");
        previewButton_.setToggleState(true, juce::dontSendNotification);
    }
    else
    {
        previewButton_.setIcon(IconButton::Icon::Play);
        previewButton_.setLabel("Preview");
        previewButton_.setToggleState(false, juce::dontSendNotification);
    }

    previewProgress_ = 0.0;
    repaint();
}

void SampleBrowserPanel::onAudioFileDoubleClicked(juce::File file)
{
    if (file.isDirectory())
    {
        selectDirectory(file);
        return;
    }
    if (file.existsAsFile())
    {
        selectedFile_ = file;
        const bool isSamePlaying = engine_.sequencer().isPreviewActive() &&
                                   currentPreviewPath_ == file.getFullPathName().toStdString();
        previewCurrentSelection(0.0, !isSamePlaying);
    }
}

void SampleBrowserPanel::startSampleDrag(const juce::File& file)
{
    auto* ddc = juce::DragAndDropContainer::findParentDragContainerFor(this);
    if (ddc == nullptr || ddc->isDragAndDropActive())
        return;

    constexpr int imgW = 160;
    constexpr int imgH = 26;
    juce::Image dragImg(juce::Image::ARGB, imgW, imgH, true);
    {
        juce::Graphics g(dragImg);
        g.setColour(Palette::tone(0xee161a22));
        g.fillRoundedRectangle(0.5f, 0.5f, imgW - 1.0f, imgH - 1.0f, 4.0f);
        g.setColour(Palette::accent);
        g.drawRoundedRectangle(0.5f, 0.5f, imgW - 1.0f, imgH - 1.0f, 4.0f, 1.5f);

        g.setFont(Typography::bold(12.0f));
        g.drawText(juce::CharPointer_UTF8("\xe2\x99\xab"), 6, 0, 16, imgH, juce::Justification::centred);

        g.setColour(Palette::text);
        g.setFont(Typography::small(false));
        g.drawText(file.getFileName(), 24, 0, imgW - 30, imgH, juce::Justification::centredLeft, true);
    }

    const juce::Point<int> offset(-15, -13);
    ddc->startDragging(file.getFullPathName(), this, juce::ScaledImage(dragImg, 1.0), true, &offset);
}

void SampleBrowserPanel::setProjectDirectory(const juce::File& projectDir)
{
    if (projectDirectory_ == projectDir)
        return;
    projectDirectory_ = projectDir;
    refreshDrives();
    rebuildFolderTreeRoots();
    if (currentDirectory_.isDirectory())
        revealDirectoryInTree(currentDirectory_);
}

void SampleBrowserPanel::refreshDrives()
{
    driveSelector_.clear(juce::dontSendNotification);
    driveList_.clear();

    int id = 1;
    if (projectDirectory_.isDirectory())
    {
        const juce::String projName = projectDirectory_.getFileName().isNotEmpty()
                                          ? projectDirectory_.getFileName()
                                          : projectDirectory_.getFullPathName();
        driveList_.push_back(projectDirectory_);
        driveSelector_.addItem("Project (" + projName + ")", id++);
    }
    else
    {
        driveSelector_.addItem("Project Folder (unsaved)", 9998);
        driveSelector_.setItemEnabled(9998, false);
    }
    driveSelector_.addSeparator();

    juce::Array<juce::File> roots;
    juce::File::findFileSystemRoots(roots);

    for (const auto& root : roots)
    {
        juce::String name = root.getFullPathName();
        juce::String vol = root.getVolumeLabel();
        juce::String label = name;
        if (vol.isNotEmpty())
            label += " [" + vol + "]";
        if (root.isOnCDRomDrive())
            label += " (CD/DVD)";
        else if (root.isOnRemovableDrive())
            label += " (Removable/USB)";
        else if (root.isOnHardDisk())
            label += " (Drive)";

        driveList_.push_back(root);
        driveSelector_.addItem(label, id++);
    }

    driveSelector_.addSeparator();

    auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    auto desktop = juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
    auto music = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);

    if (home.exists())
    {
        driveList_.push_back(home);
        driveSelector_.addItem("Home (" + home.getFileName() + ")", id++);
    }
    if (desktop.exists())
    {
        driveList_.push_back(desktop);
        driveSelector_.addItem("Desktop", id++);
    }
    if (music.exists())
    {
        driveList_.push_back(music);
        driveSelector_.addItem("Music", id++);
    }
    if (docs.exists())
    {
        driveList_.push_back(docs);
        driveSelector_.addItem("Documents", id++);
    }

    driveSelector_.addSeparator();
    driveSelector_.addItem("Browse Folder...", 9999);
}

void SampleBrowserPanel::selectDirectory(juce::File dir)
{
    if (dir.exists() && dir.isDirectory())
    {
        revealDirectoryInTree(dir);
        populateFilesForDirectory(dir);

        for (std::size_t i = 0; i < driveList_.size(); ++i)
        {
            if (driveList_[i] == dir)
            {
                driveSelector_.setSelectedId(static_cast<int>(i + 1), juce::dontSendNotification);
                return;
            }
        }
    }
}

void SampleBrowserPanel::previewCurrentSelection(double startNorm, bool forceStart)
{
    if (!forceStart && engine_.sequencer().isPreviewActive())
    {
        engine_.sequencer().stopPreview();
        currentPreviewPath_.clear();
        previewProgress_ = 0.0;
        previewButton_.setIcon(IconButton::Icon::Play);
        previewButton_.setLabel("Preview");
        previewButton_.setToggleState(false, juce::dontSendNotification);
        repaint();
        return;
    }

    const auto file = selectedFile_;
    if (!file.existsAsFile())
        return;

    const auto filePath = file.getFullPathName().toStdString();
    if (!importer_.isSupportedFormat(filePath))
        return;

    // If still decoding asynchronously on background worker, request auto-play on completion instead of blocking UI
    if (selectedAudio_ == nullptr || selectedAudio_->numFrames() == 0 || selectedAudioPath_ != filePath)
    {
        previewLoading_ = true;
        fileDetailsLabel_.setText("Loading preview...", juce::dontSendNotification);
        const std::uint64_t gen = previewGeneration_.fetch_add(1, std::memory_order_acq_rel) + 1;
        {
            std::lock_guard<std::mutex> lk(previewMutex_);
            pendingPreviewJob_ = PreviewLoadJob{gen, file, engine_.sampleRate(), true};
        }
        previewCv_.notify_one();
        repaint();
        return;
    }

    currentPreviewPath_ = filePath;
    const double rawDur = static_cast<double>(selectedAudio_->numFrames()) / engine_.sampleRate();
    std::shared_ptr<const AudioData> audioToPlay = selectedAudio_;
    int startDelaySamples = 0;
    bool loopPreview = false;

    const bool hasAcid = (selectedAcidMeta_.has_value() && selectedAcidMeta_->isAcidized);
    // Only sync-stretch short/medium loops (<= 30s) so huge files/songs preview instantaneously
    const bool isLoopCandidate = (rawDur <= 30.0) &&
        (hasAcid ? (!selectedAcidMeta_->isOneShot && !selectedAcidMeta_->isDiskBased)
                 : (rawDur >= 0.35 && rawDur <= 16.0));

    std::int64_t initialFrame = 0;
    bool syncedPhase = false;

    if (syncPreviewToggle_.getToggleState() && isLoopCandidate && rawDur > 0.05 && song_.bpm() > 20.0 && startNorm <= 0.001)
    {
        double loopBeats = 4.0;
        if (hasAcid && selectedAcidMeta_->numBeats > 0)
        {
            loopBeats = static_cast<double>(selectedAcidMeta_->numBeats);
        }
        else
        {
            const double secPerBeat = 60.0 / song_.bpm();
            const double estBeats = rawDur / secPerBeat;
            if (estBeats < 1.5) loopBeats = 1.0;
            else if (estBeats < 3.0) loopBeats = 2.0;
            else if (estBeats < 6.0) loopBeats = 4.0;
            else if (estBeats < 12.0) loopBeats = 8.0;
            else loopBeats = 16.0;
        }

        const double origBpm = (loopBeats * 60.0) / rawDur;
        const double ratio = (origBpm > 20.0 && origBpm < 300.0) ? (origBpm / song_.bpm()) : 1.0;
        const int semitones = hasAcid
            ? Sample::keyConformSemitones(selectedAcidMeta_->rootNote, song_.projectRootNote())
            : 0;
        const double pitchScale = std::pow(2.0, static_cast<double>(semitones) / 12.0);

        if (std::abs(ratio - 1.0) > 0.002 || semitones != 0)
        {
            AudioData stretched = TimeStretcher::stretch(*selectedAudio_, ratio, engine_.sampleRate(), pitchScale);
            audioToPlay = std::make_shared<const AudioData>(std::move(stretched));
        }

        if (audioToPlay->numFrames() > 0)
        {
            const std::int64_t pos = std::max<std::int64_t>(0, engine_.sequencer().position());
            initialFrame = pos % audioToPlay->numFrames();
            startDelaySamples = 0;
            syncedPhase = true;
        }

        if (engine_.sequencer().isPlaying())
            loopPreview = true;
    }

    if (!syncedPhase)
    {
        initialFrame = std::clamp<std::int64_t>(
            static_cast<std::int64_t>(std::llround(std::clamp(startNorm, 0.0, 0.999) * static_cast<double>(audioToPlay->numFrames()))),
            0, std::max<std::int64_t>(0, audioToPlay->numFrames() - 1));
    }

    previewDuration_ = static_cast<double>(audioToPlay->numFrames()) / engine_.sampleRate();
    previewProgress_ = (audioToPlay->numFrames() > 0)
        ? std::clamp(static_cast<double>(initialFrame) / static_cast<double>(audioToPlay->numFrames()), 0.0, 1.0)
        : 0.0;
    previewButton_.setIcon(IconButton::Icon::Stop);
    previewButton_.setLabel("Stop");
    previewButton_.setToggleState(true, juce::dontSendNotification);
    engine_.sequencer().triggerPreview(audioToPlay, startDelaySamples, loopPreview, initialFrame);
    repaint();
}

void SampleBrowserPanel::mouseDown(const juce::MouseEvent& e)
{
    if (!waveformRect_.isEmpty() && waveformRect_.contains(e.getPosition()) &&
        selectedAudio_ != nullptr && selectedAudio_->numFrames() > 0)
    {
        const double norm = std::clamp(
            static_cast<double>(e.getPosition().x - waveformRect_.getX()) /
                static_cast<double>(std::max(1, waveformRect_.getWidth())),
            0.0, 0.995);
        previewCurrentSelection(norm, true);
        return;
    }
    juce::Component::mouseDown(e);
}

void SampleBrowserPanel::timerCallback()
{
    const bool isPlaying = engine_.sequencer().isPreviewActive();
    if (!isPlaying)
    {
        if (!currentPreviewPath_.empty() || previewButton_.getLabel() != "Preview")
        {
            currentPreviewPath_.clear();
            previewProgress_ = 0.0;
            previewButton_.setIcon(IconButton::Icon::Play);
            previewButton_.setLabel("Preview");
            previewButton_.setToggleState(false, juce::dontSendNotification);
            repaint(previewStripRect_);
        }
    }
    else
    {
        if (previewButton_.getLabel() != "Stop")
        {
            previewButton_.setIcon(IconButton::Icon::Stop);
            previewButton_.setLabel("Stop");
            previewButton_.setToggleState(true, juce::dontSendNotification);
        }
        previewProgress_ = std::clamp(engine_.sequencer().previewProgress(), 0.0, 1.0);
        repaint(waveformRect_);
    }
}

void SampleBrowserPanel::importCurrentSelection(SampleKind kind, int loopBars)
{
    if (engine_.sequencer().isPreviewActive())
    {
        engine_.sequencer().stopPreview();
        currentPreviewPath_.clear();
        previewProgress_ = 0.0;
        previewButton_.setIcon(IconButton::Icon::Play);
        previewButton_.setLabel("Preview");
        previewButton_.setToggleState(false, juce::dontSendNotification);
        repaint();
    }

    const auto file = selectedFile_;
    if (!file.existsAsFile())
        return;

    const auto filePath = file.getFullPathName().toStdString();
    if (!importer_.isSupportedFormat(filePath))
        return;

    auto result = importer_.importFile(filePath, engine_.sampleRate(), kind, loopBars);
    if (!result.has_value())
        return;

    const auto sampleId = song_.addSample(std::move(result->sample));
    stretchCache_.setRawAudio(sampleId, std::make_shared<const AudioData>(std::move(result->audio)));

    if (onImported_)
        onImported_(sampleId);
}

void SampleBrowserPanel::paint(juce::Graphics& g)
{
    g.fillAll(Palette::surface);

    // Top navigation bar background
    g.setColour(Palette::panelBackground);
    g.fillRect(0, 0, getWidth(), 28);
    g.setColour(Palette::gridLine);
    g.drawHorizontalLine(27, 0.0f, static_cast<float>(getWidth()));

    // Bottom audition strip background
    if (!previewStripRect_.isEmpty())
    {
        g.setColour(Palette::panelHeader);
        g.fillRect(previewStripRect_);
        g.setColour(Palette::gridLine);
        g.drawHorizontalLine(previewStripRect_.getY(), 0.0f, static_cast<float>(getWidth()));
    }

    // Inline compact waveform preview
    if (!waveformRect_.isEmpty())
    {
        g.setColour(Palette::background);
        g.fillRoundedRectangle(waveformRect_.toFloat(), 3.0f);
        g.setColour(Palette::gridLine.withAlpha(0.8f));
        g.drawRoundedRectangle(waveformRect_.toFloat(), 3.0f, 1.0f);

        if (selectedAudio_ != nullptr && selectedAudio_->numFrames() > 0)
        {
            const float cy = static_cast<float>(waveformRect_.getCentreY());
            const float maxAmp = static_cast<float>(waveformRect_.getHeight() - 6) * 0.5f;
            const int w = std::max(1, waveformRect_.getWidth() - 4);
            const int bx = waveformRect_.getX() + 2;
            const std::int64_t totalFrames = selectedAudio_->numFrames();
            const float* audioL = selectedAudio_->left();
            const float* audioR = selectedAudio_->right();

            g.setColour(Palette::accent.withAlpha(0.22f));
            g.drawHorizontalLine(static_cast<int>(cy), static_cast<float>(bx), static_cast<float>(bx + w));

            g.saveState();
            g.reduceClipRegion(waveformRect_.reduced(2, 2));
            g.setColour(Palette::accent.brighter(0.2f));

            for (int px = 0; px < w; ++px)
            {
                const std::int64_t f0 = (static_cast<std::int64_t>(px) * totalFrames) / w;
                const std::int64_t f1 =
                    std::min<std::int64_t>(totalFrames, (static_cast<std::int64_t>(px + 1) * totalFrames) / w);

                float minVal = 0.0f;
                float maxVal = 0.0f;
                if (f1 > f0)
                {
                    const std::int64_t stepSize = std::max<std::int64_t>(1, (f1 - f0) / 24);
                    for (std::int64_t f = f0; f < f1; f += stepSize)
                    {
                        const float s = 0.5f * (audioL[f] + audioR[f]);
                        minVal = std::min(minVal, s);
                        maxVal = std::max(maxVal, s);
                    }
                }
                const float y1 = cy - maxVal * maxAmp;
                const float y2 = cy - minVal * maxAmp;
                g.drawVerticalLine(bx + px, std::min(y1, y2), std::max(y1, y2) + 1.0f);
            }

            if (engine_.sequencer().isPreviewActive() && previewDuration_ > 0.0)
            {
                const float playheadX =
                    static_cast<float>(bx) + static_cast<float>(w) * static_cast<float>(previewProgress_);
                g.setColour(Palette::ink());
                g.drawVerticalLine(static_cast<int>(playheadX), static_cast<float>(waveformRect_.getY()),
                                   static_cast<float>(waveformRect_.getBottom()));
            }
            g.restoreState();
        }
        else
        {
            g.setColour(Palette::textDim.withAlpha(0.55f));
            g.setFont(Typography::small(false));
            g.drawText(previewLoading_ ? "Loading waveform..." : "Waveform Preview (click to seek)",
                       waveformRect_, juce::Justification::centred, false);
        }
    }
}

void SampleBrowserPanel::setPreviewVolume(float gain)
{
    const float clamped = std::clamp(gain, 0.0f, 1.5f);
    previewVolumeSlider_.setValue(clamped, juce::dontSendNotification);
    engine_.sequencer().setPreviewGain(clamped);
}

void SampleBrowserPanel::applyToolPreferences(const juce::String& dirPath, bool autoPrev, bool syncPrev, int treeW)
{
    autoPreviewToggle_.setToggleState(autoPrev, juce::dontSendNotification);
    syncPreviewToggle_.setToggleState(syncPrev, juce::dontSendNotification);
    treeWidth_ = std::clamp(treeW, 130, 600);
    if (dirPath.trim().isNotEmpty())
    {
        const juce::File d(dirPath);
        if (d.isDirectory())
            selectDirectory(d);
    }
    resized();
}

void SampleBrowserPanel::setFavoriteFolders(const juce::StringArray& favs)
{
    favoriteFolders_ = favs;
    rebuildFolderTreeRoots();
    updatePinButtonState();
}

void SampleBrowserPanel::togglePinCurrentFolder()
{
    if (!currentDirectory_.isDirectory())
        return;
    const juce::String path = currentDirectory_.getFullPathName();
    const int idx = favoriteFolders_.indexOf(path);
    if (idx >= 0)
        favoriteFolders_.remove(idx);
    else
        favoriteFolders_.add(path);
    rebuildFolderTreeRoots();
    updatePinButtonState();
}

void SampleBrowserPanel::updatePinButtonState()
{
    const bool pinned = currentDirectory_.isDirectory() &&
                        favoriteFolders_.contains(currentDirectory_.getFullPathName());
    pinFolderButton_.setButtonText(pinned ? "Pinned" : "Pin");
    pinFolderButton_.setColour(juce::TextButton::buttonColourId,
                               pinned ? Palette::accent.withAlpha(0.28f) : Palette::surface);
    pinFolderButton_.setColour(juce::TextButton::textColourOffId,
                               pinned ? Palette::accent : Palette::textDim);
}

void SampleBrowserPanel::applyFileFilter()
{
    const juce::String query = searchBox_.getText().trim().toLowerCase();
    if (query.isEmpty())
    {
        fileListView_->setFiles(allDirectoryFiles_, allDirectoryFolderCount_);
    }
    else
    {
        std::vector<juce::File> filtered;
        int filteredFolders = 0;
        for (std::size_t i = 0; i < allDirectoryFiles_.size(); ++i)
        {
            const auto& f = allDirectoryFiles_[i];
            if (f.getFileName().toLowerCase().contains(query))
            {
                filtered.push_back(f);
                if (static_cast<int>(i) < allDirectoryFolderCount_)
                    ++filteredFolders;
            }
        }
        fileListView_->setFiles(std::move(filtered), filteredFolders);
    }
    fileListViewport_->setViewPosition(0, 0);
}

void SampleBrowserPanel::resized()
{
    const bool narrow = (getWidth() < 460);

    if (narrow)
    {
        constexpr int kRow1H = 26;
        constexpr int kRow2H = 24;
        constexpr int kTopBarH = kRow1H + kRow2H + 4;
        constexpr int kStripH = 56;

        auto top1 = juce::Rectangle<int>(0, 0, getWidth(), kRow1H).reduced(6, 2);
        browseFolderButton_.setBounds(top1.removeFromRight(24));
        top1.removeFromRight(4);
        upFolderButton_.setBounds(top1.removeFromRight(24));
        top1.removeFromRight(4);
        driveSelector_.setBounds(top1);

        auto top2 = juce::Rectangle<int>(0, kRow1H + 2, getWidth(), kRow2H).reduced(6, 1);
        const int btnW = std::max(50, (top2.getWidth() - 4) / 2);
        addLoopButton_.setBounds(top2.removeFromLeft(btnW));
        top2.removeFromLeft(4);
        addOneShotButton_.setBounds(top2);

        pathLabel_.setVisible(false);
        paneSplitter_->setVisible(false);

        const int contentH = std::max(80, getHeight() - kTopBarH - kStripH);
        const int treeH = std::clamp(contentH * 36 / 100, 64, std::max(64, contentH - 80));
        folderTree_->setBounds(0, kTopBarH, getWidth(), treeH);
        fileListViewport_->setBounds(0, kTopBarH + treeH + 2, getWidth(), std::max(40, contentH - treeH - 2));
        fileListView_->setViewportSize(std::max(1, fileListViewport_->getMaximumVisibleWidth()),
                                       std::max(1, fileListViewport_->getMaximumVisibleHeight()));

        previewStripRect_ = juce::Rectangle<int>(0, kTopBarH + contentH, getWidth(), kStripH);
        auto strip = previewStripRect_.reduced(6, 4);
        auto ctrlRow = strip.removeFromTop(24);
        previewButton_.setBounds(ctrlRow.removeFromLeft(68));
        ctrlRow.removeFromLeft(4);
        chopButton_.setBounds(ctrlRow.removeFromLeft(68));
        ctrlRow.removeFromLeft(4);
        autoPreviewToggle_.setBounds(ctrlRow.removeFromLeft(54));
        ctrlRow.removeFromLeft(4);
        syncPreviewToggle_.setBounds(ctrlRow.removeFromLeft(54));
        ctrlRow.removeFromLeft(4);
        previewVolLabel_.setBounds(ctrlRow.removeFromLeft(28));
        previewVolumeSlider_.setBounds(ctrlRow.withWidth(std::min(90, ctrlRow.getWidth())));

        strip.removeFromTop(2);
        fileNameLabel_.setBounds(strip.removeFromTop(14));
        fileDetailsLabel_.setBounds(strip);
        waveformRect_ = {};
        return;
    }

    pathLabel_.setVisible(true);
    paneSplitter_->setVisible(true);

    constexpr int kTopBarH = 28;
    constexpr int kStripH = 40;
    constexpr int kSplitterW = 5;

    // Top bar: [Drive Selector] [Up] [Browse] [Path]  ...  [+ Loop] [+ One-Shot]
    auto topBar = juce::Rectangle<int>(0, 0, getWidth(), kTopBarH).reduced(6, 2);
    driveSelector_.setBounds(topBar.removeFromLeft(165));
    topBar.removeFromLeft(4);
    upFolderButton_.setBounds(topBar.removeFromLeft(24));
    topBar.removeFromLeft(4);
    browseFolderButton_.setBounds(topBar.removeFromLeft(24));
    topBar.removeFromLeft(4);
    pinFolderButton_.setBounds(topBar.removeFromLeft(Typography::scaledPx(48)));
    topBar.removeFromLeft(8);

    addOneShotButton_.setBounds(topBar.removeFromRight(88));
    topBar.removeFromRight(4);
    addLoopButton_.setBounds(topBar.removeFromRight(68));
    topBar.removeFromRight(8);

    const int searchW = std::clamp(topBar.getWidth() / 3, 110, 190);
    if (topBar.getWidth() >= searchW + 60)
    {
        searchBox_.setVisible(true);
        searchBox_.setBounds(topBar.removeFromRight(searchW).reduced(0, 1));
        topBar.removeFromRight(6);
    }
    else
    {
        searchBox_.setVisible(false);
    }

    pathLabel_.setBounds(topBar);

    // Bottom compact audition strip
    const int contentH = std::max(40, getHeight() - kTopBarH - kStripH);
    previewStripRect_ = juce::Rectangle<int>(0, kTopBarH + contentH, getWidth(), kStripH);

    auto strip = previewStripRect_.reduced(8, 4);
    previewButton_.setBounds(strip.removeFromLeft(Typography::scaledPx(74)));
    strip.removeFromLeft(4);
    chopButton_.setBounds(strip.removeFromLeft(Typography::scaledPx(76)));
    strip.removeFromLeft(6);
    autoPreviewToggle_.setBounds(strip.removeFromLeft(Typography::scaledPx(56)));
    strip.removeFromLeft(4);
    syncPreviewToggle_.setBounds(strip.removeFromLeft(Typography::scaledPx(56)));
    strip.removeFromLeft(6);
    previewVolLabel_.setBounds(strip.removeFromLeft(Typography::scaledPx(30)));
    previewVolumeSlider_.setBounds(strip.removeFromLeft(Typography::scaledPx(82)));
    strip.removeFromLeft(8);

    auto infoCol = strip.removeFromLeft(std::min(280, std::max(140, strip.getWidth() / 2)));
    fileNameLabel_.setBounds(infoCol.removeFromTop(17));
    fileDetailsLabel_.setBounds(infoCol);
    strip.removeFromLeft(8);

    waveformRect_ = strip;

    // Middle ACID Explorer dual-pane: Folder Tree (left) | Splitter | Multi-Column File List (right)
    const int maxTreeW = std::max(130, getWidth() - 220);
    const int clampedTreeW = std::clamp(treeWidth_, 130, maxTreeW);

    folderTree_->setBounds(0, kTopBarH, clampedTreeW, contentH);
    paneSplitter_->setBounds(clampedTreeW, kTopBarH, kSplitterW, contentH);

    const int listX = clampedTreeW + kSplitterW;
    const int listW = std::max(0, getWidth() - listX);
    fileListViewport_->setBounds(listX, kTopBarH, listW, contentH);
    fileListView_->setViewportSize(std::max(1, fileListViewport_->getMaximumVisibleWidth()),
                                   std::max(1, fileListViewport_->getMaximumVisibleHeight()));
}

} // namespace trami
