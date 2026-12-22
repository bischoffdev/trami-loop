#include "ui/TransportBar.h"
#include "ui/TramiLookAndFeel.h"

#include "model/Timing.h"

#include <cmath>

namespace trami
{

// ==============================================================================
// TransportButton Implementation
// ==============================================================================
TransportBar::TransportButton::TransportButton(TransportIcon icon, const juce::String& tooltipText)
    : juce::Button("btn"), icon_(icon)
{
    setTooltip(tooltipText);
}

void TransportBar::TransportButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                                                bool shouldDrawButtonAsDown)
{
    const auto r = getLocalBounds().toFloat();
    const bool isOn = getToggleState();

    // Brushed metallic vertical bevel fill (matching Screenshot 2)
    juce::Colour topCol = shouldDrawButtonAsDown ? Palette::tone(0xff1e1e23)
                        : shouldDrawButtonAsHighlighted ? Palette::tone(0xff4c4c55)
                        : (isOn && icon_ != TransportIcon::Record ? Palette::tone(0xff384654) : Palette::tone(0xff424249));
    juce::Colour botCol = shouldDrawButtonAsDown ? Palette::tone(0xff2c2c32)
                        : shouldDrawButtonAsHighlighted ? Palette::tone(0xff32323a)
                        : (isOn && icon_ != TransportIcon::Record ? Palette::tone(0xff25303c) : Palette::tone(0xff27272d));

    juce::ColourGradient grad(topCol, r.getX(), r.getY(), botCol, r.getX(), r.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRect(r);

    // Subtle top specular highlight
    if (!shouldDrawButtonAsDown)
    {
        g.setColour(Palette::ink().withAlpha(0.14f));
        g.drawHorizontalLine(0, r.getX(), r.getRight());
    }

    if (borderLeft_)
    {
        g.setColour(Palette::tone(0xff18181c));
        g.drawVerticalLine(0, 0.0f, r.getHeight());
        g.setColour(Palette::ink().withAlpha(0.06f));
        g.drawVerticalLine(1, 1.0f, r.getHeight() - 1.0f);
    }
    if (borderRight_)
    {
        g.setColour(Palette::tone(0xff18181c));
        g.drawVerticalLine(static_cast<int>(r.getWidth()) - 1, 0.0f, r.getHeight());
    }

    const float cx = r.getCentreX();
    const float cy = r.getCentreY();
    const juce::Colour activeColour(0xff5ac8fa);
    const juce::Colour inactiveColour = shouldDrawButtonAsHighlighted ? Palette::ink() : Palette::tone(0xffdcdce4);

    switch (icon_)
    {
    case TransportIcon::Record:
    {
        // Glossy 3D red record sphere
        const float dotR = 7.4f;
        if (isOn)
        {
            g.setColour(juce::Colour(0xffff2d2d).withAlpha(0.35f));
            g.fillEllipse(cx - dotR - 3.2f, cy - dotR - 3.2f, (dotR + 3.2f) * 2.0f, (dotR + 3.2f) * 2.0f);
        }
        const juce::Colour coreCol = isOn ? juce::Colour(0xffff3b30) : juce::Colour(0xffc93b3b);
        const juce::Colour edgeCol = isOn ? juce::Colour(0xff9e0b0b) : juce::Colour(0xff6b1717);
        juce::ColourGradient orb(coreCol.brighter(0.45f), cx - 2.5f, cy - 3.0f,
                                 edgeCol, cx + dotR, cy + dotR, true);
        g.setGradientFill(orb);
        g.fillEllipse(cx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f);

        // Specular highlight dot
        g.setColour(juce::Colours::white.withAlpha(isOn ? 0.72f : 0.45f));
        g.fillEllipse(cx - 3.6f, cy - 4.2f, 4.2f, 2.8f);
        break;
    }
    case TransportIcon::Play:
    {
        juce::Path p;
        p.startNewSubPath(cx - 7.2f, cy - 9.2f);
        p.lineTo(cx + 9.4f, cy);
        p.lineTo(cx - 7.2f, cy + 9.2f);
        p.closeSubPath();
        g.setColour(juce::Colours::black.withAlpha(0.4f));
        g.fillPath(p, juce::AffineTransform::translation(0.0f, 1.2f));
        g.setColour(isOn ? juce::Colour(0xff4ade80) : inactiveColour);
        g.fillPath(p);
        break;
    }
    case TransportIcon::Rewind:
    {
        // Return-to-start icon |<
        const juce::Colour col = shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown ? Palette::ink() : inactiveColour;
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRect(cx - 8.5f, cy - 6.8f, 2.8f, 15.6f);
        g.setColour(col);
        g.fillRect(cx - 8.5f, cy - 7.8f, 2.8f, 15.6f);

        juce::Path p;
        p.startNewSubPath(cx - 4.5f, cy);
        p.lineTo(cx + 8.0f, cy - 7.8f);
        p.lineTo(cx + 8.0f, cy + 7.8f);
        p.closeSubPath();
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillPath(p, juce::AffineTransform::translation(0.0f, 1.2f));
        g.setColour(col);
        g.fillPath(p);
        break;
    }
    case TransportIcon::Stop:
    {
        constexpr float s = 13.5f;
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRoundedRectangle(cx - s * 0.5f, cy - s * 0.5f + 1.2f, s, s, 2.0f);
        g.setColour(shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown ? Palette::ink() : inactiveColour);
        g.fillRoundedRectangle(cx - s * 0.5f, cy - s * 0.5f, s, s, 2.0f);
        break;
    }
    case TransportIcon::Loop:
    {
        // Sleek ribbon loop / cycle glyph
        g.setColour(isOn ? activeColour : inactiveColour);
        juce::Path ribbon;
        ribbon.addArc(cx - 6.8f, cy - 8.4f, 13.6f, 13.6f,
                      -juce::MathConstants<float>::pi * 0.85f, juce::MathConstants<float>::pi * 0.85f, true);
        g.strokePath(ribbon, juce::PathStrokeType(2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // Crossed tails at bottom
        g.drawLine(cx - 5.4f, cy + 3.2f, cx + 7.4f, cy + 8.4f, 2.4f);
        g.drawLine(cx + 5.4f, cy + 3.2f, cx - 7.4f, cy + 8.4f, 2.4f);
        break;
    }
    case TransportIcon::CountIn:
    {
        g.setColour(isOn ? activeColour : inactiveColour);
        constexpr float dotR = 2.8f;
        g.fillEllipse(cx - dotR, cy - 8.0f - dotR, dotR * 2.0f, dotR * 2.0f);

        g.setFont(Typography::micro(true));
        g.drawText("1 2 3 4", getLocalBounds().withTrimmedTop(18), juce::Justification::centred, false);
        break;
    }
    case TransportIcon::Metronome:
    {
        g.setColour(isOn ? activeColour : inactiveColour);
        juce::Path m;
        m.startNewSubPath(cx - 4.5f, cy - 8.8f);
        m.lineTo(cx + 4.5f, cy - 8.8f);
        m.lineTo(cx + 8.2f, cy + 8.8f);
        m.lineTo(cx - 8.2f, cy + 8.8f);
        m.closeSubPath();
        g.strokePath(m, juce::PathStrokeType(1.7f));

        juce::Path arm;
        arm.startNewSubPath(cx, cy + 7.0f);
        arm.lineTo(cx + 5.6f, cy - 6.4f);
        g.strokePath(arm, juce::PathStrokeType(1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

        g.fillRect(cx + 2.4f, cy - 2.6f, 3.6f, 3.6f);
        break;
    }
    case TransportIcon::Dock:
    {
        // Window + dock position icon
        g.setColour(inactiveColour);
        const auto box = juce::Rectangle<float>(cx - 7.0f, cy - 6.0f, 14.0f, 12.0f);
        g.drawRoundedRectangle(box, 2.0f, 1.4f);
        g.setColour(activeColour.withAlpha(0.85f));
        g.fillRect(box.getX() + 2.0f, box.getBottom() - 4.0f, box.getWidth() - 4.0f, 2.2f);
        g.fillRect(box.getX() + 2.0f, box.getY() + 2.0f, box.getWidth() - 4.0f, 2.0f);
        break;
    }
    case TransportIcon::Groove:
    {
        g.setColour(isOn ? activeColour : inactiveColour);
        g.fillEllipse(cx - 6.5f, cy + 1.0f, 5.0f, 4.0f);
        g.fillRect(cx - 2.5f, cy - 7.0f, 1.4f, 10.0f);
        juce::Path flag;
        flag.startNewSubPath(cx - 1.1f, cy - 7.0f);
        flag.quadraticTo(cx + 2.5f, cy - 5.0f, cx + 1.0f, cy - 1.5f);
        g.strokePath(flag, juce::PathStrokeType(1.3f));

        constexpr float clockR = 4.2f;
        const float clockX = cx + 4.5f;
        const float clockY = cy + 3.5f;
        g.drawEllipse(clockX - clockR, clockY - clockR, clockR * 2.0f, clockR * 2.0f, 1.2f);
        g.drawLine(clockX, clockY, clockX, clockY - 2.5f, 1.2f);
        g.drawLine(clockX, clockY, clockX + 2.0f, clockY, 1.2f);
        break;
    }
    }

    if (learning_)
    {
        g.setColour(Palette::accent.withAlpha(0.95f));
        g.drawRoundedRectangle(r.reduced(1.0f), 3.0f, 1.8f);
    }
}

void TransportBar::TransportButton::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onRightClick)
    {
        onRightClick(e.getScreenPosition());
        return;
    }
    juce::Button::mouseDown(e);
}

// ==============================================================================
// StepperButton Implementation
// ==============================================================================
TransportBar::StepperButton::StepperButton(bool isUp)
    : juce::Button(isUp ? "Up" : "Down"), isUp_(isUp)
{
    setTooltip(isUp ? "Increase Tempo (+1 BPM)" : "Decrease Tempo (-1 BPM)");
}

void TransportBar::StepperButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                                              bool shouldDrawButtonAsDown)
{
    const auto r = getLocalBounds().toFloat();
    const juce::Colour bg = shouldDrawButtonAsDown ? Palette::tone(0xff1d2024)
                          : shouldDrawButtonAsHighlighted ? Palette::tone(0xff343940)
                          : Palette::tone(0xff272b30);

    g.setColour(bg);
    g.fillRect(r);

    const float cx = r.getCentreX();
    const float cy = r.getCentreY();
    juce::Path p;

    if (isUp_)
    {
        p.startNewSubPath(cx - 3.5f, cy + 1.5f);
        p.lineTo(cx, cy - 2.5f);
        p.lineTo(cx + 3.5f, cy + 1.5f);
    }
    else
    {
        p.startNewSubPath(cx - 3.5f, cy - 1.5f);
        p.lineTo(cx, cy + 2.5f);
        p.lineTo(cx + 3.5f, cy - 1.5f);
    }
    p.closeSubPath();

    g.setColour(shouldDrawButtonAsHighlighted ? Palette::ink() : Palette::tone(0xff98a0ac));
    g.fillPath(p);
}

// ==============================================================================
// TimeSigButton Implementation
// ==============================================================================
TransportBar::TimeSigButton::TimeSigButton()
    : juce::Button("Time Signature")
{
    setTooltip("Time Signature: 4/4 meter (Click to change)");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void TransportBar::TimeSigButton::setTimeSignature(int numerator, int denominator)
{
    if (numerator_ != numerator || denominator_ != denominator)
    {
        numerator_ = numerator;
        denominator_ = denominator;
        setTooltip("Time Signature: " + juce::String(numerator_) + "/" + juce::String(denominator_) + " (Click to change)");
        repaint();
    }
}

void TransportBar::TimeSigButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto bounds = getLocalBounds().toFloat().reduced(1.0f);
    if (shouldDrawButtonAsDown)
    {
        g.setColour(Palette::ink().withAlpha(0.12f));
        g.fillRoundedRectangle(bounds, 4.0f);
    }
    else if (shouldDrawButtonAsHighlighted)
    {
        g.setColour(Palette::ink().withAlpha(0.07f));
        g.fillRoundedRectangle(bounds, 4.0f);
    }

    g.setFont(Typography::bold(11.0f));
    g.setColour(shouldDrawButtonAsHighlighted ? Palette::accent : Palette::tone(0xffe2e8f0));
    g.drawText(juce::String(numerator_), 0, 1, getWidth(), 14, juce::Justification::centred);

    g.setColour(Palette::ink().withAlpha(0.22f));
    g.drawHorizontalLine(16, 7.0f, static_cast<float>(getWidth() - 7));

    g.setColour(shouldDrawButtonAsHighlighted ? Palette::accent : Palette::tone(0xffe2e8f0));
    g.drawText(juce::String(denominator_), 0, 16, getWidth(), 15, juce::Justification::centred);
}

// ==============================================================================
// TransportBar::TempoLabel (draggable / scrollable / editable BPM)
// ==============================================================================
class TransportBar::TempoLabel : public juce::Label
{
public:
    TempoLabel(Song& song, ActionCallback onModified, std::function<void()> onUpdate)
        : song_(song), onModified_(std::move(onModified)), onUpdate_(std::move(onUpdate))
    {
        setFont(Typography::bold(13.0f));
        setColour(juce::Label::textColourId, Palette::tone(0xffe2e8f0));
        setJustificationType(juce::Justification::centred);
        setEditable(true, true, false);
        setTooltip("Tempo in BPM (20 - 300). Drag up/down, scroll, click to type, or Shift+Click to Tap Tempo");
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);

        onEditorShow = [this]()
        {
            if (auto* ed = getCurrentTextEditor())
            {
                ed->setFont(Typography::bold(13.0f));
                ed->setJustification(juce::Justification::centred);
                ed->setText(juce::String(std::round(song_.bpm())), false);
                ed->selectAll();
            }
        };

        onTextChange = [this]()
        {
            const double val = getText().trim().getDoubleValue();
            if (val > 0.0)
            {
                song_.setBpm(juce::jlimit(20.0, 300.0, val));
                if (onModified_)
                    onModified_();
            }
            if (onUpdate_)
                onUpdate_();
        };
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isShiftDown() && !e.mods.isPopupMenu())
        {
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            if (!tapTimesMs_.empty() && (nowMs - tapTimesMs_.back()) > 2500.0)
                tapTimesMs_.clear();
            tapTimesMs_.push_back(nowMs);
            if (tapTimesMs_.size() > 5)
                tapTimesMs_.erase(tapTimesMs_.begin());
            if (tapTimesMs_.size() >= 2)
            {
                const double avgIntervalMs = (tapTimesMs_.back() - tapTimesMs_.front()) /
                                             static_cast<double>(tapTimesMs_.size() - 1);
                if (avgIntervalMs > 180.0 && avgIntervalMs < 3000.0)
                {
                    const double tappedBpm = std::clamp(std::round(60000.0 / avgIntervalMs), 20.0, 300.0);
                    song_.setBpm(tappedBpm);
                    if (onModified_)
                        onModified_();
                    if (onUpdate_)
                        onUpdate_();
                }
            }
            return;
        }
        dragStartBpm_ = song_.bpm();
        dragStartY_ = e.getScreenY();
        isDragging_ = false;
        juce::Label::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int dy = dragStartY_ - e.getScreenY();
        if (std::abs(dy) > 2 || isDragging_)
        {
            isDragging_ = true;
            const double step = e.mods.isShiftDown() ? 0.1 : 0.5;
            const double next = std::clamp(std::round((dragStartBpm_ + dy * step) * 10.0) / 10.0, 20.0, 300.0);
            if (std::abs(next - song_.bpm()) > 0.01)
            {
                song_.setBpm(next);
                if (onModified_)
                    onModified_();
                if (onUpdate_)
                    onUpdate_();
            }
            return;
        }
        juce::Label::mouseDrag(e);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (isDragging_)
        {
            isDragging_ = false;
            return;
        }
        juce::Label::mouseUp(e);
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (std::abs(wheel.deltaY) < 0.001f)
            return;
        const double delta = (wheel.deltaY > 0.0f ? 1.0 : -1.0) * (e.mods.isShiftDown() ? 0.5 : 1.0);
        const double next = std::clamp(song_.bpm() + delta, 20.0, 300.0);
        song_.setBpm(next);
        if (onModified_)
            onModified_();
        if (onUpdate_)
            onUpdate_();
    }

private:
    Song& song_;
    ActionCallback onModified_;
    std::function<void()> onUpdate_;
    double dragStartBpm_ = 120.0;
    int dragStartY_ = 0;
    bool isDragging_ = false;
    std::vector<double> tapTimesMs_;
};

// ==============================================================================
// SwingLabel Implementation
// ==============================================================================
class TransportBar::SwingLabel : public juce::Label
{
public:
    SwingLabel(Song& song, ActionCallback onModified, std::function<void()> onUpdate,
               std::function<void(double)> onSwingChanged = nullptr)
        : song_(song), onModified_(std::move(onModified)), onUpdate_(std::move(onUpdate)),
          onSwingChanged_(std::move(onSwingChanged))
    {
        setFont(Typography::bold(12.0f));
        setColour(juce::Label::textColourId, Palette::tone(0xffe2e8f0));
        setJustificationType(juce::Justification::centred);
        setEditable(true, true, false);
        setTooltip("Swing percentage (0% - 100%). Click to type, drag or scroll to adjust, right-click for presets");
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);

        onEditorShow = [this]() {
            if (auto* ed = getCurrentTextEditor())
            {
                ed->setFont(Typography::bold(12.0f));
                ed->setJustification(juce::Justification::centred);
                const double pct = song_.swing() * 100.0;
                if (std::abs(pct - std::round(pct)) < 0.05)
                    ed->setText(juce::String(juce::roundToInt(pct)), false);
                else
                    ed->setText(juce::String(pct, 1), false);
                ed->selectAll();
            }
        };

        onTextChange = [this]() {
            juce::String text = getText().trim().replace("%", "");
            const double val = text.getDoubleValue();
            const double sw = std::clamp(val / 100.0, 0.0, 1.0);
            song_.setSwing(sw);
            if (onSwingChanged_)
                onSwingChanged_(sw);
            else if (onModified_)
                onModified_();
            if (onUpdate_)
                onUpdate_();
        };
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            showPresetMenu(e);
            return;
        }

        dragStartSwing_ = song_.swing();
        dragStartY_ = e.getScreenY();
        isDragging_ = false;

        juce::Label::mouseDown(e);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int dy = dragStartY_ - e.getScreenY();
        if (std::abs(dy) > 2 || isDragging_)
        {
            isDragging_ = true;
            const double sensitivity = e.mods.isShiftDown() ? 0.001 : 0.005;
            const double newSwing = std::clamp(dragStartSwing_ + dy * sensitivity, 0.0, 1.0);
            song_.setSwing(newSwing);
            if (onSwingChanged_)
                onSwingChanged_(newSwing);
            else if (onModified_)
                onModified_();
            if (onUpdate_)
                onUpdate_();
            return;
        }

        juce::Label::mouseDrag(e);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (isDragging_)
        {
            isDragging_ = false;
            return;
        }
        juce::Label::mouseUp(e);
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        juce::ignoreUnused(e);
        song_.setSwing(0.0);
        if (onSwingChanged_)
            onSwingChanged_(0.0);
        else if (onModified_)
            onModified_();
        if (onUpdate_)
            onUpdate_();
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const double step = (e.mods.isShiftDown() ? 0.05 : 0.01);
        const double dir = (wheel.deltaY > 0.0f) ? 1.0 : -1.0;
        const double newSwing = std::clamp(song_.swing() + dir * step, 0.0, 1.0);
        song_.setSwing(newSwing);
        if (onSwingChanged_)
            onSwingChanged_(newSwing);
        else if (onModified_)
            onModified_();
        if (onUpdate_)
            onUpdate_();
    }

private:
    void showPresetMenu(const juce::MouseEvent& e)
    {
        juce::PopupMenu m;
        m.addItem(1, "Straight (0%)", true, song_.swing() == 0.0);
        m.addSeparator();
        m.addItem(2, "Subtle (15%)", true, std::abs(song_.swing() - 0.15) < 0.01);
        m.addItem(3, "Light (25%)", true, std::abs(song_.swing() - 0.25) < 0.01);
        m.addItem(4, "Classic Half (50%)", true, std::abs(song_.swing() - 0.50) < 0.01);
        m.addItem(5, "MPC / Triplet (66.7%)", true, std::abs(song_.swing() - (2.0 / 3.0)) < 0.01);
        m.addItem(6, "Heavy (75%)", true, std::abs(song_.swing() - 0.75) < 0.01);
        m.addItem(7, "Hard (85%)", true, std::abs(song_.swing() - 0.85) < 0.01);
        m.addSeparator();
        m.addItem(10, "Reset to 0%");

        m.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this).withTargetScreenArea(
                            juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                        [this](int result) {
                            if (result == 1) song_.setSwing(0.0);
                            else if (result == 2) song_.setSwing(0.15);
                            else if (result == 3) song_.setSwing(0.25);
                            else if (result == 4) song_.setSwing(0.50);
                            else if (result == 5) song_.setSwing(2.0 / 3.0);
                            else if (result == 6) song_.setSwing(0.75);
                            else if (result == 7) song_.setSwing(0.85);
                            else if (result == 10) song_.setSwing(0.0);
                            else return;

                            if (onSwingChanged_) onSwingChanged_(song_.swing());
                            else if (onModified_) onModified_();
                            if (onUpdate_) onUpdate_();
                        });
    }

    Song& song_;
    ActionCallback onModified_;
    std::function<void()> onUpdate_;
    std::function<void(double)> onSwingChanged_;
    double dragStartSwing_ = 0.0;
    int dragStartY_ = 0;
    bool isDragging_ = false;
};

class TransportBar::SwingSlider : public juce::Slider
{
public:
    SwingSlider(Song& song, ActionCallback onModified, std::function<void()> onUpdate,
                std::function<void(double)> onSwingChanged = nullptr)
        : juce::Slider(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox),
          song_(song), onModified_(std::move(onModified)), onUpdate_(std::move(onUpdate)),
          onSwingChanged_(std::move(onSwingChanged))
    {
        setRange(0.0, 100.0, 0.5);
        setDoubleClickReturnValue(true, 0.0);
        setTooltip("Swing Groove (0% - 100%). Drag to adjust, double-click: 0%, right-click: Presets");
        setColour(juce::Slider::thumbColourId, Palette::accent);
        setColour(juce::Slider::trackColourId, Palette::accent.withAlpha(0.35f));
        setColour(juce::Slider::backgroundColourId, Palette::tone(0xff1e2228));

        onValueChange = [this]() {
            const double val = getValue() / 100.0;
            song_.setSwing(val);
            if (onSwingChanged_)
                onSwingChanged_(val);
            else if (onModified_)
                onModified_();
            if (onUpdate_)
                onUpdate_();
        };
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            showPresetMenu(e);
            return;
        }
        juce::Slider::mouseDown(e);
    }

private:
    void showPresetMenu(const juce::MouseEvent& e)
    {
        juce::PopupMenu m;
        m.addItem(1, "Straight (0%)", true, song_.swing() == 0.0);
        m.addSeparator();
        m.addItem(2, "Subtle (15%)", true, std::abs(song_.swing() - 0.15) < 0.01);
        m.addItem(3, "Light (25%)", true, std::abs(song_.swing() - 0.25) < 0.01);
        m.addItem(4, "Classic Half (50%)", true, std::abs(song_.swing() - 0.50) < 0.01);
        m.addItem(5, "MPC / Triplet (66.7%)", true, std::abs(song_.swing() - (2.0 / 3.0)) < 0.01);
        m.addItem(6, "Heavy (75%)", true, std::abs(song_.swing() - 0.75) < 0.01);
        m.addItem(7, "Hard (85%)", true, std::abs(song_.swing() - 0.85) < 0.01);
        m.addSeparator();
        m.addItem(10, "Reset to 0%");

        m.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this).withTargetScreenArea(
                            juce::Rectangle<int>(e.getScreenX(), e.getScreenY(), 1, 1)),
                        [this](int result) {
                            if (result == 1) song_.setSwing(0.0);
                            else if (result == 2) song_.setSwing(0.15);
                            else if (result == 3) song_.setSwing(0.25);
                            else if (result == 4) song_.setSwing(0.50);
                            else if (result == 5) song_.setSwing(2.0 / 3.0);
                            else if (result == 6) song_.setSwing(0.75);
                            else if (result == 7) song_.setSwing(0.85);
                            else if (result == 10) song_.setSwing(0.0);
                            else return;

                            setValue(song_.swing() * 100.0, juce::dontSendNotification);
                            if (onSwingChanged_) onSwingChanged_(song_.swing());
                            else if (onModified_) onModified_();
                            if (onUpdate_) onUpdate_();
                        });
    }

    Song& song_;
    ActionCallback onModified_;
    std::function<void()> onUpdate_;
    std::function<void(double)> onSwingChanged_;
};

// ==============================================================================
// PerformanceIndicator Implementation (Studio One style dual-bar Performance box)
// ==============================================================================
class TransportBar::PerformanceIndicator final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PerformanceIndicator()
    {
        setTooltip("System Performance - Audio DSP Load: 0.0% | Active Voices: 0");
    }

    void setMetrics(const AudioEngine::PerformanceMetrics& m)
    {
        const float nextCpu = std::clamp(m.cpuLoad, 0.0f, 1.0f);
        const float nextSec = std::clamp(m.secondaryLoad, 0.0f, 1.0f);
        if (std::abs(nextCpu - cpuLoad_) > 0.003f ||
            std::abs(nextSec - secondaryLoad_) > 0.003f ||
            m.activeVoices != activeVoices_ ||
            m.pdcLatencySamples != pdcLatencySamples_)
        {
            cpuLoad_ = nextCpu;
            secondaryLoad_ = nextSec;
            activeVoices_ = m.activeVoices;
            pdcLatencySamples_ = m.pdcLatencySamples;

            juce::String tip = juce::String::formatted(
                "System Performance - Audio CPU: %.1f%% | Voice/Peak Load: %.1f%% | Active Voices: %d",
                cpuLoad_ * 100.0f, secondaryLoad_ * 100.0f, activeVoices_);
            if (pdcLatencySamples_ > 0)
                tip += " | PDC Latency: " + juce::String(pdcLatencySamples_) + " smp";
            setTooltip(tip);
            repaint();
        }
    }

    void updateMidiActivity(std::uint64_t count)
    {
        const float prev = midiFlash_;
        if (count != lastMidiCount_)
        {
            lastMidiCount_ = count;
            midiFlash_ = 1.0f;
        }
        else if (midiFlash_ > 0.0f)
        {
            midiFlash_ = std::max(0.0f, midiFlash_ - 0.14f);
        }
        if (std::abs(midiFlash_ - prev) > 0.01f)
            repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds();
        const auto f = box.toFloat();

        // Recessed dark LCD frame (unified CPU/Performance + MIDI LED status box)
        juce::ColourGradient lcdGrad(Palette::tone(0xff141418), f.getX(), f.getY(),
                                     Palette::tone(0xff1f1f25), f.getX(), f.getBottom(), false);
        g.setGradientFill(lcdGrad);
        g.fillRoundedRectangle(f, 5.5f);
        g.setColour(Palette::tone(0xff0d0d10));
        g.drawRoundedRectangle(f, 5.5f, 1.0f);
        g.setColour(Palette::ink().withAlpha(0.09f));
        g.drawHorizontalLine(box.getBottom() - 1, f.getX() + 5.0f, f.getRight() - 5.0f);

        // Left section: two stacked horizontal load bars
        constexpr float midiSectionW = 28.0f;
        const float divX = f.getWidth() - midiSectionW;
        const float barX = 7.0f;
        const float barW = std::max(10.0f, divX - barX - 6.0f);
        const float barH = 4.2f;
        const float topBarY = 5.5f;
        const float botBarY = 11.8f;

        auto drawMeterBar = [&](float y, float normLoad, bool isPrimary)
        {
            const juce::Rectangle<float> track(barX, y, barW, barH);
            g.setColour(Palette::tone(0xff2a2d35));
            g.fillRoundedRectangle(track, 1.2f);
            g.setColour(Palette::tone(0xff101115));
            g.drawRoundedRectangle(track, 1.2f, 0.7f);

            const float effectiveNorm = isPrimary ? std::max(0.04f, normLoad) : normLoad;
            const float fillW = std::clamp(effectiveNorm * barW, 0.0f, barW);
            if (fillW >= 1.0f)
            {
                juce::Colour fillCol = isPrimary ? juce::Colour(0xff4cc2ff) : juce::Colour(0xff38bdf8);
                if (normLoad > 0.90f)
                    fillCol = juce::Colour(0xffef4444);
                else if (normLoad > 0.72f)
                    fillCol = juce::Colour(0xfff59e0b);

                g.setColour(fillCol);
                g.fillRoundedRectangle(barX, y, fillW, barH, 1.0f);
            }
        };

        drawMeterBar(topBarY, cpuLoad_, true);
        drawMeterBar(botBarY, secondaryLoad_, false);

        g.setFont(Typography::micro(true));
        g.setColour(Palette::tone(0xffc8c8d4));
        g.drawText("CPU", 4, 17, static_cast<int>(divX) - 6, 15, juce::Justification::centred, false);

        // Subtle internal divider
        g.setColour(Palette::ink().withAlpha(0.08f));
        g.drawVerticalLine(static_cast<int>(divX), 5.0f, f.getBottom() - 5.0f);

        // Right section: MIDI activity LED dot + label
        const float ledCx = divX + midiSectionW * 0.5f;
        const float ledCy = 10.5f;
        const float ledR = 3.5f;
        if (midiFlash_ > 0.02f)
        {
            g.setColour(juce::Colour(0xff38bdf8).withAlpha(0.35f * midiFlash_));
            g.fillEllipse(ledCx - ledR * 1.9f, ledCy - ledR * 1.9f, ledR * 3.8f, ledR * 3.8f);
            g.setColour(juce::Colour(0xff38bdf8).interpolatedWith(juce::Colours::white, 0.4f * midiFlash_));
            g.fillEllipse(ledCx - ledR, ledCy - ledR, ledR * 2.0f, ledR * 2.0f);
        }
        else
        {
            g.setColour(Palette::tone(0xff2c303a));
            g.fillEllipse(ledCx - ledR, ledCy - ledR, ledR * 2.0f, ledR * 2.0f);
        }

        g.setFont(Typography::micro(true));
        g.setColour(midiFlash_ > 0.05f ? juce::Colour(0xff7dd3fc) : Palette::tone(0xff8c8c9c));
        g.drawText("MIDI", static_cast<int>(divX), 17, static_cast<int>(midiSectionW), 15,
                   juce::Justification::centred, false);
    }

    std::function<void()> onCpuClicked;
    std::function<void()> onMidiClicked;

    void mouseDown(const juce::MouseEvent& e) override
    {
        const float divX = static_cast<float>(getWidth()) - 34.0f;
        if (static_cast<float>(e.x) >= divX)
        {
            if (onMidiClicked)
                onMidiClicked();
        }
        else if (onCpuClicked)
        {
            onCpuClicked();
        }
    }

private:
    float cpuLoad_ = 0.0f;
    float secondaryLoad_ = 0.0f;
    int activeVoices_ = 0;
    int pdcLatencySamples_ = 0;
    std::uint64_t lastMidiCount_ = 0;
    float midiFlash_ = 0.0f;
};

// ==============================================================================
// MidiIndicator Implementation (matching recessed LCD box with live activity LED)
// ==============================================================================
class TransportBar::MidiIndicator final : public juce::Component, public juce::SettableTooltipClient
{
public:
    MidiIndicator()
    {
        setTooltip("MIDI Input Activity (Hardware & Virtual Keyboard)");
    }

    void updateActivity(std::uint64_t count)
    {
        if (count != lastCount_)
        {
            lastCount_ = count;
            glow_ = 1.0f;
            repaint();
        }
        else if (glow_ > 0.0f)
        {
            glow_ = std::max(0.0f, glow_ - 0.14f);
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto box = getLocalBounds();
        const auto f = box.toFloat();

        juce::ColourGradient lcdGrad(Palette::tone(0xff141418), f.getX(), f.getY(),
                                     Palette::tone(0xff1f1f25), f.getX(), f.getBottom(), false);
        g.setGradientFill(lcdGrad);
        g.fillRoundedRectangle(f, 5.5f);
        g.setColour(Palette::tone(0xff0d0d10));
        g.drawRoundedRectangle(f, 5.5f, 1.0f);
        g.setColour(Palette::ink().withAlpha(0.09f));
        g.drawHorizontalLine(box.getBottom() - 1, f.getX() + 5.0f, f.getRight() - 5.0f);

        // Glowing MIDI activity bar / LED at top
        const float barX = 9.0f;
        const float barW = std::max(8.0f, f.getWidth() - 18.0f);
        const float barY = 7.0f;
        const float barH = 6.0f;
        const juce::Rectangle<float> ledTrack(barX, barY, barW, barH);

        g.setColour(Palette::tone(0xff2a2d35));
        g.fillRoundedRectangle(ledTrack, 2.5f);

        if (glow_ > 0.01f)
        {
            const juce::Colour ledCol = juce::Colour(0xffa78bfa).interpolatedWith(juce::Colour(0xff38bdf8), glow_ * 0.4f);
            g.setColour(ledCol.withAlpha(glow_ * 0.35f));
            g.fillRoundedRectangle(ledTrack.expanded(2.0f, 1.5f), 3.5f);
            g.setColour(ledCol.withAlpha(0.25f + 0.75f * glow_));
            g.fillRoundedRectangle(ledTrack, 2.5f);
        }

        g.setColour(Palette::tone(0xff101115));
        g.drawRoundedRectangle(ledTrack, 2.5f, 0.7f);

        g.setFont(Typography::bold(9.5f));
        g.setColour(glow_ > 0.15f ? Palette::ink() : Palette::tone(0xffc8c8d4));
        g.drawText("MIDI", 2, 17, box.getWidth() - 4, 15, juce::Justification::centred, false);
    }

private:
    std::uint64_t lastCount_ = 0;
    float glow_ = 0.0f;
};

// ==============================================================================
// TransportBar Implementation
// ==============================================================================
TransportBar::TransportBar(Song& song, AudioEngine& engine,
                           ActionCallback onModelModified,
                           ActionCallback onRecordToggle)
    : song_(song), engine_(engine),
      onModelModified_(std::move(onModelModified)),
      onRecordToggle_(std::move(onRecordToggle))
{
    // Record
    recordButton_.onClick = [this]() {
        if (onRecordToggle_)
            onRecordToggle_();
    };
    recordButton_.onRightClick = [this](juce::Point<int> pt) {
        showButtonMidiLearnMenu(MidiRemoteAction::RecordToggle, pt);
    };
    addAndMakeVisible(recordButton_);

    // Play
    playButton_.onClick = [this]() {
        auto& seq = engine_.sequencer();
        const bool wasRecording = (engine_.recorder().state() != RecordState::Idle);
        if (seq.isPlaying() || wasRecording)
        {
            if (wasRecording)
                engine_.recorder().stop();
            seq.requestPlaying(false);
        }
        else
        {
            seq.requestPlaying(true);
        }
    };
    playButton_.onRightClick = [this](juce::Point<int> pt) {
        showButtonMidiLearnMenu(MidiRemoteAction::PlayToggle, pt);
    };
    addAndMakeVisible(playButton_);

    // Rewind
    rewindButton_.onClick = [this]() {
        engine_.sequencer().requestRewind();
    };
    rewindButton_.onRightClick = [this](juce::Point<int> pt) {
        showButtonMidiLearnMenu(MidiRemoteAction::Rewind, pt);
    };
    addAndMakeVisible(rewindButton_);

    // Stop
    stopButton_.onClick = [this]() {
        const bool wasRecording = (engine_.recorder().state() != RecordState::Idle);
        const bool wasPlaying = engine_.sequencer().isPlaying();
        if (wasRecording)
            engine_.recorder().stop();
        if (wasPlaying || wasRecording)
        {
            engine_.sequencer().requestPlaying(false);
        }
        else if (isLooping_ && loopEnd_ > loopStart_ && loopStart_ > 0)
        {
            const Timing timing(song_.bpm(), engine_.sampleRate(), song_.swing());
            const int targetStep = loopIsBars_ ? (loopStart_ * song_.stepsPerBar()) : loopStart_;
            engine_.sequencer().requestSeek(timing.stepToSample(targetStep));
        }
        else
        {
            engine_.sequencer().requestRewind();
        }
    };
    stopButton_.onRightClick = [this](juce::Point<int> pt) {
        showButtonMidiLearnMenu(MidiRemoteAction::Stop, pt);
    };
    addAndMakeVisible(stopButton_);

    // Loop
    loopButton_.setClickingTogglesState(true);
    setLooping(isLooping_);
    loopButton_.onClick = [this]() {
        setLooping(loopButton_.getToggleState());
    };
    loopButton_.onRightClick = [this](juce::Point<int> pt) {
        showButtonMidiLearnMenu(MidiRemoteAction::LoopToggle, pt);
    };
    addAndMakeVisible(loopButton_);

    // Count-in (Pre-count, independent of Metronome)
    countInButton_.setClickingTogglesState(true);
    isCountIn_ = engine_.recorder().isPreCountEnabled();
    countInButton_.setToggleState(isCountIn_, juce::dontSendNotification);
    countInButton_.onClick = [this]() {
        isCountIn_ = countInButton_.getToggleState();
        engine_.recorder().setPreCountEnabled(isCountIn_);
    };
    countInButton_.onRightClick = [this](juce::Point<int> pt) {
        showButtonMidiLearnMenu(MidiRemoteAction::CountInToggle, pt);
    };
    addAndMakeVisible(countInButton_);

    // Position display
    positionLabel_.setFont(Typography::bold(19.0f));
    positionLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffedf2f7));
    positionLabel_.setJustificationType(juce::Justification::centred);
    positionLabel_.setText("1 : 1 : 000", juce::dontSendNotification);
    positionLabel_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(positionLabel_);

    // Dock / Detach Transport Bar button
    dockButton_.onClick = [this]() {
        const auto screenPt = dockButton_.getScreenBounds().getBottomLeft();
        showDockMenu(screenPt);
    };
    dockButton_.onRightClick = [this](juce::Point<int> pt) { showDockMenu(pt); };
    addAndMakeVisible(dockButton_);

    // Mode button retired in favor of inline BARS/TIME chip inside the unified LCD
    modeButton_.setVisible(false);

    // Tempo Label (draggable / scrollable / click-to-type; steppers retired)
    tempoUp_.setVisible(false);
    tempoDown_.setVisible(false);

    tempoLabel_ = std::make_unique<TempoLabel>(song_, onModelModified_, [this]() { updateDisplay(); });
    addAndMakeVisible(tempoLabel_.get());

    // Metronome Click
    metroButton_.setClickingTogglesState(true);
    metroButton_.setToggleState(engine_.sequencer().isMetronomeEnabled(), juce::dontSendNotification);
    metroButton_.onClick = [this]() {
        engine_.sequencer().setMetronomeEnabled(metroButton_.getToggleState());
    };
    metroButton_.onRightClick = [this](juce::Point<int> pt) {
        showButtonMidiLearnMenu(MidiRemoteAction::MetronomeToggle, pt);
    };
    addAndMakeVisible(metroButton_);

    // Swing controls (percentage text field + slider)
    swingLabel_ = std::make_unique<SwingLabel>(song_, onModelModified_, [this]() { updateDisplay(); },
                                               [this](double s) { if (onSwingChanged_) onSwingChanged_(s); });
    addAndMakeVisible(swingLabel_.get());

    swingSlider_ = std::make_unique<SwingSlider>(song_, onModelModified_, [this]() { updateDisplay(); },
                                                 [this](double s) { if (onSwingChanged_) onSwingChanged_(s); });
    swingSlider_->setValue(song_.swing() * 100.0, juce::dontSendNotification);
    swingSlider_->setVisible(false);

    addAndMakeVisible(timeSigButton_);
    timeSigButton_.onClick = [this]() {
        struct SigOption { int num; int den; const char* label; };
        static constexpr SigOption kOptions[] = {
            {2, 4, "2/4"},
            {3, 4, "3/4 (Waltz)"},
            {4, 4, "4/4 (Common)"},
            {5, 4, "5/4"},
            {6, 4, "6/4"},
            {7, 4, "7/4"},
            {3, 8, "3/8"},
            {6, 8, "6/8"},
            {7, 8, "7/8"},
            {9, 8, "9/8"},
            {12, 8, "12/8"},
            {2, 2, "2/2 (Cut Time)"}
        };
        const int curNum = song_.timeSigNumerator();
        const int curDen = song_.timeSigDenominator();

        juce::PopupMenu menu;
        for (int i = 0; i < static_cast<int>(std::size(kOptions)); ++i)
        {
            const auto& opt = kOptions[i];
            menu.addItem(i + 1, opt.label, true, curNum == opt.num && curDen == opt.den);
            if (i == 5)
                menu.addSeparator();
        }
        menu.addSeparator();
        menu.addItem(100, "Custom...");

        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&timeSigButton_), [this](int result) {
            if (result <= 0)
                return;
            if (result == 100)
            {
                auto* aw = new juce::AlertWindow("Custom Time Signature",
                                                 "Enter beats per bar (1-16) and beat unit (2, 4, 8, or 16):",
                                                 juce::MessageBoxIconType::NoIcon);
                aw->addTextEditor("num", juce::String(song_.timeSigNumerator()), "Beats per bar (Numerator):");
                aw->addComboBox("den", {"2", "4", "8", "16"}, "Beat unit (Denominator):");
                if (auto* cb = aw->getComboBoxComponent("den"))
                {
                    const int d = song_.timeSigDenominator();
                    cb->setSelectedId(d == 2 ? 1 : (d == 8 ? 3 : (d == 16 ? 4 : 2)), juce::dontSendNotification);
                }
                aw->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
                aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                aw->enterModalState(true, juce::ModalCallbackFunction::create([this, aw](int r) {
                    if (r == 1)
                    {
                        const int n = std::clamp(aw->getTextEditorContents("num").getIntValue(), 1, 16);
                        int d = 4;
                        if (auto* cb = aw->getComboBoxComponent("den"))
                            d = cb->getText().getIntValue();
                        song_.setTimeSignature(n, d);
                        updateDisplay();
                        if (onTimeSignatureChanged_)
                            onTimeSignatureChanged_();
                        if (onModelModified_)
                            onModelModified_();
                        if (onShowToast_)
                            onShowToast_("Time Signature: " + juce::String(song_.timeSigNumerator()) + "/" +
                                         juce::String(song_.timeSigDenominator()));
                    }
                    delete aw;
                }), false);
                return;
            }

            static constexpr std::pair<int, int> kPairs[] = {
                {2, 4}, {3, 4}, {4, 4}, {5, 4}, {6, 4}, {7, 4},
                {3, 8}, {6, 8}, {7, 8}, {9, 8}, {12, 8}, {2, 2}
            };
            const int idx = result - 1;
            if (idx >= 0 && idx < static_cast<int>(std::size(kPairs)))
            {
                song_.setTimeSignature(kPairs[idx].first, kPairs[idx].second);
                updateDisplay();
                if (onTimeSignatureChanged_)
                    onTimeSignatureChanged_();
                if (onModelModified_)
                    onModelModified_();
                if (onShowToast_)
                    onShowToast_("Time Signature: " + juce::String(song_.timeSigNumerator()) + "/" +
                                 juce::String(song_.timeSigDenominator()));
            }
        });
    };

    // Master Level & Volume Capsule (Screenshot 2)

    // Master Project Key selector (compact borderless inside Musical Context pill)
    keyCombo_.setTooltip("Master Project Key (automatic loop key conforming)");
    keyCombo_.setColour(juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    keyCombo_.setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    keyCombo_.addItem("Key: Off", 100);
    static constexpr const char* kPitchNames[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    for (int i = 0; i < 12; ++i)
        keyCombo_.addItem(juce::String("Key: ") + kPitchNames[i], i + 1);
    keyCombo_.setSelectedId(100, juce::dontSendNotification);
    keyCombo_.onChange = [this]() {
        const int id = keyCombo_.getSelectedId();
        if (id == 100)
            song_.setProjectRootNote(-1);
        else if (id >= 1 && id <= 12)
            song_.setProjectRootNote(60 + (id - 1));
        if (onModelModified_)
            onModelModified_();
        if (onShowToast_)
        {
            const int rn = song_.projectRootNote();
            onShowToast_(rn >= 0 ? ("Master Key: " + juce::String(Sample::pitchClassName(rn))) : "Master Key Conforming: OFF");
        }
    };
    addAndMakeVisible(keyCombo_);

    // Studio One style Performance Indicator (CPU & Voice/Disk load bars)
    performanceIndicator_ = std::make_unique<PerformanceIndicator>();
    performanceIndicator_->setMouseCursor(juce::MouseCursor::PointingHandCursor);
    performanceIndicator_->onCpuClicked = [this]() {
        if (onOpenAudioSettings_)
            onOpenAudioSettings_();
    };
    performanceIndicator_->onMidiClicked = [this]() {
        if (onOpenMidiSettings_)
            onOpenMidiSettings_();
    };
    addAndMakeVisible(performanceIndicator_.get());

    // MIDI Input Activity Indicator (next to Performance)
    midiIndicator_ = std::make_unique<MidiIndicator>();
    addAndMakeVisible(midiIndicator_.get());

    updateDisplay();
    startTimerHz(30);
}

TransportBar::~TransportBar()
{
    stopTimer();
}

void TransportBar::setLooping(bool looping)
{
    isLooping_ = looping;
    loopButton_.setToggleState(isLooping_, juce::dontSendNotification);
    engine_.sequencer().setLoopingEnabled(looping);
    if (onModelModified_)
        onModelModified_();
}

void TransportBar::setCountInEnabled(bool enabled)
{
    isCountIn_ = enabled;
    countInButton_.setToggleState(isCountIn_, juce::dontSendNotification);
    engine_.recorder().setPreCountEnabled(isCountIn_);
    repaint();
}

void TransportBar::setLoopRange(int start, int end, bool isBars)
{
    loopStart_ = start;
    loopEnd_ = end;
    loopIsBars_ = isBars;
    repaint();
}

void TransportBar::triggerRecordToggle()
{
    if (recordButton_.onClick)
        recordButton_.onClick();
}

void TransportBar::triggerPlayToggle()
{
    if (playButton_.onClick)
        playButton_.onClick();
}

void TransportBar::triggerPlay()
{
    if (!engine_.sequencer().isPlaying())
        engine_.sequencer().requestPlaying(true);
}

void TransportBar::triggerStop()
{
    if (stopButton_.onClick)
        stopButton_.onClick();
}

void TransportBar::triggerRewind()
{
    if (rewindButton_.onClick)
        rewindButton_.onClick();
}

void TransportBar::triggerLoopToggle()
{
    setLooping(!isLooping_);
}

void TransportBar::triggerMetronomeToggle()
{
    const bool next = !metroButton_.getToggleState();
    metroButton_.setToggleState(next, juce::dontSendNotification);
    engine_.sequencer().setMetronomeEnabled(next);
}

void TransportBar::triggerCountInToggle()
{
    setCountInEnabled(!isCountIn_);
}

void TransportBar::showButtonMidiLearnMenu(MidiRemoteAction action, juce::Point<int> screenPos)
{
    auto& remote = engine_.midiRemote();
    const auto existing = remote.bindingFor(action);
    const bool isLearningThis = (remote.learningAction() == action);
    const juce::String actionName = juce::String::fromUTF8(MidiRemoteMapper::actionDisplayName(action));

    juce::PopupMenu m;
    m.addSectionHeader("MIDI Remote: " + actionName);
    if (existing.has_value())
    {
        const auto lbl = juce::String::fromUTF8(MidiRemoteMapper::formatBindingLabel(*existing).c_str());
        m.addItem(-1, "Assigned: " + lbl, false);
    }
    if (isLearningThis)
        m.addItem(2, "Cancel MIDI Learn");
    else
        m.addItem(1, existing.has_value() ? "Re-Learn MIDI Control..." : "Learn MIDI Control...");

    if (existing.has_value())
        m.addItem(3, "Clear MIDI Mapping");

    m.addSeparator();
    m.addItem(4, "MIDI Settings & Remote Map...");

    juce::Component::SafePointer<TransportBar> safeThis(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({screenPos.x, screenPos.y, 1, 1}),
                    [safeThis, action, actionName](int res)
                    {
                        if (safeThis == nullptr || res <= 0)
                            return;
                        auto& rem = safeThis->engine_.midiRemote();
                        if (res == 1)
                        {
                            rem.armLearn(action);
                            if (safeThis->onShowToast_)
                                safeThis->onShowToast_("MIDI Learn: Press a button on your MIDI controller for " + actionName + "...");
                        }
                        else if (res == 2)
                        {
                            rem.cancelLearn();
                            if (safeThis->onShowToast_)
                                safeThis->onShowToast_("MIDI Learn cancelled");
                        }
                        else if (res == 3)
                        {
                            rem.clearBinding(action);
                            if (safeThis->onRemoteBindingsEdited_)
                                safeThis->onRemoteBindingsEdited_();
                            if (safeThis->onShowToast_)
                                safeThis->onShowToast_("Cleared MIDI mapping for " + actionName);
                        }
                        else if (res == 4 && safeThis->onOpenMidiSettings_)
                        {
                            safeThis->onOpenMidiSettings_();
                        }
                    });
}

void TransportBar::showDockMenu(juce::Point<int> screenPos)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Dock at Bottom", true, dockMode_ == DockMode::Bottom);
    menu.addItem(2, "Dock Below Top Toolbar", true, dockMode_ == DockMode::TopBelowToolbar);
    menu.addSeparator();
    menu.addItem(3, "Detach to Floating Window", true, dockMode_ == DockMode::Floating);

    juce::Component::SafePointer<TransportBar> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea({screenPos.x, screenPos.y, 1, 1}),
                       [safeThis](int res) {
                           if (safeThis == nullptr || !safeThis->onDockModeRequested_)
                               return;
                           if (res == 1)
                               safeThis->onDockModeRequested_(DockMode::Bottom);
                           else if (res == 2)
                               safeThis->onDockModeRequested_(DockMode::TopBelowToolbar);
                           else if (res == 3)
                               safeThis->onDockModeRequested_(DockMode::Floating);
                       });
}

void TransportBar::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showDockMenu(e.getScreenPosition());
        return;
    }

    if (modeChipRect_.contains(e.getPosition()))
    {
        showSeconds_ = !showSeconds_;
        timerCallback();
        repaint();
        return;
    }

    if (loopRangeRect_.contains(e.getPosition()))
    {
        juce::PopupMenu menu;
        if (loopIsBars_)
        {
            menu.addItem(1, "Loop 1 Bar", true, (loopEnd_ - loopStart_) == 1);
            menu.addItem(2, "Loop 2 Bars", true, (loopEnd_ - loopStart_) == 2);
            menu.addItem(3, "Loop 4 Bars", true, (loopEnd_ - loopStart_) == 4);
            menu.addItem(4, "Loop 8 Bars", true, (loopEnd_ - loopStart_) == 8);
            menu.addItem(5, "Loop 16 Bars", true, (loopEnd_ - loopStart_) == 16);
            menu.addSeparator();
            menu.addItem(6, "Expand to Full Length", true, loopStart_ == 0 && loopEnd_ == std::max(2, song_.lengthBars()));
            const int startBar = std::max(0, loopStart_);
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this), [this, startBar](int result) {
                if (!onLoopRangeChanged_) return;
                if (result == 1) onLoopRangeChanged_(startBar, startBar + 1);
                else if (result == 2) onLoopRangeChanged_(startBar, startBar + 2);
                else if (result == 3) onLoopRangeChanged_(startBar, startBar + 4);
                else if (result == 4) onLoopRangeChanged_(startBar, startBar + 8);
                else if (result == 5) onLoopRangeChanged_(startBar, startBar + 16);
                else if (result == 6) onLoopRangeChanged_(0, std::max(2, song_.lengthBars()));
            });
        }
        else
        {
            const int spb = song_.stepsPerBar();
            const int startStep = std::max(0, loopStart_);
            menu.addItem(1, "Loop 1 Bar", true, (loopEnd_ - loopStart_) == spb);
            menu.addItem(2, "Loop 2 Bars", true, (loopEnd_ - loopStart_) == spb * 2);
            menu.addItem(3, "Loop 4 Bars", true, (loopEnd_ - loopStart_) == spb * 4);
            menu.addItem(5, "Loop 8 Bars", true, (loopEnd_ - loopStart_) == spb * 8);
            menu.addItem(6, "Loop 16 Bars", true, (loopEnd_ - loopStart_) == spb * 16);
            menu.addSeparator();
            menu.addItem(4, "Expand to Full Length");
            menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this), [this, spb, startStep](int result) {
                if (!onLoopRangeChanged_) return;
                if (result == 1) onLoopRangeChanged_(startStep, startStep + spb);
                else if (result == 2) onLoopRangeChanged_(startStep, startStep + spb * 2);
                else if (result == 3) onLoopRangeChanged_(startStep, startStep + spb * 4);
                else if (result == 5) onLoopRangeChanged_(startStep, startStep + spb * 8);
                else if (result == 6) onLoopRangeChanged_(startStep, startStep + spb * 16);
                else if (result == 4) onLoopRangeChanged_(0, 0); // entire pattern
            });
        }
        return;
    }

    juce::Component::mouseDown(e);
}

void TransportBar::updateDisplay()
{
    if (tempoLabel_ != nullptr && !tempoLabel_->isBeingEdited())
    {
        const double bpm = song_.bpm();
        if (std::abs(bpm - std::round(bpm)) < 0.05)
            tempoLabel_->setText(juce::String(juce::roundToInt(bpm)), juce::dontSendNotification);
        else
            tempoLabel_->setText(juce::String(bpm, 1), juce::dontSendNotification);
    }
    if (swingLabel_ != nullptr && !swingLabel_->isBeingEdited())
    {
        const double sw = song_.swing();
        const double pct = sw * 100.0;
        if (std::abs(pct - std::round(pct)) < 0.05)
            swingLabel_->setText(juce::String(juce::roundToInt(pct)) + "%", juce::dontSendNotification);
        else
            swingLabel_->setText(juce::String(pct, 1) + "%", juce::dontSendNotification);

        swingLabel_->setColour(juce::Label::textColourId, sw > 0.001 ? Palette::accent : Palette::tone(0xffe2e8f0));
    }
    if (swingSlider_ != nullptr && !swingSlider_->isMouseButtonDown())
    {
        swingSlider_->setValue(song_.swing() * 100.0, juce::dontSendNotification);
        const double pct = song_.swing() * 100.0;
        const juce::String pctStr = (std::abs(pct - std::round(pct)) < 0.05)
            ? juce::String(juce::roundToInt(pct)) + "%"
            : juce::String(pct, 1) + "%";
        swingSlider_->setTooltip("Swing Groove: " + pctStr + " (Double-click: 0%, Right-click: Presets)");
    }
    metroButton_.setToggleState(engine_.sequencer().isMetronomeEnabled(), juce::dontSendNotification);
    isCountIn_ = engine_.recorder().isPreCountEnabled();
    countInButton_.setToggleState(isCountIn_, juce::dontSendNotification);
    countInButton_.setTooltip("Toggle Pre-count (" + juce::String(song_.timeSigNumerator()) + " beats, independent of Metronome)");
    timeSigButton_.setTimeSignature(song_.timeSigNumerator(), song_.timeSigDenominator());
    const int rn = song_.projectRootNote();
    keyCombo_.setSelectedId(rn >= 0 ? ((rn % 12) + 1) : 100, juce::dontSendNotification);
    repaint();
}

void TransportBar::paint(juce::Graphics& g)
{
    // Brushed dark-metallic play bar gradient (matching Screenshot 2)
    {
        juce::ColourGradient barGrad(Palette::tone(0xff48484f), 0.0f, 0.0f,
                                     Palette::tone(0xff232328), 0.0f, static_cast<float>(getHeight()), false);
        barGrad.addColour(0.48, Palette::tone(0xff323238));
        g.setGradientFill(barGrad);
        g.fillAll();
    }

    // Crisp top seam & specular highlight
    g.setColour(Palette::tone(0xff141418));
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.setColour(Palette::ink().withAlpha(0.14f));
    g.drawHorizontalLine(1, 0.0f, static_cast<float>(getWidth()));

    const auto drawRecessedLcd = [&g](juce::Rectangle<int> box) {
        const auto f = box.toFloat();
        juce::ColourGradient lcdGrad(Palette::tone(0xff141418), f.getX(), f.getY(),
                                     Palette::tone(0xff1f1f25), f.getX(), f.getBottom(), false);
        g.setGradientFill(lcdGrad);
        g.fillRoundedRectangle(f, 5.5f);
        g.setColour(Palette::tone(0xff0d0d10));
        g.drawRoundedRectangle(f, 5.5f, 1.0f);
        g.setColour(Palette::ink().withAlpha(0.09f));
        g.drawHorizontalLine(box.getBottom(), f.getX() + 5.0f, f.getRight() - 5.0f);
    };

    const auto drawMetallicCapsule = [&g](juce::Rectangle<int> box) {
        const auto f = box.toFloat();
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillRoundedRectangle(f.translated(0.0f, 1.0f), 6.0f);
        g.setColour(Palette::tone(0xff141418));
        g.fillRoundedRectangle(f, 6.0f);
        g.setColour(Palette::ink().withAlpha(0.12f));
        g.drawRoundedRectangle(f.expanded(0.5f), 6.2f, 0.8f);
    };

    // ------------------------------------------------------------------
    // Zone 1 (Left): Unified Musical Context Pill (BPM | 4/4 | Key | Swing)
    // ------------------------------------------------------------------
    if (!musicPillRect_.isEmpty())
    {
        drawRecessedLcd(musicPillRect_);

        g.setFont(Typography::micro(true));
        g.setColour(Palette::textDim);
        g.drawText("BPM", bpmSlotRect_.getX(), musicPillRect_.getY() + 2, bpmSlotRect_.getWidth(), 10,
                   juce::Justification::centred);

        const bool hasSwing = song_.swing() > 0.001;
        g.setColour(hasSwing ? Palette::accent : Palette::textDim);
        g.drawText("SWING", swingSlotRect_.getX(), musicPillRect_.getY() + 2, swingSlotRect_.getWidth(), 10,
                   juce::Justification::centred);

        // Subtle internal vertical dividers
        g.setColour(Palette::ink().withAlpha(0.12f));
        const float divTop = static_cast<float>(musicPillRect_.getY() + 5);
        const float divBot = static_cast<float>(musicPillRect_.getBottom() - 5);
        g.drawVerticalLine(bpmSlotRect_.getRight(), divTop, divBot);
        g.drawVerticalLine(timeSigButton_.getRight() + 1, divTop, divBot);
        g.drawVerticalLine(swingSlotRect_.getX() - 1, divTop, divBot);
    }

    // ------------------------------------------------------------------
    // Zone 2 (Center): 5-Button Transport Capsule + Unified Position/Loop LCD
    // ------------------------------------------------------------------
    if (!transportPillRect_.isEmpty())
        drawMetallicCapsule(transportPillRect_);

    if (!lcdRect_.isEmpty())
    {
        drawRecessedLcd(lcdRect_);

        // Inline BARS / TIME clickable chip
        const auto chipF = modeChipRect_.toFloat().reduced(1.0f, 7.0f);
        g.setColour(Palette::ink().withAlpha(0.08f));
        g.fillRoundedRectangle(chipF, 3.0f);
        g.setColour(Palette::ink().withAlpha(0.16f));
        g.drawRoundedRectangle(chipF, 3.0f, 0.8f);
        g.setFont(Typography::micro(true));
        g.setColour(Palette::textDim.brighter(0.15f));
        g.drawText(showSeconds_ ? "TIME" : "BARS", modeChipRect_, juce::Justification::centred);

        // Divider before compact Loop range readout
        g.setColour(Palette::ink().withAlpha(0.12f));
        g.drawVerticalLine(loopRangeRect_.getX(),
                           static_cast<float>(lcdRect_.getY() + 5),
                           static_cast<float>(lcdRect_.getBottom() - 5));

        g.setFont(Typography::micro(true));
        g.setColour(isLooping_ ? Palette::accent : Palette::textDim);
        g.drawText("LOOP", loopRangeRect_.getX() + 2, lcdRect_.getY() + 2, loopRangeRect_.getWidth() - 4, 10,
                   juce::Justification::centred);

        juce::String rangeStr;
        if (loopIsBars_)
        {
            rangeStr = juce::String(loopStart_ + 1) + "-" + juce::String(loopEnd_ + 1);
        }
        else
        {
            const int spb = song_.stepsPerBar();
            const int sBar = (loopStart_ / spb) + 1;
            const int eBar = (loopEnd_ / spb) + 1;
            rangeStr = juce::String(sBar) + "-" + juce::String(eBar);
        }

        g.setFont(Typography::body(true));
        g.setColour(isLooping_ ? Palette::tone(0xffeef2f7) : Palette::textDim.brighter(0.12f));
        g.drawText(rangeStr, loopRangeRect_.getX() + 2, lcdRect_.getY() + 13, loopRangeRect_.getWidth() - 4, 18,
                   juce::Justification::centred);
    }

    // ------------------------------------------------------------------
    // Zone 3 (Right): Click Capsule (Metronome + Pre-count) & Dock Button
    // ------------------------------------------------------------------
    if (!clickPillRect_.isEmpty())
        drawMetallicCapsule(clickPillRect_);
    if (!dockPillRect_.isEmpty())
        drawMetallicCapsule(dockPillRect_);
}

void TransportBar::resized()
{
    constexpr int barY = 7;
    const int barH = std::max(34, getHeight() - barY * 2);
    constexpr int kMargin = 12;
    const int w = getWidth();

    // Zone 1 (Left): Musical Context Pill (BPM | 4/4 | Key | Swing)
    constexpr int kBpmW = 56;
    constexpr int kTimeSigW = 36;
    constexpr int kKeyW = 78;
    constexpr int kSwingW = 54;
    constexpr int kMusicW = kBpmW + 1 + kTimeSigW + 1 + kKeyW + 1 + kSwingW + 6;
    musicPillRect_ = {kMargin, barY, kMusicW, barH};

    int mx = musicPillRect_.getX() + 3;
    bpmSlotRect_ = {mx, barY, kBpmW, barH};
    if (tempoLabel_ != nullptr)
        tempoLabel_->setBounds(mx, barY + 14, kBpmW, barH - 16);
    mx += kBpmW + 1;

    timeSigButton_.setBounds(mx, barY + 1, kTimeSigW, barH - 2);
    mx += kTimeSigW + 1;

    keyCombo_.setBounds(mx, barY + 5, kKeyW, barH - 10);
    mx += kKeyW + 1;

    swingSlotRect_ = {mx, barY, kSwingW, barH};
    if (swingLabel_ != nullptr)
        swingLabel_->setBounds(mx, barY + 14, kSwingW, barH - 16);

    // Zone 3 (Right): Click Capsule (Metronome | Pre-count) + Compact Status LCD + Dock/Detach button
    constexpr int kDockW = 32;
    constexpr int kPerfW = 96;
    constexpr int kClickBtnW = 42;
    constexpr int kClickPillW = kClickBtnW * 2 + 2;
    constexpr int kRightGap = 8;

    const int dockX = std::max(kMargin, w - kMargin - kDockW);
    dockPillRect_ = {dockX, barY, kDockW, barH};
    dockButton_.setBounds(dockX + 1, barY + 1, kDockW - 2, barH - 2);
    dockButton_.setBorderSides(false, false);

    const int perfX = dockX - kRightGap - kPerfW;
    if (performanceIndicator_ != nullptr)
        performanceIndicator_->setBounds(perfX, barY, kPerfW, barH);

    const int clickX = perfX - kRightGap - kClickPillW;
    clickPillRect_ = {clickX, barY, kClickPillW, barH};
    metroButton_.setBounds(clickX + 1, barY + 1, kClickBtnW, barH - 2);
    metroButton_.setBorderSides(false, true);
    countInButton_.setBounds(clickX + 1 + kClickBtnW, barY + 1, kClickBtnW, barH - 2);
    countInButton_.setBorderSides(false, false);

    // Zone 2 (Center): 5-Button Transport Capsule (generous hit targets) + Unified Position/Loop LCD
    constexpr int kTransBtnW = 48;
    constexpr int kPlayBtnW = 58;
    constexpr int kTransPillW = kTransBtnW * 4 + kPlayBtnW + 2;
    constexpr int kLcdGap = 12;
    constexpr int kLcdW = 256;
    constexpr int kCenterTotalW = kTransPillW + kLcdGap + kLcdW;

    const int minCenterX = musicPillRect_.getRight() + 12;
    const int maxCenterX = std::max(minCenterX, clickPillRect_.getX() - 12 - kCenterTotalW);
    const int centerX = std::clamp((w - kCenterTotalW) / 2, minCenterX, maxCenterX);

    transportPillRect_ = {centerX, barY, kTransPillW, barH};
    int tx = centerX + 1;

    rewindButton_.setBounds(tx, barY + 1, kTransBtnW, barH - 2);
    rewindButton_.setBorderSides(false, true);
    tx += kTransBtnW;

    stopButton_.setBounds(tx, barY + 1, kTransBtnW, barH - 2);
    stopButton_.setBorderSides(false, true);
    tx += kTransBtnW;

    playButton_.setBounds(tx, barY + 1, kPlayBtnW, barH - 2);
    playButton_.setBorderSides(false, true);
    tx += kPlayBtnW;

    recordButton_.setBounds(tx, barY + 1, kTransBtnW, barH - 2);
    recordButton_.setBorderSides(false, true);
    tx += kTransBtnW;

    loopButton_.setBounds(tx, barY + 1, kTransBtnW, barH - 2);
    loopButton_.setBorderSides(false, false);

    const int lcdX = transportPillRect_.getRight() + kLcdGap;
    lcdRect_ = {lcdX, barY, kLcdW, barH};
    positionLabel_.setBounds(lcdX + 4, barY + 1, 138, barH - 2);
    modeChipRect_ = {lcdX + 144, barY, 40, barH};
    loopRangeRect_ = {lcdX + 186, barY, kLcdW - 186, barH};

    // Retired standalone controls kept hidden
    modeButton_.setVisible(false);
    tempoUp_.setVisible(false);
    tempoDown_.setVisible(false);
    if (swingSlider_ != nullptr)
        swingSlider_->setVisible(false);
    if (midiIndicator_ != nullptr)
        midiIndicator_->setVisible(false);
}

void TransportBar::timerCallback()
{
    const bool isPlaying = engine_.sequencer().isPlaying();
    playButton_.setToggleState(isPlaying, juce::dontSendNotification);

    const auto recState = engine_.recorder().state();
    recordButton_.setToggleState(recState != RecordState::Idle, juce::dontSendNotification);

    if (performanceIndicator_ != nullptr)
    {
        performanceIndicator_->setMetrics(engine_.performanceMetrics());
        performanceIndicator_->updateMidiActivity(engine_.midiActivityCount());
    }

    const auto learning = engine_.midiRemote().learningAction();
    recordButton_.setLearningHighlight(learning == MidiRemoteAction::RecordToggle);
    playButton_.setLearningHighlight(learning == MidiRemoteAction::PlayToggle || learning == MidiRemoteAction::Play);
    stopButton_.setLearningHighlight(learning == MidiRemoteAction::Stop);
    rewindButton_.setLearningHighlight(learning == MidiRemoteAction::Rewind);
    loopButton_.setLearningHighlight(learning == MidiRemoteAction::LoopToggle);
    countInButton_.setLearningHighlight(learning == MidiRemoteAction::CountInToggle);
    metroButton_.setLearningHighlight(learning == MidiRemoteAction::MetronomeToggle);

    if (recState == RecordState::CountingIn)
    {
        const int beat = engine_.recorder().currentCountInBeat();
        const int totalBeats = std::max(1, engine_.recorder().countInTotalBeats());
        positionLabel_.setColour(juce::Label::textColourId, juce::Colour(0xfff59e0b));
        positionLabel_.setText("PRE  " + juce::String(beat) + " / " + juce::String(totalBeats),
                               juce::dontSendNotification);
        return;
    }
    positionLabel_.setColour(juce::Label::textColourId, Palette::tone(0xffedf2f7));

    const std::int64_t pos = engine_.sequencer().position();

    if (showSeconds_)
    {
        const double totalSecs = std::max(0.0, static_cast<double>(pos) / engine_.sampleRate());
        const int mins = static_cast<int>(totalSecs) / 60;
        const int secs = static_cast<int>(totalSecs) % 60;
        const int millis = static_cast<int>(std::fmod(totalSecs, 1.0) * 1000.0);
        positionLabel_.setText(juce::String::formatted("%02d : %02d : %03d", mins, secs, millis),
                               juce::dontSendNotification);
    }
    else
    {
        const Timing timing(song_.bpm(), engine_.sampleRate(), song_.swing());
        const double step = static_cast<double>(pos) / timing.samplesPerStep();
        const int spb = song_.stepsPerBar();
        const int spBeat = song_.stepsPerBeat();
        const int bar = static_cast<int>(step / spb) + 1;
        const int beat = (static_cast<int>(step) % spb) / spBeat + 1;
        const int tick = juce::roundToInt((step - std::floor(step)) * 240.0);

        positionLabel_.setText(juce::String::formatted("%d : %d : %03d", bar, beat, tick),
                               juce::dontSendNotification);
    }
}

} // namespace trami
