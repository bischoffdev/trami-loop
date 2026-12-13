#include "ui/IconButton.h"
#include "ui/TramiLookAndFeel.h"

#include <cmath>

namespace trami
{

IconButton::IconButton(const juce::String& buttonName, Icon icon, const juce::String& label)
    : juce::Button(buttonName), icon_(icon), label_(label)
{
    if (label.isEmpty() && getTooltip().isEmpty() && !buttonName.isEmpty())
        setTooltip(buttonName);
}

void IconButton::setIcon(Icon icon)
{
    if (icon_ != icon)
    {
        icon_ = icon;
        repaint();
    }
}

void IconButton::setLabel(const juce::String& label)
{
    if (label_ != label)
    {
        label_ = label;
        if (label_.isEmpty() && getTooltip().isEmpty() && !getName().isEmpty())
            setTooltip(getName());
        repaint();
    }
}

void IconButton::setActiveColour(juce::Colour colour)
{
    activeColour_ = colour;
    repaint();
}

void IconButton::setOnDropdownClick(std::function<void(juce::Rectangle<int> screenBounds)> cb)
{
    onDropdownClick_ = std::move(cb);
    repaint();
}

bool IconButton::isInDropdownZone(int x) const noexcept
{
    return onDropdownClick_ != nullptr && getWidth() >= 36 && x >= getWidth() - 17;
}

void IconButton::mouseMove(const juce::MouseEvent& e)
{
    const bool inDrop = isInDropdownZone(e.x);
    if (inDrop != hoverDropdown_)
    {
        hoverDropdown_ = inDrop;
        repaint();
    }
    juce::Button::mouseMove(e);
}

void IconButton::mouseExit(const juce::MouseEvent& e)
{
    if (hoverDropdown_)
    {
        hoverDropdown_ = false;
        repaint();
    }
    juce::Button::mouseExit(e);
}

void IconButton::mouseDown(const juce::MouseEvent& e)
{
    if (onDropdownClick_ && isEnabled() && (e.mods.isPopupMenu() || isInDropdownZone(e.x)))
    {
        suppressNextClick_ = true;
        onDropdownClick_(getScreenBounds());
        return;
    }
    suppressNextClick_ = false;
    juce::Button::mouseDown(e);
}

void IconButton::mouseUp(const juce::MouseEvent& e)
{
    if (suppressNextClick_)
    {
        suppressNextClick_ = false;
        return;
    }
    juce::Button::mouseUp(e);
}

void IconButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    const float radius = (getHeight() <= 22) ? Style::kCompactRadius : Style::kControlRadius;
    const bool isOn = getToggleState();
    const bool enabled = isEnabled();

    juce::Colour iconCol = Palette::tone(0xffd0d0dc);
    juce::Colour textCol = Palette::tone(0xffdcdce6);

    if (flat_)
    {
        if (isOn)
        {
            g.setColour(activeColour_.withAlpha(0.22f));
            g.fillRoundedRectangle(bounds, radius);
            g.setColour(activeColour_.withAlpha(0.68f));
            g.drawRoundedRectangle(bounds, radius, 1.0f);
            iconCol = activeColour_.brighter(0.32f);
            textCol = Palette::ink();
        }
        else if (shouldDrawButtonAsDown)
        {
            g.setColour(juce::Colours::black.withAlpha(0.24f));
            g.fillRoundedRectangle(bounds, radius);
            iconCol = Palette::ink();
            textCol = Palette::ink();
        }
        else if (shouldDrawButtonAsHighlighted)
        {
            g.setColour(Palette::ink().withAlpha(0.09f));
            g.fillRoundedRectangle(bounds, radius);
            iconCol = Palette::ink();
            textCol = Palette::ink();
        }
        if (!enabled)
        {
            iconCol = iconCol.withMultipliedAlpha(0.35f);
            textCol = textCol.withMultipliedAlpha(0.35f);
        }
    }
    else
    {
        juce::Colour accent = activeColour_;
        if (icon_ == Icon::Record)
        {
            accent = juce::Colour(0xffef5350);
            iconCol = isOn ? juce::Colour(0xffff5252) : juce::Colour(0xffe53935);
            if (isOn)
                textCol = Palette::ink();
        }
        else if (icon_ == Icon::Play && isOn)
        {
            accent = juce::Colour(0xff66bb6a);
            iconCol = accent;
            textCol = Palette::ink();
        }
        else if (icon_ == Icon::Loop && isOn)
        {
            accent = juce::Colour(0xffffca28);
            iconCol = accent;
            textCol = Palette::ink();
        }
        else if (icon_ == Icon::Follow && isOn)
        {
            accent = Palette::accent;
            iconCol = accent;
            textCol = Palette::ink();
        }
        else if (isOn)
        {
            iconCol = activeColour_.brighter(0.25f);
            textCol = Palette::ink();
        }
        else if (shouldDrawButtonAsDown || shouldDrawButtonAsHighlighted)
        {
            iconCol = Palette::ink();
            textCol = Palette::ink();
        }

        Style::drawBevelControl(g, bounds, radius, Palette::surface, true,
                                isOn, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown, accent);
        if (!enabled)
        {
            iconCol = iconCol.withMultipliedAlpha(0.35f);
            textCol = textCol.withMultipliedAlpha(0.35f);
        }
    }

    auto contentBounds = bounds;
    juce::Rectangle<float> dropdownBounds;
    if (onDropdownClick_ != nullptr && bounds.getWidth() >= 36.0f)
        dropdownBounds = contentBounds.removeFromRight(16.0f);

    const float totalW = contentBounds.getWidth();
    const float totalH = contentBounds.getHeight();
    juce::Rectangle<float> iconArea;
    juce::Rectangle<float> labelArea;

    // Prefer clean horizontal icon + label layout on toolbar-height buttons
    const bool useHorizontal = !label_.isEmpty() && (totalW >= 52.0f && totalW > totalH * 1.35f);

    if (label_.isEmpty())
    {
        iconArea = contentBounds.reduced(2.0f);
    }
    else if (useHorizontal)
    {
        const float iconW = std::min(20.0f, totalH - 6.0f);
        auto inner = contentBounds.reduced(5.0f, 2.0f);
        iconArea = inner.removeFromLeft(iconW);
        inner.removeFromLeft(3.0f);
        labelArea = inner;
    }
    else
    {
        const float iconH = std::round(totalH * 0.52f);
        iconArea = contentBounds.removeFromTop(iconH);
        labelArea = contentBounds;
    }

    if (shouldDrawButtonAsDown)
    {
        iconArea.translate(0.0f, 1.0f);
        labelArea.translate(0.0f, 1.0f);
    }

    drawIcon(g, iconArea, iconCol);

    if (!label_.isEmpty())
    {
        g.setColour(textCol);
        float fontSz = (useHorizontal || totalH >= 38.0f) ? Typography::bodySize() : Typography::smallSize();
        auto font = juce::Font(Typography::boldRaw(fontSz));

        const float textW = static_cast<float>(font.getStringWidth(label_));
        const float maxTextW = labelArea.getWidth() - 2.0f;
        if (textW > maxTextW && maxTextW > 10.0f)
        {
            fontSz = std::max(8.5f, fontSz * (maxTextW / textW));
            font = juce::Font(Typography::boldRaw(fontSz));
        }
        g.setFont(font);

        g.drawText(label_, labelArea,
                   useHorizontal ? juce::Justification::centredLeft : juce::Justification::centred,
                   false);
    }

    if (!dropdownBounds.isEmpty())
    {
        if (hoverDropdown_ && shouldDrawButtonAsHighlighted)
        {
            g.setColour(Palette::ink().withAlpha(0.08f));
            g.fillRoundedRectangle(dropdownBounds.reduced(1.0f, 2.0f), 3.0f);
        }

        g.setColour(Palette::ink().withAlpha(0.16f));
        g.drawVerticalLine(juce::roundToInt(dropdownBounds.getX()),
                           dropdownBounds.getY() + 4.0f,
                           dropdownBounds.getBottom() - 4.0f);

        const float cx = dropdownBounds.getCentreX() + 0.5f;
        const float cy = dropdownBounds.getCentreY() + 0.5f;
        juce::Path chevron;
        chevron.startNewSubPath(cx - 3.2f, cy - 1.5f);
        chevron.lineTo(cx, cy + 2.0f);
        chevron.lineTo(cx + 3.2f, cy - 1.5f);
        g.setColour((hoverDropdown_ ? Palette::ink() : textCol).withMultipliedAlpha(enabled ? 0.9f : 0.35f));
        g.strokePath(chevron, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void IconButton::drawIcon(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    g.setColour(colour);
    const float cx = std::round(area.getCentreX());
    const float cy = std::round(area.getCentreY()) + 1.0f;

    switch (icon_)
    {
    case Icon::Play:
    {
        juce::Path p;
        p.addTriangle(cx - 5.0f, cy - 6.5f, cx + 6.5f, cy, cx - 5.0f, cy + 6.5f);
        g.fillPath(p);
        break;
    }
    case Icon::Stop:
    {
        g.fillRoundedRectangle(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f, 1.5f);
        break;
    }
    case Icon::Record:
    {
        g.fillEllipse(cx - 5.5f, cy - 5.5f, 11.0f, 11.0f);
        break;
    }
    case Icon::Rewind:
    {
        juce::Path p;
        p.addTriangle(cx, cy - 5.5f, cx - 6.0f, cy, cx, cy + 5.5f);
        p.addTriangle(cx + 6.0f, cy - 5.5f, cx, cy, cx + 6.0f, cy + 5.5f);
        g.fillPath(p);
        g.fillRect(cx - 7.5f, cy - 5.5f, 2.0f, 11.0f);
        break;
    }
    case Icon::Loop:
    {
        juce::Path p;
        p.startNewSubPath(cx - 6.5f, cy + 1.5f);
        p.lineTo(cx - 6.5f, cy - 2.5f);
        p.cubicTo(cx - 6.5f, cy - 5.5f, cx + 6.5f, cy - 5.5f, cx + 6.5f, cy - 2.5f);
        p.lineTo(cx + 6.5f, cy - 0.5f);

        p.startNewSubPath(cx + 6.5f, cy - 1.5f);
        p.lineTo(cx + 6.5f, cy + 2.5f);
        p.cubicTo(cx + 6.5f, cy + 5.5f, cx - 6.5f, cy + 5.5f, cx - 6.5f, cy + 2.5f);
        p.lineTo(cx - 6.5f, cy + 0.5f);
        g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path a1;
        a1.addTriangle(cx + 6.5f, cy + 1.5f, cx + 3.5f, cy - 2.0f, cx + 9.5f, cy - 2.0f);
        g.fillPath(a1);

        juce::Path a2;
        a2.addTriangle(cx - 6.5f, cy - 1.5f, cx - 3.5f, cy + 2.0f, cx - 9.5f, cy + 2.0f);
        g.fillPath(a2);
        break;
    }
    case Icon::Metronome:
    {
        juce::Path p;
        p.startNewSubPath(cx - 6.0f, cy + 6.5f);
        p.lineTo(cx + 6.0f, cy + 6.5f);
        p.lineTo(cx + 2.5f, cy - 6.5f);
        p.lineTo(cx - 2.5f, cy - 6.5f);
        p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(1.4f));

        g.drawLine(cx, cy + 5.0f, cx + 3.5f, cy - 4.5f, 1.6f);
        g.fillEllipse(cx + 2.0f, cy - 3.5f, 3.2f, 3.2f);
        break;
    }
    case Icon::Swing:
    {
        juce::Path p;
        p.startNewSubPath(cx - 7.0f, cy);
        p.cubicTo(cx - 3.5f, cy - 6.5f, cx, cy - 6.5f, cx, cy);
        p.cubicTo(cx, cy + 6.5f, cx + 3.5f, cy + 6.5f, cx + 7.0f, cy);
        g.strokePath(p, juce::PathStrokeType(1.8f));
        break;
    }
    case Icon::Browser:
    {
        g.drawRoundedRectangle(cx - 7.0f, cy - 6.0f, 14.0f, 12.0f, 2.0f, 1.4f);
        g.fillRect(cx - 7.0f, cy - 6.0f, 4.5f, 12.0f);
        break;
    }
    case Icon::PatternMode:
    {
        const float s = 4.0f;
        g.fillRoundedRectangle(cx - s - 1.5f, cy - s - 1.5f, s, s, 1.0f);
        g.fillRoundedRectangle(cx + 1.5f, cy - s - 1.5f, s, s, 1.0f);
        g.fillRoundedRectangle(cx - s - 1.5f, cy + 1.5f, s, s, 1.0f);
        g.fillRoundedRectangle(cx + 1.5f, cy + 1.5f, s, s, 1.0f);
        break;
    }
    case Icon::ArrangerMode:
    {
        g.fillRoundedRectangle(cx - 7.0f, cy - 5.5f, 6.0f, 2.8f, 1.0f);
        g.fillRoundedRectangle(cx + 0.5f, cy - 5.5f, 6.5f, 2.8f, 1.0f);
        g.fillRoundedRectangle(cx - 4.5f, cy - 1.4f, 10.5f, 2.8f, 1.0f);
        g.fillRoundedRectangle(cx - 7.0f, cy + 2.7f, 9.0f, 2.8f, 1.0f);
        break;
    }
    case Icon::Undo:
    {
        juce::Path p;
        p.addCentredArc(cx, cy + 0.5f, 5.0f, 5.0f, 0.0f, 0.8f, 5.2f, true);
        g.strokePath(p, juce::PathStrokeType(1.6f));
        juce::Path ah;
        ah.addTriangle(cx - 6.5f, cy - 1.5f, cx - 2.5f, cy - 5.5f, cx - 2.5f, cy + 2.0f);
        g.fillPath(ah);
        break;
    }
    case Icon::Redo:
    {
        juce::Path p;
        p.addCentredArc(cx, cy + 0.5f, 5.0f, 5.0f, 0.0f, -5.2f, -0.8f, true);
        g.strokePath(p, juce::PathStrokeType(1.6f));
        juce::Path ah;
        ah.addTriangle(cx + 6.5f, cy - 1.5f, cx + 2.5f, cy - 5.5f, cx + 2.5f, cy + 2.0f);
        g.fillPath(ah);
        break;
    }
    case Icon::New:
    {
        juce::Path p;
        p.startNewSubPath(cx - 5.0f, cy - 6.0f);
        p.lineTo(cx + 1.5f, cy - 6.0f);
        p.lineTo(cx + 5.0f, cy - 2.5f);
        p.lineTo(cx + 5.0f, cy + 6.0f);
        p.lineTo(cx - 5.0f, cy + 6.0f);
        p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(1.4f));

        juce::Path fold;
        fold.startNewSubPath(cx + 1.5f, cy - 6.0f);
        fold.lineTo(cx + 1.5f, cy - 2.5f);
        fold.lineTo(cx + 5.0f, cy - 2.5f);
        g.strokePath(fold, juce::PathStrokeType(1.2f));
        break;
    }
    case Icon::Save:
    {
        juce::Path p;
        p.startNewSubPath(cx - 6.0f, cy - 6.0f);
        p.lineTo(cx + 3.0f, cy - 6.0f);
        p.lineTo(cx + 6.0f, cy - 3.0f);
        p.lineTo(cx + 6.0f, cy + 6.0f);
        p.lineTo(cx - 6.0f, cy + 6.0f);
        p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(1.4f));
        g.fillRect(cx - 3.5f, cy - 5.0f, 5.0f, 3.0f);
        g.fillRect(cx - 3.5f, cy + 1.0f, 7.0f, 4.0f);
        break;
    }
    case Icon::SaveAs:
    {
        // Floppy disk shifted slightly top-left with a crisp '+' badge bottom-right
        const float ox = cx - 1.5f;
        const float oy = cy - 1.0f;
        juce::Path p;
        p.startNewSubPath(ox - 5.0f, oy - 5.0f);
        p.lineTo(ox + 2.5f, oy - 5.0f);
        p.lineTo(ox + 5.0f, oy - 2.5f);
        p.lineTo(ox + 5.0f, oy + 1.2f);
        p.startNewSubPath(ox + 1.0f, oy + 5.0f);
        p.lineTo(ox - 5.0f, oy + 5.0f);
        p.lineTo(ox - 5.0f, oy - 5.0f);
        g.strokePath(p, juce::PathStrokeType(1.35f));
        g.fillRect(ox - 3.0f, oy - 4.2f, 4.5f, 2.5f);
        g.fillRect(ox - 3.0f, oy + 0.8f, 3.8f, 3.2f);
        // '+' badge at bottom-right
        const float bx = cx + 4.2f;
        const float by = cy + 3.8f;
        g.drawLine(bx - 2.6f, by, bx + 2.6f, by, 1.5f);
        g.drawLine(bx, by - 2.6f, bx, by + 2.6f, 1.5f);
        break;
    }
    case Icon::Open:
    {
        juce::Path p;
        p.startNewSubPath(cx - 6.5f, cy - 4.5f);
        p.lineTo(cx - 2.5f, cy - 4.5f);
        p.lineTo(cx - 1.0f, cy - 2.5f);
        p.lineTo(cx + 6.5f, cy - 2.5f);
        p.lineTo(cx + 6.5f, cy + 5.5f);
        p.lineTo(cx - 6.5f, cy + 5.5f);
        p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(1.4f));
        break;
    }
    case Icon::Export:
    {
        g.drawHorizontalLine(static_cast<int>(cy + 5.5f), cx - 6.0f, cx + 6.0f);
        g.drawLine(cx, cy - 6.0f, cx, cy + 2.0f, 1.8f);
        juce::Path ah;
        ah.addTriangle(cx, cy + 3.5f, cx - 4.0f, cy - 0.5f, cx + 4.0f, cy - 0.5f);
        g.fillPath(ah);
        break;
    }
    case Icon::Settings:
    {
        g.drawLine(cx - 4.5f, cy - 5.5f, cx - 4.5f, cy + 5.5f, 1.4f);
        g.drawLine(cx, cy - 5.5f, cx, cy + 5.5f, 1.4f);
        g.drawLine(cx + 4.5f, cy - 5.5f, cx + 4.5f, cy + 5.5f, 1.4f);
        g.fillEllipse(cx - 6.0f, cy - 2.5f, 3.0f, 3.0f);
        g.fillEllipse(cx - 1.5f, cy + 1.0f, 3.0f, 3.0f);
        g.fillEllipse(cx + 3.0f, cy - 1.5f, 3.0f, 3.0f);
        break;
    }
    case Icon::Plus:
    {
        g.drawLine(cx, cy - 5.0f, cx, cy + 5.0f, 2.0f);
        g.drawLine(cx - 5.0f, cy, cx + 5.0f, cy, 2.0f);
        break;
    }
    case Icon::Duplicate:
    {
        g.drawRoundedRectangle(cx - 5.5f, cy - 3.5f, 8.0f, 8.0f, 1.5f, 1.3f);
        g.drawRoundedRectangle(cx - 2.5f, cy - 6.5f, 8.0f, 8.0f, 1.5f, 1.3f);
        break;
    }
    case Icon::Delete:
    {
        g.drawLine(cx - 5.5f, cy - 4.5f, cx + 5.5f, cy - 4.5f, 1.4f);
        g.drawRoundedRectangle(cx - 4.5f, cy - 3.5f, 9.0f, 9.0f, 1.0f, 1.3f);
        g.drawLine(cx - 1.5f, cy - 1.5f, cx - 1.5f, cy + 3.5f, 1.2f);
        g.drawLine(cx + 1.5f, cy - 1.5f, cx + 1.5f, cy + 3.5f, 1.2f);
        break;
    }
    case Icon::Edit:
    {
        juce::Path p;
        p.startNewSubPath(cx + 4.5f, cy - 5.5f);
        p.lineTo(cx + 6.0f, cy - 4.0f);
        p.lineTo(cx - 2.5f, cy + 4.5f);
        p.lineTo(cx - 5.5f, cy + 5.5f);
        p.lineTo(cx - 4.5f, cy + 2.5f);
        p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(1.4f));
        break;
    }
    case Icon::ZoomIn:
    {
        g.drawEllipse(cx - 5.0f, cy - 6.0f, 9.0f, 9.0f, 1.4f);
        g.drawLine(cx + 2.0f, cy + 1.0f, cx + 5.5f, cy + 4.5f, 2.0f);
        g.drawLine(cx - 2.5f, cy - 1.5f, cx + 1.5f, cy - 1.5f, 1.4f);
        g.drawLine(cx - 0.5f, cy - 3.5f, cx - 0.5f, cy + 0.5f, 1.4f);
        break;
    }
    case Icon::ZoomOut:
    {
        g.drawEllipse(cx - 5.0f, cy - 6.0f, 9.0f, 9.0f, 1.4f);
        g.drawLine(cx + 2.0f, cy + 1.0f, cx + 5.5f, cy + 4.5f, 2.0f);
        g.drawLine(cx - 2.5f, cy - 1.5f, cx + 1.5f, cy - 1.5f, 1.4f);
        break;
    }
    case Icon::ZoomReset:
    {
        g.drawEllipse(cx - 5.0f, cy - 6.0f, 9.0f, 9.0f, 1.4f);
        g.drawLine(cx + 2.0f, cy + 1.0f, cx + 5.5f, cy + 4.5f, 2.0f);
        break;
    }
    case Icon::Follow:
    {
        // Vertical playhead line
        g.setColour(colour);
        g.drawVerticalLine(juce::roundToInt(cx + 3.0f), cy - 6.0f, cy + 6.0f);

        // Playhead top triangle marker
        juce::Path phMarker;
        phMarker.addTriangle(cx + 0.5f, cy - 6.0f, cx + 5.5f, cy - 6.0f, cx + 3.0f, cy - 2.5f);
        g.fillPath(phMarker);

        // Right-pointing tracking arrow
        juce::Path arrow;
        arrow.startNewSubPath(cx - 7.0f, cy + 0.5f);
        arrow.lineTo(cx - 0.5f, cy + 0.5f);
        arrow.lineTo(cx - 3.5f, cy - 2.5f);
        arrow.startNewSubPath(cx - 0.5f, cy + 0.5f);
        arrow.lineTo(cx - 3.5f, cy + 3.5f);
        g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        break;
    }
    case Icon::Keyboard:
    {
        // Mini piano keyboard (outer frame + white key dividers + black keys)
        const juce::Rectangle<float> kb(cx - 7.5f, cy - 5.0f, 15.0f, 10.0f);
        g.setColour(colour);
        g.drawRoundedRectangle(kb, 1.5f, 1.3f);
        const float kw = kb.getWidth() / 4.0f;
        for (int i = 1; i < 4; ++i)
        {
            const float x = kb.getX() + kw * static_cast<float>(i);
            g.drawLine(x, kb.getY() + 1.0f, x, kb.getBottom() - 1.0f, 1.0f);
        }
        // Three black keys on top half
        const float bkW = 2.4f;
        const float bkH = 5.4f;
        for (int i : {1, 2, 3})
        {
            const float x = kb.getX() + kw * static_cast<float>(i) - bkW * 0.5f;
            g.fillRect(x, kb.getY() + 0.8f, bkW, bkH);
        }
        break;
    }
    case Icon::SelectTool:
    {
        // Classic cursor arrow pointer
        juce::Path p;
        p.startNewSubPath(cx - 4.5f, cy - 6.5f);
        p.lineTo(cx - 4.5f, cy + 4.5f);
        p.lineTo(cx - 1.5f, cy + 1.8f);
        p.lineTo(cx + 1.2f, cy + 6.5f);
        p.lineTo(cx + 3.0f, cy + 5.5f);
        p.lineTo(cx + 0.3f, cy + 0.9f);
        p.lineTo(cx + 4.5f, cy + 0.9f);
        p.closeSubPath();
        g.fillPath(p);
        break;
    }
    case Icon::PaintTool:
    {
        // Angled pencil / brush drawing on a baseline
        juce::Path p;
        p.startNewSubPath(cx + 3.2f, cy - 6.0f);
        p.lineTo(cx + 5.8f, cy - 3.4f);
        p.lineTo(cx - 1.5f, cy + 3.9f);
        p.lineTo(cx - 5.2f, cy + 4.8f);
        p.lineTo(cx - 4.3f, cy + 1.1f);
        p.closeSubPath();
        g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        g.drawLine(cx + 1.4f, cy - 4.2f, cx + 4.0f, cy - 1.6f, 1.2f);
        g.drawLine(cx - 5.5f, cy + 6.2f, cx + 5.5f, cy + 6.2f, 1.3f);
        break;
    }
    case Icon::EraseTool:
    {
        // Angled two-tone eraser block + baseline
        juce::Path outer;
        outer.startNewSubPath(cx - 5.5f, cy + 1.5f);
        outer.lineTo(cx + 0.5f, cy - 4.5f);
        outer.lineTo(cx + 5.5f, cy + 0.5f);
        outer.lineTo(cx + 0.5f, cy + 5.0f);
        outer.lineTo(cx - 3.5f, cy + 5.0f);
        outer.closeSubPath();
        g.strokePath(outer, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

        juce::Path topHalf;
        topHalf.startNewSubPath(cx - 2.5f, cy - 1.5f);
        topHalf.lineTo(cx + 0.5f, cy - 4.5f);
        topHalf.lineTo(cx + 5.5f, cy + 0.5f);
        topHalf.lineTo(cx + 2.5f, cy + 3.2f);
        topHalf.closeSubPath();
        g.fillPath(topHalf);
        g.drawLine(cx - 5.5f, cy + 5.5f, cx + 5.5f, cy + 5.5f, 1.3f);
        break;
    }
    case Icon::SplitTool:
    {
        // Two clip halves separated by a vertical cut line with top/bottom slice ticks
        g.drawRoundedRectangle(cx - 6.5f, cy - 3.2f, 4.8f, 6.4f, 1.0f, 1.3f);
        g.drawRoundedRectangle(cx + 1.7f, cy - 3.2f, 4.8f, 6.4f, 1.0f, 1.3f);
        g.drawLine(cx, cy - 6.2f, cx, cy + 6.2f, 1.5f);
        juce::Path topTick;
        topTick.addTriangle(cx - 2.2f, cy - 6.2f, cx + 2.2f, cy - 6.2f, cx, cy - 3.6f);
        g.fillPath(topTick);
        break;
    }
    case Icon::JoinClips:
    {
        // Two clip blocks merging together with a bridge connector
        g.fillRoundedRectangle(cx - 6.5f, cy - 3.5f, 5.2f, 7.0f, 1.2f);
        g.fillRoundedRectangle(cx + 1.3f, cy - 3.5f, 5.2f, 7.0f, 1.2f);
        g.drawLine(cx - 2.5f, cy, cx + 2.5f, cy, 2.0f);
        g.drawLine(cx, cy - 5.5f, cx, cy + 5.5f, 1.3f);
        break;
    }
    case Icon::Marker:
    {
        // Timeline marker flagpole with pennant flag
        g.drawLine(cx - 3.8f, cy - 6.0f, cx - 3.8f, cy + 6.2f, 1.6f);
        juce::Path flag;
        flag.startNewSubPath(cx - 3.2f, cy - 5.8f);
        flag.lineTo(cx + 5.5f, cy - 2.5f);
        flag.lineTo(cx - 3.2f, cy + 1.0f);
        flag.closeSubPath();
        g.fillPath(flag);
        break;
    }
    case Icon::Crossfade:
    {
        // Crossing X-fade curves inside top/bottom rails
        juce::Path fadeOut;
        fadeOut.startNewSubPath(cx - 6.2f, cy - 4.5f);
        fadeOut.cubicTo(cx - 1.5f, cy - 4.5f, cx + 1.5f, cy + 4.5f, cx + 6.2f, cy + 4.5f);
        g.strokePath(fadeOut, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        juce::Path fadeIn;
        fadeIn.startNewSubPath(cx - 6.2f, cy + 4.5f);
        fadeIn.cubicTo(cx - 1.5f, cy + 4.5f, cx + 1.5f, cy - 4.5f, cx + 6.2f, cy - 4.5f);
        g.strokePath(fadeIn, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        break;
    }
    case Icon::EnvelopeLock:
    {
        // Envelope breakpoint line on left + compact padlock on right
        g.drawLine(cx - 6.5f, cy + 3.5f, cx - 2.8f, cy - 3.5f, 1.5f);
        g.drawLine(cx - 2.8f, cy - 3.5f, cx + 0.5f, cy + 0.5f, 1.5f);
        g.fillEllipse(cx - 7.5f, cy + 2.3f, 2.4f, 2.4f);
        g.fillEllipse(cx - 4.0f, cy - 4.7f, 2.4f, 2.4f);

        // Padlock body & shackle
        g.fillRoundedRectangle(cx + 0.8f, cy - 0.2f, 5.8f, 5.2f, 1.0f);
        juce::Path shackle;
        shackle.addCentredArc(cx + 3.7f, cy - 0.5f, 1.8f, 2.2f, 0.0f,
                              -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.strokePath(shackle,
                     juce::PathStrokeType(1.3f),
                     juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, cx + 3.7f, cy - 0.5f));
        break;
    }
    case Icon::RippleEdit:
    {
        // Left-pointing shift arrow + trailing clip blocks
        juce::Path arr;
        arr.startNewSubPath(cx - 1.0f, cy);
        arr.lineTo(cx - 6.2f, cy);
        arr.lineTo(cx - 3.4f, cy - 2.8f);
        arr.startNewSubPath(cx - 6.2f, cy);
        arr.lineTo(cx - 3.4f, cy + 2.8f);
        g.strokePath(arr, juce::PathStrokeType(1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));

        g.fillRoundedRectangle(cx + 0.2f, cy - 4.2f, 2.8f, 8.4f, 0.8f);
        g.fillRoundedRectangle(cx + 4.0f, cy - 4.2f, 2.8f, 8.4f, 0.8f);
        break;
    }
    }
}

} // namespace trami

