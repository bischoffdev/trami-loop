#include "ui/PatternView.h"
#include "ui/PluginPickerPopover.h"

#include "io/AcidChunkReader.h"
#include "io/MidiFileIO.h"
#include "model/Timing.h"
#include "ui/StudioOneZoomCorner.h"
#include "ui/TramiLookAndFeel.h"
#include "ui/VirtualMidiKeyboardWindow.h"

#include <cmath>

namespace trami
{

class ZoomScrollBar final : public juce::Component, public juce::SettableTooltipClient
{
  public:
    explicit ZoomScrollBar(bool isHorizontal) : isHorizontal_(isHorizontal)
    {
        setOpaque(true);
        setTooltip(
            isHorizontal_
                ? "Drag bar to scroll horizontally | Drag left/right ends to zoom time | Double-click to reset zoom"
                : "Drag bar to scroll vertically | Drag top/bottom ends to zoom track height | Double-click to reset "
                  "zoom");
    }

    void setRange(double startFrac, double visibleFrac)
    {
        const double clampedVis = std::clamp(visibleFrac, 0.02, 1.0);
        const double clampedStart = std::clamp(startFrac, 0.0, std::max(0.0, 1.0 - clampedVis));
        if (std::abs(clampedStart - startFrac_) > 1e-4 || std::abs(clampedVis - visibleFrac_) > 1e-4)
        {
            startFrac_ = clampedStart;
            visibleFrac_ = clampedVis;
            repaint();
        }
    }

    std::function<void(double newStartFrac)> onScroll;
    std::function<void(double newStartFrac, double newVisibleFrac)> onZoomRange;
    std::function<void()> onResetZoom;

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(Palette::tone(0xff141418));
        g.fillRect(b);

        const auto thumb = thumbBounds();
        const bool active = (dragMode_ != DragMode::None || hoverZone_ != DragMode::None);
        g.setColour(active ? Palette::tone(0xff5a5a68) : Palette::tone(0xff42424d));
        g.fillRoundedRectangle(thumb, 4.0f);
        g.setColour(Palette::ink().withAlpha(active ? 0.22f : 0.10f));
        g.drawRoundedRectangle(thumb, 4.0f, 1.0f);

        // Draw crisp draggable zoom end-caps at both ends of the thumb
        const bool startLit = (dragMode_ == DragMode::ResizeStart || hoverZone_ == DragMode::ResizeStart);
        const bool endLit = (dragMode_ == DragMode::ResizeEnd || hoverZone_ == DragMode::ResizeEnd);

        if (isHorizontal_)
        {
            const float cy = thumb.getCentreY();
            const float xL = thumb.getX() + 4.5f;
            const float xR = thumb.getRight() - 4.5f;
            g.setColour(startLit ? Palette::accent : Palette::ink().withAlpha(0.55f));
            g.drawVerticalLine(juce::roundToInt(xL), cy - 3.5f, cy + 3.5f);
            g.drawVerticalLine(juce::roundToInt(xL + 2.5f), cy - 2.5f, cy + 2.5f);

            g.setColour(endLit ? Palette::accent : Palette::ink().withAlpha(0.55f));
            g.drawVerticalLine(juce::roundToInt(xR), cy - 3.5f, cy + 3.5f);
            g.drawVerticalLine(juce::roundToInt(xR - 2.5f), cy - 2.5f, cy + 2.5f);
        }
        else
        {
            const float cx = thumb.getCentreX();
            const float yT = thumb.getY() + 4.5f;
            const float yB = thumb.getBottom() - 4.5f;
            g.setColour(startLit ? Palette::accent : Palette::ink().withAlpha(0.55f));
            g.drawHorizontalLine(juce::roundToInt(yT), cx - 3.5f, cx + 3.5f);
            g.drawHorizontalLine(juce::roundToInt(yT + 2.5f), cx - 2.5f, cx + 2.5f);

            g.setColour(endLit ? Palette::accent : Palette::ink().withAlpha(0.55f));
            g.drawHorizontalLine(juce::roundToInt(yB), cx - 3.5f, cx + 3.5f);
            g.drawHorizontalLine(juce::roundToInt(yB - 2.5f), cx - 2.5f, cx + 2.5f);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const auto zone = hitTestZone(e.getPosition());
        if (zone != hoverZone_)
        {
            hoverZone_ = zone;
            repaint();
        }
        if (zone == DragMode::ResizeStart || zone == DragMode::ResizeEnd)
            setMouseCursor(isHorizontal_ ? juce::MouseCursor::LeftRightResizeCursor
                                         : juce::MouseCursor::UpDownResizeCursor);
        else if (zone == DragMode::MoveThumb)
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        else
            setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        if (hoverZone_ != DragMode::None)
        {
            hoverZone_ = DragMode::None;
            repaint();
        }
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        dragMode_ = hitTestZone(e.getPosition());
        dragStartPx_ = isHorizontal_ ? e.x : e.y;
        dragStartFrac_ = startFrac_;
        dragStartVisFrac_ = visibleFrac_;

        if (dragMode_ == DragMode::None)
        {
            // Clicked on track outside thumb: center thumb on click
            const float len = static_cast<float>(std::max(1, isHorizontal_ ? getWidth() : getHeight()));
            const double clickFrac = static_cast<double>(dragStartPx_) / static_cast<double>(len);
            const double nextStart = std::clamp(clickFrac - visibleFrac_ * 0.5, 0.0, std::max(0.0, 1.0 - visibleFrac_));
            if (onScroll)
                onScroll(nextStart);
            dragMode_ = DragMode::MoveThumb;
            dragStartFrac_ = nextStart;
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragMode_ == DragMode::None)
            return;
        const float trackLen = static_cast<float>(std::max(1, isHorizontal_ ? getWidth() : getHeight()));
        const int curPx = isHorizontal_ ? e.x : e.y;
        const double deltaFrac = static_cast<double>(curPx - dragStartPx_) / static_cast<double>(trackLen);

        if (dragMode_ == DragMode::MoveThumb)
        {
            const double nextStart =
                std::clamp(dragStartFrac_ + deltaFrac, 0.0, std::max(0.0, 1.0 - dragStartVisFrac_));
            if (onScroll)
                onScroll(nextStart);
        }
        else if (dragMode_ == DragMode::ResizeStart)
        {
            const double endFrac = dragStartFrac_ + dragStartVisFrac_;
            const double newStart = std::clamp(dragStartFrac_ + deltaFrac, 0.0, std::max(0.0, endFrac - 0.02));
            const double newVis = std::clamp(endFrac - newStart, 0.02, 1.0);
            if (onZoomRange)
                onZoomRange(newStart, newVis);
        }
        else if (dragMode_ == DragMode::ResizeEnd)
        {
            const double newEnd =
                std::clamp(dragStartFrac_ + dragStartVisFrac_ + deltaFrac, std::min(1.0, dragStartFrac_ + 0.02), 1.0);
            const double newVis = std::clamp(newEnd - dragStartFrac_, 0.02, 1.0);
            if (onZoomRange)
                onZoomRange(dragStartFrac_, newVis);
        }
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        dragMode_ = DragMode::None;
        repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        if (onResetZoom)
            onResetZoom();
    }

  private:
    enum class DragMode
    {
        None,
        MoveThumb,
        ResizeStart,
        ResizeEnd
    };

    juce::Rectangle<float> thumbBounds() const
    {
        const float w = static_cast<float>(getWidth());
        const float h = static_cast<float>(getHeight());
        constexpr float minThumbLen = 28.0f;

        if (isHorizontal_)
        {
            const float rawW = static_cast<float>(visibleFrac_) * w;
            const float thumbW = std::clamp(rawW, std::min(minThumbLen, w), w);
            const float maxStart = std::max(0.0f, w - thumbW);
            const float x =
                (rawW >= minThumbLen)
                    ? std::clamp(static_cast<float>(startFrac_) * w, 0.0f, maxStart)
                    : ((visibleFrac_ < 0.999)
                           ? std::clamp(static_cast<float>(startFrac_ / std::max(1e-6, 1.0 - visibleFrac_)) * maxStart,
                                        0.0f, maxStart)
                           : 0.0f);
            return {x + 1.0f, 2.0f, std::max(12.0f, thumbW - 2.0f), std::max(6.0f, h - 4.0f)};
        }
        else
        {
            const float rawH = static_cast<float>(visibleFrac_) * h;
            const float thumbH = std::clamp(rawH, std::min(minThumbLen, h), h);
            const float maxStart = std::max(0.0f, h - thumbH);
            const float y =
                (rawH >= minThumbLen)
                    ? std::clamp(static_cast<float>(startFrac_) * h, 0.0f, maxStart)
                    : ((visibleFrac_ < 0.999)
                           ? std::clamp(static_cast<float>(startFrac_ / std::max(1e-6, 1.0 - visibleFrac_)) * maxStart,
                                        0.0f, maxStart)
                           : 0.0f);
            return {2.0f, y + 1.0f, std::max(6.0f, w - 4.0f), std::max(12.0f, thumbH - 2.0f)};
        }
    }

    DragMode hitTestZone(juce::Point<int> pt) const
    {
        const auto t = thumbBounds();
        if (!t.expanded(2.0f).contains(pt.toFloat()))
            return DragMode::None;

        constexpr float handleSize = 10.0f;
        if (isHorizontal_)
        {
            if (static_cast<float>(pt.x) <= t.getX() + handleSize)
                return DragMode::ResizeStart;
            if (static_cast<float>(pt.x) >= t.getRight() - handleSize)
                return DragMode::ResizeEnd;
            return DragMode::MoveThumb;
        }
        else
        {
            if (static_cast<float>(pt.y) <= t.getY() + handleSize)
                return DragMode::ResizeStart;
            if (static_cast<float>(pt.y) >= t.getBottom() - handleSize)
                return DragMode::ResizeEnd;
            return DragMode::MoveThumb;
        }
    }

    bool isHorizontal_ = true;
    double startFrac_ = 0.0;
    double visibleFrac_ = 1.0;
    DragMode hoverZone_ = DragMode::None;
    DragMode dragMode_ = DragMode::None;
    int dragStartPx_ = 0;
    double dragStartFrac_ = 0.0;
    double dragStartVisFrac_ = 1.0;
};

class PatternView::SyncViewport : public juce::Viewport
{
  public:
    SyncViewport() : hZoomBar_(true), vZoomBar_(false)
    {
        setScrollBarThickness(StudioOneZoomCorner::kThickness);
        setScrollBarsShown(false, false, true, true); // wheel scroll active; custom zoom-edge scrollbars rendered below
        addAndMakeVisible(hZoomBar_);
        addAndMakeVisible(vZoomBar_);
        addAndMakeVisible(zoomCorner_);
    }

    StudioOneZoomCorner& zoomCorner() noexcept { return zoomCorner_; }
    ZoomScrollBar& hZoomBar() noexcept { return hZoomBar_; }
    ZoomScrollBar& vZoomBar() noexcept { return vZoomBar_; }

    void syncZoomBars()
    {
        const auto* comp = getViewedComponent();
        if (comp == nullptr)
            return;
        const int totalW = std::max(1, comp->getWidth());
        const int totalH = std::max(1, comp->getHeight());
        const int viewW = std::max(1, getViewWidth());
        const int viewH = std::max(1, getViewHeight());

        hZoomBar_.setRange(static_cast<double>(getViewPositionX()) / static_cast<double>(totalW),
                           static_cast<double>(viewW) / static_cast<double>(totalW));
        vZoomBar_.setRange(static_cast<double>(getViewPositionY()) / static_cast<double>(totalH),
                           static_cast<double>(viewH) / static_cast<double>(totalH));
    }

    std::function<void(const juce::Rectangle<int>&)> onAreaChanged;
    void visibleAreaChanged(const juce::Rectangle<int>& newVisibleArea) override
    {
        syncZoomBars();
        if (onAreaChanged)
            onAreaChanged(newVisibleArea);
    }

    void resized() override
    {
        juce::Viewport::resized();

        constexpr int T = StudioOneZoomCorner::kThickness;
        constexpr int L = StudioOneZoomCorner::kSliderLength;
        constexpr int totalSize = L + T;
        const int w = getWidth();
        const int h = getHeight();

        vZoomBar_.setBounds(w - T, PatternGrid::kRulerHeight, T,
                            std::max(0, h - PatternGrid::kRulerHeight - totalSize));
        hZoomBar_.setBounds(0, h - T, std::max(0, w - totalSize), T);
        zoomCorner_.setBounds(w - totalSize, h - totalSize, totalSize, totalSize);
        syncZoomBars();
    }

  private:
    ZoomScrollBar hZoomBar_;
    ZoomScrollBar vZoomBar_;
    StudioOneZoomCorner zoomCorner_;
};

class PatternView::HeaderCorner : public juce::Component
{
  public:
    HeaderCorner() { setOpaque(true); }

    std::function<void(float deltaY)> onScrollY;

    void paint(juce::Graphics& g) override
    {
        juce::ColourGradient grad(Palette::tone(0xff34343a), 0.0f, 0.0f, Palette::tone(0xff222226), 0.0f,
                                  static_cast<float>(getHeight()), false);
        g.setGradientFill(grad);
        g.fillRect(getLocalBounds());
        g.setColour(Palette::ink().withAlpha(0.08f));
        g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
        g.setColour(Palette::tone(0xff141417));
        g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
        g.drawVerticalLine(getWidth() - 1, 0.0f, static_cast<float>(getHeight()));
    }

    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (onScrollY && wheel.deltaY != 0.0f)
            onScrollY(wheel.deltaY);
    }
};

class PatternView::PatternRuler : public juce::Component, public juce::TooltipClient
{
  public:
    PatternRuler(PatternGrid& grid, juce::Viewport& gridViewport) : grid_(grid), gridViewport_(gridViewport)
    {
        setOpaque(true);
    }

    void setScrollX(int scrollX)
    {
        if (scrollX_ != scrollX)
        {
            scrollX_ = scrollX;
            repaint();
        }
    }

    int scrollX() const noexcept { return scrollX_; }

    juce::String getTooltip() override { return grid_.getTooltip(); }

    void paint(juce::Graphics& g) override
    {
        juce::Graphics::ScopedSaveState save(g);
        g.addTransform(juce::AffineTransform::translation(static_cast<float>(-scrollX_), 0.0f));
        const int renderWidth = std::max(grid_.getWidth(), scrollX_ + getWidth());
        grid_.paintRuler(g, renderWidth);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        grid_.mouseMove(toGridEvent(e));
        setMouseCursor(grid_.getMouseCursor());
    }

    void mouseExit(const juce::MouseEvent& e) override
    {
        grid_.mouseExit(toGridEvent(e));
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        lastDragLocalPos_ = e.getPosition();
        grid_.mouseDown(toGridEvent(e));
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        lastDragLocalPos_ = e.getPosition();
        autoScrollForEdge(e.x);
        grid_.mouseDrag(toGridEvent(e));
        setMouseCursor(grid_.getMouseCursor());
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        grid_.mouseUp(toGridEvent(e));
        setMouseCursor(grid_.getMouseCursor());
        repaint();
    }

    void tickAutoScroll()
    {
        if (!isMouseButtonDown() || !grid_.isRulerHorizontalDrag())
            return;
        if (autoScrollForEdge(lastDragLocalPos_.x))
        {
            const auto mods = juce::ModifierKeys::currentModifiers;
            auto src = juce::Desktop::getInstance().getMainMouseSource();
            juce::MouseEvent synthetic(src, lastDragLocalPos_.toFloat(), mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, this, this,
                                       juce::Time::getCurrentTime(), lastDragLocalPos_.toFloat(),
                                       juce::Time::getCurrentTime(), 1, false);
            grid_.mouseDrag(toGridEvent(synthetic));
            repaint();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        grid_.mouseDoubleClick(toGridEvent(e));
        repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            grid_.mouseWheelMove(toGridEvent(e), wheel);
            return;
        }
        const float delta = (wheel.deltaX != 0.0f) ? wheel.deltaX : wheel.deltaY;
        if (delta != 0.0f)
        {
            const int currentX = gridViewport_.getViewPositionX();
            int deltaX = juce::roundToInt(-delta * 60.0f);
            if (deltaX == 0 && delta != 0.0f)
                deltaX = (delta > 0.0f ? -1 : 1);
            gridViewport_.setViewPosition(currentX + deltaX, gridViewport_.getViewPositionY());
        }
    }

  private:
    bool autoScrollForEdge(int localX)
    {
        if (!grid_.isRulerHorizontalDrag())
            return false;

        constexpr int kEdgeMargin = 28;
        const int curX = gridViewport_.getViewPositionX();
        const int maxScroll = std::max(0, grid_.getWidth() - gridViewport_.getViewWidth());
        int nextX = curX;

        if (localX < kEdgeMargin && curX > 0)
        {
            const int speed = std::clamp(kEdgeMargin - localX, 8, 48);
            nextX = std::max(0, curX - speed);
        }
        else if (localX > getWidth() - kEdgeMargin && curX < maxScroll)
        {
            const int speed = std::clamp(localX - (getWidth() - kEdgeMargin), 8, 48);
            nextX = std::min(maxScroll, curX + speed);
        }

        if (nextX != curX)
        {
            gridViewport_.setViewPosition(nextX, gridViewport_.getViewPositionY());
            scrollX_ = gridViewport_.getViewPositionX();
            return true;
        }
        return false;
    }

    juce::MouseEvent toGridEvent(const juce::MouseEvent& e) const
    {
        return e.getEventRelativeTo(&grid_).withNewPosition(juce::Point<int>(e.x + scrollX_, e.y));
    }

    PatternGrid& grid_;
    juce::Viewport& gridViewport_;
    int scrollX_ = 0;
    juce::Point<int> lastDragLocalPos_;
};

class PatternView::MasterBusLane : public juce::Component
{
  public:
    static constexpr int kHeight = 64;

    class MasterFxButton : public juce::TextButton
    {
      public:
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

    MasterBusLane(Song& song, AudioEngine& engine, PatternGrid& grid, std::function<PatternId()> getPatternId,
                  std::function<void()> onMasterFx, std::function<void()> onMasterFxBypass,
                  std::function<void()> onAutomationChanged, std::function<void()> onPushUndo,
                  std::function<void(bool)> onMuteAll, std::function<void(bool)> onSoloAll)
        : song_(song), engine_(engine), grid_(grid), getPatternId_(std::move(getPatternId)),
          onMasterFx_(std::move(onMasterFx)), onMasterFxBypass_(std::move(onMasterFxBypass)),
          onAutomationChanged_(std::move(onAutomationChanged)), onPushUndo_(std::move(onPushUndo)),
          onMuteAll_(std::move(onMuteAll)), onSoloAll_(std::move(onSoloAll))
    {
        setOpaque(true);

        muteAllButton_.setTooltip("Mute / Unmute All Tracks");
        muteAllButton_.onClick = [this]()
        {
            if (onMuteAll_)
                onMuteAll_(muteAllButton_.getToggleState());
        };
        addAndMakeVisible(muteAllButton_);

        soloAllButton_.setTooltip("Solo / Unsolo All Tracks");
        soloAllButton_.onClick = [this]()
        {
            if (onSoloAll_)
                onSoloAll_(soloAllButton_.getToggleState());
        };
        addAndMakeVisible(soloAllButton_);

        fxButton_.setButtonText("fx");
        fxButton_.setTooltip("Master Bus VST3/AU FX Rack (Right-click or Alt+click to bypass all)");
        fxButton_.onClick = [this]()
        {
            if (onMasterFx_)
                onMasterFx_();
        };
        fxButton_.onBypassToggle = [this]()
        {
            if (onMasterFxBypass_)
                onMasterFxBypass_();
        };
        addAndMakeVisible(fxButton_);

        envButton_.setButtonText("Env");
        envButton_.setClickingTogglesState(true);
        envButton_.setTooltip(
            "Toggle Master Volume Automation Curve (left-click lane to add points, right-click point to delete)");
        envButton_.onClick = [this]()
        {
            const auto pid = getPatternId_();
            const auto* pat = song_.findPattern(pid);
            if (pat == nullptr)
                return;
            if (onPushUndo_)
                onPushUndo_();
            if (envButton_.getToggleState())
            {
                if (pat->masterVolumeAutomation.empty())
                {
                    const double total = static_cast<double>(std::max(kStepsPerBar, pat->lengthSteps()));
                    song_.setMasterAutomation(
                        pid, {{0.0, 1.0f, EnvelopeCurve::Linear}, {total, 1.0f, EnvelopeCurve::Linear}});
                }
            }
            else
            {
                song_.setMasterAutomation(pid, {});
            }
            if (onAutomationChanged_)
                onAutomationChanged_();
            updateButtonStates();
            repaint();
        };
        addAndMakeVisible(envButton_);

        volumeSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        volumeSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        volumeSlider_.setScrollWheelEnabled(false);
        volumeSlider_.setRange(0.0, 2.0, 0.01);
        volumeSlider_.setDoubleClickReturnValue(true, 1.0);
        volumeSlider_.setValue(song_.masterVolume(), juce::dontSendNotification);
        volumeSlider_.setTooltip("Master Volume (Double-click to reset to 0.0 dB)");
        volumeSlider_.onValueChange = [this]()
        {
            const float vol = static_cast<float>(volumeSlider_.getValue());
            song_.setMasterVolume(vol);
            engine_.sequencer().setMasterVolume(vol);
            volLabel_.setText(formatDb(vol), juce::dontSendNotification);
        };
        addAndMakeVisible(volumeSlider_);

        volLabel_.setFont(Typography::bold(9.5f));
        volLabel_.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
        volLabel_.setColour(juce::Label::backgroundColourId, Palette::tone(0xff16161b));
        volLabel_.setColour(juce::Label::outlineColourId, Palette::tone(0xff32323c));
        volLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffd8d8e4));
        volLabel_.setColour(juce::Label::backgroundWhenEditingColourId, Palette::tone(0xff101015));
        volLabel_.setColour(juce::Label::textWhenEditingColourId, Palette::ink());
        volLabel_.setJustificationType(juce::Justification::centred);
        volLabel_.setEditable(true, true, false);
        volLabel_.setMouseCursor(juce::MouseCursor::IBeamCursor);
        volLabel_.setTooltip("Master Volume (Click to type dB, e.g. 0, -6, +3, -inf)");
        volLabel_.setText(formatDb(song_.masterVolume()), juce::dontSendNotification);
        volLabel_.onTextChange = [this]()
        {
            const juce::String raw = volLabel_.getText().trim().toLowerCase();
            float vol = song_.masterVolume();
            if (raw == "-inf" || raw == "inf" || raw == "mute" || raw == "off")
                vol = 0.0f;
            else if (raw.endsWith("%"))
                vol = std::clamp(static_cast<float>(raw.dropLastCharacters(1).trim().getDoubleValue() / 100.0), 0.0f,
                                 2.0f);
            else if (raw.isNotEmpty())
            {
                juce::String cleaned = raw.endsWith("db") ? raw.dropLastCharacters(2).trim() : raw;
                const double db = cleaned.getDoubleValue();
                vol = (db <= -60.0) ? 0.0f : std::clamp(static_cast<float>(std::pow(10.0, db / 20.0)), 0.0f, 2.0f);
            }
            song_.setMasterVolume(vol);
            engine_.sequencer().setMasterVolume(vol);
            volumeSlider_.setValue(vol, juce::dontSendNotification);
            volLabel_.setText(formatDb(vol), juce::dontSendNotification);
        };
        addAndMakeVisible(volLabel_);
    }

    static juce::String formatDb(float gain)
    {
        if (gain <= 0.0005f)
            return "-inf";
        const float db = 20.0f * std::log10(gain);
        if (std::abs(db) < 0.05f)
            return "0.0dB";
        return juce::String::formatted("%+.1fdB", db);
    }

    void setLayoutMetrics(int headerWidth, int splitterWidth)
    {
        if (headerWidth_ != headerWidth || splitterWidth_ != splitterWidth)
        {
            headerWidth_ = headerWidth;
            splitterWidth_ = splitterWidth;
            resized();
            repaint();
        }
    }

    void setScrollX(int scrollX)
    {
        if (scrollX_ != scrollX)
        {
            scrollX_ = scrollX;
            repaint();
        }
    }

    void setMeterLevels(float l, float r, bool clipped)
    {
        float nextL = std::max(l, peakL_ * 0.82f);
        float nextR = std::max(r, peakR_ * 0.82f);
        if (nextL < 0.001f)
            nextL = 0.0f;
        if (nextR < 0.001f)
            nextR = 0.0f;

        // Peak-hold tracker (holds ~0.8s at 30Hz then gently decays)
        auto updateHold = [](float level, float& hold, int& holdTicks) -> bool
        {
            const float prev = hold;
            if (level >= hold)
            {
                hold = level;
                holdTicks = 24;
            }
            else if (holdTicks > 0)
            {
                --holdTicks;
            }
            else
            {
                hold *= 0.92f;
                if (hold < 0.002f)
                    hold = 0.0f;
            }
            return std::abs(hold - prev) > 1e-5f;
        };
        const bool holdChangedL = updateHold(nextL, holdL_, holdTicksL_);
        const bool holdChangedR = updateHold(nextR, holdR_, holdTicksR_);

        const bool nextClip = clipped;
        if (std::abs(nextL - peakL_) > 1e-5f || std::abs(nextR - peakR_) > 1e-5f || holdChangedL || holdChangedR ||
            nextClip != clipped_)
        {
            peakL_ = nextL;
            peakR_ = nextR;
            clipped_ = nextClip;
            repaint(0, 0, headerWidth_, getHeight());
        }
    }

    void updateButtonStates()
    {
        const auto* pat = song_.findPattern(getPatternId_());
        const bool hasFx = (pat != nullptr && !pat->masterFxChain.empty());
        const bool allBypassed = hasFx && std::all_of(pat->masterFxChain.begin(), pat->masterFxChain.end(),
                                                      [](const PluginSlot& s) { return s.bypassed; });
        const bool hasEnv = (pat != nullptr && !pat->masterVolumeAutomation.empty());

        if (hasFx && !allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff06b6d4).withAlpha(0.32f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff22d3ee));
        }
        else if (allBypassed)
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffb45309).withAlpha(0.45f));
            fxButton_.setColour(juce::TextButton::textColourOffId, juce::Colour(0xfffbbf24));
        }
        else
        {
            fxButton_.setColour(juce::TextButton::buttonColourId, Palette::surface.brighter(0.08f));
            fxButton_.setColour(juce::TextButton::textColourOffId, Palette::textDim);
        }
        fxButton_.setTooltip("Master Bus VST3/AU FX Rack (" +
                             juce::String(pat != nullptr ? pat->masterFxChain.size() : 0) + " plugin" +
                             ((pat != nullptr && pat->masterFxChain.size() == 1) ? "" : "s") +
                             (allBypassed ? ", BYPASSED" : "") + ") - Right-click or Alt+click to bypass all");

        envButton_.setToggleState(hasEnv, juce::dontSendNotification);
        envButton_.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffca8a04).withAlpha(0.45f));
        envButton_.setColour(juce::TextButton::textColourOnId, juce::Colour(0xfffde047));

        bool allMuted = false;
        bool allSoloed = false;
        if (pat != nullptr && !pat->tracks.empty())
        {
            allMuted =
                std::all_of(pat->tracks.begin(), pat->tracks.end(), [](const PatternTrack& t) { return t.muted; });
            allSoloed =
                std::all_of(pat->tracks.begin(), pat->tracks.end(), [](const PatternTrack& t) { return t.solo; });
        }
        muteAllButton_.setToggleState(allMuted, juce::dontSendNotification);
        soloAllButton_.setToggleState(allSoloed, juce::dontSendNotification);

        if (!volumeSlider_.isMouseButtonDown())
            volumeSlider_.setValue(song_.masterVolume(), juce::dontSendNotification);
        if (!volLabel_.isBeingEdited())
            volLabel_.setText(formatDb(song_.masterVolume()), juce::dontSendNotification);
    }

    void resized() override
    {
        constexpr int kStripWidth = 14;
        const int btnY = 4;
        envButton_.setBounds(headerWidth_ - 42, btnY, 34, 19);
        fxButton_.setBounds(headerWidth_ - 74, btnY, 28, 19);

        constexpr int readoutW = 42;
        constexpr int padLeft = kStripWidth + 8;
        constexpr int padRight = 8;
        const int volY = 26;
        const int volH = 19;

        muteAllButton_.setBounds(padLeft, volY, 22, volH);
        soloAllButton_.setBounds(padLeft + 22, volY, 22, volH);

        // Align Master volume slider left edge with Track volume slider (kStripWidth + 165)
        const int sliderX = kStripWidth + 165;
        const int sliderW = std::max(40, headerWidth_ - sliderX - padRight - readoutW - 4);
        volumeSlider_.setBounds(sliderX, volY, sliderW, volH);
        volLabel_.setBounds(sliderX + sliderW + 4, volY + 1, readoutW, volH - 2);
    }

    void paint(juce::Graphics& g) override
    {
        const int h = getHeight();
        const int laneX = headerWidth_ + splitterWidth_;
        const int laneW = std::max(0, getWidth() - laneX);

        // 1. Left Master Header
        {
            juce::ColourGradient hdrGrad(Palette::tone(0xff312c32), 0.0f, 0.0f, Palette::tone(0xff232025), 0.0f,
                                         static_cast<float>(h), false);
            g.setGradientFill(hdrGrad);
            g.fillRect(0, 0, headerWidth_, h);

            // Coral/red Master Bus accent bar (same 14px width as Track color bar)
            constexpr int kStripWidth = 14;
            g.setColour(juce::Colour(0xffef4444));
            g.fillRect(0, 0, kStripWidth, h);

            // Top & bottom borders
            g.setColour(Palette::tone(0xff52525b));
            g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
            g.setColour(Palette::tone(0xff141418));
            g.drawHorizontalLine(h - 1, 0.0f, static_cast<float>(getWidth()));

            g.setColour(Palette::tone(0xfff4f4f8));
            g.setFont(Typography::body(true));
            g.drawText("Master", kStripWidth + 8, 4, std::max(40, headerWidth_ - kStripWidth - 92), 20,
                       juce::Justification::centredLeft, true);

            // Live Stereo Peak Meter + Latched CLIP indicator along bottom of Master Header
            constexpr float clipW = 30.0f;
            constexpr float clipGap = 4.0f;
            const float meterX = static_cast<float>(kStripWidth + 8);
            const float meterW = std::max(24.0f, static_cast<float>(headerWidth_ - kStripWidth - 16) - clipW - clipGap);
            const float meterY = static_cast<float>(h - 16);
            const float chanH = 3.5f;
            const float gapH = 1.5f;
            const float troughH = chanH * 2.0f + gapH + 2.0f;
            g.setColour(Palette::tone(0xff111115));
            g.fillRoundedRectangle(meterX, meterY - 1.0f, meterW, troughH, 2.0f);

            auto drawChan = [&](float cy, float level, float hold)
            {
                if (level > 0.001f)
                {
                    const float db = 20.0f * std::log10(std::max(1e-5f, level));
                    const float norm = std::clamp((db + 48.0f) / 51.0f, 0.0f, 1.0f);
                    const float fillW = meterW * norm;
                    if (fillW >= 1.0f)
                    {
                        juce::ColourGradient grad(juce::Colour(0xff22c55e), meterX, cy, juce::Colour(0xffef4444),
                                                  meterX + meterW, cy, false);
                        grad.addColour(0.68, juce::Colour(0xff84cc16));
                        grad.addColour(0.84, juce::Colour(0xfff59e0b));
                        g.setGradientFill(grad);
                        g.fillRect(meterX + 1.0f, cy, std::max(1.0f, fillW - 2.0f), chanH);
                    }
                }
                if (hold > 0.002f)
                {
                    const float hdb = 20.0f * std::log10(std::max(1e-5f, hold));
                    const float hnorm = std::clamp((hdb + 48.0f) / 51.0f, 0.0f, 1.0f);
                    const float hx = meterX + 1.0f + std::max(0.0f, (meterW - 3.0f) * hnorm);
                    g.setColour(hold >= 0.99f ? juce::Colour(0xffef4444) : Palette::ink().withAlpha(0.85f));
                    g.fillRect(hx, cy, 1.8f, chanH);
                }
            };
            drawChan(meterY, peakL_, holdL_);
            drawChan(meterY + chanH + gapH, peakR_, holdR_);

            // Latched CLIP LED pill (click to reset)
            const auto clipRect =
                juce::Rectangle<float>(meterX + meterW + clipGap, meterY - 1.5f, clipW, troughH + 1.0f);
            if (clipped_)
            {
                g.setColour(juce::Colour(0xffef4444).withAlpha(0.35f));
                g.fillRoundedRectangle(clipRect.expanded(1.5f), 3.0f);
                g.setColour(juce::Colour(0xffef4444));
                g.fillRoundedRectangle(clipRect, 2.0f);
                g.setColour(juce::Colours::white);
            }
            else
            {
                g.setColour(Palette::tone(0xff18181d));
                g.fillRoundedRectangle(clipRect, 2.0f);
                g.setColour(Palette::tone(0xff2c2c34));
                g.drawRoundedRectangle(clipRect, 2.0f, 0.8f);
                g.setColour(Palette::tone(0xff52525e));
            }
            g.setFont(Typography::micro(true));
            g.drawText("CLIP", clipRect.toNearestInt(), juce::Justification::centred, false);
        }

        // Splitter divider
        g.setColour(Palette::tone(0xff18181d));
        g.fillRect(headerWidth_, 0, splitterWidth_, h);

        // 2. Right Master Automation Timeline Lane
        if (laneW <= 0)
            return;

        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(laneX, 0, laneW, h);

        g.setColour(Palette::tone(0xff1b1b20));
        g.fillRect(laneX, 0, laneW, h);
        g.setColour(Palette::tone(0xff52525b));
        g.drawHorizontalLine(0, static_cast<float>(laneX), static_cast<float>(laneX + laneW));

        // Unity 0 dB center reference dashed line
        const float unityY = valueToY(1.0f);
        g.setColour(Palette::ink().withAlpha(0.10f));
        g.drawHorizontalLine(juce::roundToInt(unityY), static_cast<float>(laneX), static_cast<float>(laneX + laneW));

        const auto* pat = song_.findPattern(getPatternId_());
        const int totalSteps = (pat != nullptr) ? pat->lengthSteps() : kStepsPerBar;
        const double stepW = grid_.stepWidthDouble();

        // Bar lines & alternating second-measure shading synced with PatternGrid
        const int spb = song_.stepsPerBar();
        if (stepW > 0.0 && spb > 0)
        {
            const int firstBar =
                std::max(0, static_cast<int>(std::floor(static_cast<double>(scrollX_) / (stepW * spb))));
            const int lastBar = static_cast<int>(std::ceil(static_cast<double>(scrollX_ + laneW) / (stepW * spb)));
            for (int bar = firstBar; bar <= lastBar; ++bar)
            {
                const int bx0 = laneX + grid_.stepToX(static_cast<double>(bar * spb)) - scrollX_;
                const int bx1 = laneX + grid_.stepToX(static_cast<double>((bar + 1) * spb)) - scrollX_;
                if ((bar % 2) == 1 && bx1 > bx0)
                {
                    g.setColour(Palette::ink().withAlpha(0.045f));
                    g.fillRect(bx0, 1, bx1 - bx0, h - 2);
                }
                g.setColour(Palette::ink().withAlpha(0.08f));
                g.drawVerticalLine(bx0, 1.0f, static_cast<float>(h - 1));
            }
        }

        // Master Volume Automation Curve
        if (pat != nullptr && !pat->masterVolumeAutomation.empty())
        {
            const auto& pts = pat->masterVolumeAutomation;
            juce::Path curvePath;
            juce::Path fillPath;

            const float startX = static_cast<float>(laneX);
            const float endX = static_cast<float>(laneX + laneW);
            const float firstPx = static_cast<float>(laneX + grid_.stepToX(pts.front().position) - scrollX_);
            const float lastPx = static_cast<float>(laneX + grid_.stepToX(pts.back().position) - scrollX_);
            const float firstValY = valueToY(pts.front().value);
            const float lastValY = valueToY(pts.back().value);

            const float pathStartX = std::min(startX, firstPx);
            const float pathEndX = std::max(endX, lastPx);

            curvePath.startNewSubPath(pathStartX, firstValY);
            fillPath.startNewSubPath(pathStartX, static_cast<float>(h - 1));
            fillPath.lineTo(pathStartX, firstValY);

            for (const auto& pt : pts)
            {
                const float px = static_cast<float>(laneX + grid_.stepToX(pt.position) - scrollX_);
                const float py = valueToY(pt.value);
                curvePath.lineTo(px, py);
                fillPath.lineTo(px, py);
            }

            if (pathEndX > lastPx)
            {
                curvePath.lineTo(pathEndX, lastValY);
                fillPath.lineTo(pathEndX, lastValY);
            }
            fillPath.lineTo(pathEndX, static_cast<float>(h - 1));
            fillPath.closeSubPath();

            g.setColour(juce::Colour(0xfffacc15).withAlpha(0.14f));
            g.fillPath(fillPath);

            g.setColour(juce::Colour(0xfffacc15));
            g.strokePath(curvePath, juce::PathStrokeType(1.8f));

            // Draw editable nodes
            for (int i = 0; i < static_cast<int>(pts.size()); ++i)
            {
                const float px =
                    static_cast<float>(laneX + grid_.stepToX(pts[static_cast<std::size_t>(i)].position) - scrollX_);
                const float py = valueToY(pts[static_cast<std::size_t>(i)].value);
                const bool active = (i == dragPointIndex_);
                const float r = active ? 4.5f : 3.5f;
                g.setColour(Palette::tone(0xff141418));
                g.fillEllipse(px - r - 1.0f, py - r - 1.0f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
                g.setColour(active ? Palette::ink() : juce::Colour(0xfffacc15));
                g.fillEllipse(px - r, py - r, r * 2.0f, r * 2.0f);
            }
        }
        else
        {
            g.setColour(Palette::ink().withAlpha(0.24f));
            g.setFont(Typography::regular(11.0f));
            g.drawText("Master Volume Automation - Click to add automation point", laneX + 12, 0, laneW - 24, h,
                       juce::Justification::centredLeft, true);
        }

        // Synced Playhead line
        const double ph = grid_.playheadStep();
        if (ph >= 0.0 && ph <= static_cast<double>(totalSteps))
        {
            const int phX = laneX + grid_.stepToX(ph) - scrollX_;
            if (phX >= laneX && phX <= laneX + laneW)
            {
                g.setColour(juce::Colour(0xffef4444).withAlpha(0.85f));
                g.drawVerticalLine(phX, 0.0f, static_cast<float>(h));
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        // Clicking the Master header meter / CLIP badge resets the latched clip indicator
        if (e.x < headerWidth_)
        {
            if (e.y >= getHeight() - 18 && clipped_)
            {
                clipped_ = false;
                engine_.sequencer().resetClipped();
                repaint(0, 0, headerWidth_, getHeight());
            }
            return;
        }
        const int laneX = headerWidth_ + splitterWidth_;
        if (e.x < laneX)
            return;

        const auto pid = getPatternId_();
        const auto* pat = song_.findPattern(pid);
        if (pat == nullptr)
            return;

        auto pts = pat->masterVolumeAutomation;
        const int hit = findPointAt(e.getPosition(), pts);

        if (e.mods.isPopupMenu())
        {
            if (hit >= 0 && hit < static_cast<int>(pts.size()))
            {
                if (onPushUndo_)
                    onPushUndo_();
                pts.erase(pts.begin() + hit);
                song_.setMasterAutomation(pid, std::move(pts));
                if (onAutomationChanged_)
                    onAutomationChanged_();
                updateButtonStates();
                repaint();
            }
            return;
        }

        if (hit >= 0)
        {
            dragPointIndex_ = hit;
            pushedUndoForDrag_ = false;
            repaint();
            return;
        }

        // Left-click on lane/curve: add new point and start dragging immediately
        if (onPushUndo_)
            onPushUndo_();
        pushedUndoForDrag_ = true;
        const double step = std::max(0.0, grid_.xToStep(e.x - laneX + scrollX_));
        const float val = yToValue(static_cast<float>(e.y));
        if (pts.empty())
        {
            const double total = static_cast<double>(std::max(kStepsPerBar, pat->lengthSteps()));
            pts.push_back({0.0, 1.0f, EnvelopeCurve::Linear});
            pts.push_back({total, 1.0f, EnvelopeCurve::Linear});
        }
        pts.push_back({step, val, EnvelopeCurve::Linear});
        std::sort(pts.begin(), pts.end(),
                  [](const EnvelopePoint& a, const EnvelopePoint& b) { return a.position < b.position; });

        // Locate newly inserted point index
        dragPointIndex_ = -1;
        for (int i = 0; i < static_cast<int>(pts.size()); ++i)
        {
            if (std::abs(pts[static_cast<std::size_t>(i)].position - step) < 1e-4 &&
                std::abs(pts[static_cast<std::size_t>(i)].value - val) < 1e-4f)
            {
                dragPointIndex_ = i;
                break;
            }
        }
        song_.setMasterAutomation(pid, std::move(pts));
        if (onAutomationChanged_)
            onAutomationChanged_();
        updateButtonStates();
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragPointIndex_ < 0)
            return;
        const int laneX = headerWidth_ + splitterWidth_;
        const auto pid = getPatternId_();
        const auto* pat = song_.findPattern(pid);
        if (pat == nullptr)
            return;

        auto pts = pat->masterVolumeAutomation;
        if (dragPointIndex_ >= static_cast<int>(pts.size()))
            return;

        const double total = static_cast<double>(std::max(kStepsPerBar, pat->lengthSteps()));
        double step = std::clamp(grid_.xToStep(e.x - laneX + scrollX_), 0.0, total);
        const float val = yToValue(static_cast<float>(e.y));

        // Clamp between neighbors so points don't cross over
        if (dragPointIndex_ > 0)
            step = std::max(step, pts[static_cast<std::size_t>(dragPointIndex_ - 1)].position + 0.05);
        if (dragPointIndex_ + 1 < static_cast<int>(pts.size()))
            step = std::min(step, pts[static_cast<std::size_t>(dragPointIndex_ + 1)].position - 0.05);

        if (!pushedUndoForDrag_)
        {
            if (onPushUndo_)
                onPushUndo_();
            pushedUndoForDrag_ = true;
        }
        pts[static_cast<std::size_t>(dragPointIndex_)].position = step;
        pts[static_cast<std::size_t>(dragPointIndex_)].value = val;
        song_.setMasterAutomation(pid, std::move(pts));
        if (onAutomationChanged_)
            onAutomationChanged_();
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragPointIndex_ >= 0)
        {
            dragPointIndex_ = -1;
            pushedUndoForDrag_ = false;
            repaint();
        }
    }

  private:
    float valueToY(float value) const noexcept
    {
        const float pad = 6.0f;
        const float usable = std::max(4.0f, static_cast<float>(getHeight()) - pad * 2.0f);
        const float norm = std::clamp(value / 2.0f, 0.0f, 1.0f);
        return pad + (1.0f - norm) * usable;
    }

    float yToValue(float y) const noexcept
    {
        const float pad = 6.0f;
        const float usable = std::max(4.0f, static_cast<float>(getHeight()) - pad * 2.0f);
        const float norm = 1.0f - std::clamp((y - pad) / usable, 0.0f, 1.0f);
        return std::clamp(norm * 2.0f, 0.0f, 2.0f);
    }

    int findPointAt(juce::Point<int> p, const std::vector<EnvelopePoint>& pts) const
    {
        const int laneX = headerWidth_ + splitterWidth_;
        int best = -1;
        float bestDist = 9.0f;
        for (int i = 0; i < static_cast<int>(pts.size()); ++i)
        {
            const float px =
                static_cast<float>(laneX + grid_.stepToX(pts[static_cast<std::size_t>(i)].position) - scrollX_);
            const float py = valueToY(pts[static_cast<std::size_t>(i)].value);
            const float d = std::hypot(px - static_cast<float>(p.x), py - static_cast<float>(p.y));
            if (d < bestDist)
            {
                bestDist = d;
                best = i;
            }
        }
        return best;
    }

    Song& song_;
    AudioEngine& engine_;
    PatternGrid& grid_;
    std::function<PatternId()> getPatternId_;
    std::function<void()> onMasterFx_;
    std::function<void()> onMasterFxBypass_;
    std::function<void()> onAutomationChanged_;
    std::function<void()> onPushUndo_;
    std::function<void(bool)> onMuteAll_;
    std::function<void(bool)> onSoloAll_;
    bool pushedUndoForDrag_ = false;

    DAWMuteButton muteAllButton_;
    DAWSoloButton soloAllButton_;
    MasterFxButton fxButton_;
    juce::TextButton envButton_;
    DAWVolumeSlider volumeSlider_;
    juce::Label volLabel_;
    int headerWidth_ = TrackHeaderList::kHeaderWidth;
    int splitterWidth_ = 5;
    int scrollX_ = 0;
    float peakL_ = 0.0f;
    float peakR_ = 0.0f;
    float holdL_ = 0.0f;
    float holdR_ = 0.0f;
    int holdTicksL_ = 0;
    int holdTicksR_ = 0;
    bool clipped_ = false;
    int dragPointIndex_ = -1;
};

class PatternView::ResizeSplitter final : public juce::Component, public juce::SettableTooltipClient
{
  public:
    explicit ResizeSplitter(bool isVertical) : isVertical_(isVertical)
    {
        setMouseCursor(isVertical_ ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
        setTooltip(isVertical_ ? "Drag to resize Track Control Area width" : "Drag to resize Sound Browser height");
    }

    std::function<void(int deltaPx)> onDragDelta;
    std::function<void()> onDragStart;

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour(isDragging_ ? Palette::accent.withAlpha(0.45f)
                                : (isHovered_ ? Palette::tone(0xff42424c) : Palette::tone(0xff18181d)));
        g.fillRect(r);

        // Subtle centered grip dots / pill
        g.setColour(isDragging_ ? Palette::accent
                                : (isHovered_ ? Palette::tone(0xffb4b4c2) : Palette::tone(0xff52525e)));
        const float cx = r.getCentreX();
        const float cy = r.getCentreY();
        if (isVertical_)
        {
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse(cx - 1.2f, cy + static_cast<float>(i) * 5.0f - 1.2f, 2.4f, 2.4f);
        }
        else
        {
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse(cx + static_cast<float>(i) * 6.0f - 1.2f, cy - 1.2f, 2.4f, 2.4f);
        }
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        isHovered_ = true;
        repaint();
    }
    void mouseExit(const juce::MouseEvent&) override
    {
        isHovered_ = false;
        repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        isDragging_ = true;
        dragStartScreen_ = e.getScreenPosition();
        if (onDragStart)
            onDragStart();
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!isDragging_)
            return;
        const auto cur = e.getScreenPosition();
        const int delta = isVertical_ ? (cur.x - dragStartScreen_.x) : (cur.y - dragStartScreen_.y);
        if (onDragDelta)
            onDragDelta(delta);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        isDragging_ = false;
        repaint();
    }

  private:
    bool isVertical_ = true;
    bool isHovered_ = false;
    bool isDragging_ = false;
    juce::Point<int> dragStartScreen_;
};

class PatternView::EdgeDockOpenButton final : public juce::Button
{
  public:
    enum class Edge
    {
        Left,
        Right,
        Bottom
    };

    EdgeDockOpenButton(Edge edge, const juce::String& tooltip) : juce::Button("EdgeDockOpen"), edge_(edge)
    {
        setTooltip(tooltip);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setLabels(juce::StringArray labels)
    {
        if (labels_ != labels)
        {
            labels_ = std::move(labels);
            repaint();
        }
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour(down ? Palette::panelHeader.brighter(0.18f)
                         : (highlighted ? Palette::panelHeader.brighter(0.08f) : Palette::panelBackground));
        g.fillRect(b);

        g.setColour(Palette::gridLine);
        if (edge_ == Edge::Left)
            g.drawVerticalLine(getWidth() - 1, 0.0f, b.getHeight());
        else if (edge_ == Edge::Right)
            g.drawVerticalLine(0, 0.0f, b.getHeight());
        else
            g.drawHorizontalLine(0, 0.0f, b.getWidth());

        const float cx = b.getCentreX();
        const float cy = (edge_ == Edge::Bottom) ? b.getCentreY() : 14.0f;
        const float r = 3.8f;
        juce::Path p;
        if (edge_ == Edge::Left)
        {
            p.startNewSubPath(cx - r * 0.45f, cy - r);
            p.lineTo(cx + r * 0.55f, cy);
            p.lineTo(cx - r * 0.45f, cy + r);
        }
        else if (edge_ == Edge::Right)
        {
            p.startNewSubPath(cx + r * 0.45f, cy - r);
            p.lineTo(cx - r * 0.55f, cy);
            p.lineTo(cx + r * 0.45f, cy + r);
        }
        else
        {
            p.startNewSubPath(cx - r, cy + r * 0.45f);
            p.lineTo(cx, cy - r * 0.55f);
            p.lineTo(cx + r, cy + r * 0.45f);
        }
        g.setColour(highlighted ? Palette::text : Palette::textDim.brighter(0.15f));
        g.strokePath(p, juce::PathStrokeType(1.65f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

        if ((edge_ == Edge::Left || edge_ == Edge::Right) && !labels_.isEmpty())
        {
            const juce::String joined = labels_.joinIntoString("  |  ");
            juce::Graphics::ScopedSaveState ss(g);
            g.addTransform(
                juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, cx, b.getCentreY() + 10.0f));
            g.setFont(Typography::bold(11.0f));
            g.setColour((highlighted || externalHighlight_) ? Palette::text : Palette::textDim);
            const int span = std::max(80, getHeight() - 40);
            g.drawText(joined, static_cast<int>(cx) - span / 2, static_cast<int>(b.getCentreY() + 10.0f) - 10, span, 20,
                       juce::Justification::centred, true);
        }

        if (externalHighlight_)
        {
            g.setColour(Palette::accent.withAlpha(0.28f));
            g.fillRect(b);
            g.setColour(Palette::accent);
            g.drawRect(b.reduced(1.0f), 2.0f);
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

  private:
    Edge edge_;
    juce::StringArray labels_;
    bool externalHighlight_ = false;
};

PatternView::PatternView(Song& song, AudioEngine& engine, StretchCache& stretchCache)
    : song_(song), engine_(engine), stretchCache_(stretchCache)
{
    setWantsKeyboardFocus(true);

    if (song_.patterns().empty())
        currentPattern_ = song_.addPattern("Unnamed Song", 1);
    else
        currentPattern_ = song_.patterns().front().id;

    if (!song_.samples().empty())
        activeSample_ = song_.samples().front().id;

    // Toolbar setup
    openProjectButton_.setFlat(true);
    openProjectButton_.setTooltip("Open Project (Cmd+O) - click arrow for Recent Projects");
    openProjectButton_.onClick = [this]()
    {
        if (onOpenProject_)
            onOpenProject_();
    };
    openProjectButton_.setOnDropdownClick([this](juce::Rectangle<int> screenBounds)
    {
        if (onOpenRecentMenu_)
            onOpenRecentMenu_(screenBounds);
    });
    addAndMakeVisible(openProjectButton_);

    saveButton_.setFlat(true);
    saveButton_.setTooltip("Save Project (Cmd+S)");
    saveButton_.onClick = [this]()
    {
        if (onSaveProject_)
            onSaveProject_();
    };
    addAndMakeVisible(saveButton_);

    saveAsButton_.setFlat(true);
    saveAsButton_.setTooltip("Save Project As... (Cmd+Shift+S)");
    saveAsButton_.onClick = [this]()
    {
        if (onSaveProjectAs_)
            onSaveProjectAs_();
    };
    addAndMakeVisible(saveAsButton_);

    // Per-dock reopen buttons (sleek vector chevron strips along the edge when collapsed)
    leftDockOpenBtn_ = std::make_unique<EdgeDockOpenButton>(EdgeDockOpenButton::Edge::Left, "Open Left Dock");
    leftDockOpenBtn_->onClick = [this]()
    {
        showLeftDock_ = true;
        resized();
    };
    addChildComponent(leftDockOpenBtn_.get());

    rightDockOpenBtn_ = std::make_unique<EdgeDockOpenButton>(EdgeDockOpenButton::Edge::Right, "Open Right Dock");
    rightDockOpenBtn_->onClick = [this]()
    {
        showRightDock_ = true;
        resized();
    };
    addChildComponent(rightDockOpenBtn_.get());

    bottomDockOpenBtn_ = std::make_unique<EdgeDockOpenButton>(EdgeDockOpenButton::Edge::Bottom, "Open Bottom Dock (B)");
    bottomDockOpenBtn_->onClick = [this]() { setDockVisible(true); };
    addChildComponent(bottomDockOpenBtn_.get());

    // Song Title (placed above Track Controls in HeaderCorner)
    patternTitle_.setFont(Typography::heading(true));
    patternTitle_.setColour(juce::Label::textColourId, Palette::tone(0xffeeeef5));
    patternTitle_.setJustificationType(juce::Justification::centredLeft);
    patternTitle_.setEditable(false, true, false);
    patternTitle_.setTooltip("Song Name (Double-click to rename)");
    patternTitle_.onTextChange = [this]()
    {
        const juce::String newName = patternTitle_.getText().trim();
        if (newName.isNotEmpty())
        {
            if (onPushUndo_)
                onPushUndo_();
            song_.renamePattern(currentPattern_, newName.toStdString());
            if (onSongRenamed_)
                onSongRenamed_(newName);
        }
    };
    addAndMakeVisible(patternTitle_);

    // Quick one-click Grid Snap segmented bar (Off, 1B, 1/2, 1/4, 1/8, 1/16, 1/32)
    rasterLabel_.setFont(Typography::bold(12.0f));
    rasterLabel_.setColour(juce::Label::textColourId, Palette::textDim);
    rasterLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(rasterLabel_);

    static constexpr std::array<const char*, 7> kRasterLabels = {"Off", "1B", "1/2", "1/4", "1/8", "1/16", "1/32"};
    static constexpr std::array<const char*, 7> kRasterTooltips = {
        "Grid Off (free placement)", "Grid: 1 Bar", "Grid: 1/2 Note", "Grid: 1/4 Note (Beat)",
        "Grid: 1/8 Note",            "Grid: 1/16 Note", "Grid: 1/32 Note"};
    for (std::size_t i = 0; i < rasterButtons_.size(); ++i)
    {
        auto& btn = rasterButtons_[i];
        btn.setButtonText(kRasterLabels[i]);
        btn.setTooltip(kRasterTooltips[i]);
        btn.setClickingTogglesState(false);
        btn.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        btn.setColour(juce::TextButton::buttonOnColourId, Palette::accent.withAlpha(0.32f));
        btn.setColour(juce::TextButton::textColourOffId, Palette::textDim);
        btn.setColour(juce::TextButton::textColourOnId, Palette::text);
        const int stepsVal = kRasterOptions[i];
        btn.onClick = [this, stepsVal]() { setRasterSteps(stepsVal); };
        addAndMakeVisible(btn);
    }
    setRasterSteps(2); // Default 1/16

    // Add Track dropdown button (Audio Track / MIDI Track / Track Folder)
    addTrackButton_.setTooltip("Add a new Audio Track, MIDI Track, or Track Folder");
    addTrackButton_.onClick = [this]()
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Add Audio Track");
        menu.addItem(2, "Add MIDI Track");
        menu.addSeparator();
        menu.addItem(3, "Add Track Folder");
        juce::Component::SafePointer<PatternView> safeThis(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addTrackButton_),
                           [safeThis](int res)
                           {
                               if (safeThis == nullptr)
                                   return;
                               if (res == 1)
                                   safeThis->addTrack();
                               else if (res == 2)
                                   safeThis->addMidiTrack();
                               else if (res == 3 && safeThis->trackHeaders_ != nullptr)
                                   safeThis->trackHeaders_->createEmptyFolder();
                           });
    };
    addAndMakeVisible(addTrackButton_);

    // Kept hidden (merged into + Track menu)
    addMidiTrackButton_.setVisible(false);

    // Compact Edit Modes menu button (Auto-Crossfade, Envelope Lock, Ripple Edit)
    optionsButton_.setButtonText("Edit Modes " + juce::String::fromUTF8("\xe2\x96\xbe"));
    optionsButton_.setTooltip("Edit Modes (Auto-Crossfade, Envelope Lock, Ripple Edit)");
    optionsButton_.onClick = [this]()
    {
        juce::PopupMenu menu;
        menu.addItem(1, "Auto-Crossfade", true, song_.autoCrossfadeEnabled());
        menu.addItem(2, "Envelope Lock", true, song_.envelopeLockEnabled());
        menu.addItem(3, "Ripple Edit", true, song_.rippleEditEnabled());

        juce::Component::SafePointer<PatternView> safeThis(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&optionsButton_),
                           [safeThis](int res)
                           {
                               if (safeThis == nullptr)
                                   return;
                               if (res == 1)
                               {
                                   const bool on = !safeThis->song_.autoCrossfadeEnabled();
                                   safeThis->song_.setAutoCrossfadeEnabled(on);
                                   safeThis->syncToolbarTogglesFromSong();
                                   safeThis->publishSnapshotQuick();
                                   if (safeThis->grid_ != nullptr)
                                       safeThis->grid_->repaint();
                                   if (safeThis->onShowToast_)
                                       safeThis->onShowToast_(on ? "Auto-Crossfade: ON" : "Auto-Crossfade: OFF");
                               }
                               else if (res == 2)
                               {
                                   const bool on = !safeThis->song_.envelopeLockEnabled();
                                   safeThis->song_.setEnvelopeLockEnabled(on);
                                   safeThis->syncToolbarTogglesFromSong();
                                   if (safeThis->onShowToast_)
                                       safeThis->onShowToast_(on ? "Envelope Lock: ON" : "Envelope Lock: OFF");
                               }
                               else if (res == 3)
                               {
                                   const bool on = !safeThis->song_.rippleEditEnabled();
                                   safeThis->song_.setRippleEditEnabled(on);
                                   safeThis->syncToolbarTogglesFromSong();
                                   if (safeThis->onShowToast_)
                                       safeThis->onShowToast_(on ? "Ripple Edit: ON" : "Ripple Edit: OFF");
                               }
                           });
    };
    addAndMakeVisible(optionsButton_);

    // Follow Playhead Toggle
    followToggle_.setFlat(true);
    followToggle_.setActiveColour(juce::Colour(0xff60a5fa));
    followToggle_.setClickingTogglesState(true);
    followToggle_.setToggleState(followPlayhead_, juce::dontSendNotification);
    followToggle_.setTooltip("Toggle Playhead Follow (Auto-Scroll) (F)");
    followToggle_.onClick = [this]()
    {
        setFollowPlayhead(followToggle_.getToggleState());
        if (onShowToast_)
            onShowToast_(followPlayhead_ ? "Playhead Follow: ON" : "Playhead Follow: OFF");
    };
    addAndMakeVisible(followToggle_);

    // Virtual MIDI Keyboard Toggle
    virtualKeyboardBtn_.setFlat(true);
    virtualKeyboardBtn_.setActiveColour(juce::Colour(0xff38bdf8));
    virtualKeyboardBtn_.setClickingTogglesState(false);
#if JUCE_MAC
    virtualKeyboardBtn_.setTooltip("Toggle Virtual MIDI Keyboard (Cmd+K)");
#else
    virtualKeyboardBtn_.setTooltip("Toggle Virtual MIDI Keyboard (Ctrl+K)");
#endif
    virtualKeyboardBtn_.onClick = [this]()
    {
        if (onToggleVirtualKeyboard_)
            onToggleVirtualKeyboard_();
    };
    addAndMakeVisible(virtualKeyboardBtn_);

    // Edit Tool & Action buttons
    for (auto* toolBtn : {&selectToolButton_, &paintToolButton_, &eraseToolButton_, &splitButton_})
    {
        toolBtn->setFlat(true);
        toolBtn->setActiveColour(juce::Colour(0xff38bdf8));
    }

    selectToolButton_.setTooltip("Select / Move Tool (V)");
    selectToolButton_.onClick = [this]() { setActiveTool(PatternGrid::EditTool::Select); };
    addAndMakeVisible(selectToolButton_);

    paintToolButton_.setTooltip("Paint / Draw Tool: Drag horizontally to paint loop regions (P)");
    paintToolButton_.onClick = [this]() { setActiveTool(PatternGrid::EditTool::Paint); };
    addAndMakeVisible(paintToolButton_);

    eraseToolButton_.setTooltip("Erase Tool: Click or drag to erase clips (E)");
    eraseToolButton_.onClick = [this]() { setActiveTool(PatternGrid::EditTool::Erase); };
    addAndMakeVisible(eraseToolButton_);

    splitButton_.setTooltip("Split Tool (S): Click any clip on the grid to slice it");
    splitButton_.onClick = [this]() { setActiveTool(PatternGrid::EditTool::Split); };
    addAndMakeVisible(splitButton_);

    joinButton_.setFlat(true);
    joinButton_.setTooltip("Join Selected Clips on the Same Track (J)");
    joinButton_.onClick = [this]()
    {
        if (grid_ != nullptr && grid_->selectedClips().size() >= 2)
            clipsJoinRequested(grid_->selectedClips());
    };
    addAndMakeVisible(joinButton_);

    markerButton_.setFlat(true);
    markerButton_.setTooltip("Add Timeline Marker at Playhead (M)");
    markerButton_.onClick = [this]()
    {
        if (grid_ != nullptr)
        {
            const double mStep = (grid_->playheadStep() >= 0.0)
                                     ? grid_->playheadStep()
                                     : std::max(0.0, static_cast<double>(grid_->cursorStep()));
            markerAddRequested(mStep);
        }
    };
    addAndMakeVisible(markerButton_);

    // Auto-Crossfade / Envelope Lock / Ripple Edit Toolbar Toggles
    auto setupModeToggle = [this](IconButton& btn, const juce::String& tooltip, bool initial)
    {
        btn.setFlat(true);
        btn.setActiveColour(juce::Colour(0xffa78bfa));
        btn.setClickingTogglesState(true);
        btn.setToggleState(initial, juce::dontSendNotification);
        btn.setTooltip(tooltip);
        addAndMakeVisible(btn);
    };

    setupModeToggle(autoCrossfadeToggle_, "Auto-Crossfade: Automatically crossfade overlapping clips on the same track",
                    song_.autoCrossfadeEnabled());
    autoCrossfadeToggle_.onClick = [this]()
    {
        const bool on = autoCrossfadeToggle_.getToggleState();
        song_.setAutoCrossfadeEnabled(on);
        publishSnapshotQuick();
        if (grid_ != nullptr)
            grid_->repaint();
        if (onShowToast_)
            onShowToast_(on ? "Auto-Crossfade: ON" : "Auto-Crossfade: OFF");
    };

    setupModeToggle(envLockToggle_, "Envelope Lock: Move and reverse automation/envelope curves together with clips",
                    song_.envelopeLockEnabled());
    envLockToggle_.onClick = [this]()
    {
        const bool on = envLockToggle_.getToggleState();
        song_.setEnvelopeLockEnabled(on);
        if (onShowToast_)
            onShowToast_(on ? "Envelope Lock: ON" : "Envelope Lock: OFF");
    };

    setupModeToggle(rippleEditToggle_, "Ripple Edit: Deleting a clip automatically shifts downstream clips earlier",
                    song_.rippleEditEnabled());
    rippleEditToggle_.onClick = [this]()
    {
        const bool on = rippleEditToggle_.getToggleState();
        song_.setRippleEditEnabled(on);
        if (onShowToast_)
            onShowToast_(on ? "Ripple Edit: ON" : "Ripple Edit: OFF");
    };

    waveScaleLabel_.setFont(Typography::bold(11.0f));
    waveScaleLabel_.setColour(juce::Label::textColourId, Palette::textDim);
    waveScaleLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(waveScaleLabel_);

    waveScaleSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    waveScaleSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    waveScaleSlider_.setRange(0.5, 4.0, 0.05);
    waveScaleSlider_.setValue(1.0, juce::dontSendNotification);
    waveScaleSlider_.setDoubleClickReturnValue(true, 1.0);
    waveScaleSlider_.setTooltip("Waveform Display Size (0.5x - 4.0x, double-click to reset to 1.0x)");
    waveScaleSlider_.onValueChange = [this]()
    {
        if (grid_ != nullptr)
            grid_->setWaveformDisplayGain(static_cast<float>(waveScaleSlider_.getValue()));
    };
    addAndMakeVisible(waveScaleSlider_);

    // Multi-purpose Bottom Dock Panel (Explorer / Properties / Mixer / FX)
    dockPanel_ = std::make_unique<BottomDockPanel>(
        song_, engine_, stretchCache_, currentPattern_,
        [this](SampleId id)
        {
            activeSample_ = id;
            updateSampleSelector();
            republish();
        },
        [this]()
        {
            if (trackHeaders_ != nullptr)
                trackHeaders_->updateFromModel();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            publishSnapshotQuick();
            republish();
            if (grid_ != nullptr)
                grid_->repaint();
        });
    dockPanel_->explorer().setOnAddToNewTrack([this](const juce::String& filePath, SampleKind kind)
                                              { importAndAssignToTrack(filePath, -1, 0, false, kind); });
    dockPanel_->pianoRoll().setOnPushUndo(
        [this]()
        {
            if (onPushUndo_)
                onPushUndo_();
        });
    dockPanel_->onCollapseRequested = [this]() { setDockVisible(false); };
    dockPanel_->onRevealRequested = [this]() { setDockVisible(true); };
    dockPanel_->onLeftCollapseRequested = [this]()
    {
        showLeftDock_ = false;
        resized();
    };
    dockPanel_->onLeftRevealRequested = [this]()
    {
        showLeftDock_ = true;
        resized();
    };
    dockPanel_->onRightCollapseRequested = [this]()
    {
        showRightDock_ = false;
        resized();
    };
    dockPanel_->onRightRevealRequested = [this]()
    {
        showRightDock_ = true;
        resized();
    };
    dockPanel_->onAllTabsDetached = [this]() { setDockVisible(false); };
    dockPanel_->onDockStateChanged = [this]()
    {
        resized();
        if (onDockStateChanged_)
            onDockStateChanged_();
    };
    if (auto* leftDock = dockPanel_->leftDockComponent())
        addChildComponent(leftDock);
    if (auto* rightDock = dockPanel_->rightDockComponent())
        addChildComponent(rightDock);
    dockPanel_->pianoRoll().onTrackSoloChanged = [this](int track)
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
        {
            if (track >= 0 && track < static_cast<int>(pat->tracks.size()))
            {
                const auto& trk = pat->tracks[static_cast<std::size_t>(track)];
                engine_.sequencer().setTrackMix(track, trk.mix.volume, trk.mix.pan, trk.muted, trk.solo);
            }
        }
        if (trackHeaders_ != nullptr)
            trackHeaders_->updateFromModel();
        if (masterBusLane_ != nullptr)
            masterBusLane_->updateButtonStates();
        if (dockPanel_ != nullptr)
            dockPanel_->mixer().refreshFromModel();
        publishSnapshotQuick();
    };
    dockPanel_->pianoRoll().onSeekRequested = [this](int step) { playheadSeekRequested(step); };
    dockPanel_->mixer().onTrackMixChanged = [this](int track)
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
        {
            if (track >= 0 && track < static_cast<int>(pat->tracks.size()))
            {
                const auto& trk = pat->tracks[static_cast<std::size_t>(track)];
                engine_.sequencer().setTrackMix(track, trk.mix.volume, trk.mix.pan, trk.muted, trk.solo);
            }
        }
        if (trackHeaders_ != nullptr)
            trackHeaders_->updateFromModel();
        if (masterBusLane_ != nullptr)
            masterBusLane_->updateButtonStates();
        publishSnapshotQuick();
    };
    dockPanel_->mixer().onOpenAudioSettings = [this]()
    {
        if (onOpenAudioSettings_)
            onOpenAudioSettings_();
    };
    dockPanel_->mixer().onTrackFxClicked = [this](int track) { openTrackFxDialog(track); };
    dockPanel_->mixer().onTrackFxBypass = [this](int track) { toggleTrackFxBypass(track); };
    dockPanel_->mixer().onTrackInstrumentClicked = [this](int track, bool forcePicker)
    { openTrackInstrumentPicker(track, forcePicker); };
    dockPanel_->mixer().onFxChainModified = [this]()
    {
        if (onPushUndo_)
            onPushUndo_();
        if (trackHeaders_ != nullptr)
            trackHeaders_->updateFromModel();
        if (masterBusLane_ != nullptr)
            masterBusLane_->updateButtonStates();
        if (dockPanel_ != nullptr)
            dockPanel_->fxRack().refreshFromModel();
        republish();
    };
    dockPanel_->mixer().onTracksSelected = [this](const std::unordered_set<int>& tracks, int primary)
    {
        if (trackHeaders_ != nullptr)
            trackHeaders_->setSelectedTracks(tracks, primary);
        syncActiveMidiTrack(primary);
        if (dockPanel_ != nullptr)
            dockPanel_->selectTracks(tracks, primary);
        if (primary >= 0)
            jumpToTrack(primary);
    };
    dockPanel_->mixer().onTrackSelected = [this](int track)
    {
        if (trackHeaders_ != nullptr && trackHeaders_->selectedTracks().size() <= 1)
            trackHeaders_->setSelectedTrack(track);
        syncActiveMidiTrack(track);
        if (dockPanel_ != nullptr && trackHeaders_ != nullptr)
            dockPanel_->selectTracks(trackHeaders_->selectedTracks(), track);
        jumpToTrack(track);
    };
    dockPanel_->properties().onPushUndo = [this]()
    {
        if (onPushUndo_)
            onPushUndo_();
    };
    dockPanel_->waveEditor().onPushUndo = [this]()
    {
        if (onPushUndo_)
            onPushUndo_();
    };
    dockPanel_->waveEditor().onShowToast = [this](const juce::String& msg)
    {
        if (onShowToast_)
            onShowToast_(msg);
    };
    dockPanel_->waveEditor().getTimelinePlayheadStep = [this]() -> double
    {
        return (grid_ != nullptr) ? grid_->playheadStep() : 0.0;
    };
    dockPanel_->waveEditor().onTrackCreated = [this](int newTrackIdx)
    {
        updateSampleSelector();
        if (trackHeaders_ != nullptr)
            trackHeaders_->updateFromModel();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        publishSnapshotQuick();
        republish();
        resized();
        if (grid_ != nullptr)
            grid_->repaint();
        if (newTrackIdx >= 0)
            jumpToTrack(newTrackIdx);
    };
    dockPanel_->mixer().onMasterFxClicked = [this]() { openMasterFxDialog(); };
    dockPanel_->mixer().onMasterFxBypass = [this]() { toggleMasterFxBypass(); };
    dockPanel_->mixer().onAddBus = [this]()
    {
        if (onPushUndo_)
            onPushUndo_();
        const int newIdx = song_.addBusToPattern(currentPattern_);
        if (newIdx >= 0)
        {
            syncAllTrackMixes();
            if (auto* pat = song_.findPattern(currentPattern_))
                engine_.pluginHost().syncFromPattern(*pat);
            if (dockPanel_ != nullptr)
            {
                setDockVisible(true);
                dockPanel_->refreshFromModel();
                dockPanel_->revealTab(BottomDockPanel::Tab::Mixer);
                dockPanel_->mixer().setSelectedBus(newIdx);
            }
            publishSnapshotQuick();
            if (onShowToast_)
                onShowToast_("Added Bus " + juce::String(newIdx + 1));
        }
    };
    dockPanel_->mixer().onDeleteBus = [this](int busIndex)
    {
        if (onPushUndo_)
            onPushUndo_();
        if (song_.removeBusFromPattern(currentPattern_, busIndex))
        {
            syncAllTrackMixes();
            if (auto* pat = song_.findPattern(currentPattern_))
                engine_.pluginHost().syncFromPattern(*pat);
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            publishSnapshotQuick();
            if (onShowToast_)
                onShowToast_("Deleted Bus " + juce::String(busIndex + 1));
        }
    };
    dockPanel_->mixer().onBusMixChanged = [this](int busIndex)
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
        {
            if (busIndex >= 0 && busIndex < static_cast<int>(pat->buses.size()))
            {
                const auto& b = pat->buses[static_cast<std::size_t>(busIndex)];
                engine_.sequencer().setBusMix(busIndex, b.mix.volume, b.mix.pan, b.muted, b.solo);
            }
        }
        publishSnapshotQuick();
    };
    dockPanel_->mixer().onBusFxClicked = [this](int busIndex)
    {
        if (dockPanel_ != nullptr)
        {
            setDockVisible(true);
            dockPanel_->showBusFx(busIndex);
        }
    };
    dockPanel_->mixer().onBusFxBypass = [this](int busIndex)
    {
        auto* pat = song_.findPattern(currentPattern_);
        if (pat == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pat->buses.size()))
            return;
        auto& chain = pat->buses[static_cast<std::size_t>(busIndex)].fxChain;
        if (chain.empty())
            return;
        if (onPushUndo_)
            onPushUndo_();
        const bool allBypassed =
            std::all_of(chain.begin(), chain.end(), [](const PluginSlot& s) { return s.bypassed; });
        for (auto& s : chain)
            s.bypassed = !allBypassed;
        engine_.pluginHost().syncFromPattern(*pat);
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        publishSnapshotQuick();
    };
    dockPanel_->mixer().onTrackOutputBusChanged = [this](int trackIndex, int busIndex)
    {
        if (onPushUndo_)
            onPushUndo_();
        if (song_.setTrackOutputBus(currentPattern_, trackIndex, busIndex))
        {
            engine_.sequencer().setTrackOutputBus(trackIndex, busIndex);
            publishSnapshotQuick();
        }
    };
    auto createBusForTracks = [this](const std::vector<int>& trackIndices)
    {
        if (onPushUndo_)
            onPushUndo_();
        const int newIdx = song_.addBusToPattern(currentPattern_);
        if (newIdx >= 0)
        {
            for (int ti : trackIndices)
            {
                if (song_.setTrackOutputBus(currentPattern_, ti, newIdx))
                    engine_.sequencer().setTrackOutputBus(ti, newIdx);
            }
            syncAllTrackMixes();
            if (auto* pat = song_.findPattern(currentPattern_))
                engine_.pluginHost().syncFromPattern(*pat);
            if (dockPanel_ != nullptr)
            {
                setDockVisible(true);
                dockPanel_->refreshFromModel();
                dockPanel_->revealTab(BottomDockPanel::Tab::Mixer);
                dockPanel_->mixer().setSelectedBus(newIdx);
            }
            publishSnapshotQuick();
            republish();
        }
    };
    auto routeTracksToBus = [this](const std::vector<int>& trackIndices, int busIndex)
    {
        if (trackIndices.empty())
            return;
        if (onPushUndo_)
            onPushUndo_();
        bool changed = false;
        for (int ti : trackIndices)
        {
            if (song_.setTrackOutputBus(currentPattern_, ti, busIndex))
            {
                engine_.sequencer().setTrackOutputBus(ti, busIndex);
                changed = true;
            }
        }
        if (changed)
        {
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            publishSnapshotQuick();
            republish();
        }
    };
    dockPanel_->mixer().onCreateBusForTracks = createBusForTracks;
    dockPanel_->mixer().onRouteTracksToBus = routeTracksToBus;
    dockPanel_->mixer().onMasterMixChanged = [this]()
    {
        if (masterBusLane_ != nullptr)
            masterBusLane_->updateButtonStates();
    };
    dockPanel_->mixer().onMuteAll = [this](bool muted)
    {
        if (auto* pat = song_.findPattern(currentPattern_))
        {
            for (auto& trk : pat->tracks)
                trk.muted = muted;
            syncAllTrackMixes();
            if (trackHeaders_ != nullptr)
                trackHeaders_->updateFromModel();
            if (masterBusLane_ != nullptr)
                masterBusLane_->updateButtonStates();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            publishSnapshotQuick();
        }
    };
    dockPanel_->mixer().onSoloAll = [this](bool soloed)
    {
        if (auto* pat = song_.findPattern(currentPattern_))
        {
            for (auto& trk : pat->tracks)
                trk.solo = soloed;
            syncAllTrackMixes();
            if (trackHeaders_ != nullptr)
                trackHeaders_->updateFromModel();
            if (masterBusLane_ != nullptr)
                masterBusLane_->updateButtonStates();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            publishSnapshotQuick();
        }
    };
    dockPanel_->fxRack().onPushUndo = [this]()
    {
        if (onPushUndo_)
            onPushUndo_();
    };
    dockPanel_->fxRack().onChainModified = [this]()
    {
        if (trackHeaders_ != nullptr)
            trackHeaders_->updateFromModel();
        if (masterBusLane_ != nullptr)
            masterBusLane_->updateButtonStates();
        if (dockPanel_ != nullptr)
            dockPanel_->mixer().refreshFromModel();
        if (grid_ != nullptr)
            grid_->repaint();
        publishSnapshotQuick();
    };
    dockPanel_->fxRack().onJumpToTrack = [this](int track) { jumpToTrack(track); };
    dockPanel_->fxRack().onJumpToClip = [this](ClipId clipId) { jumpToClip(clipId); };
    addAndMakeVisible(dockPanel_.get());

    // Grid & Track headers
    trackHeaders_ = std::make_unique<TrackHeaderList>(
        song_, currentPattern_,
        [this](int track)
        {
            if (const auto* pat = song_.findPattern(currentPattern_))
            {
                if (track >= 0 && track < static_cast<int>(pat->tracks.size()))
                {
                    const auto& trk = pat->tracks[static_cast<std::size_t>(track)];
                    engine_.sequencer().setTrackMix(track, trk.mix.volume, trk.mix.pan, trk.muted, trk.solo);
                }
            }
            if (masterBusLane_ != nullptr)
                masterBusLane_->updateButtonStates();
            if (dockPanel_ != nullptr)
                dockPanel_->mixer().refreshFromModel();
            publishSnapshotQuick();
        });
    trackHeaders_->setOnAddTrack([this]() { addTrack(); });
    trackHeaders_->setOnAddMidiTrack([this]() { addMidiTrack(); });
    trackHeaders_->setOnTrackTypeChanged([this](int track, SampleKind newKind) { setTrackKind(track, newKind); });
    trackHeaders_->setOnTrackRenamed(
        [this](int, const std::string&)
        {
            if (grid_ != nullptr)
                grid_->repaint();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
        });
    trackHeaders_->setOnDuplicateTrack([this](int track) { duplicateTrack(track, false); });
    trackHeaders_->setOnDuplicateTrackShared([this](int track) { duplicateTrack(track, true); });
    trackHeaders_->setOnTrackMidiRoutingChanged(
        [this](int /*track*/)
        {
            if (auto* pat = song_.findPattern(currentPattern_))
                engine_.pluginHost().syncFromPattern(*pat);
            syncAllTrackMixes();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            publishSnapshotQuick();
            republish();
        });
    trackHeaders_->setOnDeleteTrack([this](int track) { deleteTrack(track); });
    trackHeaders_->setOnDeleteTracks([this](const std::vector<int>& tracks) { deleteTracks(tracks); });
    trackHeaders_->setOnMoveTrack([this](int from, int to) { moveTrack(from, to); });
    trackHeaders_->setOnMoveTracks([this](const std::vector<int>& tracks, int targetFolderId, int insertIdx)
                                   { moveTracks(tracks, targetFolderId, insertIdx); });
    trackHeaders_->setOnTrackProperties(
        [this](int track)
        {
            ensureDockVisible();
            if (dockPanel_ != nullptr)
                dockPanel_->showTrackProperties(track);
        });
    trackHeaders_->setOnTrackFx([this](int track) { openTrackFxDialog(track); });
    trackHeaders_->setOnTrackFxBypass([this](int track) { toggleTrackFxBypass(track); });
    trackHeaders_->setOnTrackInstrument([this](int track, bool forcePicker)
                                        { openTrackInstrumentPicker(track, forcePicker); });
    trackHeaders_->setOnTrackColorChanged(
        [this]()
        {
            if (grid_ != nullptr)
                grid_->repaint();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
        });
    trackHeaders_->setOnPushUndo(
        [this]()
        {
            if (onPushUndo_)
                onPushUndo_();
        });
    trackHeaders_->setInputChannelNamesProvider([this]() { return engine_.inputChannelNames(); });
    trackHeaders_->setInputDeviceNameProvider([this]() { return engine_.inputDeviceName(); });
    trackHeaders_->setOnOpenAudioSettings(
        [this]()
        {
            if (onOpenAudioSettings_)
                onOpenAudioSettings_();
        });
    trackHeaders_->setTrackPeakProvider(
        [this](int track) -> std::pair<float, float>
        {
            if (const auto* pat = song_.findPattern(currentPattern_))
            {
                if (track >= 0 && track < static_cast<int>(pat->tracks.size()))
                    return engine_.trackMeterLevels(pat->tracks[static_cast<std::size_t>(track)], track);
            }
            return engine_.sequencer().trackPeakLevels(track);
        });
    trackHeaders_->setOnSelectionVisualsChanged(
        [this](const std::unordered_set<int>& tracks)
        {
            if (grid_ != nullptr)
                grid_->setSelectedTracks(tracks);
        });
    trackHeaders_->setOnTracksSelected(
        [this](const std::unordered_set<int>& tracks, int primary)
        {
            syncActiveMidiTrack(primary);
            if (dockPanel_ != nullptr)
                dockPanel_->selectTracks(tracks, primary);
        });
    trackHeaders_->setOnTrackSelected(
        [this](int track, SampleId sampleId)
        {
            syncActiveMidiTrack(track);
            if (dockPanel_ != nullptr && trackHeaders_ != nullptr)
                dockPanel_->selectTracks(trackHeaders_->selectedTracks(), track);
            if (sampleId.isValid())
            {
                activeSample_ = sampleId;
                updateSampleSelector();
            }
        });
    trackHeaders_->setOnFileDropped([this](const juce::String& filePath, int track)
                                    { fileDroppedOnTrack(filePath, track); });
    trackHeaders_->setOnFoldersChanged([this]()
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
            engine_.pluginHost().syncFromPattern(*pat);
        syncAllTrackMixes();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        if (grid_ != nullptr)
            grid_->repaint();
        republish();
        resized();
    });
    trackHeaders_->setOnCreateBusForTracks([this](const std::vector<int>& trackIndices)
    {
        if (dockPanel_ != nullptr && dockPanel_->mixer().onCreateBusForTracks)
            dockPanel_->mixer().onCreateBusForTracks(trackIndices);
    });
    trackHeaders_->setOnRouteTracksToBus([this](const std::vector<int>& trackIndices, int busIndex)
    {
        if (dockPanel_ != nullptr && dockPanel_->mixer().onRouteTracksToBus)
            dockPanel_->mixer().onRouteTracksToBus(trackIndices, busIndex);
    });
    trackHeaders_->onMouseWheel = [this](const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
    {
        if (gridViewport_ != nullptr)
            gridViewport_->mouseWheelMove(e, wheel);
    };
    trackHeaders_->onMarqueeStart = [this](const juce::MouseEvent& e)
    {
        if (grid_ != nullptr)
        {
            const auto gridPt = grid_->getLocalPoint(trackHeaders_.get(), e.getPosition());
            grid_->startMarquee(gridPt, e.mods);
        }
    };
    trackHeaders_->onMarqueeDrag = [this](const juce::MouseEvent& e)
    {
        if (grid_ != nullptr)
        {
            const auto gridPt = grid_->getLocalPoint(trackHeaders_.get(), e.getPosition());
            grid_->updateMarquee(gridPt);
        }
    };
    trackHeaders_->onMarqueeEnd = [this](const juce::MouseEvent&)
    {
        if (grid_ != nullptr)
            grid_->finishMarquee();
    };

    trackHeadersViewport_ = std::make_unique<juce::Viewport>();
    trackHeadersViewport_->setViewedComponent(trackHeaders_.get(), false);
    trackHeadersViewport_->setScrollBarsShown(false, false, false, false);
    trackHeadersViewport_->addMouseListener(this, true);
    addAndMakeVisible(trackHeadersViewport_.get());

    grid_ = std::make_unique<PatternGrid>(song_, stretchCache_, currentPattern_, *this);
    grid_->onOnboardingExplorerHover = [this](bool hovered)
    {
        if (dockPanel_ != nullptr)
        {
            dockPanel_->setTabHighlighted(BottomDockPanel::Tab::Explorer, hovered);
            const auto zone = dockPanel_->tabZone(BottomDockPanel::Tab::Explorer);
            if (leftDockOpenBtn_ != nullptr)
                leftDockOpenBtn_->setExternalHighlight(hovered && zone == BottomDockPanel::DockZone::Left &&
                                                       !showLeftDock_);
            if (rightDockOpenBtn_ != nullptr)
                rightDockOpenBtn_->setExternalHighlight(hovered && zone == BottomDockPanel::DockZone::Right &&
                                                        !showRightDock_);
        }
    };
    grid_->onOnboardingExplorerClicked = [this]()
    {
        if (dockPanel_ != nullptr)
        {
            dockPanel_->setTabHighlighted(BottomDockPanel::Tab::Explorer, false);
            if (leftDockOpenBtn_ != nullptr)
                leftDockOpenBtn_->setExternalHighlight(false);
            if (rightDockOpenBtn_ != nullptr)
                rightDockOpenBtn_->setExternalHighlight(false);
            dockPanel_->revealTab(BottomDockPanel::Tab::Explorer);
            resized();
        }
    };
    grid_->onOnboardingAddTrackHover = [this](bool hovered)
    {
        if (highlightAddTrackBtn_ != hovered)
        {
            highlightAddTrackBtn_ = hovered;
            repaint(addTrackButton_.getBounds().expanded(6));
        }
    };
    grid_->onOnboardingAddTrackClicked = [this]()
    {
        highlightAddTrackBtn_ = false;
        repaint(addTrackButton_.getBounds().expanded(6));
        if (addTrackButton_.onClick)
            addTrackButton_.onClick();
    };
    trackHeaders_->setTrackHeight(grid_->trackHeight());
    setActiveTool(PatternGrid::EditTool::Select);

    gridViewport_ = std::make_unique<SyncViewport>();
    gridViewport_->setViewedComponent(grid_.get(), false);
    gridViewport_->onAreaChanged = [this](const juce::Rectangle<int>& area)
    {
        if (trackHeadersViewport_ != nullptr)
            trackHeadersViewport_->setViewPosition(0, area.getY());
        if (ruler_ != nullptr)
            ruler_->setScrollX(area.getX());
        if (masterBusLane_ != nullptr)
            masterBusLane_->setScrollX(area.getX());
    };
    gridViewport_->hZoomBar().onScroll = [this](double startFrac)
    {
        if (grid_ == nullptr || gridViewport_ == nullptr)
            return;
        const int targetX = juce::roundToInt(startFrac * static_cast<double>(grid_->getWidth()));
        gridViewport_->setViewPosition(targetX, gridViewport_->getViewPositionY());
    };
    gridViewport_->hZoomBar().onZoomRange = [this](double newStartFrac, double newVisFrac)
    {
        if (grid_ == nullptr || gridViewport_ == nullptr)
            return;
        const auto* pat = song_.findPattern(currentPattern_);
        const int totalSteps = std::max(1, pat != nullptr ? pat->lengthSteps() : kStepsPerBar);
        const int viewW = std::max(40, gridViewport_->getViewWidth());
        const double desiredTotalW = static_cast<double>(viewW) / std::clamp(newVisFrac, 0.02, 1.0);
        const double desiredStepW = desiredTotalW / static_cast<double>(totalSteps);
        const float targetZoomX =
            std::clamp(static_cast<float>(desiredStepW / static_cast<double>(PatternGrid::kDefaultStepWidth)),
                       StudioOneZoomCorner::kMinZoomX, StudioOneZoomCorner::kMaxZoomX);
        const double anchorStep = newStartFrac * static_cast<double>(totalSteps);
        applyZoomAtStep(targetZoomX, anchorStep, 0);
        gridViewport_->syncZoomBars();
    };
    gridViewport_->hZoomBar().onResetZoom = [this]() { resetZoom(); };

    gridViewport_->vZoomBar().onScroll = [this](double startFrac)
    {
        if (grid_ == nullptr || gridViewport_ == nullptr)
            return;
        const int targetY = juce::roundToInt(startFrac * static_cast<double>(grid_->getHeight()));
        gridViewport_->setViewPosition(gridViewport_->getViewPositionX(), targetY);
    };
    gridViewport_->vZoomBar().onZoomRange = [this](double newStartFrac, double newVisFrac)
    {
        if (grid_ == nullptr || gridViewport_ == nullptr)
            return;
        const auto* pat = song_.findPattern(currentPattern_);
        const int numTracks = std::max(1, pat != nullptr ? static_cast<int>(pat->tracks.size()) : 1);
        const int viewH = std::max(40, gridViewport_->getViewHeight());
        const double desiredTotalH = static_cast<double>(viewH) / std::clamp(newVisFrac, 0.05, 1.0);
        const double desiredTrackH = (desiredTotalH - PatternGrid::kRulerHeight) / static_cast<double>(numTracks + 1);
        const float targetZoomY = std::clamp(
            static_cast<float>(desiredTrackH / static_cast<double>(PatternGrid::kDefaultTrackHeight)), 1.0f, 2.5f);
        zoomY_ = targetZoomY;
        song_.setPatternZoom(zoomX_, zoomY_);
        gridViewport_->zoomCorner().setZoomLevels(zoomX_, zoomY_);
        grid_->setZoom(zoomX_, zoomY_);
        trackHeaders_->setTrackHeight(grid_->trackHeight());
        resized();
        const int targetY = juce::roundToInt(newStartFrac * static_cast<double>(grid_->getHeight()));
        gridViewport_->setViewPosition(gridViewport_->getViewPositionX(), std::max(0, targetY));
        gridViewport_->syncZoomBars();
    };
    gridViewport_->vZoomBar().onResetZoom = [this]() { resetZoom(); };
    gridViewport_->zoomCorner().setZoomLevels(zoomX_, zoomY_);
    gridViewport_->zoomCorner().onZoomXChanged = [this](float newZoomX)
    {
        const auto anchor =
            gridViewport_ != nullptr ? gridViewport_->getViewArea().getCentre() : juce::Point<int>(0, 0);
        applyZoom(newZoomX, zoomY_, anchor);
    };
    gridViewport_->zoomCorner().onZoomYChanged = [this](float newZoomY)
    {
        const auto anchor =
            gridViewport_ != nullptr ? gridViewport_->getViewArea().getCentre() : juce::Point<int>(0, 0);
        applyZoom(zoomX_, newZoomY, anchor);
    };
    gridViewport_->zoomCorner().onZoomIn = [this]() { zoomIn(); };
    gridViewport_->zoomCorner().onZoomOut = [this]() { zoomOut(); };
    gridViewport_->zoomCorner().onTrackHeightIn = [this]() { trackHeightIn(); };
    gridViewport_->zoomCorner().onTrackHeightOut = [this]() { trackHeightOut(); };
    gridViewport_->zoomCorner().onResetZoom = [this]() { resetZoom(); };
    gridViewport_->zoomCorner().onZoomDelta = [this](float dx, float dy)
    { applyZoom(zoomX_ * dx, zoomY_ * dy, {getWidth() / 2, 0}); };
    addAndMakeVisible(gridViewport_.get());

    headerCorner_ = std::make_unique<HeaderCorner>();
    headerCorner_->onScrollY = [this](float deltaY)
    {
        if (gridViewport_ != nullptr && deltaY != 0.0f)
        {
            const int currentY = gridViewport_->getViewPositionY();
            int dy = juce::roundToInt(-deltaY * 60.0f);
            if (dy == 0 && deltaY != 0.0f)
                dy = (deltaY > 0.0f ? -1 : 1);
            gridViewport_->setViewPosition(gridViewport_->getViewPositionX(), currentY + dy);
        }
    };
    addAndMakeVisible(headerCorner_.get());

    ruler_ = std::make_unique<PatternRuler>(*grid_, *gridViewport_);
    addAndMakeVisible(ruler_.get());

    masterBusLane_ = std::make_unique<MasterBusLane>(
        song_, engine_, *grid_, [this]() { return currentPattern_; }, [this]() { openMasterFxDialog(); },
        [this]() { toggleMasterFxBypass(); }, [this]() { publishSnapshotQuick(); },
        [this]()
        {
            if (onPushUndo_)
                onPushUndo_();
        },
        [this](bool muteAll)
        {
            if (auto* pat = song_.findPattern(currentPattern_))
            {
                for (auto& trk : pat->tracks)
                    trk.muted = muteAll;
                syncAllTrackMixes();
                if (trackHeaders_ != nullptr)
                    trackHeaders_->updateFromModel();
                if (masterBusLane_ != nullptr)
                    masterBusLane_->updateButtonStates();
                publishSnapshotQuick();
            }
        },
        [this](bool soloAll)
        {
            if (auto* pat = song_.findPattern(currentPattern_))
            {
                for (auto& trk : pat->tracks)
                    trk.solo = soloAll;
                syncAllTrackMixes();
                if (trackHeaders_ != nullptr)
                    trackHeaders_->updateFromModel();
                if (masterBusLane_ != nullptr)
                    masterBusLane_->updateButtonStates();
                publishSnapshotQuick();
            }
        });
    masterBusLane_->updateButtonStates();
    addAndMakeVisible(masterBusLane_.get());

    // Draggable vertical splitter between Track Controls and Clip Grid
    headerSplitter_ = std::make_unique<ResizeSplitter>(true);

    // Draggable vertical splitters for Left and Right Dock zones
    leftDockSplitter_ = std::make_unique<ResizeSplitter>(true);
    {
        auto startW = std::make_shared<int>(leftDockWidth_);
        leftDockSplitter_->onDragStart = [this, startW]() { *startW = leftDockWidth_; };
        leftDockSplitter_->onDragDelta = [this, startW](int dx)
        {
            const int maxW = std::max(220, getWidth() * 40 / 100);
            const int nextW = std::clamp(*startW + dx, 200, maxW);
            if (nextW != leftDockWidth_)
            {
                leftDockWidth_ = nextW;
                resized();
            }
        };
    }
    addChildComponent(leftDockSplitter_.get());

    rightDockSplitter_ = std::make_unique<ResizeSplitter>(true);
    {
        auto startW = std::make_shared<int>(rightDockWidth_);
        rightDockSplitter_->onDragStart = [this, startW]() { *startW = rightDockWidth_; };
        rightDockSplitter_->onDragDelta = [this, startW](int dx)
        {
            const int maxW = std::max(220, getWidth() * 40 / 100);
            const int nextW = std::clamp(*startW - dx, 200, maxW);
            if (nextW != rightDockWidth_)
            {
                rightDockWidth_ = nextW;
                resized();
            }
        };
    }
    addChildComponent(rightDockSplitter_.get());
    {
        auto startWidth = std::make_shared<int>(trackHeaderWidth_);
        headerSplitter_->onDragStart = [this, startWidth]() { *startWidth = trackHeaderWidth_; };
        headerSplitter_->onDragDelta = [this, startWidth](int dx)
        {
            const int maxW = std::min(TrackHeaderList::kMaxHeaderWidth,
                                      std::max(TrackHeaderList::kMinHeaderWidth, getWidth() - 240));
            const int nextW = std::clamp(*startWidth + dx, TrackHeaderList::kMinHeaderWidth, maxW);
            if (nextW != trackHeaderWidth_)
            {
                trackHeaderWidth_ = nextW;
                resized();
            }
        };
    }
    addAndMakeVisible(headerSplitter_.get());

    // Draggable horizontal splitter between Timeline and Sound Browser
    browserSplitter_ = std::make_unique<ResizeSplitter>(false);
    {
        auto startHeight = std::make_shared<int>(browserHeight_);
        browserSplitter_->onDragStart = [this, startHeight]() { *startHeight = browserHeight_; };
        browserSplitter_->onDragDelta = [this, startHeight](int dy)
        {
            const int maxH = std::max(140, (getHeight() - 42) * 65 / 100);
            const int nextH = std::clamp(*startHeight - dy, 110, maxH);
            if (nextH != browserHeight_)
            {
                browserHeight_ = nextH;
                resized();
            }
        };
    }
    addAndMakeVisible(browserSplitter_.get());

    const auto* initialPat = song_.findPattern(currentPattern_);
    const int initialTotalSteps = initialPat != nullptr ? initialPat->lengthSteps() : 32;
    loopStartStep_ = 0;
    loopEndStep_ = initialTotalSteps;
    if (grid_ != nullptr)
        grid_->setLoopRegion(loopStartStep_, loopEndStep_);

    updateLengthSelector();
    updateSampleSelector();
    publishSnapshotQuick();
    republish();
    startTimerHz(30);
}

PatternView::~PatternView()
{
    stopTimer();
}

void PatternView::setPattern(PatternId patternId, bool forceReload)
{
    const bool isSamePattern = !forceReload && (currentPattern_ == patternId);
    const auto savedViewPos = (gridViewport_ != nullptr) ? gridViewport_->getViewPosition() : juce::Point<int>{0, 0};

    currentPattern_ = patternId;
    activeBank_.clear();
    ++republishGeneration_;
    pasteTargetTrack_ = -1;
    pasteTargetStep_ = -1;
    const auto* pat = song_.findPattern(patternId);
    const int patSteps = pat != nullptr ? pat->lengthSteps() : song_.stepsPerBar();
    if (!isSamePattern || loopEndStep_ <= loopStartStep_)
    {
        loopStartStep_ = 0;
        loopEndStep_ = patSteps;
    }
    else
    {
        loopStartStep_ = std::clamp(loopStartStep_, 0, std::max(0, patSteps - 1));
        loopEndStep_ = std::clamp(loopEndStep_, loopStartStep_ + 1, patSteps);
    }
    trackHeaders_->setPattern(patternId);
    grid_->setPattern(patternId);
    if (grid_ != nullptr)
    {
        grid_->setLoopRegion(loopStartStep_, loopEndStep_);
        grid_->setSelectedTracks(trackHeaders_->selectedTracks());
    }
    if (onLoopRegionChanged_)
        onLoopRegionChanged_(loopStartStep_, loopEndStep_);
    if (ruler_ != nullptr)
        ruler_->repaint();
    if (!isSamePattern)
        resetPlayhead();
    updateLengthSelector();
    syncToolbarTogglesFromSong();
    trackHeaders_->updateFromModel();
    if (pat != nullptr)
        engine_.pluginHost().syncFromPattern(*pat);
    if (masterBusLane_ != nullptr)
    {
        masterBusLane_->updateButtonStates();
        masterBusLane_->repaint();
    }
    if (dockPanel_ != nullptr)
    {
        if (isSamePattern)
            dockPanel_->refreshFromModel();
        else
            dockPanel_->setPattern(patternId);
    }
    syncAllTrackMixes();
    publishSnapshotQuick();
    republish();
    resized();
    if (isSamePattern && gridViewport_ != nullptr)
    {
        gridViewport_->setViewPosition(savedViewPos);
        if (ruler_ != nullptr)
            ruler_->setScrollX(gridViewport_->getViewPositionX());
        if (masterBusLane_ != nullptr)
        {
            masterBusLane_->setScrollX(gridViewport_->getViewPositionX());
            masterBusLane_->repaint();
        }
    }
}

void PatternView::ensureDockVisible()
{
    if (!showBrowser_)
    {
        showBrowser_ = true;
        if (dockPanel_ != nullptr)
        {
            dockPanel_->setCollapsed(false);
            dockPanel_->setVisible(true);
        }
        resized();
    }
}

void PatternView::syncToolbarTogglesFromSong()
{
    autoCrossfadeToggle_.setToggleState(song_.autoCrossfadeEnabled(), juce::dontSendNotification);
    envLockToggle_.setToggleState(song_.envelopeLockEnabled(), juce::dontSendNotification);
    const bool rippleOn = song_.rippleEditEnabled();
    rippleEditToggle_.setToggleState(rippleOn, juce::dontSendNotification);
    optionsButton_.setButtonText(rippleOn ? "Ripple ON *" : "Edit Modes");
    optionsButton_.setColour(juce::TextButton::buttonColourId,
                             rippleOn ? juce::Colour(0xfff59e0b).withAlpha(0.28f) : Palette::surface);
    optionsButton_.setColour(juce::TextButton::textColourOffId,
                             rippleOn ? juce::Colour(0xfffbbf24) : Palette::text);
}

void PatternView::clipFxRequested(ClipId clipId)
{
    const Clip* clip = song_.findClip(currentPattern_, clipId);
    if (clip == nullptr)
        return;

    ensureDockVisible();
    if (dockPanel_ != nullptr)
        dockPanel_->showClipFx(clipId);
}

void PatternView::jumpToClip(ClipId clipId)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || grid_ == nullptr || gridViewport_ == nullptr)
        return;

    for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
    {
        for (const auto& c : pat->tracks[static_cast<std::size_t>(t)].clips)
        {
            if (c.id == clipId)
            {
                grid_->setSelectedClip(clipId);
                const int clipX = grid_->stepToX(c.startStep);
                const int rowY = grid_->trackRowY(t);
                const int clipY = (rowY >= 0) ? rowY : (PatternGrid::kRulerHeight + t * grid_->trackHeight());
                const int viewW = std::max(1, gridViewport_->getViewWidth());
                const int viewH = std::max(1, gridViewport_->getViewHeight());
                const int targetX = std::max(0, clipX - viewW / 4);
                const int targetY = std::max(0, clipY - viewH / 3);
                gridViewport_->setViewPosition(targetX, targetY);
                if (auto* topWin = getTopLevelComponent())
                    topWin->toFront(true);
                grid_->repaint();
                return;
            }
        }
    }
}

void PatternView::jumpToTrack(int track)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || grid_ == nullptr || gridViewport_ == nullptr)
        return;
    if (track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;

    const int rowY = grid_->trackRowY(track);
    const int trackY = (rowY >= 0) ? rowY : (PatternGrid::kRulerHeight + track * grid_->trackHeight());
    const int viewH = std::max(1, gridViewport_->getViewHeight());
    const int targetY = std::max(0, trackY - viewH / 3);
    gridViewport_->setViewPosition(gridViewport_->getViewPositionX(), targetY);
    if (auto* topWin = getTopLevelComponent())
        topWin->toFront(true);
    grid_->repaint();
}

void PatternView::handleMidiRemoteAction(MidiRemoteAction action, float value)
{
    auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || pat->tracks.empty())
        return;

    const int numTracks = static_cast<int>(pat->tracks.size());
    const int curTrack = (trackHeaders_ != nullptr && trackHeaders_->firstSelectedTrack() >= 0 &&
                          trackHeaders_->firstSelectedTrack() < numTracks)
                             ? trackHeaders_->firstSelectedTrack()
                             : 0;

    auto refreshMixUi = [&]()
    {
        syncAllTrackMixes();
        if (trackHeaders_ != nullptr)
            trackHeaders_->updateFromModel();
        if (masterBusLane_ != nullptr)
            masterBusLane_->updateButtonStates();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
    };

    switch (action)
    {
        case MidiRemoteAction::PrevTrack:
        case MidiRemoteAction::NextTrack:
        {
            const int next = std::clamp(curTrack + (action == MidiRemoteAction::NextTrack ? 1 : -1), 0, numTracks - 1);
            if (trackHeaders_ != nullptr)
                trackHeaders_->setSelectedTrack(next);
            engine_.sequencer().setSelectedTrack(next);
            if (dockPanel_ != nullptr && trackHeaders_ != nullptr)
                dockPanel_->selectTracks(trackHeaders_->selectedTracks(), next);
            jumpToTrack(next);
            break;
        }
        case MidiRemoteAction::SelectedTrackMuteToggle:
        {
            auto& trk = pat->tracks[static_cast<std::size_t>(curTrack)];
            trk.muted = !trk.muted;
            refreshMixUi();
            break;
        }
        case MidiRemoteAction::SelectedTrackSoloToggle:
        {
            auto& trk = pat->tracks[static_cast<std::size_t>(curTrack)];
            trk.solo = !trk.solo;
            refreshMixUi();
            break;
        }
        case MidiRemoteAction::SelectedTrackArmToggle:
        {
            auto& trk = pat->tracks[static_cast<std::size_t>(curTrack)];
            trk.armed = !trk.armed;
            refreshMixUi();
            publishSnapshotQuick();
            break;
        }
        case MidiRemoteAction::SelectedTrackVolume:
        {
            auto& trk = pat->tracks[static_cast<std::size_t>(curTrack)];
            trk.mix.volume = std::clamp(value, 0.0f, 1.0f);
            engine_.sequencer().setTrackVolume(curTrack, trk.mix.volume);
            if (trackHeaders_ != nullptr)
                trackHeaders_->updateFromModel();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            break;
        }
        case MidiRemoteAction::SelectedTrackPan:
        {
            auto& trk = pat->tracks[static_cast<std::size_t>(curTrack)];
            float pan = std::clamp(value * 2.0f - 1.0f, -1.0f, 1.0f);
            if (std::abs(pan) < 0.025f)
                pan = 0.0f; // Snap center CC 64 cleanly to C
            trk.mix.pan = pan;
            engine_.sequencer().setTrackPan(curTrack, trk.mix.pan);
            if (trackHeaders_ != nullptr)
                trackHeaders_->updateFromModel();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            break;
        }
        case MidiRemoteAction::MasterVolume:
        {
            const float mv = std::clamp(value, 0.0f, 1.0f);
            song_.setMasterVolume(mv);
            engine_.sequencer().setMasterVolume(mv);
            if (masterBusLane_ != nullptr)
                masterBusLane_->updateButtonStates();
            if (dockPanel_ != nullptr)
                dockPanel_->refreshFromModel();
            break;
        }
        default:
            break;
    }
}

void PatternView::clipFxBypassRequested(ClipId clipId)
{
    const Clip* clip = song_.findClip(currentPattern_, clipId);
    if (clip == nullptr || clip->fxChain.empty())
        return;

    const bool allBypassed =
        std::all_of(clip->fxChain.begin(), clip->fxChain.end(), [](const PluginSlot& s) { return s.bypassed; });
    auto nextChain = clip->fxChain;
    for (auto& s : nextChain)
        s.bypassed = !allBypassed;

    if (onPushUndo_)
        onPushUndo_();
    song_.setClipFxChain(currentPattern_, clipId, std::move(nextChain));
    if (const auto* pat = song_.findPattern(currentPattern_))
        engine_.pluginHost().syncFromPattern(*pat);
    publishSnapshotQuick();
    if (grid_ != nullptr)
        grid_->repaint();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    if (onShowToast_)
        onShowToast_(allBypassed ? "Clip FX Enabled" : "Clip FX Bypassed");
}

void PatternView::toggleTrackFxBypass(int track)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;

    const auto& trk = pat->tracks[static_cast<std::size_t>(track)];
    if (trk.fxChain.empty())
        return;

    const bool allBypassed =
        std::all_of(trk.fxChain.begin(), trk.fxChain.end(), [](const PluginSlot& s) { return s.bypassed; });
    auto nextChain = trk.fxChain;
    for (auto& s : nextChain)
        s.bypassed = !allBypassed;

    if (onPushUndo_)
        onPushUndo_();
    song_.setTrackFxChain(currentPattern_, track, std::move(nextChain));
    if (const auto* p = song_.findPattern(currentPattern_))
        engine_.pluginHost().syncFromPattern(*p);
    if (trackHeaders_ != nullptr)
        trackHeaders_->updateFromModel();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    publishSnapshotQuick();
    if (onShowToast_)
        onShowToast_(allBypassed ? ("Track " + juce::String(track + 1) + " FX Enabled")
                                 : ("Track " + juce::String(track + 1) + " FX Bypassed"));
}

void PatternView::toggleMasterFxBypass()
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || pat->masterFxChain.empty())
        return;

    const bool allBypassed = std::all_of(pat->masterFxChain.begin(), pat->masterFxChain.end(),
                                         [](const PluginSlot& s) { return s.bypassed; });
    auto nextChain = pat->masterFxChain;
    for (auto& s : nextChain)
        s.bypassed = !allBypassed;

    if (onPushUndo_)
        onPushUndo_();
    song_.setMasterFxChain(currentPattern_, std::move(nextChain));
    if (const auto* p = song_.findPattern(currentPattern_))
        engine_.pluginHost().syncFromPattern(*p);
    if (masterBusLane_ != nullptr)
        masterBusLane_->updateButtonStates();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    publishSnapshotQuick();
    if (onShowToast_)
        onShowToast_(allBypassed ? "Master FX Enabled" : "Master FX Bypassed");
}

void PatternView::openTrackFxDialog(int track)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;

    ensureDockVisible();
    if (dockPanel_ != nullptr)
        dockPanel_->showTrackFx(track);
}

void PatternView::openMasterFxDialog()
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr)
        return;

    ensureDockVisible();
    if (dockPanel_ != nullptr)
        dockPanel_->showMasterFx();
}

void PatternView::loopRegionChanged(int startStep, int endStep)
{
    loopStartStep_ = startStep;
    loopEndStep_ = endStep;
    publishSnapshotQuick();
    if (ruler_ != nullptr)
        ruler_->repaint();
    if (onLoopRegionChanged_)
        onLoopRegionChanged_(loopStartStep_, loopEndStep_);
}

void PatternView::setLoopRegion(int startStep, int endStep)
{
    const auto* pat = song_.findPattern(currentPattern_);
    const int totalSteps = pat != nullptr ? pat->lengthSteps() : song_.stepsPerBar();
    loopStartStep_ = std::clamp(startStep, 0, totalSteps);
    loopEndStep_ = (endStep <= 0) ? totalSteps : std::clamp(endStep, loopStartStep_ + 1, totalSteps);
    if (grid_ != nullptr)
        grid_->setLoopRegion(loopStartStep_, loopEndStep_);
    if (ruler_ != nullptr)
        ruler_->repaint();
    publishSnapshotQuick();
    if (onLoopRegionChanged_)
        onLoopRegionChanged_(loopStartStep_, loopEndStep_);
}

void PatternView::playheadSeekRequested(int step)
{
    const Timing timing(song_.bpm(), engine_.sampleRate(), song_.swing());
    const std::int64_t targetSample = timing.stepToSample(step);
    engine_.sequencer().requestSeek(targetSample);
    if (grid_ != nullptr)
        grid_->setPlayheadStep(static_cast<double>(step));
    if (ruler_ != nullptr)
        ruler_->repaint();
    if (followPlayhead_)
        scrollToPlayheadIfNeeded(static_cast<double>(step));
}

void PatternView::setDockVisible(bool visible)
{
    showBrowser_ = visible;
    if (dockPanel_ != nullptr)
        dockPanel_->setCollapsed(!showBrowser_);
    resized();
    if (onDockStateChanged_)
        onDockStateChanged_();
}

void PatternView::setDockHeight(int h)
{
    browserHeight_ = std::clamp(h, 140, 900);
    resized();
}

void PatternView::setLeftDockWidth(int w)
{
    leftDockWidth_ = std::clamp(w, 200, 640);
    resized();
}

void PatternView::setRightDockWidth(int w)
{
    rightDockWidth_ = std::clamp(w, 200, 640);
    resized();
}

void PatternView::setLeftDockVisible(bool visible)
{
    showLeftDock_ = visible;
    resized();
}

void PatternView::setRightDockVisible(bool visible)
{
    showRightDock_ = visible;
    resized();
}

void PatternView::setTrackHeaderWidth(int w)
{
    trackHeaderWidth_ = std::clamp(w, TrackHeaderList::kMinHeaderWidth, TrackHeaderList::kMaxHeaderWidth);
    resized();
}

void PatternView::setTopDockedTransportBar(juce::Component* bar, int height)
{
    if (topDockedTransportBar_ != nullptr && topDockedTransportBar_ != bar &&
        topDockedTransportBar_->getParentComponent() == this)
    {
        removeChildComponent(topDockedTransportBar_);
    }
    topDockedTransportBar_ = bar;
    topDockedTransportH_ = (bar != nullptr) ? std::max(0, height) : 0;
    if (topDockedTransportBar_ != nullptr)
        addAndMakeVisible(topDockedTransportBar_);
    resized();
}

void PatternView::setRasterSteps(int steps)
{
    const int valid = (steps == 0 || steps == 32 || steps == 16 || steps == 8 || steps == 4 || steps == 2 || steps == 1) ? steps : 2;
    currentRasterSteps_ = valid;
    for (std::size_t i = 0; i < rasterButtons_.size(); ++i)
        rasterButtons_[i].setToggleState(kRasterOptions[i] == valid, juce::dontSendNotification);
    if (grid_ != nullptr)
        grid_->setRasterSteps(valid);
}

void PatternView::setWaveformScale(double scale)
{
    const double clamped = std::clamp(scale, 0.5, 4.0);
    waveScaleSlider_.setValue(clamped, juce::dontSendNotification);
    if (grid_ != nullptr)
        grid_->setWaveformDisplayGain(static_cast<float>(clamped));
}

void PatternView::setFollowPlayhead(bool enabled)
{
    followPlayhead_ = enabled;
    followToggle_.setToggleState(followPlayhead_, juce::dontSendNotification);
    if (followPlayhead_ && grid_ != nullptr)
    {
        scrollToPlayheadIfNeeded(grid_->playheadStep());
    }
}

void PatternView::setVirtualKeyboardActive(bool active)
{
    virtualKeyboardBtn_.setToggleState(active, juce::dontSendNotification);
}

void PatternView::scrollToPlayheadIfNeeded(double phStep)
{
    if (gridViewport_ == nullptr || grid_ == nullptr || phStep < 0.0)
        return;

    const int phX = grid_->stepToX(phStep);
    const int viewX = gridViewport_->getViewPositionX();
    const int viewW = gridViewport_->getViewWidth();

    if (viewW <= 0)
        return;

    if (grid_->isMouseButtonDown() || (ruler_ != nullptr && ruler_->isMouseButtonDown()) ||
        gridViewport_->getHorizontalScrollBar().isMouseButtonDown() ||
        gridViewport_->getVerticalScrollBar().isMouseButtonDown())
    {
        return;
    }

    // Page-scroll: when the playhead approaches the right edge, page forward;
    // when it loops or jumps back to the left, page backward.
    if (phX >= viewX + viewW - 10 || phX < viewX)
    {
        const int targetX = std::max(0, phX - 40);
        gridViewport_->setViewPosition(targetX, gridViewport_->getViewPositionY());
    }
}

void PatternView::updateTrackHeaders()
{
    if (trackHeaders_ != nullptr)
    {
        trackHeaders_->setPattern(currentPattern_);
        trackHeaders_->updateFromModel();
        if (grid_ != nullptr)
            grid_->setSelectedTracks(trackHeaders_->selectedTracks());
    }
    if (masterBusLane_ != nullptr)
    {
        masterBusLane_->updateButtonStates();
        masterBusLane_->repaint();
    }
    if (grid_ != nullptr)
    {
        grid_->setPattern(currentPattern_);
        grid_->setLoopRegion(loopStartStep_, loopEndStep_);
        grid_->repaint();
    }
    if (ruler_ != nullptr)
        ruler_->repaint();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
}

void PatternView::addTrack()
{
    if (onPushUndo_)
        onPushUndo_();
    song_.addTrackToPattern(currentPattern_);
    trackHeaders_->updateFromModel();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    republish();
    resized();
}

void PatternView::addMidiTrack()
{
    if (onPushUndo_)
        onPushUndo_();
    const int newIdx = song_.addMidiTrackToPattern(currentPattern_);
    trackHeaders_->updateFromModel();
    if (newIdx >= 0)
    {
        trackHeaders_->setSelectedTrack(newIdx);
        syncActiveMidiTrack(newIdx);
        if (dockPanel_ != nullptr)
            dockPanel_->selectTrack(newIdx);
    }
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    republish();
    resized();
    if (onShowToast_)
        onShowToast_("Added MIDI track - click + Instrument to load a VST3/AU instrument");
}

void PatternView::openTrackInstrumentPicker(int track, bool forcePicker)
{
    auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;
    const auto& trk = pat->tracks[static_cast<std::size_t>(track)];
    if (!trk.isMidi())
        return;

    // If an instrument is already loaded (own or shared) and Shift wasn't held, open/toggle its native GUI
    if (!forcePicker)
    {
        const int hostIdx =
            (trk.instrumentTargetTrack >= 0 && trk.instrumentTargetTrack < static_cast<int>(pat->tracks.size()) &&
             trk.instrumentTargetTrack != track)
                ? trk.instrumentTargetTrack
                : track;
        if (pat->tracks[static_cast<std::size_t>(hostIdx)].instrument.has_value())
        {
            if (engine_.pluginHost().openInstrumentEditor(hostIdx, true))
                return;
        }
    }

    // Collect other MIDI tracks that host an instrument so the user can share in 1 click
    std::vector<PluginPickerPopover::SharedHostOption> sharedHosts;
    for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
    {
        if (t == track)
            continue;
        const auto& other = pat->tracks[static_cast<std::size_t>(t)];
        if (other.isMidi() && other.instrument.has_value())
        {
            PluginPickerPopover::SharedHostOption opt;
            opt.trackIndex = t;
            opt.label = "T" + juce::String(t + 1) + ": " + juce::String::fromUTF8(other.instrument->name.c_str());
            opt.active = (trk.instrumentTargetTrack == t);
            sharedHosts.push_back(std::move(opt));
        }
    }

    const int activeHostIdx =
        (trk.instrumentTargetTrack >= 0 && trk.instrumentTargetTrack < static_cast<int>(pat->tracks.size()) &&
         trk.instrumentTargetTrack != track)
            ? trk.instrumentTargetTrack
            : track;
    const bool hasInst = pat->tracks[static_cast<std::size_t>(activeHostIdx)].instrument.has_value();
    const std::string currentId = (trk.instrument.has_value()) ? trk.instrument->identifierString : std::string{};

    juce::Component::SafePointer<PatternView> safeThis(this);
    PluginPickerPopover::Callbacks cbs;
    cbs.onPluginChosen = [safeThis, track](const juce::PluginDescription& desc)
    {
        if (safeThis == nullptr)
            return;
        auto* p = safeThis->song_.findPattern(safeThis->currentPattern_);
        if (p == nullptr || track < 0 || track >= static_cast<int>(p->tracks.size()))
            return;

        if (safeThis->onPushUndo_)
            safeThis->onPushUndo_();
        PluginSlot slot;
        slot.name = desc.name.toStdString();
        slot.format = desc.pluginFormatName.toStdString();
        slot.fileOrIdentifier = desc.fileOrIdentifier.toStdString();
        slot.identifierString = desc.createIdentifierString().toStdString();
        safeThis->song_.setTrackInstrumentTarget(safeThis->currentPattern_, track, -1);
        safeThis->song_.setTrackInstrument(safeThis->currentPattern_, track, slot);
        safeThis->engine_.sequencer().setSelectedTrack(track);
        safeThis->engine_.pluginHost().syncFromPattern(*p);
        safeThis->engine_.pluginHost().syncLatenciesIntoPattern(*p);
        safeThis->trackHeaders_->updateFromModel();
        if (safeThis->dockPanel_ != nullptr)
            safeThis->dockPanel_->refreshFromModel();
        safeThis->republish();
        safeThis->engine_.pluginHost().openInstrumentEditor(track, false);
        if (safeThis->onShowToast_)
            safeThis->onShowToast_("Loaded instrument: " + desc.name);
    };
    cbs.onShareHostChosen = [safeThis, track](int hostTrackIdx)
    {
        if (safeThis == nullptr)
            return;
        auto* p = safeThis->song_.findPattern(safeThis->currentPattern_);
        if (p == nullptr || track < 0 || track >= static_cast<int>(p->tracks.size()))
            return;

        if (safeThis->onPushUndo_)
            safeThis->onPushUndo_();
        safeThis->song_.setTrackInstrument(safeThis->currentPattern_, track, std::nullopt);
        safeThis->song_.setTrackInstrumentTarget(safeThis->currentPattern_, track, hostTrackIdx);
        safeThis->engine_.pluginHost().syncFromPattern(*p);
        safeThis->engine_.pluginHost().syncLatenciesIntoPattern(*p);
        safeThis->trackHeaders_->updateFromModel();
        if (safeThis->dockPanel_ != nullptr)
            safeThis->dockPanel_->refreshFromModel();
        safeThis->republish();
    };
    cbs.onOpenCurrentUi = [safeThis, activeHostIdx]()
    {
        if (safeThis != nullptr)
            safeThis->engine_.pluginHost().openInstrumentEditor(activeHostIdx, false);
    };
    cbs.onRemoveCurrent = [safeThis, track]()
    {
        if (safeThis == nullptr)
            return;
        auto* p = safeThis->song_.findPattern(safeThis->currentPattern_);
        if (p == nullptr || track < 0 || track >= static_cast<int>(p->tracks.size()))
            return;
        if (safeThis->onPushUndo_)
            safeThis->onPushUndo_();
        safeThis->song_.setTrackInstrumentTarget(safeThis->currentPattern_, track, -1);
        safeThis->song_.setTrackInstrument(safeThis->currentPattern_, track, std::nullopt);
        safeThis->engine_.pluginHost().syncFromPattern(*p);
        safeThis->engine_.pluginHost().syncLatenciesIntoPattern(*p);
        safeThis->trackHeaders_->updateFromModel();
        if (safeThis->dockPanel_ != nullptr)
            safeThis->dockPanel_->refreshFromModel();
        safeThis->republish();
    };
    cbs.onScanRequested = [safeThis]()
    {
        if (safeThis == nullptr)
            return;
        if (safeThis->onShowToast_)
            safeThis->onShowToast_("Scanning VST3 / AU plugins...");
        safeThis->engine_.pluginHost().scanDefaultPluginPaths();
        if (safeThis->onShowToast_)
            safeThis->onShowToast_("Plugin scan complete (" +
                                   juce::String(safeThis->engine_.pluginHost().availableInstrumentPlugins().size()) +
                                   " instruments)");
    };

    const juce::String title = "MIDI Instrument - Track " + juce::String(track + 1);
    auto picker =
        std::make_unique<PluginPickerPopover>(engine_.pluginHost(), PluginPickerPopover::Mode::Instruments, title,
                                              currentId, hasInst, std::move(sharedHosts), std::move(cbs));

    const auto mouseScreen = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().toInt();
    juce::CallOutBox::launchAsynchronously(std::move(picker), juce::Rectangle<int>(mouseScreen.x, mouseScreen.y, 1, 1),
                                           nullptr);
}

void PatternView::duplicateTrack(int track, bool shareInstrument)
{
    if (onPushUndo_)
        onPushUndo_();
    if (!shareInstrument)
    {
        if (auto* pat = song_.findPattern(currentPattern_))
            engine_.pluginHost().captureStatesIntoPattern(*pat);
    }
    if (song_.duplicateTrackInPattern(currentPattern_, track, shareInstrument) >= 0)
    {
        if (auto* pat = song_.findPattern(currentPattern_))
            engine_.pluginHost().syncFromPattern(*pat);
        syncAllTrackMixes();
        trackHeaders_->updateFromModel();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        publishSnapshotQuick();
        republish();
        resized();
        grid_->repaint();
    }
}

void PatternView::deleteTrack(int track)
{
    deleteTracks({track});
}

void PatternView::deleteTracks(const std::vector<int>& tracks)
{
    if (tracks.empty())
        return;
    if (auto* pat = song_.findPattern(currentPattern_))
        engine_.pluginHost().captureStatesIntoPattern(*pat);
    if (onPushUndo_)
        onPushUndo_();
    if (song_.removeTracksFromPattern(currentPattern_, tracks))
    {
        autoAdjustPatternLength();
        if (const auto* pat = song_.findPattern(currentPattern_))
        {
            engine_.pluginHost().syncFromPattern(*pat);
            const int maxIdx = std::max(0, static_cast<int>(pat->tracks.size()) - 1);
            const int fallback = std::clamp(*std::min_element(tracks.begin(), tracks.end()), 0, maxIdx);
            trackHeaders_->setSelectedTrack(fallback);
            syncActiveMidiTrack(fallback);
            if (dockPanel_ != nullptr)
                dockPanel_->selectTracks(trackHeaders_->selectedTracks(), fallback);
        }
        trackHeaders_->updateFromModel();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        syncAllTrackMixes();
        publishSnapshotQuick();
        republish();
        resized();
        grid_->repaint();
    }
}

void PatternView::moveTrack(int from, int to)
{
    if (onPushUndo_)
        onPushUndo_();
    if (song_.movePatternTrack(currentPattern_, from, to))
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
            engine_.pluginHost().syncFromPattern(*pat);
        trackHeaders_->setSelectedTrack(to);
        syncActiveMidiTrack(to);
        if (dockPanel_ != nullptr)
            dockPanel_->selectTracks(trackHeaders_->selectedTracks(), to);
        trackHeaders_->updateFromModel();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        syncAllTrackMixes();
        publishSnapshotQuick();
        republish();
        resized();
        grid_->repaint();
    }
}

void PatternView::moveTracks(const std::vector<int>& tracks, int targetFolderId, int insertAtTrackIndex)
{
    if (tracks.empty())
        return;
    if (onPushUndo_)
        onPushUndo_();
    const auto newIndices = song_.movePatternTracks(currentPattern_, tracks, targetFolderId, insertAtTrackIndex);
    if (!newIndices.empty())
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
            engine_.pluginHost().syncFromPattern(*pat);
        std::unordered_set<int> newSel(newIndices.begin(), newIndices.end());
        trackHeaders_->setSelectedTracks(newSel, newIndices.front());
        syncActiveMidiTrack(newIndices.front());
        if (dockPanel_ != nullptr)
            dockPanel_->selectTracks(trackHeaders_->selectedTracks(), newIndices.front());
        trackHeaders_->updateFromModel();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        syncAllTrackMixes();
        publishSnapshotQuick();
        republish();
        resized();
        grid_->repaint();
    }
}

void PatternView::duplicateCurrentPattern()
{
    if (onPushUndo_)
        onPushUndo_();
    if (auto newId = song_.duplicatePattern(currentPattern_))
    {
        setPattern(*newId);
    }
}

void PatternView::deleteCurrentPattern()
{
    if (song_.patterns().size() <= 1)
        return;

    if (onPushUndo_)
        onPushUndo_();

    const auto oldId = currentPattern_;
    song_.removePattern(oldId);
    if (!song_.patterns().empty())
        setPattern(song_.patterns().front().id);
}

void PatternView::setTrackKind(int trackIndex, SampleKind newKind)
{
    if (onPushUndo_)
        onPushUndo_();

    const auto sid = song_.patternTrackSample(currentPattern_, trackIndex);
    if (sid.isValid())
        stretchCache_.invalidateSample(sid);

    song_.setPatternTrackKind(currentPattern_, trackIndex, newKind);

    updateSampleSelector();
    trackHeaders_->updateFromModel();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    publishSnapshotQuick();
    republish();
    grid_->repaint();
}

void PatternView::toggleCurrentTrackType() {}

void PatternView::syncAllTrackMixes()
{
    engine_.sequencer().resetTrackMix();
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr)
        return;

    const int numBuses = std::min<int>(static_cast<int>(pat->buses.size()), Sequencer::kMaxBuses);
    engine_.sequencer().setBusCount(numBuses);
    for (int b = 0; b < numBuses; ++b)
    {
        const auto& bus = pat->buses[static_cast<std::size_t>(b)];
        engine_.sequencer().setBusMix(b, bus.mix.volume, bus.mix.pan, bus.muted, bus.solo);
    }

    for (std::size_t t = 0; t < pat->tracks.size() && t < PlaybackSnapshot::kMaxTrackMixes; ++t)
    {
        const auto& trk = pat->tracks[t];
        engine_.sequencer().setTrackMix(static_cast<int>(t), trk.mix.volume, trk.mix.pan, trk.muted, trk.solo);
        engine_.sequencer().setTrackOutputBus(static_cast<int>(t), trk.outputBus);
    }
    if (dockPanel_ != nullptr)
        dockPanel_->mixer().refreshFromModel();
}

void PatternView::publishSnapshotQuick(const std::vector<DragClipOverride>* overrides)
{
    const auto rawBank = stretchCache_.getRawBank();
    const auto& bankToUse = activeBank_.empty() ? rawBank : activeBank_;
    engine_.publish(SnapshotBuilder::buildPattern(song_, currentPattern_, bankToUse, engine_.sampleRate(),
                                                  loopStartStep_, loopEndStep_, &rawBank, overrides, &stretchCache_));
}

void PatternView::repaintGrid()
{
    if (grid_ != nullptr)
    {
        grid_->setLoopEnabled(engine_.sequencer().isLoopingEnabled());
        grid_->repaint();
    }
    if (ruler_ != nullptr)
        ruler_->repaint();
    if (masterBusLane_ != nullptr)
        masterBusLane_->repaint();
}

void PatternView::onTimeSignatureChanged()
{
    const auto* pat = song_.findPattern(currentPattern_);
    bool hasAnyClips = false;
    if (pat != nullptr)
    {
        for (const auto& trk : pat->tracks)
        {
            if (!trk.clips.empty())
            {
                hasAnyClips = true;
                break;
            }
        }
    }

    if (pat != nullptr && !hasAnyClips)
    {
        loopStartStep_ = 0;
        loopEndStep_ = pat->lengthSteps();
        if (onLoopRegionChanged_)
            onLoopRegionChanged_(loopStartStep_, loopEndStep_);
    }

    if (grid_ != nullptr)
    {
        grid_->setPattern(currentPattern_);
        grid_->setLoopRegion(loopStartStep_, loopEndStep_);
        grid_->resized();
    }
    if (gridViewport_ != nullptr)
        gridViewport_->syncZoomBars();
    repaintGrid();
}

void PatternView::clipsDragging(const std::vector<DragClipOverride>& items)
{
    publishSnapshotQuick(&items);
}

void PatternView::clipsDragEnded()
{
    publishSnapshotQuick(nullptr);
}

void PatternView::updateLengthSelector()
{
    const Pattern* p = song_.findPattern(currentPattern_);
    if (p != nullptr)
        patternTitle_.setText(p->name, juce::dontSendNotification);
}

void PatternView::updateSampleSelector()
{
    if (activeSample_.isValid() && song_.findSample(activeSample_) == nullptr)
        activeSample_ = {};
    if (!activeSample_.isValid() && !song_.samples().empty())
        activeSample_ = song_.samples().front().id;
}

void PatternView::republish()
{
    const std::uint64_t gen = ++republishGeneration_;
    stretchCache_.requestUpdateAsync(song_, engine_.sampleRate(),
                                     [this, gen](SampleBank newBank)
                                     {
                                         juce::MessageManager::callAsync(
                                             [this, gen, bank = std::move(newBank)]() mutable
                                             {
                                                 if (gen != republishGeneration_)
                                                     return;
                                                 activeBank_ = std::move(bank);
                                                 syncAllTrackMixes();
                                                 const auto rawBank = stretchCache_.getRawBank();
                                                 engine_.publish(SnapshotBuilder::buildPattern(
                                                     song_, currentPattern_, activeBank_, engine_.sampleRate(),
                                                     loopStartStep_, loopEndStep_, &rawBank, nullptr, &stretchCache_));
                                                 if (trackHeaders_ != nullptr)
                                                     trackHeaders_->updateFromModel();
                                                 if (auto* p = song_.findPattern(currentPattern_))
                                                 {
                                                     engine_.pluginHost().syncFromPattern(*p);
                                                     engine_.pluginHost().syncLatenciesIntoPattern(*p);
                                                 }
                                                 if (masterBusLane_ != nullptr)
                                                 {
                                                     masterBusLane_->updateButtonStates();
                                                     masterBusLane_->repaint();
                                                 }
                                                 if (grid_ != nullptr)
                                                     grid_->repaint();
                                             });
                                     });
}

void PatternView::toggleRecording()
{
    auto& rec = engine_.recorder();
    auto& seq = engine_.sequencer();

    if (rec.state() == RecordState::Idle)
    {
        const bool alreadyPlaying = seq.isPlaying();
        punchedInWhilePlaying_ = alreadyPlaying;

        const Timing timing(song_.bpm(), engine_.sampleRate(), song_.swing());
        const double samplesPerStep = timing.samplesPerStep();
        const auto* pat = song_.findPattern(currentPattern_);
        const int totalSteps = pat != nullptr ? pat->lengthSteps() : song_.stepsPerBar();
        const double rawStep = (samplesPerStep > 0.0) ? (static_cast<double>(seq.position()) / samplesPerStep) : 0.0;
        recordStartStep_ = std::fmod(std::max(0.0, rawStep), static_cast<double>(std::max(1, totalSteps)));

        // When punching in while playback is already running, skip pre-count and start recording immediately
        const bool usePreCount = !alreadyPlaying && rec.isPreCountEnabled();
        const int beatsInBar = std::max(1, song_.timeSigNumerator());
        const double samplesPerQuarter = (60.0 / std::max(20.0, song_.bpm())) * engine_.sampleRate();
        const int beatSamples =
            std::max(1, static_cast<int>(
                            std::llround(samplesPerQuarter * (4.0 / static_cast<double>(song_.timeSigDenominator())))));
        const int countInSamples = usePreCount ? (beatSamples * beatsInBar) : 0;

        int recInputChannel = 0;
        bool recStereo = true;
        int armedTrackIdx = -1;
        bool armedIsMidi = false;

        if (auto* mutPat = song_.findPattern(currentPattern_))
        {
            for (std::size_t t = 0; t < mutPat->tracks.size(); ++t)
            {
                if (mutPat->tracks[t].armed)
                {
                    armedTrackIdx = static_cast<int>(t);
                    break;
                }
            }
            if (armedTrackIdx < 0 && !mutPat->tracks.empty())
            {
                const int sel = (trackHeaders_ != nullptr) ? trackHeaders_->firstSelectedTrack() : -1;
                if (sel >= 0 && sel < static_cast<int>(mutPat->tracks.size()))
                    armedTrackIdx = sel;
                else
                    armedTrackIdx = 0;
                mutPat->tracks[static_cast<std::size_t>(armedTrackIdx)].armed = true;
                if (trackHeaders_ != nullptr)
                    trackHeaders_->updateFromModel();
                if (dockPanel_ != nullptr)
                    dockPanel_->mixer().refreshFromModel();
            }
            if (armedTrackIdx >= 0 && armedTrackIdx < static_cast<int>(mutPat->tracks.size()))
            {
                const auto& armedTrk = mutPat->tracks[static_cast<std::size_t>(armedTrackIdx)];
                armedIsMidi = armedTrk.isMidi();
                recInputChannel = armedTrk.inputChannel;
                recStereo = armedTrk.inputStereo;
                if (engine_.numInputChannels() == 1)
                {
                    recInputChannel = 0;
                    recStereo = false;
                }
            }
        }

        recordTargetTrack_ = armedTrackIdx;
        isRecordingMidi_ = armedIsMidi;

        // Pre-count is independent of the metronome: keep the playhead parked until pre-count finishes.
        if (usePreCount)
            seq.requestPlaying(false);

        if (isRecordingMidi_)
        {
            midiRecLastStep_ = recordStartStep_;
            midiRecPrevStep_ = -1.0;
            midiRecHasPlayed_ = alreadyPlaying;
            midiRecPreWrapFlushed_ = false;
            midiRecUndoPushed_ = false;
            midiRecAnyCommitted_ = false;
            midiRecPendingEvents_.clear();
            publishSnapshotQuick();
            seq.startMidiRecording(armedTrackIdx);
            // Reuse AudioRecorder state machine for pre-count clicks and TransportBar REC indicator;
            // finishMidiRecording() is driven reliably by stop / timerCallback (works even with 0 audio inputs).
            rec.start(countInSamples, 0, nullptr, 0, false, usePreCount ? beatSamples : 0);
        }
        else
        {
            rec.start(
                countInSamples, engine_.recordingLatencySamples(),
                [this](AudioData recorded)
                {
                    juce::MessageManager::callAsync([this, audio = std::move(recorded)]() mutable
                                                    { onRecordFinished(std::move(audio)); });
                },
                recInputChannel, recStereo, usePreCount ? beatSamples : 0);
        }

        if (!usePreCount && !alreadyPlaying)
            seq.requestPlaying(true);

        if (onShowToast_)
        {
            const juce::String preStr =
                usePreCount ? (", " + juce::String(beatsInBar) + "-beat pre-count") : juce::String();
            const juce::String actionPrefix = alreadyPlaying ? "Punched in: " : "";
            if (isRecordingMidi_)
            {
                onShowToast_(actionPrefix + "Recording MIDI on Track " + juce::String(std::max(0, armedTrackIdx) + 1) +
                             preStr + "...");
            }
            else
            {
                const juce::String modeStr = recStereo ? ("In " + juce::String(recInputChannel + 1) + "+" +
                                                          juce::String(recInputChannel + 2) + " Stereo")
                                                       : ("In " + juce::String(recInputChannel + 1) + " Mono");
                onShowToast_(actionPrefix + "Recording Track " + juce::String(std::max(0, armedTrackIdx) + 1) + " (" +
                             modeStr + preStr + ")...");
            }
        }
    }
    else
    {
        const bool wasMidi = isRecordingMidi_;
        const bool keepPlaying = punchedInWhilePlaying_ && seq.isPlaying();
        punchedInWhilePlaying_ = false;
        rec.stop();
        if (!keepPlaying)
            seq.requestPlaying(false);
        if (wasMidi)
            finishMidiRecording();
        recordTargetTrack_ = -1;
        if (grid_ != nullptr)
            grid_->clearLiveRecordingPreview();
        if (onShowToast_ && !wasMidi)
            onShowToast_(keepPlaying ? "Punched out (playback continuing)" : "Recording stopped");
    }
}

ClipId PatternView::commitRecordedMidiToTrack(int targetTrack, double rangeStartStep, double rangeEndStep,
                                              const std::vector<MidiNote>& notes, const std::vector<MidiCCEvent>& ccs,
                                              bool& outOverdubbed)
{
    outOverdubbed = false;
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || targetTrack < 0 || targetTrack >= static_cast<int>(pat->tracks.size()) ||
        !pat->tracks[static_cast<std::size_t>(targetTrack)].isMidi())
        return {};

    if (notes.empty() && ccs.empty())
        return {};

    const int spb = std::max(1, song_.stepsPerBar());
    const double clipLenSteps = std::max(static_cast<double>(spb),
                                         std::ceil(std::max(0.25, rangeEndStep - rangeStartStep) / static_cast<double>(spb)) *
                                             static_cast<double>(spb));
    const double clipEndStep = rangeStartStep + clipLenSteps;
    if (clipEndStep > static_cast<double>(pat->lengthSteps()))
    {
        const int neededBars =
            std::max(pat->lengthBars + 1, static_cast<int>(std::ceil(clipEndStep / static_cast<double>(spb))));
        patternLengthExtensionRequested(neededBars);
    }

    if (!midiRecUndoPushed_ && onPushUndo_)
    {
        onPushUndo_();
        midiRecUndoPushed_ = true;
    }

    ClipId resultClipId;

    // Check for existing MIDI clips on this track that overlap the recorded range -> overdub / merge!
    std::vector<Clip> overlappingClips;
    if (const auto* freshPat = song_.findPattern(currentPattern_);
        freshPat != nullptr && targetTrack >= 0 && targetTrack < static_cast<int>(freshPat->tracks.size()))
    {
        for (const auto& existing : freshPat->tracks[static_cast<std::size_t>(targetTrack)].clips)
        {
            if (!existing.isMidi())
                continue;
            const double exStart = existing.startStep;
            const double exEnd = existing.startStep + std::max(0.25, existing.lengthSteps);
            if (exStart < clipEndStep - 1e-6 && exEnd > rangeStartStep + 1e-6)
                overlappingClips.push_back(existing);
        }
    }

    if (!overlappingClips.empty())
    {
        std::sort(overlappingClips.begin(), overlappingClips.end(),
                  [](const Clip& a, const Clip& b) { return a.startStep < b.startStep; });

        double mergedStart = rangeStartStep;
        double mergedEnd = clipEndStep;
        for (const auto& ex : overlappingClips)
        {
            mergedStart = std::min(mergedStart, ex.startStep);
            mergedEnd = std::max(mergedEnd, ex.startStep + std::max(0.25, ex.lengthSteps));
        }

        std::vector<MidiNote> mergedNotes;
        std::vector<MidiCCEvent> mergedCCs;
        for (const auto& ex : overlappingClips)
        {
            const double shift = ex.startStep - mergedStart;
            for (auto n : ex.midiNotes)
            {
                n.startStep = std::max(0.0, n.startStep - ex.offsetSteps + shift);
                mergedNotes.push_back(n);
            }
            for (auto cc : ex.midiCC)
            {
                cc.step = std::max(0.0, cc.step - ex.offsetSteps + shift);
                mergedCCs.push_back(cc);
            }
        }

        const double recShift = rangeStartStep - mergedStart;
        for (auto n : notes)
        {
            n.startStep = std::max(0.0, n.startStep + recShift);
            mergedNotes.push_back(n);
        }
        for (auto cc : ccs)
        {
            cc.step = std::max(0.0, cc.step + recShift);
            mergedCCs.push_back(cc);
        }

        std::sort(mergedNotes.begin(), mergedNotes.end(),
                  [](const MidiNote& a, const MidiNote& b) { return a.startStep < b.startStep; });
        std::sort(mergedCCs.begin(), mergedCCs.end(),
                  [](const MidiCCEvent& a, const MidiCCEvent& b) { return a.step < b.step; });

        const ClipId keepId = overlappingClips.front().id;
        for (std::size_t i = 1; i < overlappingClips.size(); ++i)
            song_.removeClip(currentPattern_, overlappingClips[i].id);

        song_.resizeClip(currentPattern_, keepId, mergedStart,
                         std::max(static_cast<double>(spb), mergedEnd - mergedStart), 0.0);
        song_.setClipMidiNotes(currentPattern_, keepId, std::move(mergedNotes));
        song_.setClipMidiCC(currentPattern_, keepId, std::move(mergedCCs));
        resultClipId = keepId;
        outOverdubbed = true;
    }
    else if (auto newClipId = song_.placeMidiClip(currentPattern_, targetTrack, rangeStartStep, clipLenSteps))
    {
        song_.setClipMidiNotes(currentPattern_, *newClipId, notes);
        if (!ccs.empty())
            song_.setClipMidiCC(currentPattern_, *newClipId, ccs);
        resultClipId = *newClipId;
    }

    if (resultClipId.isValid())
        midiRecAnyCommitted_ = true;
    return resultClipId;
}

void PatternView::flushMidiLoopRecordingPass(double currentStep, double samplesPerStep,
                                             double effectiveLoopStart, double effectiveLoopEnd, bool didWrap)
{
    if (!isRecordingMidi_ || recordTargetTrack_ < 0)
        return;

    auto fresh = engine_.sequencer().drainRecordedMidiEvents();
    midiRecPendingEvents_.insert(midiRecPendingEvents_.end(), fresh.begin(), fresh.end());

    std::vector<RecordedMidiEvent> passEvents;
    std::vector<RecordedMidiEvent> carryEvents;

    if (didWrap)
    {
        // Split any events that arrived after the audio thread wrapped back to effectiveLoopStart
        bool seenWrap = false;
        double prevEvStep = -1.0;
        for (const auto& ev : midiRecPendingEvents_)
        {
            const double evStep = static_cast<double>(ev.samplePosition) / samplesPerStep;
            if (!seenWrap)
            {
                if ((prevEvStep >= 0.0 && evStep < prevEvStep - 0.5) ||
                    (midiRecPrevStep_ >= 0.0 && evStep < midiRecPrevStep_ - 0.5 && evStep < effectiveLoopStart + 2.0))
                {
                    seenWrap = true;
                }
            }
            if (seenWrap)
                carryEvents.push_back(ev);
            else
                passEvents.push_back(ev);
            prevEvStep = evStep;
        }
    }
    else
    {
        passEvents = std::move(midiRecPendingEvents_);
    }

    struct PendingNote
    {
        int note;
        int channel;
        std::uint8_t vel;
        double startStep;
        RecordedMidiEvent origEvent;
    };
    std::vector<PendingNote> held;
    std::vector<MidiNote> notes;
    std::vector<MidiCCEvent> ccs;
    double maxRelEnd = 0.0;

    for (const auto& ev : passEvents)
    {
        const double absStep = static_cast<double>(ev.samplePosition) / samplesPerStep;
        const double relStep = std::max(0.0, absStep - recordStartStep_);
        const std::uint8_t type = ev.status & 0xF0;
        const int ch = (ev.status & 0x0F) + 1;

        if (type == 0x90 && ev.data2 > 0)
        {
            held.push_back({ev.data1, ch, ev.data2, relStep, ev});
        }
        else if (type == 0x80 || (type == 0x90 && ev.data2 == 0))
        {
            for (auto it = held.begin(); it != held.end(); ++it)
            {
                if (it->note == ev.data1 && it->channel == ch)
                {
                    const double dur = std::max(0.25, relStep - it->startStep);
                    notes.push_back({static_cast<std::uint8_t>(it->note), it->vel,
                                     static_cast<std::uint8_t>(it->channel), it->startStep, dur});
                    maxRelEnd = std::max(maxRelEnd, it->startStep + dur);
                    held.erase(it);
                    break;
                }
            }
        }
        else if (type == 0xB0)
        {
            ccs.push_back({ev.data1, ev.data2, static_cast<std::uint8_t>(ch), relStep});
            maxRelEnd = std::max(maxRelEnd, relStep + 0.25);
        }
    }

    if (didWrap)
    {
        // Close any notes still held across the loop wrap at effectiveLoopEnd
        const double relLoopEnd = std::max(maxRelEnd, effectiveLoopEnd - recordStartStep_);
        for (const auto& h : held)
        {
            const double dur = std::max(0.25, relLoopEnd - h.startStep);
            notes.push_back({static_cast<std::uint8_t>(h.note), h.vel,
                             static_cast<std::uint8_t>(h.channel), h.startStep, dur});
            maxRelEnd = std::max(maxRelEnd, h.startStep + dur);
        }
        midiRecPendingEvents_ = std::move(carryEvents);
    }
    else
    {
        // Pre-wrap flush: keep still-held NoteOns pending so their upcoming NoteOff closes them cleanly
        midiRecPendingEvents_.clear();
        for (const auto& h : held)
            midiRecPendingEvents_.push_back(h.origEvent);
    }

    if (!notes.empty() || !ccs.empty())
    {
        bool overdubbed = false;
        const double rangeEnd = std::max(effectiveLoopEnd, recordStartStep_ + maxRelEnd);
        const ClipId committed = commitRecordedMidiToTrack(recordTargetTrack_, recordStartStep_, rangeEnd, notes, ccs, overdubbed);
        if (committed.isValid())
        {
            publishSnapshotQuick();
            if (grid_ != nullptr)
                grid_->repaint();
            if (dockPanel_ != nullptr)
                dockPanel_->pianoRoll().refreshFromModel();
        }
    }

    if (didWrap)
    {
        recordStartStep_ = effectiveLoopStart;
        midiRecLastStep_ = currentStep;
    }
}

void PatternView::finishMidiRecording()
{
    if (!isRecordingMidi_)
        return;
    isRecordingMidi_ = false;

    const int targetTrack = recordTargetTrack_;
    recordTargetTrack_ = -1;
    auto events = engine_.sequencer().stopMidiRecording();
    if (!midiRecPendingEvents_.empty())
    {
        midiRecPendingEvents_.insert(midiRecPendingEvents_.end(), events.begin(), events.end());
        events = std::move(midiRecPendingEvents_);
        midiRecPendingEvents_.clear();
    }
    midiRecPrevStep_ = -1.0;
    midiRecPreWrapFlushed_ = false;

    if (grid_ != nullptr)
        grid_->clearLiveRecordingPreview();

    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || targetTrack < 0 || targetTrack >= static_cast<int>(pat->tracks.size()) ||
        !pat->tracks[static_cast<std::size_t>(targetTrack)].isMidi())
    {
        midiRecUndoPushed_ = false;
        midiRecAnyCommitted_ = false;
        return;
    }

    if (events.empty())
    {
        const bool hadPreviousPasses = midiRecAnyCommitted_;
        midiRecUndoPushed_ = false;
        midiRecAnyCommitted_ = false;
        if (hadPreviousPasses)
        {
            if (trackHeaders_ != nullptr)
                trackHeaders_->updateFromModel();
            autoAdjustPatternLength();
            publishSnapshotQuick();
            republish();
            if (onShowToast_)
                onShowToast_("Recorded MIDI loop on Track " + juce::String(targetTrack + 1));
        }
        else if (onShowToast_)
        {
            onShowToast_("MIDI recording stopped (no notes recorded)");
        }
        return;
    }

    const Timing timing(song_.bpm(), std::max(8000.0, engine_.sampleRate()), song_.swing());
    const double samplesPerStep = std::max(1.0, timing.samplesPerStep());
    const double seqStep = static_cast<double>(engine_.sequencer().position()) / samplesPerStep;
    const double endStepGlobal = std::max({recordStartStep_ + 0.25, midiRecLastStep_, seqStep});

    std::vector<MidiNote> notes;
    std::vector<MidiCCEvent> ccs;
    struct PendingNote
    {
        int note;
        int channel;
        std::uint8_t vel;
        double startStep;
    };
    std::vector<PendingNote> held;

    double maxRelEnd = 0.0;
    for (const auto& ev : events)
    {
        const double absStep = static_cast<double>(ev.samplePosition) / samplesPerStep;
        const double relStep = std::max(0.0, absStep - recordStartStep_);
        const std::uint8_t type = ev.status & 0xF0;
        const int ch = (ev.status & 0x0F) + 1;

        if (type == 0x90 && ev.data2 > 0)
        {
            held.push_back({ev.data1, ch, ev.data2, relStep});
        }
        else if (type == 0x80 || (type == 0x90 && ev.data2 == 0))
        {
            for (auto it = held.begin(); it != held.end(); ++it)
            {
                if (it->note == ev.data1 && it->channel == ch)
                {
                    const double dur = std::max(0.25, relStep - it->startStep);
                    notes.push_back({static_cast<std::uint8_t>(it->note), it->vel,
                                     static_cast<std::uint8_t>(it->channel), it->startStep, dur});
                    maxRelEnd = std::max(maxRelEnd, it->startStep + dur);
                    held.erase(it);
                    break;
                }
            }
        }
        else if (type == 0xB0)
        {
            ccs.push_back({ev.data1, ev.data2, static_cast<std::uint8_t>(ch), relStep});
            maxRelEnd = std::max(maxRelEnd, relStep + 0.25);
        }
    }

    // Close any notes still held when recording stopped
    const double relStopStep = std::max(maxRelEnd, endStepGlobal - recordStartStep_);
    for (const auto& h : held)
    {
        const double dur = std::max(0.25, relStopStep - h.startStep);
        notes.push_back(
            {static_cast<std::uint8_t>(h.note), h.vel, static_cast<std::uint8_t>(h.channel), h.startStep, dur});
        maxRelEnd = std::max(maxRelEnd, h.startStep + dur);
    }

    if (notes.empty() && ccs.empty())
    {
        const bool hadPreviousPasses = midiRecAnyCommitted_;
        midiRecUndoPushed_ = false;
        midiRecAnyCommitted_ = false;
        if (onShowToast_)
            onShowToast_(hadPreviousPasses ? ("Recorded MIDI loop on Track " + juce::String(targetTrack + 1))
                                           : "MIDI recording stopped (no notes recorded)");
        return;
    }

    const int recordedNoteCount = static_cast<int>(notes.size());
    bool overdubbed = false;
    const ClipId resultClipId =
        commitRecordedMidiToTrack(targetTrack, recordStartStep_, recordStartStep_ + maxRelEnd, notes, ccs, overdubbed);

    midiRecUndoPushed_ = false;
    midiRecAnyCommitted_ = false;

    if (resultClipId.isValid())
    {
        if (grid_ != nullptr)
        {
            grid_->setSelectedClip(resultClipId);
            grid_->repaint();
        }
        if (dockPanel_ != nullptr)
            dockPanel_->showPianoRollForClip(resultClipId, targetTrack);
    }

    if (trackHeaders_ != nullptr)
        trackHeaders_->updateFromModel();
    autoAdjustPatternLength();
    publishSnapshotQuick();
    republish();
    if (onShowToast_)
    {
        if (overdubbed)
            onShowToast_("Overdubbed " + juce::String(recordedNoteCount) + " MIDI note" +
                         (recordedNoteCount == 1 ? "" : "s") + " on Track " + juce::String(targetTrack + 1));
        else
            onShowToast_("Recorded MIDI clip on Track " + juce::String(targetTrack + 1));
    }
}

void PatternView::onRecordFinished(AudioData recorded)
{
    if (onPushUndo_)
        onPushUndo_();

    Sample s;
    const int takeNum = static_cast<int>(song_.samples().size()) + 1;
    s.name = ("Take " + juce::String(takeNum)).toStdString();
    s.fileName = "Take_" + std::to_string(takeNum) + ".wav";
    s.durationSeconds = static_cast<double>(recorded.numFrames()) / engine_.sampleRate();
    s.kind = SampleKind::OneShot;

    const auto id = song_.addSample(s);
    stretchCache_.setRawAudio(id, std::make_shared<const AudioData>(std::move(recorded)));
    activeSample_ = id;

    int targetTrackIdx = -1;
    if (const auto* pat = song_.findPattern(currentPattern_))
    {
        for (std::size_t t = 0; t < pat->tracks.size(); ++t)
        {
            if (pat->tracks[t].armed && !pat->tracks[t].isMidi())
            {
                targetTrackIdx = static_cast<int>(t);
                break;
            }
        }
    }

    if (targetTrackIdx < 0)
    {
        targetTrackIdx = song_.addTrackToPattern(currentPattern_, id);
        song_.renamePatternTrack(currentPattern_, targetTrackIdx, s.name);
        song_.setPatternTrackKind(currentPattern_, targetTrackIdx, s.kind);
    }
    else if (!song_.patternTrackSample(currentPattern_, targetTrackIdx).isValid())
    {
        song_.setPatternTrackSample(currentPattern_, targetTrackIdx, id);
    }

    const double stepSec = (60.0 / std::max(20.0, song_.bpm())) / static_cast<double>(kStepsPerBeat);
    const double durSteps = (stepSec > 0.0) ? (s.durationSeconds / stepSec) : static_cast<double>(kStepsPerBar);
    const double endStep = recordStartStep_ + durSteps;
    if (const auto* pat = song_.findPattern(currentPattern_))
    {
        if (endStep > static_cast<double>(pat->lengthSteps()))
        {
            const int spb = std::max(1, song_.stepsPerBar());
            const int neededBars =
                std::max(pat->lengthBars + 1, static_cast<int>(std::ceil(endStep / static_cast<double>(spb))));
            patternLengthExtensionRequested(neededBars);
        }
    }

    song_.placeClip(currentPattern_, targetTrackIdx, id, recordStartStep_, durSteps, 0.0);

    if (trackHeaders_ != nullptr)
        trackHeaders_->updateFromModel();
    updateSampleSelector();
    publishSnapshotQuick();
    republish();
    resized();
    if (onShowToast_)
        onShowToast_("Recorded " + juce::String(s.name) + " onto Track " + juce::String(targetTrackIdx + 1));
}

void PatternView::syncActiveMidiTrack(int trackIndex)
{
    engine_.sequencer().setSelectedTrack(trackIndex);
    if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr)
    {
        const auto* pat = song_.findPattern(currentPattern_);
        if (pat != nullptr && trackIndex >= 0 && trackIndex < static_cast<int>(pat->tracks.size()) &&
            pat->tracks[static_cast<std::size_t>(trackIndex)].isMidi())
        {
            const auto& trk = pat->tracks[static_cast<std::size_t>(trackIndex)];
            const juce::String name = trk.name.empty() ? ("MIDI Track " + juce::String(trackIndex + 1))
                                                       : juce::String::fromUTF8(trk.name.c_str());
            vkb->setTargetTrack(trackIndex, name, trk.midiInputChannel, trk.drumMode);
        }
        else
        {
            vkb->setTargetTrack(-1, {}, 0, false);
        }
    }
}

void PatternView::syncVirtualKeyboardTarget()
{
    const int selTrack = (trackHeaders_ != nullptr) ? trackHeaders_->firstSelectedTrack() : -1;
    syncActiveMidiTrack(selTrack);
}

void PatternView::clipClicked(ClipId clipId)
{
    if (dockPanel_ == nullptr)
        return;

    std::unordered_set<ClipId> selClips;
    if (grid_ != nullptr)
    {
        for (const auto& cid : grid_->selectedClips())
        {
            if (cid.isValid())
                selClips.insert(cid);
        }
    }
    if (clipId.isValid())
        selClips.insert(clipId);

    int trackIdx = -1;
    if (clipId.isValid())
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
        {
            for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
            {
                for (const auto& c : pat->tracks[static_cast<std::size_t>(t)].clips)
                {
                    if (c.id == clipId)
                    {
                        trackIdx = t;
                        break;
                    }
                }
                if (trackIdx >= 0)
                    break;
            }
        }
    }

    if (trackIdx >= 0)
    {
        if (trackHeaders_ != nullptr)
            trackHeaders_->setSelectedTrack(trackIdx);
        syncActiveMidiTrack(trackIdx);
    }

    dockPanel_->selectClips(selClips, clipId, trackIdx);
}

void PatternView::clipDoubleClicked(ClipId clipId)
{
    if (!clipId.isValid())
        return;

    int trackIdx = -1;
    bool isMidiClip = false;
    if (const auto* pat = song_.findPattern(currentPattern_))
    {
        for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
        {
            for (const auto& c : pat->tracks[static_cast<std::size_t>(t)].clips)
            {
                if (c.id == clipId)
                {
                    trackIdx = t;
                    isMidiClip = c.isMidi();
                    break;
                }
            }
            if (trackIdx >= 0)
                break;
        }
    }
    ensureDockVisible();
    if (dockPanel_ != nullptr)
    {
        if (isMidiClip)
            dockPanel_->showPianoRollForClip(clipId, trackIdx);
        else
            dockPanel_->showWaveEditorForClip(clipId, trackIdx);
    }
}

void PatternView::clipMoved(ClipId clipId, int newTrack, double newStep)
{
    clipsMoved({{clipId, newTrack, newStep}});
}

void PatternView::clipsMoved(const std::vector<PatternGrid::ClipMoveInfo>& moves)
{
    if (moves.empty())
        return;

    const auto* p = song_.findPattern(currentPattern_);
    if (p != nullptr)
    {
        double maxEndStep = 0.0;
        for (const auto& m : moves)
        {
            if (const auto* c = song_.findClip(currentPattern_, m.clipId))
                maxEndStep = std::max(maxEndStep, m.newStep + c->lengthSteps);
        }
        if (maxEndStep > static_cast<double>(p->lengthSteps()))
        {
            const int neededBars = std::max(
                p->lengthBars + 1, static_cast<int>(std::ceil(maxEndStep / static_cast<double>(kStepsPerBar))));
            patternLengthExtensionRequested(neededBars);
        }
    }

    if (onPushUndo_)
        onPushUndo_();

    // Capture original positions for Envelope Lock before moving
    struct EnvMoveSpan
    {
        int track = -1;
        double oldStart = 0.0;
        double oldEnd = 0.0;
        double deltaStep = 0.0;
    };
    std::vector<EnvMoveSpan> envSpans;
    if (song_.envelopeLockEnabled())
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
        {
            for (const auto& m : moves)
            {
                for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
                {
                    for (const auto& c : pat->tracks[static_cast<std::size_t>(t)].clips)
                    {
                        if (c.id == m.clipId && t == m.newTrack)
                        {
                            const double span =
                                (grid_ != nullptr) ? grid_->clipSpan(c, t) : std::max(1.0, c.lengthSteps);
                            const double delta = m.newStep - c.startStep;
                            if (std::abs(delta) > 1e-6)
                                envSpans.push_back({t, c.startStep, c.startStep + span, delta});
                        }
                    }
                }
            }
        }
    }

    for (const auto& m : moves)
        song_.moveClip(currentPattern_, m.clipId, m.newTrack, m.newStep);

    // Apply Envelope Lock: shift track automation points that belonged to moved clips' time ranges
    if (!envSpans.empty())
    {
        if (const auto* pat = song_.findPattern(currentPattern_))
        {
            auto shiftCurve = [&](int trackIdx, TrackEnvelopeType type, const std::vector<EnvelopePoint>& orig)
            {
                if (orig.empty())
                    return;
                auto pts = orig;
                bool modified = false;
                for (auto& pt : pts)
                {
                    for (const auto& sp : envSpans)
                    {
                        if (sp.track == trackIdx && pt.position >= sp.oldStart - 1e-4 &&
                            pt.position <= sp.oldEnd + 1e-4)
                        {
                            pt.position = std::max(0.0, pt.position + sp.deltaStep);
                            modified = true;
                            break;
                        }
                    }
                }
                if (modified)
                    song_.setTrackAutomation(currentPattern_, trackIdx, type, std::move(pts));
            };
            for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
            {
                const auto& trk = pat->tracks[static_cast<std::size_t>(t)];
                shiftCurve(t, TrackEnvelopeType::Volume, trk.volumeAutomation);
                shiftCurve(t, TrackEnvelopeType::Pan, trk.panAutomation);
                shiftCurve(t, TrackEnvelopeType::FxSend, trk.fxAutomation);
            }
        }
    }

    autoAdjustPatternLength();

    publishSnapshotQuick();
    republish();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::clipResized(ClipId clipId, double newStartStep, double newLengthSteps, double newOffsetSteps)
{
    clipsResized({{clipId, newStartStep, newLengthSteps, newOffsetSteps}});
}

void PatternView::clipsResized(const std::vector<PatternGrid::ClipResizeInfo>& resizes)
{
    if (resizes.empty())
        return;

    const auto* p = song_.findPattern(currentPattern_);
    if (p != nullptr)
    {
        double maxEndStep = 0.0;
        for (const auto& r : resizes)
            maxEndStep = std::max(maxEndStep, r.newStartStep + r.newLengthSteps);
        if (maxEndStep > static_cast<double>(p->lengthSteps()))
        {
            const int neededBars = std::max(
                p->lengthBars + 1, static_cast<int>(std::ceil(maxEndStep / static_cast<double>(kStepsPerBar))));
            patternLengthExtensionRequested(neededBars);
        }
    }

    if (onPushUndo_)
        onPushUndo_();

    for (const auto& r : resizes)
        song_.resizeClip(currentPattern_, r.clipId, r.newStartStep, r.newLengthSteps, r.newOffsetSteps);

    autoAdjustPatternLength();

    publishSnapshotQuick();
    republish();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::patternLengthExtensionRequested(int minBars)
{
    const auto* p = song_.findPattern(currentPattern_);
    if (p == nullptr || minBars <= p->lengthBars)
        return;

    const int targetBars = std::clamp(minBars, 1, 9999);
    if (song_.setPatternLength(currentPattern_, targetBars))
    {
        updateLengthSelector();
        republish();
        resized();
    }
}

void PatternView::autoAdjustPatternLength()
{
    const auto* p = song_.findPattern(currentPattern_);
    if (p == nullptr)
        return;

    double maxClipEndStep = 0.0;
    for (int t = 0; t < static_cast<int>(p->tracks.size()); ++t)
    {
        const auto& track = p->tracks[static_cast<std::size_t>(t)];
        for (const auto& clip : track.clips)
        {
            const double span = (clip.lengthSteps > 0.0)
                                    ? clip.lengthSteps
                                    : (grid_ != nullptr ? grid_->clipSpan(clip, t) : static_cast<double>(kStepsPerBar));
            maxClipEndStep = std::max(maxClipEndStep, clip.startStep + span);
        }
    }

    // A song always starts with and has at least 1 bar.
    // If clips exist, length in bars is exactly enough to contain all clips.
    const int spb = std::max(1, song_.stepsPerBar());
    const int neededBars = std::max(1, static_cast<int>(std::ceil((maxClipEndStep - 1e-4) / static_cast<double>(spb))));

    if (neededBars != p->lengthBars)
    {
        const int oldTotalSteps = p->lengthSteps();
        if (song_.setPatternLength(currentPattern_, neededBars))
        {
            const auto* updated = song_.findPattern(currentPattern_);
            const int newTotalSteps = updated != nullptr ? updated->lengthSteps() : (neededBars * spb);
            const bool loopOff = !engine_.sequencer().isLoopingEnabled();
            if (loopEndStep_ > newTotalSteps || (loopOff && loopEndStep_ == oldTotalSteps))
            {
                loopStartStep_ = std::clamp(loopStartStep_, 0, std::max(0, newTotalSteps - 1));
                loopEndStep_ = newTotalSteps;
                if (grid_ != nullptr)
                    grid_->setLoopRegion(loopStartStep_, loopEndStep_);
                if (ruler_ != nullptr)
                    ruler_->repaint();
                if (onLoopRegionChanged_)
                    onLoopRegionChanged_(loopStartStep_, loopEndStep_);
            }
            republish();
            resized();
            if (grid_ != nullptr)
                grid_->repaint();
        }
    }
}

void PatternView::clipEnvelopeChanged(ClipId clipId, float gain, float fadeInSteps, float fadeOutSteps)
{
    if (const Clip* c = song_.findClip(currentPattern_, clipId); c == nullptr || c->isMidi())
        return;
    if (onPushUndo_)
        onPushUndo_();
    song_.setClipEnvelope(currentPattern_, clipId, gain, fadeInSteps, fadeOutSteps);
    publishSnapshotQuick();
    republish();
    grid_->repaint();
}

void PatternView::clipVolumeEnvelopeChanged(ClipId clipId, std::vector<EnvelopePoint> points)
{
    if (const Clip* c = song_.findClip(currentPattern_, clipId); c == nullptr || c->isMidi())
        return;
    if (onPushUndo_)
        onPushUndo_();
    song_.setClipVolumeEnvelope(currentPattern_, clipId, std::move(points));
    publishSnapshotQuick();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::clipPanEnvelopeChanged(ClipId clipId, std::vector<EnvelopePoint> points)
{
    if (const Clip* c = song_.findClip(currentPattern_, clipId); c == nullptr || c->isMidi())
        return;
    if (onPushUndo_)
        onPushUndo_();
    song_.setClipPanEnvelope(currentPattern_, clipId, std::move(points));
    publishSnapshotQuick();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::trackAutomationChanged(int track, TrackEnvelopeType type, std::vector<EnvelopePoint> points)
{
    if (onPushUndo_)
        onPushUndo_();
    song_.setTrackAutomation(currentPattern_, track, type, std::move(points));
    publishSnapshotQuick();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::clipSplitRequested(const std::vector<ClipId>& clipIds, double splitStep)
{
    if (clipIds.empty())
        return;

    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr)
        return;

    if (onPushUndo_)
        onPushUndo_();

    std::vector<ClipId> newSelection;
    int splitCount = 0;
    const double snapStep = (grid_ != nullptr) ? std::max(0.25, static_cast<double>(grid_->rasterSteps())) : 1.0;

    for (auto cid : clipIds)
    {
        const Clip* c = song_.findClip(currentPattern_, cid);
        if (c == nullptr)
            continue;

        int trackIdx = -1;
        for (std::size_t t = 0; t < pat->tracks.size(); ++t)
        {
            for (const auto& tc : pat->tracks[t].clips)
            {
                if (tc.id == cid)
                {
                    trackIdx = static_cast<int>(t);
                    break;
                }
            }
            if (trackIdx >= 0)
                break;
        }

        const double span = song_.defaultClipSpanSteps(*c, trackIdx, currentPattern_);
        const double clipStart = c->startStep;
        const double clipEnd = clipStart + span;

        auto isStrictlyInside = [&](double s) { return s > clipStart + 0.05 && s < clipEnd - 0.05; };

        double targetSplit = splitStep;
        if (!isStrictlyInside(targetSplit) && grid_ != nullptr)
        {
            if (isStrictlyInside(grid_->lastClickedStepOnClip()))
                targetSplit = grid_->lastClickedStepOnClip();
            else if (isStrictlyInside(grid_->playheadStep()))
                targetSplit = grid_->playheadStep();
            else if (isStrictlyInside(static_cast<double>(grid_->cursorStep())))
                targetSplit = static_cast<double>(grid_->cursorStep());
        }

        if (!isStrictlyInside(targetSplit))
        {
            // Snap midpoint to grid if possible, otherwise exact midpoint
            const double mid = clipStart + span * 0.5;
            const double snappedMid = std::round(mid / snapStep) * snapStep;
            targetSplit = isStrictlyInside(snappedMid) ? snappedMid : mid;
        }

        if (auto res = song_.splitClip(currentPattern_, cid, targetSplit))
        {
            // Select only the right half so the split seam is immediately visible
            // and pressing Split again continues splitting the remaining half
            newSelection.push_back(res->second);
            ++splitCount;
        }
    }

    if (splitCount > 0)
    {
        if (grid_ != nullptr)
            grid_->setSelectedClips(newSelection);
        publishSnapshotQuick();
        republish();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        if (grid_ != nullptr)
            grid_->repaint();
        if (onShowToast_)
            onShowToast_(juce::String::formatted("Split %d clip%s", splitCount, splitCount > 1 ? "s" : ""));
    }
}

void PatternView::clipsJoinRequested(const std::vector<ClipId>& clipIds)
{
    if (clipIds.size() < 2)
        return;

    const auto* patCheck = song_.findPattern(currentPattern_);
    if (patCheck == nullptr)
        return;

    if (onPushUndo_)
        onPushUndo_();

    std::vector<ClipId> joinedSelection;
    std::vector<ClipId> midiClipIds;

    // Separate MIDI clips (merged cleanly via Song::joinClips) from Audio clips (bounced into a consolidated waveform)
    std::vector<std::pair<int, std::vector<Clip>>> audioTrackGroups;
    for (int t = 0; t < static_cast<int>(patCheck->tracks.size()); ++t)
    {
        const auto& trk = patCheck->tracks[static_cast<std::size_t>(t)];
        std::vector<Clip> matched;
        for (const auto& c : trk.clips)
        {
            if (std::find(clipIds.begin(), clipIds.end(), c.id) != clipIds.end())
                matched.push_back(c);
        }
        if (matched.size() < 2)
            continue;

        if (trk.isMidi())
        {
            for (const auto& c : matched)
                midiClipIds.push_back(c.id);
        }
        else
        {
            std::sort(matched.begin(), matched.end(), [](const Clip& a, const Clip& b) {
                return a.startStep < b.startStep;
            });
            audioTrackGroups.emplace_back(t, std::move(matched));
        }
    }

    // 1. Join MIDI tracks via Song::joinClips
    if (midiClipIds.size() >= 2)
    {
        if (auto joinedId = song_.joinClips(currentPattern_, midiClipIds))
            joinedSelection.push_back(*joinedId);
    }

    // 2. Consolidate/bounce Audio tracks so all selected clips' waveforms, timing, gains, fades & reversals are preserved
    if (!audioTrackGroups.empty())
    {
        const double sr = std::max(8000.0, engine_.sampleRate());
        const Timing timing(song_.bpm(), sr, song_.swing());
        const auto rawBank = stretchCache_.getRawBank();
        const auto& bankToUse = activeBank_.empty() ? rawBank : activeBank_;
        auto snap = SnapshotBuilder::buildPattern(song_, currentPattern_, bankToUse, sr,
                                                  0, 0, &rawBank, nullptr, &stretchCache_);

        for (const auto& [trackIdx, matched] : audioTrackGroups)
        {
            const auto* pat = song_.findPattern(currentPattern_);
            if (pat == nullptr || trackIdx < 0 || trackIdx >= static_cast<int>(pat->tracks.size()))
                continue;

            const double minStart = matched.front().startStep;
            double maxEnd = minStart;
            std::unordered_set<std::uint64_t> matchedIds;
            for (const auto& c : matched)
            {
                matchedIds.insert(c.id.value);
                const double span = song_.defaultClipSpanSteps(c, trackIdx, currentPattern_);
                maxEnd = std::max(maxEnd, c.startStep + span);
            }

            const std::int64_t regionStartSample = timing.stepToSample(minStart);
            const std::int64_t regionEndSample = timing.stepToSample(maxEnd);
            const std::int64_t regionFrames = std::max<std::int64_t>(1, regionEndSample - regionStartSample);

            AudioData bounced;
            bounced.channels.assign(2, std::vector<float>(static_cast<std::size_t>(regionFrames), 0.0f));
            auto& outL = bounced.channels[0];
            auto& outR = bounced.channels[1];

            if (snap != nullptr)
            {
                for (const auto& ev : snap->events)
                {
                    if (ev.track != trackIdx || ev.audio == nullptr || ev.audio->numFrames() <= 0)
                        continue;
                    if (matchedIds.count(ev.clipId) == 0)
                        continue;

                    const std::int64_t srcTotal = ev.audio->numFrames();
                    const std::int64_t avail = std::max<std::int64_t>(0, srcTotal - ev.audioOffset);
                    const std::int64_t playLen = (ev.maxFrames >= 0) ? std::min<std::int64_t>(ev.maxFrames, avail) : avail;
                    if (playLen <= 0)
                        continue;

                    const float* srcL = ev.audio->left();
                    const float* srcR = ev.audio->right();
                    for (std::int64_t f = 0; f < playLen; ++f)
                    {
                        const std::int64_t dst = (ev.startSample + f) - regionStartSample;
                        if (dst < 0 || dst >= regionFrames)
                            continue;

                        float env = 1.0f;
                        if (ev.fadeInSamples > 0 && f < ev.fadeInSamples)
                            env *= static_cast<float>(f) / static_cast<float>(ev.fadeInSamples);
                        if (ev.fadeOutSamples > 0 && f >= playLen - ev.fadeOutSamples)
                            env *= static_cast<float>(playLen - f) / static_cast<float>(ev.fadeOutSamples);

                        const std::int64_t srcIdx = ev.reversed
                                                        ? (srcTotal - 1 - (ev.audioOffset + f))
                                                        : (ev.audioOffset + f);
                        if (srcIdx < 0 || srcIdx >= srcTotal)
                            continue;

                        outL[static_cast<std::size_t>(dst)] += srcL[srcIdx] * ev.gainLeft * env;
                        outR[static_cast<std::size_t>(dst)] += srcR[srcIdx] * ev.gainRight * env;
                    }
                }
            }

            const SampleKind trkKind = song_.patternTrackKind(currentPattern_, trackIdx);
            const Sample* firstSample = song_.findSample(matched.front().sampleId);
            const std::string baseName = (firstSample != nullptr && !firstSample->name.empty())
                                             ? firstSample->name
                                             : ("Track " + std::to_string(trackIdx + 1));

            Sample consolidated;
            consolidated.name = baseName + " (Joined)";
            consolidated.fileName = "joined_t" + std::to_string(trackIdx + 1) + "_" +
                                    std::to_string(matched.front().id.value) + ".wav";
            consolidated.kind = trkKind;
            consolidated.durationSeconds = static_cast<double>(regionFrames) / sr;
            const double regionSteps = std::max(0.25, maxEnd - minStart);
            const double regionBeats = regionSteps / static_cast<double>(std::max(1, song_.stepsPerBeat()));
            consolidated.loopBeats = regionBeats;
            consolidated.loopBars = std::max(1, static_cast<int>(std::round(regionBeats / 4.0)));
            consolidated.acidBpm = song_.bpm();
            consolidated.rootNote = (firstSample != nullptr) ? firstSample->rootNote : -1;

            const SampleId newSid = song_.addSample(std::move(consolidated));
            stretchCache_.setRawAudio(newSid, std::make_shared<const AudioData>(std::move(bounced)));

            for (const auto& c : matched)
                song_.removeClip(currentPattern_, c.id);

            if (auto newCid = song_.placeClip(currentPattern_, trackIdx, newSid, minStart, regionSteps))
                joinedSelection.push_back(*newCid);
        }
    }

    if (!joinedSelection.empty())
    {
        if (grid_ != nullptr)
            grid_->setSelectedClips(joinedSelection);
        updateSampleSelector();
        publishSnapshotQuick();
        republish();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        if (grid_ != nullptr)
            grid_->repaint();
        if (onShowToast_)
            onShowToast_("Joined clips into 1 consolidated region");
    }
}

void PatternView::clipPainted(int track, double startStep, double lengthSteps)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || track < 0 || track >= static_cast<int>(pat->tracks.size()) || lengthSteps <= 0.0)
        return;

    const bool isMidiTrack = pat->tracks[static_cast<std::size_t>(track)].isMidi();
    SampleId sid;
    if (!isMidiTrack)
    {
        sid = song_.patternTrackSample(currentPattern_, track);
        if (!sid.isValid())
            sid = activeSample_;
        if (!sid.isValid())
        {
            if (onShowToast_)
                onShowToast_("Select or drop a sample on this track first to paint clips");
            return;
        }
    }

    const double endStep = startStep + lengthSteps;
    if (endStep > static_cast<double>(pat->lengthSteps()))
    {
        const int neededBars =
            std::max(pat->lengthBars + 1, static_cast<int>(std::ceil(endStep / static_cast<double>(kStepsPerBar))));
        patternLengthExtensionRequested(neededBars);
    }

    if (onPushUndo_)
        onPushUndo_();

    auto cid = isMidiTrack ? song_.placeMidiClip(currentPattern_, track, startStep, lengthSteps)
                           : song_.placeClip(currentPattern_, track, sid, startStep, lengthSteps, 0.0);
    if (cid)
    {
        if (grid_ != nullptr)
            grid_->setSelectedClip(*cid);
        if (trackHeaders_ != nullptr)
            trackHeaders_->updateFromModel();
        publishSnapshotQuick();
        republish();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        if (grid_ != nullptr)
            grid_->repaint();
    }
}

void PatternView::markerAddRequested(double step)
{
    if (onPushUndo_)
        onPushUndo_();
    const int id = song_.addMarker(currentPattern_, step, "");
    if (id > 0)
    {
        if (ruler_ != nullptr)
            ruler_->repaint();
        if (grid_ != nullptr)
            grid_->repaint();
        if (onShowToast_)
            onShowToast_("Added Marker " + juce::String(id));
    }
}

void PatternView::markerMoved(int markerId, double newStep)
{
    if (onPushUndo_)
        onPushUndo_();
    if (song_.moveMarker(currentPattern_, markerId, newStep))
    {
        if (ruler_ != nullptr)
            ruler_->repaint();
        if (grid_ != nullptr)
            grid_->repaint();
    }
}

void PatternView::markerRenameRequested(int markerId)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr)
        return;

    juce::String currentName = "Marker";
    double currentStep = 0.0;
    bool found = false;
    for (const auto& m : pat->markers)
    {
        if (m.id == markerId)
        {
            currentName = m.name;
            currentStep = m.step;
            found = true;
            break;
        }
    }
    if (!found)
        return;

    struct MarkerEditorDialog final : public juce::Component
    {
        juce::Label nameLabel{"nameLabel", "Marker Name:"};
        juce::TextEditor nameEditor;
        juce::Label barLabel{"barLabel", "Bar (1-based):"};
        juce::TextEditor barEditor;
        juce::Label beatStepLabel{"stepLabel", "Step in Bar (1-16):"};
        juce::TextEditor stepEditor;
        juce::TextButton saveBtn{"Save"};
        juce::TextButton deleteBtn{"Delete Marker"};
        juce::TextButton cancelBtn{"Cancel"};

        std::function<void(juce::String, double)> onSave;
        std::function<void()> onDelete;

        MarkerEditorDialog(const juce::String& initialName, double initialStep)
        {
            const int totalStep = std::max(0, juce::roundToInt(initialStep));
            const int barOneBased = (totalStep / kStepsPerBar) + 1;
            const double stepInBarOneBased =
                std::fmod(std::max(0.0, initialStep), static_cast<double>(kStepsPerBar)) + 1.0;

            for (auto* lbl : {&nameLabel, &barLabel, &beatStepLabel})
            {
                lbl->setFont(Typography::body(false));
                lbl->setColour(juce::Label::textColourId, Palette::text);
                addAndMakeVisible(lbl);
            }

            auto styleEditor = [](juce::TextEditor& ed)
            {
                ed.setFont(Typography::regular(13.0f));
                ed.setColour(juce::TextEditor::backgroundColourId, Palette::background);
                ed.setColour(juce::TextEditor::textColourId, Palette::text);
                ed.setColour(juce::TextEditor::outlineColourId, Palette::gridBeatLine);
                ed.setColour(juce::TextEditor::focusedOutlineColourId, Palette::accent);
                ed.setSelectAllWhenFocused(true);
            };

            styleEditor(nameEditor);
            nameEditor.setText(initialName, false);
            addAndMakeVisible(nameEditor);

            styleEditor(barEditor);
            barEditor.setInputRestrictions(5, "0123456789");
            barEditor.setText(juce::String(barOneBased), false);
            addAndMakeVisible(barEditor);

            styleEditor(stepEditor);
            stepEditor.setInputRestrictions(6, "0123456789.");
            stepEditor.setText(juce::String(stepInBarOneBased, 1), false);
            addAndMakeVisible(stepEditor);

            saveBtn.setColour(juce::TextButton::buttonColourId, Palette::accent.withAlpha(0.35f));
            saveBtn.setColour(juce::TextButton::textColourOffId, Palette::ink());
            addAndMakeVisible(saveBtn);

            deleteBtn.setColour(juce::TextButton::buttonColourId, Palette::danger.withAlpha(0.28f));
            deleteBtn.setColour(juce::TextButton::textColourOffId, Palette::danger.brighter(0.3f));
            addAndMakeVisible(deleteBtn);

            cancelBtn.setColour(juce::TextButton::buttonColourId, Palette::surface);
            cancelBtn.setColour(juce::TextButton::textColourOffId, Palette::text);
            addAndMakeVisible(cancelBtn);

            auto triggerSave = [this]()
            {
                if (onSave)
                {
                    const int bar = std::max(1, barEditor.getText().getIntValue());
                    const double stInBar =
                        juce::jlimit(1.0, static_cast<double>(kStepsPerBar), stepEditor.getText().getDoubleValue());
                    const double newStep = static_cast<double>((bar - 1) * kStepsPerBar) + (stInBar - 1.0);
                    onSave(nameEditor.getText().trim(), std::max(0.0, newStep));
                }
                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState(1);
            };

            saveBtn.onClick = triggerSave;
            nameEditor.onReturnKey = triggerSave;
            barEditor.onReturnKey = triggerSave;
            stepEditor.onReturnKey = triggerSave;

            deleteBtn.onClick = [this]()
            {
                if (onDelete)
                    onDelete();
                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState(2);
            };

            cancelBtn.onClick = [this]()
            {
                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState(0);
            };

            setSize(340, 175);
        }

        void parentHierarchyChanged() override
        {
            if (isShowing())
                nameEditor.grabKeyboardFocus();
        }

        void paint(juce::Graphics& g) override { g.fillAll(Palette::surface); }

        void resized() override
        {
            auto area = getLocalBounds().reduced(14);
            auto row1 = area.removeFromTop(26);
            nameLabel.setBounds(row1.removeFromLeft(110));
            nameEditor.setBounds(row1);

            area.removeFromTop(10);
            auto row2 = area.removeFromTop(26);
            barLabel.setBounds(row2.removeFromLeft(110));
            barEditor.setBounds(row2.removeFromLeft(65));
            row2.removeFromLeft(10);
            beatStepLabel.setBounds(row2.removeFromLeft(110));
            stepEditor.setBounds(row2);

            area.removeFromTop(20);
            auto btnRow = area.removeFromTop(28);
            deleteBtn.setBounds(btnRow.removeFromLeft(110));
            cancelBtn.setBounds(btnRow.removeFromRight(75));
            btnRow.removeFromRight(8);
            saveBtn.setBounds(btnRow.removeFromRight(75));
        }
    };

    auto* editor = new MarkerEditorDialog(currentName, currentStep);
    editor->onSave = [this, markerId](juce::String newName, double newStep)
    {
        if (onPushUndo_)
            onPushUndo_();
        if (newName.isNotEmpty())
            song_.renameMarker(currentPattern_, markerId, newName.toStdString());
        song_.moveMarker(currentPattern_, markerId, newStep);
        if (ruler_ != nullptr)
            ruler_->repaint();
        if (grid_ != nullptr)
            grid_->repaint();
        if (onShowToast_)
            onShowToast_("Updated Marker: " + (newName.isNotEmpty() ? newName : juce::String(markerId)));
    };
    editor->onDelete = [this, markerId]() { markerDeleteRequested(markerId); };

    juce::DialogWindow::LaunchOptions opt;
    opt.content.setOwned(editor);
    opt.dialogTitle = "Edit Timeline Marker #" + juce::String(markerId);
    opt.dialogBackgroundColour = Palette::surface;
    opt.escapeKeyTriggersCloseButton = true;
    opt.useNativeTitleBar = true;
    opt.resizable = false;
    opt.launchAsync();
}

void PatternView::markerDeleteRequested(int markerId)
{
    if (onPushUndo_)
        onPushUndo_();
    if (song_.removeMarker(currentPattern_, markerId))
    {
        if (ruler_ != nullptr)
            ruler_->repaint();
        if (grid_ != nullptr)
            grid_->repaint();
        if (onShowToast_)
            onShowToast_("Deleted Marker " + juce::String(markerId));
    }
}

void PatternView::tabLoopToMarkerSection(int direction)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (pat == nullptr || pat->markers.empty())
        return;

    std::vector<int> bounds;
    bounds.push_back(0);
    for (const auto& m : pat->markers)
    {
        const int st = juce::roundToInt(m.step);
        if (st > bounds.back() && st < pat->lengthSteps())
            bounds.push_back(st);
    }
    bounds.push_back(pat->lengthSteps());
    if (bounds.size() < 2)
        return;

    int curIdx = 0;
    for (std::size_t i = 0; i + 1 < bounds.size(); ++i)
    {
        if (std::abs(loopStartStep_ - bounds[i]) <= 2)
        {
            curIdx = static_cast<int>(i);
            break;
        }
    }

    const int numSections = static_cast<int>(bounds.size()) - 1;
    const int nextIdx = (curIdx + direction + numSections) % numSections;
    setLoopRegion(bounds[static_cast<std::size_t>(nextIdx)], bounds[static_cast<std::size_t>(nextIdx + 1)]);
    if (onShowToast_)
        onShowToast_("Loop section: Step " + juce::String(loopStartStep_ + 1) + " - " + juce::String(loopEndStep_ + 1));
}

void PatternView::setActiveTool(PatternGrid::EditTool tool)
{
    if (grid_ != nullptr)
        grid_->setEditTool(tool);

    selectToolButton_.setToggleState(tool == PatternGrid::EditTool::Select, juce::dontSendNotification);
    paintToolButton_.setToggleState(tool == PatternGrid::EditTool::Paint, juce::dontSendNotification);
    eraseToolButton_.setToggleState(tool == PatternGrid::EditTool::Erase, juce::dontSendNotification);
    splitButton_.setToggleState(tool == PatternGrid::EditTool::Split, juce::dontSendNotification);
}

void PatternView::clipReverseRequested(ClipId clipId)
{
    clipsReverseRequested({clipId});
}

void PatternView::envelopeLockToggleRequested()
{
    const bool next = !song_.envelopeLockEnabled();
    song_.setEnvelopeLockEnabled(next);
    envLockToggle_.setToggleState(next, juce::dontSendNotification);
    if (onShowToast_)
        onShowToast_(next ? "Envelope Lock: ON" : "Envelope Lock: OFF");
}

void PatternView::clipsReverseRequested(const std::vector<ClipId>& clipIds)
{
    if (clipIds.empty())
        return;

    if (onPushUndo_)
        onPushUndo_();

    bool anyReversed = false;
    int reversedCount = 0;
    for (auto cid : clipIds)
    {
        if (song_.findClip(currentPattern_, cid) == nullptr)
            continue;
        const bool current = song_.isClipReversed(currentPattern_, cid);
        if (song_.setClipReversed(currentPattern_, cid, !current))
        {
            ++reversedCount;
            if (!current)
                anyReversed = true;
        }
    }

    if (reversedCount == 0)
        return;

    if (onShowToast_)
    {
        if (reversedCount == 1)
            onShowToast_(anyReversed ? "Clip reversed" : "Clip restored to normal direction");
        else
            onShowToast_(juce::String::formatted("%d clips direction toggled", reversedCount));
    }

    publishSnapshotQuick();
    republish();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::clipsTransposeDelta(const std::vector<ClipId>& clipIds, int deltaSemitones)
{
    std::vector<ClipId> audioClipIds;
    audioClipIds.reserve(clipIds.size());
    for (auto cid : clipIds)
    {
        if (const Clip* c = song_.findClip(currentPattern_, cid); c != nullptr && !c->isMidi())
            audioClipIds.push_back(cid);
    }
    if (audioClipIds.empty())
        return;

    if (onPushUndo_)
        onPushUndo_();

    int lastTranspose = 0;
    for (auto cid : audioClipIds)
    {
        const int cur = song_.clipTranspose(currentPattern_, cid);
        const int next = std::clamp(cur + deltaSemitones, -48, 48);
        song_.setClipTranspose(currentPattern_, cid, next);
        lastTranspose = next;
    }

    if (onShowToast_)
    {
        const int count = static_cast<int>(audioClipIds.size());
        if (count == 1)
            onShowToast_(juce::String::formatted("Transpose: %+d st", lastTranspose));
        else
            onShowToast_(juce::String::formatted("Transposed %d clips (%+d st)", count, deltaSemitones));
    }

    publishSnapshotQuick();
    republish();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::clipsTransposeSet(const std::vector<ClipId>& clipIds, int semitones)
{
    std::vector<ClipId> audioClipIds;
    audioClipIds.reserve(clipIds.size());
    for (auto cid : clipIds)
    {
        if (const Clip* c = song_.findClip(currentPattern_, cid); c != nullptr && !c->isMidi())
            audioClipIds.push_back(cid);
    }
    if (audioClipIds.empty())
        return;

    if (onPushUndo_)
        onPushUndo_();

    const int target = std::clamp(semitones, -48, 48);
    for (auto cid : audioClipIds)
        song_.setClipTranspose(currentPattern_, cid, target);

    if (onShowToast_)
    {
        const int count = static_cast<int>(audioClipIds.size());
        if (count == 1)
            onShowToast_(juce::String::formatted("Transpose: %+d st", target));
        else
            onShowToast_(juce::String::formatted("Set %d clips transpose: %+d st", count, target));
    }

    publishSnapshotQuick();
    republish();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::clipDeleteRequested(ClipId clipId)
{
    clipsDeleteRequested({clipId});
}

void PatternView::clipsDeleteRequested(const std::vector<ClipId>& clipIds)
{
    if (clipIds.empty())
        return;

    const auto* pat = song_.findPattern(currentPattern_);
    ClipId nextClipId;

    if (pat != nullptr)
    {
        const auto lastDeletedId = clipIds.back();
        for (const auto& track : pat->tracks)
        {
            const auto it = std::find_if(track.clips.begin(), track.clips.end(),
                                         [lastDeletedId](const Clip& c) { return c.id == lastDeletedId; });
            if (it != track.clips.end())
            {
                const double curStep = it->startStep;
                const Clip* nextClip = nullptr;
                const Clip* prevClip = nullptr;

                for (const auto& c : track.clips)
                {
                    if (std::find(clipIds.begin(), clipIds.end(), c.id) != clipIds.end())
                        continue;

                    if (c.startStep >= curStep)
                    {
                        if (nextClip == nullptr || c.startStep < nextClip->startStep)
                            nextClip = &c;
                    }
                    else
                    {
                        if (prevClip == nullptr || c.startStep > prevClip->startStep)
                            prevClip = &c;
                    }
                }

                if (nextClip != nullptr)
                    nextClipId = nextClip->id;
                else if (prevClip != nullptr)
                    nextClipId = prevClip->id;

                break;
            }
        }
    }

    if (onPushUndo_)
        onPushUndo_();

    // Capture deleted clip spans for Ripple Edit before removing them
    struct RippleRange
    {
        int track = -1;
        double startStep = 0.0;
        double span = 0.0;
    };
    std::vector<RippleRange> rippleRanges;
    if (song_.rippleEditEnabled() && pat != nullptr)
    {
        for (const auto cid : clipIds)
        {
            for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
            {
                for (const auto& c : pat->tracks[static_cast<std::size_t>(t)].clips)
                {
                    if (c.id == cid)
                    {
                        const double sp = (grid_ != nullptr) ? grid_->clipSpan(c, t) : std::max(1.0, c.lengthSteps);
                        rippleRanges.push_back({t, c.startStep, sp});
                    }
                }
            }
        }
        // Sort right-to-left so multiple deletions ripple cleanly
        std::sort(rippleRanges.begin(), rippleRanges.end(),
                  [](const RippleRange& a, const RippleRange& b) { return a.startStep > b.startStep; });
    }

    for (const auto cid : clipIds)
        song_.removeClip(currentPattern_, cid);

    if (!rippleRanges.empty())
    {
        for (const auto& rr : rippleRanges)
        {
            if (const auto* curPat = song_.findPattern(currentPattern_))
            {
                if (rr.track >= 0 && rr.track < static_cast<int>(curPat->tracks.size()))
                {
                    std::vector<std::pair<ClipId, double>> toShift;
                    for (const auto& c : curPat->tracks[static_cast<std::size_t>(rr.track)].clips)
                    {
                        if (c.startStep > rr.startStep + 1e-4)
                            toShift.push_back({c.id, std::max(0.0, c.startStep - rr.span)});
                    }
                    for (const auto& [cid, newStart] : toShift)
                        song_.moveClip(currentPattern_, cid, rr.track, newStart);
                }
            }
        }
    }

    autoAdjustPatternLength();

    if (onShowToast_)
    {
        const int count = static_cast<int>(clipIds.size());
        onShowToast_(juce::String::formatted("Deleted %d clip%s", count, count > 1 ? "s" : ""));
    }

    if (grid_ != nullptr)
        grid_->setSelectedClip(nextClipId);

    publishSnapshotQuick();
    if (dockPanel_ != nullptr)
        dockPanel_->refreshFromModel();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::clipCutRequested(ClipId clipId)
{
    if (grid_ != nullptr)
    {
        const auto& sel = grid_->selectedClips();
        if (std::find(sel.begin(), sel.end(), clipId) == sel.end())
            grid_->setSelectedClip(clipId);
    }
    cutSelectedClip();
}

void PatternView::clipCopyRequested(ClipId clipId)
{
    if (grid_ != nullptr)
    {
        const auto& sel = grid_->selectedClips();
        if (std::find(sel.begin(), sel.end(), clipId) == sel.end())
            grid_->setSelectedClip(clipId);
    }
    copySelectedClip();
}

void PatternView::clipPasteRequested(int track, int step)
{
    pasteClip(track, step);
}

void PatternView::clipDuplicateRequested(ClipId clipId)
{
    if (grid_ != nullptr)
    {
        const auto& sel = grid_->selectedClips();
        if (std::find(sel.begin(), sel.end(), clipId) == sel.end())
            grid_->setSelectedClip(clipId);
    }
    duplicateSelectedClip();
}

void PatternView::copySelectedClip()
{
    if (grid_ == nullptr)
        return;

    const auto* pat = song_.findPattern(currentPattern_);
    if (!pat)
        return;

    const auto& selected = grid_->selectedClips();
    std::vector<ClipId> targetIds = selected;
    if (targetIds.empty() && grid_->selectedClip().isValid())
        targetIds.push_back(grid_->selectedClip());

    if (targetIds.empty())
        return;

    ClipClipboard cb;
    cb.sourcePatternId = currentPattern_;
    cb.minStartStep = std::numeric_limits<int>::max();
    cb.maxEndStep = 0;

    for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
    {
        const auto& track = pat->tracks[static_cast<std::size_t>(t)];
        for (const auto& c : track.clips)
        {
            if (std::find(targetIds.begin(), targetIds.end(), c.id) != targetIds.end())
            {
                const double span = grid_->clipSpan(c, t);
                ClipboardClipItem item;
                item.sampleId = c.sampleId;
                item.isMidi = c.isMidi() || track.isMidi();
                item.sourceTrackIndex = t;
                item.sourceTrackName = track.name;
                item.sourceTrackSampleId = track.sampleId;
                item.sourceTrackKind = track.kindOverride;
                item.lengthSteps = c.lengthSteps;
                item.offsetSteps = c.offsetSteps;
                item.gain = c.gain;
                item.fadeInSteps = c.fadeInSteps;
                item.fadeOutSteps = c.fadeOutSteps;
                item.reversed = c.reversed;
                item.transposeSemitones = c.transposeSemitones;
                item.volumeEnvelope = c.volumeEnvelope;
                item.panEnvelope = c.panEnvelope;
                item.fxChain = c.fxChain;
                item.midiNotes = c.midiNotes;
                item.midiCC = c.midiCC;
                item.originalStartStep = c.startStep;
                item.span = span;

                cb.minStartStep = std::min(cb.minStartStep, c.startStep);
                const double endStep = c.startStep + (span > 0.0 ? span : (c.lengthSteps > 0.0 ? c.lengthSteps : 4.0));
                cb.maxEndStep = std::max(cb.maxEndStep, endStep);
                cb.items.push_back(std::move(item));
            }
        }
    }

    if (cb.items.empty())
        return;

    cb.primaryTrackIndex = cb.items.front().sourceTrackIndex;
    pasteTargetTrack_ = -1;
    pasteTargetStep_ = -1;
    clipClipboard_ = std::move(cb);

    if (onShowToast_)
    {
        if (clipClipboard_->items.size() == 1)
            onShowToast_("Clip copied to clipboard");
        else
            onShowToast_(juce::String::formatted("%d clips copied to clipboard",
                                                 static_cast<int>(clipClipboard_->items.size())));
    }
}

void PatternView::cutSelectedClip()
{
    if (grid_ == nullptr)
        return;

    const auto& selected = grid_->selectedClips();
    std::vector<ClipId> toDelete = selected;
    if (toDelete.empty() && grid_->selectedClip().isValid())
        toDelete.push_back(grid_->selectedClip());

    if (toDelete.empty())
        return;

    copySelectedClip();
    clipsDeleteRequested(toDelete);
    if (onShowToast_)
    {
        if (toDelete.size() == 1)
            onShowToast_("Clip cut");
        else
            onShowToast_(juce::String::formatted("%d clips cut", static_cast<int>(toDelete.size())));
    }
}

int PatternView::findOrCreateRespectiveTrack(PatternId destPatternId, int sourceTrackIndex,
                                             const std::string& sourceTrackName, SampleId sourceTrackSampleId,
                                             SampleId clipSampleId, std::optional<SampleKind> sourceTrackKind,
                                             std::unordered_set<int>& claimedDestTracks)
{
    auto* destPat = song_.findPattern(destPatternId);
    if (destPat == nullptr)
        return -1;

    const SampleId sampleToMatch = sourceTrackSampleId.isValid() ? sourceTrackSampleId : clipSampleId;
    const juce::String trimmedSourceName = juce::String(sourceTrackName).trim();

    // 1. Check if track at sourceTrackIndex exists and matches sample or is empty
    if (sourceTrackIndex >= 0 && sourceTrackIndex < static_cast<int>(destPat->tracks.size()))
    {
        if (claimedDestTracks.find(sourceTrackIndex) == claimedDestTracks.end())
        {
            auto& candidateTrack = destPat->tracks[static_cast<std::size_t>(sourceTrackIndex)];
            if (sampleToMatch.isValid() && candidateTrack.sampleId == sampleToMatch)
            {
                claimedDestTracks.insert(sourceTrackIndex);
                return sourceTrackIndex;
            }
            if (!candidateTrack.sampleId.isValid() && candidateTrack.clips.empty())
            {
                if (sampleToMatch.isValid())
                    song_.setPatternTrackSample(destPatternId, sourceTrackIndex, sampleToMatch);
                if (trimmedSourceName.isNotEmpty())
                    song_.renamePatternTrack(destPatternId, sourceTrackIndex, trimmedSourceName.toStdString());
                if (sourceTrackKind.has_value())
                    song_.setPatternTrackKind(destPatternId, sourceTrackIndex, *sourceTrackKind);
                claimedDestTracks.insert(sourceTrackIndex);
                return sourceTrackIndex;
            }
        }
    }

    // 2. Exact SampleId match on any other unclaimed track in destination pattern
    if (sampleToMatch.isValid())
    {
        for (int i = 0; i < static_cast<int>(destPat->tracks.size()); ++i)
        {
            if (claimedDestTracks.find(i) == claimedDestTracks.end() &&
                destPat->tracks[static_cast<std::size_t>(i)].sampleId == sampleToMatch)
            {
                claimedDestTracks.insert(i);
                return i;
            }
        }
    }

    // 3. Track Name match on any other unclaimed track
    if (trimmedSourceName.isNotEmpty())
    {
        for (int i = 0; i < static_cast<int>(destPat->tracks.size()); ++i)
        {
            if (claimedDestTracks.find(i) == claimedDestTracks.end() &&
                trimmedSourceName.equalsIgnoreCase(
                    juce::String(destPat->tracks[static_cast<std::size_t>(i)].name).trim()))
            {
                if (sampleToMatch.isValid() && !destPat->tracks[static_cast<std::size_t>(i)].sampleId.isValid())
                    song_.setPatternTrackSample(destPatternId, i, sampleToMatch);
                claimedDestTracks.insert(i);
                return i;
            }
        }
    }

    // 4. Any other unclaimed empty track in destination pattern
    for (int i = 0; i < static_cast<int>(destPat->tracks.size()); ++i)
    {
        if (claimedDestTracks.find(i) == claimedDestTracks.end())
        {
            auto& candidateTrack = destPat->tracks[static_cast<std::size_t>(i)];
            if (!candidateTrack.sampleId.isValid() && candidateTrack.clips.empty())
            {
                if (sampleToMatch.isValid())
                    song_.setPatternTrackSample(destPatternId, i, sampleToMatch);
                if (trimmedSourceName.isNotEmpty())
                    song_.renamePatternTrack(destPatternId, i, trimmedSourceName.toStdString());
                if (sourceTrackKind.has_value())
                    song_.setPatternTrackKind(destPatternId, i, *sourceTrackKind);
                claimedDestTracks.insert(i);
                return i;
            }
        }
    }

    // 5. Track DOES NOT EXIST for this clip -> CREATE IT!
    if (static_cast<int>(destPat->tracks.size()) < kTracksPerPattern)
    {
        const int newTrackIdx = song_.addTrackToPattern(destPatternId, sampleToMatch);
        if (newTrackIdx >= 0)
        {
            if (trimmedSourceName.isNotEmpty())
                song_.renamePatternTrack(destPatternId, newTrackIdx, trimmedSourceName.toStdString());
            if (sourceTrackKind.has_value())
                song_.setPatternTrackKind(destPatternId, newTrackIdx, *sourceTrackKind);
            claimedDestTracks.insert(newTrackIdx);
            return newTrackIdx;
        }
    }

    // Fallback: clamped sourceTrackIndex
    return std::clamp(sourceTrackIndex, 0, static_cast<int>(destPat->tracks.size()) - 1);
}

void PatternView::pasteClip(int targetTrack, int targetStep)
{
    if (!clipClipboard_.has_value() || clipClipboard_->items.empty())
        return;

    const auto* pat = song_.findPattern(currentPattern_);
    if (!pat || pat->tracks.empty())
        return;

    const auto& cb = *clipClipboard_;
    const bool isCrossPattern = (cb.sourcePatternId != currentPattern_);
    const int patLength = pat->lengthSteps();
    const int initialTrackCount = static_cast<int>(pat->tracks.size());

    // Map source track index -> destination track index for this paste operation
    std::unordered_map<int, int> sourceToDestTrackMap;
    std::unordered_set<int> claimedDestTracks;

    auto getDestTrack = [&](const ClipboardClipItem& item) -> int
    {
        if (isCrossPattern)
        {
            auto it = sourceToDestTrackMap.find(item.sourceTrackIndex);
            if (it != sourceToDestTrackMap.end())
                return it->second;

            int destT = findOrCreateRespectiveTrack(currentPattern_, item.sourceTrackIndex, item.sourceTrackName,
                                                    item.sourceTrackSampleId, item.sampleId, item.sourceTrackKind,
                                                    claimedDestTracks);
            sourceToDestTrackMap[item.sourceTrackIndex] = destT;
            return destT;
        }
        else
        {
            // Within same pattern
            int baseTrack = (targetTrack >= 0) ? targetTrack
                                               : ((pasteTargetTrack_ >= 0) ? pasteTargetTrack_ : item.sourceTrackIndex);
            if (cb.items.size() == 1)
                return std::clamp(baseTrack, 0,
                                  static_cast<int>(song_.findPattern(currentPattern_)->tracks.size()) - 1);

            const int offset = baseTrack - cb.primaryTrackIndex;
            return std::clamp(item.sourceTrackIndex + offset, 0,
                              static_cast<int>(song_.findPattern(currentPattern_)->tracks.size()) - 1);
        }
    };

    int baseStep = targetStep;
    if (baseStep < 0)
    {
        if (isCrossPattern)
        {
            // For cross-pattern paste without explicit step target, keep exact clip start steps
            baseStep = -1;
        }
        else
        {
            baseStep = (pasteTargetStep_ >= 0) ? pasteTargetStep_ : -1;
            if (grid_ != nullptr)
            {
                const double ph = grid_->playheadStep();
                if (ph >= 0.0 && ph < static_cast<double>(patLength) && std::abs(ph - cb.minStartStep) > 0.001)
                {
                    const int r = grid_->rasterSteps();
                    baseStep = (r > 0) ? ((static_cast<int>(ph) / r) * r) : juce::roundToInt(ph);
                }
            }
        }
    }

    if (onPushUndo_)
        onPushUndo_();

    std::vector<ClipId> newClipIds;
    int maxPastedEndStep = 0;
    int firstPastedTrack = -1;

    // Pre-compute destination step for each item and ensure the pattern is long enough
    // so multi-clip groups never wrap or get truncated at the pattern boundary.
    auto computeDestStep = [&](const ClipboardClipItem& item) -> double
    {
        if (baseStep >= 0)
            return static_cast<double>(baseStep) + (item.originalStartStep - cb.minStartStep);
        if (isCrossPattern)
            return item.originalStartStep;
        return cb.maxEndStep + (item.originalStartStep - cb.minStartStep);
    };

    double maxNeededEndStep = static_cast<double>(patLength);
    for (const auto& item : cb.items)
    {
        const double destStep = computeDestStep(item);
        const double span = item.span > 0.0 ? item.span : (item.lengthSteps > 0.0 ? item.lengthSteps : 4.0);
        maxNeededEndStep = std::max(maxNeededEndStep, destStep + span);
    }
    if (maxNeededEndStep > static_cast<double>(patLength))
    {
        const int spb = std::max(1, song_.stepsPerBar());
        const int neededBars =
            std::max(pat->lengthBars, static_cast<int>(std::ceil(maxNeededEndStep / static_cast<double>(spb))));
        song_.setPatternLength(currentPattern_, neededBars);
    }

    const int updatedPatLength =
        song_.findPattern(currentPattern_) != nullptr ? song_.findPattern(currentPattern_)->lengthSteps() : patLength;

    bool skippedIncompatible = false;
    for (const auto& item : cb.items)
    {
        int destTrack = getDestTrack(item);
        if (destTrack < 0)
            continue;

        if (const auto* curPat = song_.findPattern(currentPattern_);
            curPat != nullptr && destTrack < static_cast<int>(curPat->tracks.size()) &&
            curPat->tracks[static_cast<std::size_t>(destTrack)].isMidi() != item.isMidi)
        {
            if (!isCrossPattern && item.sourceTrackIndex >= 0 &&
                item.sourceTrackIndex < static_cast<int>(curPat->tracks.size()) &&
                curPat->tracks[static_cast<std::size_t>(item.sourceTrackIndex)].isMidi() == item.isMidi)
            {
                destTrack = item.sourceTrackIndex;
            }
            else
            {
                skippedIncompatible = true;
                continue;
            }
        }

        const double destStep = std::max(0.0, computeDestStep(item));

        std::optional<ClipId> newClipId;
        if (item.isMidi)
        {
            const double effLen = item.lengthSteps > 0.0
                                      ? item.lengthSteps
                                      : (item.span > 0.0 ? item.span : static_cast<double>(song_.stepsPerBar()));
            newClipId = song_.placeMidiClip(currentPattern_, destTrack, destStep, effLen);
            if (newClipId.has_value())
            {
                if (item.offsetSteps > 0.0)
                    song_.resizeClip(currentPattern_, *newClipId, destStep, effLen, item.offsetSteps);
                if (!item.midiNotes.empty())
                    song_.setClipMidiNotes(currentPattern_, *newClipId, item.midiNotes);
                if (!item.midiCC.empty())
                    song_.setClipMidiCC(currentPattern_, *newClipId, item.midiCC);
            }
        }
        else
        {
            newClipId = song_.placeClip(currentPattern_, destTrack, item.sampleId, destStep, item.lengthSteps,
                                        item.offsetSteps);
        }
        if (newClipId.has_value())
        {
            if (!item.isMidi && item.reversed)
                song_.setClipReversed(currentPattern_, *newClipId, true);
            song_.setClipEnvelope(currentPattern_, *newClipId, item.gain, item.fadeInSteps, item.fadeOutSteps);
            if (item.transposeSemitones != 0)
                song_.setClipTranspose(currentPattern_, *newClipId, item.transposeSemitones);
            if (!item.volumeEnvelope.empty())
                song_.setClipVolumeEnvelope(currentPattern_, *newClipId, item.volumeEnvelope);
            if (!item.panEnvelope.empty())
                song_.setClipPanEnvelope(currentPattern_, *newClipId, item.panEnvelope);
            if (!item.fxChain.empty())
                song_.setClipFxChain(currentPattern_, *newClipId, item.fxChain);
            newClipIds.push_back(*newClipId);
            if (firstPastedTrack < 0 || item.sourceTrackIndex == cb.primaryTrackIndex)
                firstPastedTrack = destTrack;
            const double span = item.span > 0.0 ? item.span : (item.lengthSteps > 0.0 ? item.lengthSteps : 4.0);
            maxPastedEndStep = std::max(maxPastedEndStep, juce::roundToInt(destStep + span));
        }
    }

    if (!newClipIds.empty())
    {
        pasteTargetTrack_ = (firstPastedTrack >= 0) ? firstPastedTrack : 0;
        pasteTargetStep_ = maxPastedEndStep < updatedPatLength ? maxPastedEndStep : updatedPatLength;

        if (grid_ != nullptr)
        {
            grid_->setSelectedClips(newClipIds);
            grid_->setCursorPosition(pasteTargetTrack_, pasteTargetStep_);
        }

        trackHeaders_->updateFromModel();
        syncAllTrackMixes();
        autoAdjustPatternLength();
        publishSnapshotQuick();
        republish();
        if (dockPanel_ != nullptr)
            dockPanel_->refreshFromModel();
        resized();
        if (grid_ != nullptr)
            grid_->repaint();

        const int currentTrackCount = song_.findPattern(currentPattern_) != nullptr
                                          ? static_cast<int>(song_.findPattern(currentPattern_)->tracks.size())
                                          : initialTrackCount;
        const int createdCount = currentTrackCount - initialTrackCount;

        if (onShowToast_)
        {
            if (isCrossPattern)
            {
                if (createdCount > 0)
                {
                    onShowToast_(juce::String::formatted(
                        "Pasted %d clip%s and created %d track%s", static_cast<int>(newClipIds.size()),
                        newClipIds.size() > 1 ? "s" : "", createdCount, createdCount > 1 ? "s" : ""));
                }
                else if (newClipIds.size() == 1)
                    onShowToast_("Clip pasted to respective track");
                else
                    onShowToast_(juce::String::formatted("%d clips pasted to respective tracks",
                                                         static_cast<int>(newClipIds.size())));
            }
            else
            {
                if (newClipIds.size() == 1)
                    onShowToast_("Clip pasted");
                else
                    onShowToast_(juce::String::formatted("%d clips pasted", static_cast<int>(newClipIds.size())));
            }
        }
    }
    else if (skippedIncompatible && onShowToast_)
    {
        onShowToast_("Cannot paste clip onto an incompatible track type (MIDI vs Audio)");
    }
}

void PatternView::duplicateSelectedClip()
{
    if (grid_ == nullptr)
        return;

    const auto& selected = grid_->selectedClips();
    std::vector<ClipId> targetIds = selected;
    if (targetIds.empty() && grid_->selectedClip().isValid())
        targetIds.push_back(grid_->selectedClip());

    if (targetIds.empty())
        return;

    copySelectedClip();
    if (!clipClipboard_.has_value() || clipClipboard_->items.empty())
        return;

    const auto* pat = song_.findPattern(currentPattern_);
    if (!pat)
        return;

    const auto& cb = *clipClipboard_;
    const double spanTotal = cb.maxEndStep - cb.minStartStep;
    const double stepOffset = spanTotal > 0.0 ? spanTotal : 4.0;

    double maxNeededEnd = 0.0;
    for (const auto& item : cb.items)
        maxNeededEnd = std::max(maxNeededEnd, item.originalStartStep + stepOffset +
                                                  (item.lengthSteps > 0.0 ? item.lengthSteps : 4.0));
    const int neededBars =
        std::max(1, static_cast<int>(std::ceil((maxNeededEnd - 1e-4) / static_cast<double>(kStepsPerBar))));
    if (neededBars > pat->lengthBars)
    {
        song_.setPatternLength(currentPattern_, neededBars);
        pat = song_.findPattern(currentPattern_);
    }

    if (onPushUndo_)
        onPushUndo_();

    std::vector<ClipId> newClipIds;
    for (const auto& item : cb.items)
    {
        const double destStep = item.originalStartStep + stepOffset;
        if (destStep >= pat->lengthSteps())
            continue;

        std::optional<ClipId> newClipId;
        if (item.isMidi)
        {
            const double effLen = item.lengthSteps > 0.0
                                      ? item.lengthSteps
                                      : (item.span > 0.0 ? item.span : static_cast<double>(song_.stepsPerBar()));
            newClipId = song_.placeMidiClip(currentPattern_, item.sourceTrackIndex, destStep, effLen);
            if (newClipId.has_value())
            {
                if (item.offsetSteps > 0.0)
                    song_.resizeClip(currentPattern_, *newClipId, destStep, effLen, item.offsetSteps);
                if (!item.midiNotes.empty())
                    song_.setClipMidiNotes(currentPattern_, *newClipId, item.midiNotes);
                if (!item.midiCC.empty())
                    song_.setClipMidiCC(currentPattern_, *newClipId, item.midiCC);
            }
        }
        else
        {
            newClipId = song_.placeClip(currentPattern_, item.sourceTrackIndex, item.sampleId, destStep,
                                        item.lengthSteps, item.offsetSteps);
        }
        if (newClipId.has_value())
        {
            if (!item.isMidi && item.reversed)
                song_.setClipReversed(currentPattern_, *newClipId, true);
            song_.setClipEnvelope(currentPattern_, *newClipId, item.gain, item.fadeInSteps, item.fadeOutSteps);
            if (item.transposeSemitones != 0)
                song_.setClipTranspose(currentPattern_, *newClipId, item.transposeSemitones);
            if (!item.volumeEnvelope.empty())
                song_.setClipVolumeEnvelope(currentPattern_, *newClipId, item.volumeEnvelope);
            if (!item.panEnvelope.empty())
                song_.setClipPanEnvelope(currentPattern_, *newClipId, item.panEnvelope);
            if (!item.fxChain.empty())
                song_.setClipFxChain(currentPattern_, *newClipId, item.fxChain);
            newClipIds.push_back(*newClipId);
        }
    }

    if (!newClipIds.empty())
    {
        autoAdjustPatternLength();
        grid_->setSelectedClips(newClipIds);
        grid_->setCursorPosition(-1, -1);
        if (onShowToast_)
        {
            if (newClipIds.size() == 1)
                onShowToast_("Clip duplicated");
            else
                onShowToast_(juce::String::formatted("%d clips duplicated", static_cast<int>(newClipIds.size())));
        }
        publishSnapshotQuick();
        republish();
        grid_->repaint();
    }
}

void PatternView::clipDuplicatedTo(ClipId clipId, int track, double startStep)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (!pat || track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;

    const Clip* clip = nullptr;
    for (const auto& t : pat->tracks)
    {
        for (const auto& c : t.clips)
        {
            if (c.id == clipId)
            {
                clip = &c;
                break;
            }
        }
    }
    if (clip == nullptr)
        return;

    // Copy clip data by value before mutating pattern/clips vectors
    const Clip srcClip = *clip;
    const bool isMidiClip = srcClip.isMidi();
    if (pat->tracks[static_cast<std::size_t>(track)].isMidi() != isMidiClip)
        return;
    const double effLen = srcClip.lengthSteps > 0.0 ? srcClip.lengthSteps : static_cast<double>(song_.stepsPerBar());

    const int neededBars =
        std::max(1, static_cast<int>(std::ceil(((startStep + effLen) - 1e-4) / static_cast<double>(kStepsPerBar))));
    if (neededBars > pat->lengthBars)
    {
        song_.setPatternLength(currentPattern_, neededBars);
        pat = song_.findPattern(currentPattern_);
    }

    if (onPushUndo_)
        onPushUndo_();

    std::optional<ClipId> newClipId;
    if (isMidiClip)
    {
        newClipId = song_.placeMidiClip(currentPattern_, track, startStep, effLen);
        if (newClipId.has_value())
        {
            if (srcClip.offsetSteps > 0.0)
                song_.resizeClip(currentPattern_, *newClipId, startStep, effLen, srcClip.offsetSteps);
            if (!srcClip.midiNotes.empty())
                song_.setClipMidiNotes(currentPattern_, *newClipId, srcClip.midiNotes);
            if (!srcClip.midiCC.empty())
                song_.setClipMidiCC(currentPattern_, *newClipId, srcClip.midiCC);
        }
    }
    else
    {
        newClipId = song_.placeClip(currentPattern_, track, srcClip.sampleId, startStep, srcClip.lengthSteps,
                                    srcClip.offsetSteps);
    }

    if (newClipId.has_value())
    {
        if (!isMidiClip && srcClip.reversed)
            song_.setClipReversed(currentPattern_, *newClipId, true);
        song_.setClipEnvelope(currentPattern_, *newClipId, srcClip.gain, srcClip.fadeInSteps, srcClip.fadeOutSteps);
        if (srcClip.transposeSemitones != 0)
            song_.setClipTranspose(currentPattern_, *newClipId, srcClip.transposeSemitones);
        if (!srcClip.volumeEnvelope.empty())
            song_.setClipVolumeEnvelope(currentPattern_, *newClipId, srcClip.volumeEnvelope);
        if (!srcClip.panEnvelope.empty())
            song_.setClipPanEnvelope(currentPattern_, *newClipId, srcClip.panEnvelope);
        if (!srcClip.fxChain.empty())
            song_.setClipFxChain(currentPattern_, *newClipId, srcClip.fxChain);
        pasteTargetTrack_ = track;
        pasteTargetStep_ = juce::roundToInt(startStep);
        autoAdjustPatternLength();
        if (grid_ != nullptr)
            grid_->setSelectedClip(*newClipId);
        publishSnapshotQuick();
        republish();
        if (grid_ != nullptr)
            grid_->repaint();
    }
}

void PatternView::gridCellClicked(int track, int step)
{
    pasteTargetTrack_ = track;
    pasteTargetStep_ = step;
    if (track >= 0 && trackHeaders_ != nullptr)
    {
        trackHeaders_->setSelectedTrack(track);
        syncActiveMidiTrack(track);
        if (dockPanel_ != nullptr)
            dockPanel_->selectTracks(trackHeaders_->selectedTracks(), track);
    }
    if (grid_ != nullptr)
    {
        grid_->setSelectedClip({});
        grid_->setCursorPosition(track, step);
    }
}

void PatternView::gridCellDoubleClicked(int track, int step)
{
    const auto* pat = song_.findPattern(currentPattern_);
    if (!pat || track < 0 || track >= static_cast<int>(pat->tracks.size()))
        return;

    if (pat->tracks[static_cast<std::size_t>(track)].isMidi())
    {
        if (onPushUndo_)
            onPushUndo_();
        const int spb = song_.stepsPerBar();
        const double snappedBarStart = static_cast<double>((step / spb) * spb);
        if (auto newClipId = song_.placeMidiClip(currentPattern_, track, snappedBarStart, static_cast<double>(spb)))
        {
            if (grid_ != nullptr)
            {
                grid_->setSelectedClip(*newClipId);
                grid_->clearCursor();
            }
            autoAdjustPatternLength();
            publishSnapshotQuick();
            republish();
            if (grid_ != nullptr)
                grid_->repaint();
            ensureDockVisible();
            if (dockPanel_ != nullptr)
                dockPanel_->showPianoRollForClip(*newClipId, track);
        }
        return;
    }

    SampleId sid = pat->tracks[static_cast<std::size_t>(track)].sampleId;
    if (!sid.isValid())
        sid = activeSample_;
    if (!sid.isValid())
        return;

    if (onPushUndo_)
        onPushUndo_();

    auto newClipId = song_.placeClip(currentPattern_, track, sid, step);
    if (newClipId.has_value() && grid_ != nullptr)
    {
        grid_->setSelectedClip(*newClipId);
        grid_->clearCursor();
    }
    autoAdjustPatternLength();
    publishSnapshotQuick();
    republish();
    if (grid_ != nullptr)
        grid_->repaint();
}

void PatternView::fileDroppedOnGrid(const juce::String& filePath, int track, int step)
{
    handleFileDrop(filePath, track, step, true);
}

void PatternView::fileDroppedOnTrack(const juce::String& filePath, int track)
{
    handleFileDrop(filePath, track, 0, false);
}

void PatternView::handleFileDrop(const juce::String& filePath, int targetTrack, int step, bool hasSpecificStep)
{
    importAndAssignToTrack(filePath, targetTrack, step, hasSpecificStep);
}

void PatternView::importAndAssignToTrack(const juce::String& filePath, int targetTrack, int step, bool hasSpecificStep,
                                         std::optional<SampleKind> explicitKind)
{
    const std::filesystem::path p(filePath.toStdString());
    if (MidiFileIO::isMidiFile(p))
    {
        auto imported = MidiFileIO::importMidiFile(p);
        if (!imported.has_value() || imported->tracks.empty())
            return;

        if (onPushUndo_)
            onPushUndo_();

        const int targetStep = hasSpecificStep ? std::max(0, step) : 0;
        double maxEndStep = 0.0;
        for (const auto& mt : imported->tracks)
        {
            const int newTrack = song_.addMidiTrackToPattern(currentPattern_, mt.name);
            if (newTrack < 0)
                continue;
            if (mt.channel >= 1 && mt.channel <= 16)
            {
                song_.setPatternTrackMidiInput(currentPattern_, newTrack, "", mt.channel, true);
                song_.setTrackMidiOutputChannel(currentPattern_, newTrack, mt.channel);
            }
            if (mt.isDrumTrack)
                song_.setPatternTrackDrumMode(currentPattern_, newTrack, true);
            if (auto clipId = song_.placeMidiClip(currentPattern_, newTrack, targetStep, mt.lengthSteps))
            {
                if (Clip* clip = song_.findClip(currentPattern_, *clipId))
                {
                    clip->midiNotes = mt.notes;
                    clip->midiCC = mt.ccEvents;
                }
                maxEndStep = std::max(maxEndStep, static_cast<double>(targetStep) + mt.lengthSteps);
            }
        }

        const int spb = song_.stepsPerBar();
        const int neededBars = std::max(1, static_cast<int>(std::ceil((maxEndStep - 1e-4) / static_cast<double>(spb))));
        if (const auto* pat = song_.findPattern(currentPattern_); pat != nullptr && neededBars > pat->lengthBars)
            song_.setPatternLength(currentPattern_, neededBars);

        autoAdjustPatternLength();
        updateLengthSelector();
        trackHeaders_->updateFromModel();
        publishSnapshotQuick();
        republish();
        resized();
        if (onShowToast_)
            onShowToast_("Imported " + juce::String(static_cast<int>(imported->tracks.size())) + " MIDI track(s)");
        return;
    }

    if (!importer_.isSupportedFormat(p))
        return;

    // Stop Explorer preview playback immediately when a file is dropped or added to a track
    if (engine_.sequencer().isPreviewActive())
        engine_.sequencer().stopPreview();

    const juce::String lowerName = filePath.toLowerCase();
    bool hasAcidOneShot = false;
    SampleKind kind = SampleKind::OneShot;
    if (explicitKind.has_value())
    {
        kind = *explicitKind;
    }
    else
    {
        if (auto acid = AcidChunkReader::readFromFile(p))
        {
            hasAcidOneShot = acid->isOneShot;
            kind = acid->isOneShot ? SampleKind::OneShot : SampleKind::Loop;
        }
        else if (lowerName.contains("loop") || lowerName.contains("bpm") ||
                 lowerName.contains("bar") || lowerName.contains("beat"))
        {
            kind = SampleKind::Loop;
        }
    }

    int bars = 1;
    if (lowerName.contains("2bar") || lowerName.contains("2_bar") || lowerName.contains("2 bar"))
        bars = 2;
    else if (lowerName.contains("4bar") || lowerName.contains("4_bar") || lowerName.contains("4 bar"))
        bars = 4;

    auto res = importer_.importFile(p, engine_.sampleRate(), kind, bars, std::nullopt, song_.bpm());
    if (!res.has_value())
        return;

    if (explicitKind.has_value())
    {
        res->sample.kind = *explicitKind;
    }
    else if (!hasAcidOneShot && res->sample.kind == SampleKind::OneShot)
    {
        const bool looksExplicitOneShot = lowerName.contains("oneshot") || lowerName.contains("one_shot") ||
                                          lowerName.contains("one-shot") || lowerName.contains("hit") ||
                                          lowerName.contains("shot");
        if (!looksExplicitOneShot && res->sample.durationSeconds >= 1.2 && res->sample.durationSeconds <= 24.0)
        {
            res->sample.kind = SampleKind::Loop;
            const double refBpm = (song_.bpm() > 20.0) ? song_.bpm() : 120.0;
            const double secPerBar = (60.0 / refBpm) * 4.0;
            const int estBars = std::max(1, static_cast<int>(std::round(res->sample.durationSeconds / secPerBar)));
            res->sample.loopBars = estBars;
            res->sample.loopBeats = static_cast<double>(estBars * kBeatsPerBar);
            res->sample.acidBpm = Timing::loopBpm(res->sample.durationSeconds, estBars);
        }
    }

    if (onPushUndo_)
        onPushUndo_();

    const SampleKind importedKind = res->sample.kind;
    const double stepSec = (60.0 / song_.bpm()) / static_cast<double>(kStepsPerBeat);
    const int sampleSteps =
        (importedKind == SampleKind::Loop)
            ? std::max(1, static_cast<int>(std::ceil(res->sample.loopCycleSteps())))
            : std::max(1, static_cast<int>(std::ceil(res->sample.durationSeconds / std::max(0.001, stepSec))));

    const auto sampleId = song_.addSample(std::move(res->sample));
    stretchCache_.setRawAudio(sampleId, std::make_shared<const AudioData>(std::move(res->audio)));
    activeSample_ = sampleId;

    const auto* pat = song_.findPattern(currentPattern_);
    const int targetStep = hasSpecificStep ? step : 0;
    const int neededEndStep = targetStep + sampleSteps;
    const int neededBars =
        std::max(1, static_cast<int>(std::ceil((neededEndStep - 1e-4) / static_cast<double>(kStepsPerBar))));
    if (pat != nullptr && neededBars > pat->lengthBars)
    {
        song_.setPatternLength(currentPattern_, neededBars);
        pat = song_.findPattern(currentPattern_);
    }

    if (pat != nullptr && targetTrack >= 0 && targetTrack < static_cast<int>(pat->tracks.size()))
    {
        song_.replaceTrackSample(currentPattern_, targetTrack, sampleId);
        song_.setPatternTrackKind(currentPattern_, targetTrack, importedKind);
        if (hasSpecificStep)
            song_.placeClip(currentPattern_, targetTrack, sampleId, step);
    }
    else
    {
        const int newTrack = song_.addTrackToPattern(currentPattern_, sampleId);
        song_.setPatternTrackKind(currentPattern_, newTrack, importedKind);
        song_.placeClip(currentPattern_, newTrack, sampleId, targetStep);
    }

    autoAdjustPatternLength();
    updateSampleSelector();
    updateLengthSelector();
    trackHeaders_->updateFromModel();
    publishSnapshotQuick();
    republish();

    // Ensure newly loaded track/clip is visible at a reasonable zoom level
    if (grid_ != nullptr && gridViewport_ != nullptr)
    {
        const int clipEndPx = grid_->stepToX(static_cast<double>(neededEndStep));
        const int visibleW = std::max(100, gridViewport_->getWidth() - StudioOneZoomCorner::kThickness - 8);
        if (clipEndPx > visibleW)
            fitZoomToProject(8, 32);
        else
            resized();
    }
    else
    {
        resized();
    }
}

bool PatternView::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (SampleImporter::isSupportedExtension(f))
            return true;
    return false;
}

void PatternView::filesDropped(const juce::StringArray& files, int /*x*/, int /*y*/)
{
    for (const auto& f : files)
        handleFileDrop(f, -1, 0, false);
}

bool PatternView::isInterestedInDragSource(const SourceDetails& dragSourceDetails)
{
    if (dragSourceDetails.description.isString())
        return SampleImporter::isSupportedExtension(dragSourceDetails.description.toString());
    return false;
}

void PatternView::itemDropped(const SourceDetails& dragSourceDetails)
{
    if (dragSourceDetails.description.isString())
        handleFileDrop(dragSourceDetails.description.toString(), -1, 0, false);
}

void PatternView::setZoom(float x, float y)
{
    applyZoom(x, y, {0, 0});
}

void PatternView::zoomRequested(float deltaX, float deltaY, juce::Point<int> anchorInGrid)
{
    applyZoom(zoomX_ * deltaX, zoomY_ * deltaY, anchorInGrid);
}

void PatternView::zoomToLevelRequested(float targetZoomX, double anchorStep, int anchorViewportX)
{
    applyZoomAtStep(targetZoomX, anchorStep, anchorViewportX);
}

void PatternView::applyZoomAtStep(float targetZoomX, double anchorStep, int anchorViewportX)
{
    const float newZoomX = std::clamp(targetZoomX, StudioOneZoomCorner::kMinZoomX, StudioOneZoomCorner::kMaxZoomX);
    song_.setPatternZoom(newZoomX, zoomY_);

    if (std::abs(newZoomX - zoomX_) < 0.0005f)
        return;

    zoomX_ = newZoomX;

    if (gridViewport_ != nullptr)
        gridViewport_->zoomCorner().setZoomLevels(zoomX_, zoomY_);

    if (grid_ != nullptr)
        grid_->setZoom(zoomX_, zoomY_);
    if (trackHeaders_ != nullptr)
        trackHeaders_->setTrackHeight(grid_->trackHeight());

    resized();

    if (gridViewport_ != nullptr && grid_ != nullptr)
    {
        const double newStepW = grid_->stepWidthDouble();
        const int newVpX = juce::roundToInt(anchorStep * newStepW - static_cast<double>(anchorViewportX));
        gridViewport_->setViewPosition(std::max(0, newVpX), gridViewport_->getViewPositionY());
        if (ruler_ != nullptr)
        {
            ruler_->setScrollX(gridViewport_->getViewPositionX());
            ruler_->repaint();
        }
        if (masterBusLane_ != nullptr)
        {
            masterBusLane_->setScrollX(gridViewport_->getViewPositionX());
            masterBusLane_->repaint();
        }
    }
}

void PatternView::applyZoom(float targetZoomX, float targetZoomY, juce::Point<int> anchorInGrid)
{
    const float newZoomX = std::clamp(targetZoomX, StudioOneZoomCorner::kMinZoomX, StudioOneZoomCorner::kMaxZoomX);
    const float newZoomY = std::clamp(targetZoomY, 1.0f, 2.5f);

    song_.setPatternZoom(newZoomX, newZoomY);

    if (std::abs(newZoomX - zoomX_) < 0.001f && std::abs(newZoomY - zoomY_) < 0.001f)
        return;

    const double ratioX = static_cast<double>(newZoomX) / static_cast<double>(zoomX_);
    const int vpX = gridViewport_->getViewPositionX();
    const int newVpX =
        (anchorInGrid.x == 0 && anchorInGrid.y == 0)
            ? juce::roundToInt(static_cast<double>(vpX) * ratioX)
            : juce::roundToInt(static_cast<double>(vpX) + static_cast<double>(anchorInGrid.x) * (ratioX - 1.0));

    zoomX_ = newZoomX;
    zoomY_ = newZoomY;

    if (gridViewport_ != nullptr)
        gridViewport_->zoomCorner().setZoomLevels(zoomX_, zoomY_);

    if (grid_ != nullptr)
        grid_->setZoom(zoomX_, zoomY_);
    if (trackHeaders_ != nullptr)
        trackHeaders_->setTrackHeight(grid_->trackHeight());

    resized();

    if (gridViewport_ != nullptr)
    {
        gridViewport_->setViewPosition(std::max(0, newVpX), gridViewport_->getViewPositionY());
        if (ruler_ != nullptr)
        {
            ruler_->setScrollX(gridViewport_->getViewPositionX());
            ruler_->repaint();
        }
        if (masterBusLane_ != nullptr)
        {
            masterBusLane_->setScrollX(gridViewport_->getViewPositionX());
            masterBusLane_->repaint();
        }
    }
}

void PatternView::zoomIn()
{
    const auto anchor = gridViewport_ != nullptr ? gridViewport_->getViewArea().getCentre() : juce::Point<int>(0, 0);
    applyZoom(zoomX_ * 1.25f, zoomY_, anchor);
}

void PatternView::zoomOut()
{
    const auto anchor = gridViewport_ != nullptr ? gridViewport_->getViewArea().getCentre() : juce::Point<int>(0, 0);
    applyZoom(zoomX_ / 1.25f, zoomY_, anchor);
}

void PatternView::resetZoom()
{
    fitZoomToProject(4, 64);
}

void PatternView::fitZoomToProject(int minBarsVisible, int maxBarsVisible)
{
    const int viewW = gridViewport_ != nullptr
                          ? std::max(0, gridViewport_->getWidth() - StudioOneZoomCorner::kThickness - 4)
                          : std::max(0, getWidth() - trackHeaderWidth_ - 24);
    if (viewW < 120)
    {
        needsInitialAutoFit_ = true;
        return;
    }

    const auto* pat = song_.findPattern(currentPattern_);
    double maxContentStep = 0.0;
    int patternBars = 1;
    if (pat != nullptr)
    {
        patternBars = std::max(1, pat->lengthBars);
        for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
        {
            for (const auto& c : pat->tracks[static_cast<std::size_t>(t)].clips)
            {
                const double span = song_.defaultClipSpanSteps(c, t, currentPattern_);
                maxContentStep = std::max(maxContentStep, c.startStep + span);
            }
        }
    }

    const int contentBars =
        (maxContentStep > 0.1)
            ? std::max(1, static_cast<int>(std::ceil(maxContentStep / static_cast<double>(kStepsPerBar))))
            : patternBars;
    const int targetBars = std::clamp(contentBars, minBarsVisible, maxBarsVisible);
    const double targetSteps = static_cast<double>(targetBars * kStepsPerBar);

    const float fitX =
        std::clamp(static_cast<float>(static_cast<double>(viewW) /
                                      (targetSteps * static_cast<double>(PatternGrid::kDefaultStepWidth))),
                   StudioOneZoomCorner::kMinZoomX, StudioOneZoomCorner::kMaxZoomX);
    const float comfortableY = std::clamp(zoomY_, 1.0f, 1.35f);

    needsInitialAutoFit_ = false;
    isUpdatingZoom_ = true;
    zoomX_ = fitX;
    zoomY_ = comfortableY;
    song_.setPatternZoom(zoomX_, zoomY_);

    if (gridViewport_ != nullptr)
        gridViewport_->zoomCorner().setZoomLevels(zoomX_, zoomY_);
    if (grid_ != nullptr)
        grid_->setZoom(zoomX_, zoomY_);
    if (trackHeaders_ != nullptr && grid_ != nullptr)
        trackHeaders_->setTrackHeight(grid_->trackHeight());

    isUpdatingZoom_ = false;
    resized();

    if (gridViewport_ != nullptr)
        gridViewport_->setViewPosition(0, 0);
    if (ruler_ != nullptr)
    {
        ruler_->setScrollX(0);
        ruler_->repaint();
    }
    if (masterBusLane_ != nullptr)
    {
        masterBusLane_->setScrollX(0);
        masterBusLane_->repaint();
    }
}

void PatternView::resetPlayhead()
{
    if (grid_ != nullptr)
        grid_->setPlayheadStep(0.0);
    if (gridViewport_ != nullptr)
        gridViewport_->setViewPosition(0, gridViewport_->getViewPositionY());
}

void PatternView::trackHeightIn()
{
    const auto anchor = gridViewport_ != nullptr ? gridViewport_->getViewArea().getCentre() : juce::Point<int>(0, 0);
    applyZoom(zoomX_, zoomY_ * 1.2f, anchor);
}

void PatternView::trackHeightOut()
{
    const auto anchor = gridViewport_ != nullptr ? gridViewport_->getViewArea().getCentre() : juce::Point<int>(0, 0);
    applyZoom(zoomX_, zoomY_ / 1.2f, anchor);
}

void PatternView::timerCallback()
{
    if (grid_ != nullptr)
    {
        grid_->setLoopEnabled(engine_.sequencer().isLoopingEnabled());
        const Timing timing(song_.bpm(), engine_.sampleRate(), song_.swing());
        const double samplesPerStep = timing.samplesPerStep();
        if (samplesPerStep > 0.0)
        {
            const auto* pat = song_.findPattern(currentPattern_);
            int totalSteps = pat != nullptr ? pat->lengthSteps() : song_.stepsPerBar();

            const std::int64_t pos = engine_.sequencer().position();
            const double currentStep = static_cast<double>(pos) / samplesPerStep;

            // While actively recording (with looping off), automatically append a new measure before the playhead hits
            // the end
            if (pat != nullptr && engine_.sequencer().isPlaying() &&
                engine_.recorder().state() == RecordState::Recording && !engine_.sequencer().isLoopingEnabled())
            {
                const double leadSteps = static_cast<double>(std::max(2, song_.stepsPerBeat()));
                const bool loopCoversFullSong = !engine_.sequencer().isLoopingEnabled() || (loopEndStep_ >= totalSteps);
                if (loopCoversFullSong && currentStep >= static_cast<double>(totalSteps) - leadSteps)
                {
                    const int oldTotalSteps = totalSteps;
                    const int nextBars = pat->lengthBars + 1;
                    if (song_.setPatternLength(currentPattern_, nextBars))
                    {
                        const auto* updatedPat = song_.findPattern(currentPattern_);
                        totalSteps =
                            updatedPat != nullptr ? updatedPat->lengthSteps() : (nextBars * song_.stepsPerBar());
                        if (loopEndStep_ >= oldTotalSteps)
                        {
                            loopEndStep_ = totalSteps;
                            grid_->setLoopRegion(loopStartStep_, loopEndStep_);
                            if (onLoopRegionChanged_)
                                onLoopRegionChanged_(loopStartStep_, loopEndStep_);
                        }
                        updateLengthSelector();
                        publishSnapshotQuick();
                        resized();
                    }
                }
            }

            const double maxSteps = static_cast<double>(std::max(1, totalSteps));
            const double phStep = engine_.sequencer().isLoopingEnabled()
                                      ? std::fmod(currentStep, maxSteps)
                                      : std::clamp(currentStep, 0.0, maxSteps);
            grid_->setPlayheadStep(phStep);

            if (isRecordingMidi_ && (engine_.recorder().state() == RecordState::Idle ||
                                     (midiRecHasPlayed_ && !engine_.sequencer().isPlaying())))
            {
                if (engine_.recorder().state() != RecordState::Idle)
                    engine_.recorder().stop();
                finishMidiRecording();
            }
            else if (engine_.recorder().isRecording() && recordTargetTrack_ >= 0)
            {
                if (isRecordingMidi_)
                {
                    if (engine_.sequencer().isPlaying())
                    {
                        midiRecHasPlayed_ = true;
                        if (engine_.sequencer().isLoopingEnabled())
                        {
                            const double effLoopStart = (loopEndStep_ > loopStartStep_) ? static_cast<double>(loopStartStep_) : 0.0;
                            const double effLoopEnd = (loopEndStep_ > loopStartStep_)
                                                          ? static_cast<double>(loopEndStep_)
                                                          : static_cast<double>(std::max(1, totalSteps));
                            const bool didWrap = (midiRecPrevStep_ >= 0.0 && currentStep < midiRecPrevStep_ - 0.5);
                            if (didWrap)
                            {
                                midiRecPreWrapFlushed_ = false;
                                flushMidiLoopRecordingPass(currentStep, samplesPerStep, effLoopStart, effLoopEnd, true);
                            }
                            else if (!midiRecPreWrapFlushed_ && currentStep >= effLoopEnd - 0.75)
                            {
                                midiRecPreWrapFlushed_ = true;
                                flushMidiLoopRecordingPass(currentStep, samplesPerStep, effLoopStart, effLoopEnd, false);
                            }
                        }
                        midiRecPrevStep_ = currentStep;
                        midiRecLastStep_ = std::max(midiRecLastStep_, currentStep);
                    }
                    const double liveSpan = std::max(0.25, midiRecLastStep_ - recordStartStep_);
                    PatternGrid::LiveRecordingPreview preview;
                    preview.active = true;
                    preview.trackIndex = recordTargetTrack_;
                    preview.startStep = recordStartStep_;
                    preview.lengthSteps = liveSpan;

                    // Convert currently captured MIDI events into live notes (including still-held notes stretched to
                    // playhead)
                    std::vector<RecordedMidiEvent> liveEvents = midiRecPendingEvents_;
                    const auto ringEvents = engine_.sequencer().peekRecordedMidiEvents();
                    liveEvents.insert(liveEvents.end(), ringEvents.begin(), ringEvents.end());
                    struct PendingLiveNote
                    {
                        std::uint8_t note;
                        std::uint8_t vel;
                        std::uint8_t ch;
                        double startStep;
                    };
                    std::vector<PendingLiveNote> held;
                    for (const auto& ev : liveEvents)
                    {
                        const double relStep =
                            std::max(0.0, static_cast<double>(ev.samplePosition) / samplesPerStep - recordStartStep_);
                        const std::uint8_t type = ev.status & 0xF0;
                        const std::uint8_t ch = static_cast<std::uint8_t>((ev.status & 0x0F) + 1);
                        if (type == 0x90 && ev.data2 > 0)
                        {
                            held.push_back({ev.data1, ev.data2, ch, relStep});
                        }
                        else if (type == 0x80 || (type == 0x90 && ev.data2 == 0))
                        {
                            for (auto it = held.begin(); it != held.end(); ++it)
                            {
                                if (it->note == ev.data1 && it->ch == ch)
                                {
                                    preview.midiNotes.push_back({it->note, it->vel, it->ch, it->startStep,
                                                                 std::max(0.25, relStep - it->startStep)});
                                    held.erase(it);
                                    break;
                                }
                            }
                        }
                    }
                    for (const auto& h : held)
                    {
                        preview.midiNotes.push_back(
                            {h.note, h.vel, h.ch, h.startStep, std::max(0.25, liveSpan - h.startStep)});
                    }

                    grid_->setLiveRecordingPreview(std::move(preview));
                }
                else
                {
                    const double durSteps = static_cast<double>(engine_.recorder().recordedFrames()) / samplesPerStep;
                    PatternGrid::LiveRecordingPreview preview;
                    preview.active = true;
                    preview.trackIndex = recordTargetTrack_;
                    preview.startStep = recordStartStep_;
                    preview.lengthSteps = std::max(0.25, durSteps);
                    preview.peaks = engine_.recorder().copyLiveWaveformPeaks();
                    grid_->setLiveRecordingPreview(std::move(preview));
                }
            }
            else
            {
                grid_->clearLiveRecordingPreview();
            }
            if (ruler_ != nullptr)
            {
                ruler_->tickAutoScroll();
                ruler_->repaint();
            }
            const auto lv = engine_.sequencer().outputLevels();
            if (masterBusLane_ != nullptr)
            {
                masterBusLane_->setMeterLevels(lv.peakL, lv.peakR, lv.clipped);
                if (engine_.sequencer().isPlaying())
                    masterBusLane_->repaint();
            }
            if (dockPanel_ != nullptr)
                dockPanel_->setMasterMeterLevels(lv.peakL, lv.peakR, lv.clipped);

            if (followPlayhead_ && engine_.sequencer().isPlaying())
                scrollToPlayheadIfNeeded(phStep);
        }
    }
}

bool PatternView::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::spaceKey)
    {
        if (dockPanel_ != nullptr && dockPanel_->isVisible() && dockPanel_->activeTab() == BottomDockPanel::Tab::Wave &&
            dockPanel_->waveEditor().hasKeyboardFocus(true))
        {
            dockPanel_->waveEditor().togglePreview();
            return true;
        }
        auto& seq = engine_.sequencer();
        const bool wasRecording = (engine_.recorder().state() != RecordState::Idle);
        if (seq.isPlaying() || wasRecording)
        {
            if (wasRecording)
                engine_.recorder().stop();
            seq.requestPlaying(false);
            if (isRecordingMidi_)
                finishMidiRecording();
        }
        else
        {
            seq.requestPlaying(true);
        }
        return true;
    }

    if (key.getKeyCode() == '0' || key.getKeyCode() == juce::KeyPress::numberPad0)
    {
        const bool wasRecording = (engine_.recorder().state() != RecordState::Idle);
        const bool wasPlaying = engine_.sequencer().isPlaying();
        if (wasRecording)
            engine_.recorder().stop();
        if (wasPlaying || wasRecording)
        {
            engine_.sequencer().requestPlaying(false);
        }
        else if (engine_.sequencer().isLoopingEnabled() && loopEndStep_ > loopStartStep_ && loopStartStep_ > 0)
        {
            playheadSeekRequested(loopStartStep_);
        }
        else
        {
            engine_.sequencer().requestRewind();
        }
        return true;
    }

    if (key.getKeyCode() == juce::KeyPress::returnKey)
    {
        engine_.sequencer().requestRewind();
        return true;
    }

    if (key.getKeyCode() == juce::KeyPress::deleteKey || key.getKeyCode() == juce::KeyPress::backspaceKey)
    {
        if (grid_ != nullptr && grid_->selectedMarkerId() >= 0)
        {
            const int mkId = grid_->selectedMarkerId();
            grid_->clearSelectedMarker();
            markerDeleteRequested(mkId);
            return true;
        }
        if (grid_ != nullptr && !grid_->selectedClips().empty())
        {
            clipsDeleteRequested(grid_->selectedClips());
            return true;
        }
    }

    const auto mods = key.getModifiers();
    const bool isCmdOrCtrl = mods.isCommandDown() || mods.isCtrlDown();

    if (!isCmdOrCtrl && !mods.isAltDown() && (key.isKeyCode('R') || key.getKeyCode() == 'r' || key.getKeyCode() == 'R'))
    {
        if (mods.isShiftDown())
        {
            if (grid_ != nullptr)
            {
                const auto& selected = grid_->selectedClips();
                if (!selected.empty())
                {
                    clipsReverseRequested(selected);
                    return true;
                }
                if (grid_->selectedClip().isValid())
                {
                    clipReverseRequested(grid_->selectedClip());
                    return true;
                }
            }
        }
        else
        {
            toggleRecording();
            return true;
        }
    }

    if (isCmdOrCtrl)
    {
        if (key.isKeyCode('C'))
        {
            copySelectedClip();
            return true;
        }
        if (key.isKeyCode('V'))
        {
            pasteClip();
            return true;
        }
        if (key.isKeyCode('X'))
        {
            cutSelectedClip();
            return true;
        }
        if (key.isKeyCode('D'))
        {
            duplicateSelectedClip();
            return true;
        }
        if (key.getKeyCode() == '=' || key.getKeyCode() == '+')
        {
            if (mods.isShiftDown())
                trackHeightIn();
            else
                zoomIn();
            return true;
        }
        if (key.getKeyCode() == '-')
        {
            if (mods.isShiftDown())
                trackHeightOut();
            else
                zoomOut();
            return true;
        }
        if (key.getKeyCode() == '0')
        {
            resetZoom();
            return true;
        }
    }

    const bool isPlus =
        !isCmdOrCtrl && (key.getTextCharacter() == '+' || key.getKeyCode() == juce::KeyPress::numberPadAdd ||
                         key.isKeyCode('+') || (key.getKeyCode() == '=' && !mods.isAltDown()));
    const bool isMinus =
        !isCmdOrCtrl && (key.getTextCharacter() == '-' || key.getKeyCode() == juce::KeyPress::numberPadSubtract ||
                         key.isKeyCode('-') || key.getKeyCode() == '-');

    if (!isCmdOrCtrl && (key.getKeyCode() == 'F' || key.getKeyCode() == 'f'))
    {
        setFollowPlayhead(!followPlayhead_);
        if (onShowToast_)
            onShowToast_(followPlayhead_ ? "Playhead Follow: ON" : "Playhead Follow: OFF");
        return true;
    }

    if (!isCmdOrCtrl && (key.getKeyCode() == 'V' || key.getKeyCode() == 'v'))
    {
        setActiveTool(PatternGrid::EditTool::Select);
        if (onShowToast_)
            onShowToast_("Tool: Select (V)");
        return true;
    }

    if (!isCmdOrCtrl && (key.getKeyCode() == 'P' || key.getKeyCode() == 'p'))
    {
        setActiveTool(PatternGrid::EditTool::Paint);
        if (onShowToast_)
            onShowToast_("Tool: Paint / Draw (P)");
        return true;
    }

    if (!isCmdOrCtrl && (key.getKeyCode() == 'E' || key.getKeyCode() == 'e'))
    {
        setActiveTool(PatternGrid::EditTool::Erase);
        if (onShowToast_)
            onShowToast_("Tool: Erase (E)");
        return true;
    }

    if (!isCmdOrCtrl && (key.getKeyCode() == 'S' || key.getKeyCode() == 's'))
    {
        setActiveTool(PatternGrid::EditTool::Split);
        if (onShowToast_)
            onShowToast_("Tool: Split (S)");
        return true;
    }

    if (grid_ != nullptr && (isPlus || isMinus))
    {
        const auto& selected = grid_->selectedClips();
        if (!selected.empty())
        {
            clipsTransposeDelta(selected, isPlus ? 1 : -1);
            return true;
        }
        if (grid_->selectedClip().isValid())
        {
            clipsTransposeDelta({grid_->selectedClip()}, isPlus ? 1 : -1);
            return true;
        }
    }

    if (grid_ != nullptr && grid_->keyPressed(key))
        return true;

    return false;
}

void PatternView::paint(juce::Graphics& g)
{
    g.fillAll(Palette::background);

    const int kToolbarHeight = std::max(42, Typography::scaledPx(42));
    // Sleek dark brushed-metal unified workspace toolbar
    juce::ColourGradient barGrad(Palette::tone(0xff38383f), 0.0f, 0.0f, Palette::tone(0xff232328), 0.0f,
                                 static_cast<float>(kToolbarHeight), false);
    g.setGradientFill(barGrad);
    g.fillRect(0, 0, getWidth(), kToolbarHeight);

    g.setColour(Palette::ink().withAlpha(0.08f));
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.setColour(Palette::tone(0xff141418));
    g.drawHorizontalLine(kToolbarHeight - 1, 0.0f, static_cast<float>(getWidth()));

    // Calm recessed segmented troughs (no nested button borders or loud outlines)
    for (const auto& pill : toolbarGroupRects_)
    {
        if (pill.bounds.isEmpty())
            continue;
        const auto rf = pill.bounds.toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.28f));
        g.fillRoundedRectangle(rf, 5.5f);
        g.setColour(Palette::ink().withAlpha(0.07f));
        g.drawRoundedRectangle(rf.reduced(0.5f), 5.5f, 1.0f);

        g.setColour(Palette::ink().withAlpha(0.07f));
        for (int dx : pill.dividerXs)
            g.drawVerticalLine(dx, rf.getY() + 5.0f, rf.getBottom() - 5.0f);
    }

    // Subtle vertical separators on the right side
    g.setColour(Palette::ink().withAlpha(0.10f));
    for (int sx : toolbarSepXs_)
        g.drawVerticalLine(sx, 10.0f, static_cast<float>(kToolbarHeight - 10));
}

void PatternView::paintOverChildren(juce::Graphics& g)
{
    if (highlightAddTrackBtn_ && addTrackButton_.isVisible())
    {
        const auto r = addTrackButton_.getBounds().toFloat().expanded(2.0f);
        g.setColour(Palette::accent.withAlpha(0.26f));
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(Palette::accent);
        g.drawRoundedRectangle(r, 5.0f, 2.2f);
    }
}

void PatternView::resized()
{
    const int kToolbarHeight = std::max(42, Typography::scaledPx(42));
    auto toolbar = juce::Rectangle<int>(0, 0, getWidth(), kToolbarHeight).reduced(10, 5);
    toolbarGroupRects_.clear();
    toolbarSepXs_.clear();

    auto makeTrough = [&](int innerWidth) -> juce::Rectangle<int>
    {
        auto pill = toolbar.removeFromLeft(innerWidth + 6);
        toolbarGroupRects_.push_back({pill, {}});
        toolbar.removeFromLeft(10);
        return pill.reduced(3, 2);
    };

    // Group 0: Project File Actions (Open / Save / Save As)
    {
        const int kOpenW = Typography::scaledPx(78);
        const int kSaveW = Typography::scaledPx(60);
        const int kSaveAsW = Typography::scaledPx(78);
        auto g = makeTrough(kOpenW + 1 + kSaveW + 1 + kSaveAsW);
        openProjectButton_.setVisible(true);
        openProjectButton_.setBounds(g.removeFromLeft(kOpenW));
        toolbarGroupRects_.back().dividerXs.push_back(g.getX());
        g.removeFromLeft(1);
        saveButton_.setVisible(true);
        saveButton_.setBounds(g.removeFromLeft(kSaveW));
        toolbarGroupRects_.back().dividerXs.push_back(g.getX());
        g.removeFromLeft(1);
        saveAsButton_.setVisible(true);
        saveAsButton_.setBounds(g.removeFromLeft(kSaveAsW));
    }

    // Group 1: Cursor Tools (Select / Paint / Erase / Split — Sky Cyan active)
    {
        const int kSelectW = Typography::scaledPx(68);
        const int kPaintW = Typography::scaledPx(62);
        const int kEraseW = Typography::scaledPx(64);
        const int kSplitW = Typography::scaledPx(58);
        auto g = makeTrough(kSelectW + 1 + kPaintW + 1 + kEraseW + 1 + kSplitW);
        selectToolButton_.setBounds(g.removeFromLeft(kSelectW));
        toolbarGroupRects_.back().dividerXs.push_back(g.getX());
        g.removeFromLeft(1);
        paintToolButton_.setBounds(g.removeFromLeft(kPaintW));
        toolbarGroupRects_.back().dividerXs.push_back(g.getX());
        g.removeFromLeft(1);
        eraseToolButton_.setBounds(g.removeFromLeft(kEraseW));
        toolbarGroupRects_.back().dividerXs.push_back(g.getX());
        g.removeFromLeft(1);
        splitButton_.setBounds(g.removeFromLeft(kSplitW));
    }

    // Group 2: Marker action (Join remains available via J shortcut and clip right-click menu)
    {
        const int kMarkerW = Typography::scaledPx(72);
        auto g = makeTrough(kMarkerW);
        markerButton_.setBounds(g.removeFromLeft(kMarkerW));
    }
    joinButton_.setVisible(false);

    // Group 3: Compact Edit Modes dropdown (Auto-Crossfade, Envelope Lock, Ripple Edit)
    optionsButton_.setBounds(toolbar.removeFromLeft(Typography::scaledPx(104)).reduced(0, 2));

    // Keep legacy inline controls hidden (accessible via Options menu)
    autoCrossfadeToggle_.setVisible(false);
    envLockToggle_.setVisible(false);
    rippleEditToggle_.setVisible(false);
    waveScaleSlider_.setVisible(false);
    waveScaleLabel_.setVisible(false);

    // View toggles (Keys + Follow)
    {
        const int kKeysW = Typography::scaledPx(64);
        const int kFollowW = Typography::scaledPx(72);
        auto pill = toolbar.removeFromRight(kKeysW + 1 + kFollowW + 6);
        toolbarGroupRects_.push_back({pill, {}});
        auto g = pill.reduced(3, 2);
        virtualKeyboardBtn_.setBounds(g.removeFromLeft(kKeysW));
        toolbarGroupRects_.back().dividerXs.push_back(g.getX());
        g.removeFromLeft(1);
        followToggle_.setBounds(g.removeFromLeft(kFollowW));
    }

    toolbar.removeFromRight(8);
    toolbarSepXs_.push_back(toolbar.getRight());
    toolbar.removeFromRight(8);

    // Grid / Snap quick segmented bar (Off | 1B | 1/2 | 1/4 | 1/8 | 1/16 | 1/32)
    {
        const std::array<int, 7> btnWidths = {
            Typography::scaledPx(30), Typography::scaledPx(26), Typography::scaledPx(28),
            Typography::scaledPx(28), Typography::scaledPx(28), Typography::scaledPx(34),
            Typography::scaledPx(34)};
        int innerW = 6; // 6 x 1px dividers
        for (int bw : btnWidths)
            innerW += bw;

        const int pillW = innerW + 6;
        auto pill = toolbar.removeFromRight(pillW);
        toolbarGroupRects_.push_back({pill, {}});
        auto g = pill.reduced(3, 2);
        for (std::size_t i = 0; i < rasterButtons_.size(); ++i)
        {
            rasterButtons_[i].setBounds(g.removeFromLeft(btnWidths[i]));
            if (i + 1 < rasterButtons_.size())
            {
                toolbarGroupRects_.back().dividerXs.push_back(g.getX());
                g.removeFromLeft(1);
            }
        }

        const int labelW = Typography::scaledPx(36);
        if (toolbar.getWidth() >= labelW + 4)
        {
            rasterLabel_.setVisible(true);
            toolbar.removeFromRight(4);
            rasterLabel_.setBounds(toolbar.removeFromRight(labelW));
        }
        else
        {
            rasterLabel_.setVisible(false);
        }
    }

    // Content area below toolbar (and optional top-docked TransportBar directly below it)
    int contentY = kToolbarHeight;
    if (topDockedTransportBar_ != nullptr && topDockedTransportH_ > 0)
    {
        topDockedTransportBar_->setBounds(0, contentY, getWidth(), topDockedTransportH_);
        contentY += topDockedTransportH_;
    }
    const int totalH = std::max(0, getHeight() - contentY);
    constexpr int kBrowserSplitterH = 7;
    constexpr int kHeaderSplitterW = 5;
    constexpr int kSideSplitterW = 6;

    // Optional Left and Right Dock zones (each with its own open/close button)
    constexpr int kEdgeOpenStripW = 24;
    int centerX = 0;
    int rightEdge = getWidth();

    const bool hasLeftDock = (dockPanel_ != nullptr && dockPanel_->hasTabsInZone(BottomDockPanel::DockZone::Left));
    if (hasLeftDock && showLeftDock_)
    {
        if (leftDockOpenBtn_ != nullptr)
            leftDockOpenBtn_->setVisible(false);
        const int maxLeftW = std::max(200, getWidth() * 38 / 100);
        const int lw = std::clamp(leftDockWidth_, 200, maxLeftW);
        if (auto* leftDock = dockPanel_->leftDockComponent())
        {
            leftDock->setVisible(true);
            leftDock->setBounds(0, contentY, lw, totalH);
        }
        if (leftDockSplitter_ != nullptr)
        {
            leftDockSplitter_->setVisible(true);
            leftDockSplitter_->setBounds(lw, contentY, kSideSplitterW, totalH);
        }
        centerX = lw + kSideSplitterW;
    }
    else if (hasLeftDock && !showLeftDock_)
    {
        if (dockPanel_->leftDockComponent() != nullptr)
            dockPanel_->leftDockComponent()->setVisible(false);
        if (leftDockSplitter_ != nullptr)
            leftDockSplitter_->setVisible(false);
        if (leftDockOpenBtn_ != nullptr)
        {
            leftDockOpenBtn_->setLabels(dockPanel_->tabTitlesInZone(BottomDockPanel::DockZone::Left));
            leftDockOpenBtn_->setVisible(true);
            leftDockOpenBtn_->setBounds(0, contentY, kEdgeOpenStripW, totalH);
        }
        centerX = kEdgeOpenStripW;
    }
    else
    {
        if (leftDockOpenBtn_ != nullptr)
            leftDockOpenBtn_->setVisible(false);
        if (dockPanel_ != nullptr && dockPanel_->leftDockComponent() != nullptr)
            dockPanel_->leftDockComponent()->setVisible(false);
        if (leftDockSplitter_ != nullptr)
            leftDockSplitter_->setVisible(false);
    }

    const bool hasRightDock = (dockPanel_ != nullptr && dockPanel_->hasTabsInZone(BottomDockPanel::DockZone::Right));
    if (hasRightDock && showRightDock_)
    {
        if (rightDockOpenBtn_ != nullptr)
            rightDockOpenBtn_->setVisible(false);
        const int availForRight = std::max(200, (rightEdge - centerX) * 42 / 100);
        const int rw = std::clamp(rightDockWidth_, 200, availForRight);
        if (auto* rightDock = dockPanel_->rightDockComponent())
        {
            rightDock->setVisible(true);
            rightDock->setBounds(rightEdge - rw, contentY, rw, totalH);
        }
        if (rightDockSplitter_ != nullptr)
        {
            rightDockSplitter_->setVisible(true);
            rightDockSplitter_->setBounds(rightEdge - rw - kSideSplitterW, contentY, kSideSplitterW, totalH);
        }
        rightEdge -= (rw + kSideSplitterW);
    }
    else if (hasRightDock && !showRightDock_)
    {
        if (dockPanel_->rightDockComponent() != nullptr)
            dockPanel_->rightDockComponent()->setVisible(false);
        if (rightDockSplitter_ != nullptr)
            rightDockSplitter_->setVisible(false);
        if (rightDockOpenBtn_ != nullptr)
        {
            rightDockOpenBtn_->setLabels(dockPanel_->tabTitlesInZone(BottomDockPanel::DockZone::Right));
            rightDockOpenBtn_->setVisible(true);
            rightDockOpenBtn_->setBounds(rightEdge - kEdgeOpenStripW, contentY, kEdgeOpenStripW, totalH);
        }
        rightEdge -= kEdgeOpenStripW;
    }
    else
    {
        if (rightDockOpenBtn_ != nullptr)
            rightDockOpenBtn_->setVisible(false);
        if (dockPanel_ != nullptr && dockPanel_->rightDockComponent() != nullptr)
            dockPanel_->rightDockComponent()->setVisible(false);
        if (rightDockSplitter_ != nullptr)
            rightDockSplitter_->setVisible(false);
    }

    const int centerW = std::max(280, rightEdge - centerX);

    int timelineH = totalH;
    const bool hasBottomTabs = (dockPanel_ != nullptr && dockPanel_->hasTabsInZone(BottomDockPanel::DockZone::Bottom));
    const bool hasBottomBar =
        (dockPanel_ != nullptr && (hasBottomTabs || dockPanel_->hasTabsInZone(BottomDockPanel::DockZone::Floating)));
    if (bottomDockOpenBtn_ != nullptr)
        bottomDockOpenBtn_->setVisible(false);

    if (hasBottomTabs && showBrowser_)
    {
        const int maxBrowserH = std::max(140, totalH * 65 / 100);
        const int clampedBrowserH = std::clamp(browserHeight_, 140, maxBrowserH);
        timelineH = std::max(100, totalH - clampedBrowserH - kBrowserSplitterH);

        if (browserSplitter_ != nullptr)
        {
            browserSplitter_->setVisible(true);
            browserSplitter_->setBounds(centerX, contentY + timelineH, centerW, kBrowserSplitterH);
        }
        dockPanel_->setCollapsed(false);
        dockPanel_->setVisible(true);
        dockPanel_->setBounds(centerX, contentY + timelineH + kBrowserSplitterH, centerW,
                              std::max(0, totalH - timelineH - kBrowserSplitterH));
    }
    else if (hasBottomBar)
    {
        // Keep the 28px Bottom Dock tab bar visible along the bottom when collapsed so Explorer / Mixer / MIDI
        // tabs remain immediately discoverable and clickable in a single click!
        if (browserSplitter_ != nullptr)
            browserSplitter_->setVisible(false);
        timelineH = std::max(100, totalH - BottomDockPanel::kTabBarHeight);
        dockPanel_->setCollapsed(true);
        dockPanel_->setVisible(true);
        dockPanel_->setBounds(centerX, contentY + timelineH, centerW, BottomDockPanel::kTabBarHeight);
    }
    else
    {
        if (browserSplitter_ != nullptr)
            browserSplitter_->setVisible(false);
        if (dockPanel_ != nullptr)
            dockPanel_->setVisible(false);
    }

    const int masterLaneH =
        (masterBusLane_ != nullptr && timelineH >= MasterBusLane::kHeight + 60) ? MasterBusLane::kHeight : 0;
    const int tracksTimelineH = std::max(0, timelineH - masterLaneH);

    const int maxHeaderW =
        std::min(TrackHeaderList::kMaxHeaderWidth, std::max(TrackHeaderList::kMinHeaderWidth, centerW - 180));
    const int headerW = std::clamp(trackHeaderWidth_, TrackHeaderList::kMinHeaderWidth, maxHeaderW);
    trackHeadersViewport_->setBounds(centerX, contentY, headerW, tracksTimelineH);

    if (headerSplitter_ != nullptr)
    {
        headerSplitter_->setVisible(true);
        headerSplitter_->setBounds(centerX + headerW, contentY, kHeaderSplitterW, tracksTimelineH);
    }

    const int gridX = centerX + headerW + kHeaderSplitterW;
    const int gridW = std::max(0, centerX + centerW - gridX);
    gridViewport_->setBounds(gridX, contentY, gridW, tracksTimelineH);

    if (masterBusLane_ != nullptr)
    {
        masterBusLane_->setVisible(masterLaneH > 0);
        masterBusLane_->setLayoutMetrics(headerW, kHeaderSplitterW);
        masterBusLane_->setBounds(centerX, contentY + tracksTimelineH, centerW, masterLaneH);
        masterBusLane_->setScrollX(gridViewport_->getViewPositionX());
        masterBusLane_->repaint();
    }

    if (headerCorner_ != nullptr)
    {
        headerCorner_->setBounds(centerX, contentY, headerW, PatternGrid::kRulerHeight);
        constexpr int kAddTrackW = 76;
        patternTitle_.setBounds(centerX + 10, contentY + 4, std::max(40, headerW - kAddTrackW - 22),
                                PatternGrid::kRulerHeight - 8);
        patternTitle_.toFront(false);
        addMidiTrackButton_.setVisible(false);
        addTrackButton_.setBounds(centerX + headerW - kAddTrackW - 6, contentY + 5, kAddTrackW,
                                  PatternGrid::kRulerHeight - 10);
        addTrackButton_.toFront(false);
    }

    if (ruler_ != nullptr)
        ruler_->setBounds(gridX, contentY, gridW, PatternGrid::kRulerHeight);

    // Apply initial auto-fit on startup, then keep zoom stable when resizing window or toggling side docks
    const int effectiveViewW = std::max(0, gridW - StudioOneZoomCorner::kThickness - 4);
    if (!isUpdatingZoom_ && effectiveViewW >= 120)
    {
        if (needsInitialAutoFit_)
        {
            lastGridViewportW_ = effectiveViewW;
            fitZoomToProject(8, 32);
            return;
        }
        lastGridViewportW_ = effectiveViewW;
    }

    const auto* pat = song_.findPattern(currentPattern_);
    const int totalSteps = pat != nullptr ? pat->lengthSteps() : kStepsPerBar;

    const int neededGridWidth = grid_->stepToX(totalSteps);
    const int neededGridHeight = PatternGrid::kRulerHeight + grid_->totalTracksHeight() + grid_->trackHeight();
    const int finalGridH = std::max(timelineH, neededGridHeight);

    trackHeaders_->setTrackHeight(grid_->trackHeight());
    grid_->setSize(std::max(gridW, neededGridWidth), finalGridH);
    gridViewport_->syncZoomBars();
    trackHeaders_->setSize(headerW, finalGridH + StudioOneZoomCorner::kThickness);
    trackHeadersViewport_->setViewPosition(0, gridViewport_->getViewPositionY());
}

void PatternView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (trackHeadersViewport_ != nullptr &&
        (e.eventComponent == trackHeadersViewport_.get() || trackHeadersViewport_->isParentOf(e.eventComponent)))
    {
        if (gridViewport_ != nullptr && wheel.deltaY != 0.0f)
        {
            const int currentY = gridViewport_->getViewPositionY();
            int deltaY = juce::roundToInt(-wheel.deltaY * 60.0f);
            if (deltaY == 0 && wheel.deltaY != 0.0f)
                deltaY = (wheel.deltaY > 0.0f ? -1 : 1);
            gridViewport_->setViewPosition(gridViewport_->getViewPositionX(), currentY + deltaY);
            return;
        }
    }
    juce::Component::mouseWheelMove(e, wheel);
}

} // namespace trami
