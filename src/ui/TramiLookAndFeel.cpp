#include "ui/TramiLookAndFeel.h"

namespace trami
{

namespace Style
{
void drawBevelControl(juce::Graphics& g,
                      juce::Rectangle<float> bounds,
                      float radius,
                      juce::Colour baseColour,
                      bool isDefaultSurface,
                      bool isToggled,
                      bool isHighlighted,
                      bool isDown,
                      juce::Colour accentColour)
{
    juce::Colour topCol;
    juce::Colour botCol;
    juce::Colour border;

    if (isDefaultSurface)
    {
        if (isDown)
        {
            topCol = Palette::tone(0xff232328);
            botCol = Palette::tone(0xff2e2e34);
            border = Palette::tone(0xff141418);
        }
        else if (isToggled)
        {
            topCol = accentColour.interpolatedWith(Palette::tone(0xff2c2c34), 0.62f);
            botCol = accentColour.interpolatedWith(Palette::tone(0xff1d1d24), 0.72f);
            border = accentColour.withAlpha(0.85f);
        }
        else if (isHighlighted)
        {
            topCol = Palette::tone(0xff4c4c54);
            botCol = Palette::tone(0xff34343b);
            border = Palette::tone(0xff6a6a76);
        }
        else
        {
            topCol = Palette::tone(0xff424249);
            botCol = Palette::tone(0xff2b2b31);
            border = Palette::tone(0xff141418);
        }
    }
    else
    {
        juce::Colour base = baseColour;
        if (isDown)
            base = base.darker(0.18f);
        else if (isHighlighted)
            base = base.brighter(0.14f);
        topCol = base.brighter(0.14f);
        botCol = base.darker(0.16f);
        border = isToggled ? accentColour.withAlpha(0.85f)
                           : (isHighlighted ? Palette::tone(0xff6a6a76) : Palette::tone(0xff141418));
    }

    // Subtle drop shadow underneath control
    g.setColour(juce::Colours::black.withAlpha(0.26f));
    g.fillRoundedRectangle(bounds.translated(0.0f, 1.0f), radius);

    // Brushed vertical gradient fill
    juce::ColourGradient grad(topCol, bounds.getX(), bounds.getY(),
                              botCol, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(bounds, radius);

    // Delicate inner top specular highlight
    if (!isDown)
    {
        g.setColour(Palette::ink().withAlpha(isHighlighted ? 0.20f : 0.13f));
        g.drawHorizontalLine(juce::roundToInt(bounds.getY() + 1.0f),
                             bounds.getX() + radius * 0.7f, bounds.getRight() - radius * 0.7f);
    }

    // Crisp outer border (or accent ring when toggled)
    g.setColour(border);
    g.drawRoundedRectangle(bounds, radius, isToggled ? 1.3f : 1.0f);
}
} // namespace Style

TramiLookAndFeel::TramiLookAndFeel()
{
    refreshColours();
}

void TramiLookAndFeel::refreshColours()
{
    setColour(juce::ResizableWindow::backgroundColourId, Palette::background);
    setColour(juce::DocumentWindow::textColourId, Palette::text);
    setColour(juce::Label::textColourId, Palette::text);
    setColour(juce::TextButton::buttonColourId, Palette::surface);
    setColour(juce::TextButton::textColourOffId, Palette::text);
    setColour(juce::Slider::thumbColourId, Palette::accent);

    setColour(juce::ComboBox::backgroundColourId, Palette::surface);
    setColour(juce::ComboBox::textColourId, Palette::text);
    setColour(juce::ComboBox::outlineColourId, Palette::gridLine);
    setColour(juce::PopupMenu::backgroundColourId, Palette::surface);
    setColour(juce::PopupMenu::textColourId, Palette::text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, Palette::surface.brighter(0.15f));
    setColour(juce::PopupMenu::highlightedTextColourId, Palette::accent);

    setColour(juce::TooltipWindow::backgroundColourId, Palette::tone(0xf415181e));
    setColour(juce::TooltipWindow::outlineColourId, Palette::tone(0xff3e4550));
    setColour(juce::TooltipWindow::textColourId, Palette::tone(0xfff1f5f9));
}

juce::Font TramiLookAndFeel::getTextButtonFont(juce::TextButton&, int)
{
    return juce::Font(Typography::body(true));
}

juce::Font TramiLookAndFeel::getLabelFont(juce::Label& label)
{
    return label.getFont();
}

juce::Font TramiLookAndFeel::getComboBoxFont(juce::ComboBox&)
{
    return juce::Font(Typography::body(true));
}

juce::Font TramiLookAndFeel::getPopupMenuFont()
{
    return juce::Font(Typography::body(false));
}

void TramiLookAndFeel::getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator,
                                                int standardMenuItemHeight, int& idealWidth, int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 60;
        idealHeight = 9;
    }
    else
    {
        auto font = getPopupMenuFont();
        const int itemH = standardMenuItemHeight > 0 ? standardMenuItemHeight : 28;
        if (font.getHeight() > static_cast<float>(itemH) / 1.3f)
            font.setHeight(static_cast<float>(itemH) / 1.3f);

        idealHeight = itemH;
        idealWidth = juce::GlyphArrangement::getStringWidthInt(font, text) + idealHeight * 2 + 16;
    }
}

void TramiLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    g.setColour(Palette::surface.darker(0.12f));
    g.fillRoundedRectangle(r, 4.0f);

    g.setColour(Palette::gridLine.brighter(0.18f));
    g.drawRoundedRectangle(r, 4.0f, 1.0f);
}

void TramiLookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                                        bool isSeparator, bool isActive, bool isHighlighted,
                                        bool isTicked, bool hasSubMenu, const juce::String& text,
                                        const juce::String& shortcutKeyText,
                                        const juce::Drawable* icon, const juce::Colour* textColourToUse)
{
    if (isSeparator)
    {
        auto r = area.reduced(8, 0);
        r.removeFromTop(juce::roundToInt((static_cast<float>(r.getHeight()) * 0.5f) - 0.5f));
        g.setColour(findColour(juce::PopupMenu::textColourId).withAlpha(0.2f));
        g.fillRect(r.removeFromTop(1));
        return;
    }

    const auto textColour = (textColourToUse == nullptr ? findColour(juce::PopupMenu::textColourId)
                                                        : *textColourToUse);
    auto r = area.reduced(2, 1);

    if (isHighlighted && isActive)
    {
        g.setColour(findColour(juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRoundedRectangle(r.toFloat(), 3.0f);
        g.setColour(findColour(juce::PopupMenu::highlightedTextColourId));
    }
    else
    {
        g.setColour(textColour.withMultipliedAlpha(isActive ? 1.0f : 0.45f));
    }

    r.reduce(6, 0);

    auto font = getPopupMenuFont();
    const float maxFontHeight = static_cast<float>(r.getHeight()) / 1.3f;
    if (font.getHeight() > maxFontHeight)
        font.setHeight(maxFontHeight);

    g.setFont(font);

    auto iconArea = r.removeFromLeft(juce::roundToInt(maxFontHeight)).toFloat();

    if (icon != nullptr)
    {
        icon->drawWithin(g, iconArea, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize, 1.0f);
        r.removeFromLeft(juce::roundToInt(maxFontHeight * 0.5f));
    }
    else if (isTicked)
    {
        auto tick = getTickShape(1.0f);
        g.fillPath(tick, tick.getTransformToScaleToFit(iconArea.reduced(iconArea.getWidth() / 5.0f, 0.0f), true));
    }

    if (hasSubMenu)
    {
        const float arrowH = 0.6f * font.getAscent();
        const float x = static_cast<float>(r.removeFromRight(juce::roundToInt(arrowH)).getX());
        const float halfH = static_cast<float>(r.getCentreY());

        juce::Path path;
        path.startNewSubPath(x, halfH - arrowH * 0.5f);
        path.lineTo(x + arrowH * 0.6f, halfH);
        path.lineTo(x, halfH + arrowH * 0.5f);

        g.strokePath(path, juce::PathStrokeType(1.5f));
    }

    r.removeFromRight(3);
    g.drawFittedText(text, r, juce::Justification::centredLeft, 1);

    if (shortcutKeyText.isNotEmpty())
    {
        auto f2 = font;
        f2.setHeight(f2.getHeight() * 0.8f);
        f2.setHorizontalScale(0.95f);
        g.setFont(f2);
        g.setColour(textColour.withMultipliedAlpha(0.6f));
        g.drawText(shortcutKeyText, r, juce::Justification::centredRight, true);
    }
}

void TramiLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button,
                                           const juce::Colour& backgroundColour,
                                           bool shouldDrawButtonAsHighlighted,
                                           bool shouldDrawButtonAsDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const float radius = (button.getHeight() <= 22) ? Style::kCompactRadius : Style::kControlRadius;
    const bool isToggled = button.getToggleState();

    auto nearColour = [](juce::Colour a, juce::Colour b) {
        return std::abs(a.getRed() - b.getRed()) <= 2 && std::abs(a.getGreen() - b.getGreen()) <= 2 &&
               std::abs(a.getBlue() - b.getBlue()) <= 2;
    };
    const bool isDefaultSurface = (nearColour(backgroundColour, Palette::surface) ||
                                   nearColour(backgroundColour, Palette::surface.brighter(0.04f)));

    Style::drawBevelControl(g, bounds, radius, backgroundColour, isDefaultSurface,
                            isToggled, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
}

void TramiLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& button,
                                      bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const int h = button.getHeight();
    const int w = button.getWidth();
    float fontSz = (h <= 22 || w <= 28) ? Typography::smallSize() : Typography::bodySize();
    fontSz = std::min(fontSz, std::max(9.0f, static_cast<float>(h) - 4.0f));
    auto font = juce::Font(Typography::boldRaw(fontSz));

    const float textW = static_cast<float>(font.getStringWidth(button.getButtonText()));
    const float maxW = static_cast<float>(w) - 6.0f;
    if (textW > maxW && maxW > 10.0f)
    {
        fontSz = std::max(9.0f, fontSz * (maxW / textW));
        font = juce::Font(Typography::boldRaw(fontSz));
    }
    g.setFont(font);

    auto textCol = button.findColour(button.getToggleState() ? juce::TextButton::textColourOnId
                                                            : juce::TextButton::textColourOffId);
    if (shouldDrawButtonAsHighlighted)
        textCol = textCol.brighter(0.2f);

    g.setColour(textCol.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
    auto r = button.getLocalBounds().toFloat();
    if (shouldDrawButtonAsDown)
        r.translate(0.0f, 1.0f);
    g.drawText(button.getButtonText(), r.toNearestInt(), juce::Justification::centred, true);
}

void TramiLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                                    int /*buttonX*/, int /*buttonY*/, int /*buttonW*/, int /*buttonH*/,
                                    juce::ComboBox& box)
{
    const auto bounds = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    const float radius = (height <= 22) ? Style::kCompactRadius : Style::kControlRadius;
    const bool isHover = box.isMouseOver();

    Style::drawBevelControl(g, bounds, radius, Palette::surface, true,
                            false, isHover, isButtonDown);

    // Compact crisp chevron arrow on the right
    const float arrowCx = static_cast<float>(width) - 11.0f;
    const float arrowCy = static_cast<float>(height) * 0.5f;
    juce::Path p;
    p.startNewSubPath(arrowCx - 4.0f, arrowCy - 2.0f);
    p.lineTo(arrowCx, arrowCy + 2.5f);
    p.lineTo(arrowCx + 4.0f, arrowCy - 2.0f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId).withAlpha(box.isEnabled() ? 0.85f : 0.35f));
    g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void TramiLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBorderSize(juce::BorderSize<int>(1, 2, 1, 2));
    label.setBounds(5, 1, std::max(10, box.getWidth() - 20), box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
    label.setMinimumHorizontalScale(1.0f);
}

void TramiLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                                        bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const float h = static_cast<float>(button.getHeight());
    const float boxSz = std::min(15.0f, h - 4.0f);
    const float boxX = 2.0f;
    const float boxY = (h - boxSz) * 0.5f;
    const auto tickBox = juce::Rectangle<float>(boxX, boxY, boxSz, boxSz);

    const bool isOn = button.getToggleState();

    // Recessed rounded checkbox
    g.setColour(isOn ? Palette::accent.withAlpha(0.24f) : Palette::tone(0xff1c1c22));
    g.fillRoundedRectangle(tickBox, 3.5f);
    g.setColour(isOn ? Palette::accent.withAlpha(0.9f)
                     : (shouldDrawButtonAsHighlighted ? Palette::tone(0xff787886) : Palette::tone(0xff4c4c58)));
    g.drawRoundedRectangle(tickBox, 3.5f, 1.2f);

    if (isOn)
    {
        juce::Path tick;
        tick.startNewSubPath(boxX + boxSz * 0.22f, boxY + boxSz * 0.52f);
        tick.lineTo(boxX + boxSz * 0.44f, boxY + boxSz * 0.74f);
        tick.lineTo(boxX + boxSz * 0.80f, boxY + boxSz * 0.28f);
        g.setColour(Palette::onColour(Palette::accent));
        g.strokePath(tick, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setColour(button.findColour(juce::ToggleButton::textColourId)
                    .withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.5f));
    g.setFont(juce::Font(Typography::body(true)));
    const int textX = juce::roundToInt(boxX + boxSz + 6.0f);
    g.drawText(button.getButtonText(),
               textX, shouldDrawButtonAsDown ? 1 : 0,
               std::max(0, button.getWidth() - textX), button.getHeight(),
               juce::Justification::centredLeft, true);
}

void TramiLookAndFeel::drawScrollbar(juce::Graphics& g, juce::ScrollBar& /*scrollbar*/,
                                     int x, int y, int width, int height,
                                     bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                                     bool isMouseOver, bool isMouseDown)
{
    g.fillAll(Palette::surface.darker(0.22f));

    if (thumbSize > 0)
    {
        juce::Rectangle<int> thumbBounds;
        if (isScrollbarVertical)
            thumbBounds = {x + 2, thumbStartPosition + 1, width - 4, thumbSize - 2};
        else
            thumbBounds = {thumbStartPosition + 1, y + 2, thumbSize - 2, height - 4};

        juce::Colour thumbCol = isMouseDown ? Palette::textDim.brighter(0.4f)
                              : isMouseOver ? Palette::textDim.brighter(0.2f)
                                            : Palette::textDim.withAlpha(0.5f);

        g.setColour(thumbCol);
        g.fillRoundedRectangle(thumbBounds.toFloat(), 3.0f);
    }
}

void TramiLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                        float sliderPosProportional, float rotaryStartAngle, float rotaryEndAngle,
                                        juce::Slider& slider)
{
    const float size = static_cast<float>(std::min(width, height));
    if (size < 6.0f)
        return;

    const float cx = static_cast<float>(x) + static_cast<float>(width) * 0.5f;
    const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
    const float outerR = size * 0.5f - 1.5f;
    const float trackThickness = std::clamp(size * 0.14f, 2.2f, 4.0f);
    const float trackR = outerR - trackThickness * 0.5f;

    const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    const bool isBipolar = (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0);
    const float centerAngle = rotaryStartAngle + 0.5f * (rotaryEndAngle - rotaryStartAngle);

    // 1. Outer recessed arc track
    juce::Path bgArc;
    bgArc.addCentredArc(cx, cy, trackR, trackR, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(Palette::tone(0xff4a4f59));
    g.strokePath(bgArc, juce::PathStrokeType(trackThickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    // 2. Active value arc (bipolar from 12 o'clock center for Pan, or from start for unipolar)
    const float arcFrom = isBipolar ? std::min(centerAngle, angle) : rotaryStartAngle;
    const float arcTo = isBipolar ? std::max(centerAngle, angle) : angle;
    if (std::abs(arcTo - arcFrom) > 0.015f)
    {
        juce::Path valArc;
        valArc.addCentredArc(cx, cy, trackR, trackR, 0.0f, arcFrom, arcTo, true);
        g.setColour(Palette::accent);
        g.strokePath(valArc, juce::PathStrokeType(trackThickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    // 3. Inner dark circular knob body with crisp light-grey rim
    const float innerR = std::max(2.0f, trackR - trackThickness * 0.65f);
    const bool isHover = slider.isMouseOverOrDragging();
    g.setColour(isHover ? Palette::tone(0xff383c46) : Palette::tone(0xff2e3139));
    g.fillEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);

    const float rimStroke = std::clamp(size * 0.065f, 1.1f, 2.0f);
    g.setColour(isHover ? Palette::tone(0xffb8bec9) : Palette::tone(0xff969ca6));
    g.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, rimStroke);

    // 4. Crisp white radial indicator tick (points straight up at 12 o'clock when centered)
    const float tickW = std::clamp(size * 0.095f, 1.6f, 2.6f);
    const float tickLen = innerR * 0.56f;
    const float tickTopOffset = innerR * 0.22f;
    juce::Path tick;
    tick.addRoundedRectangle(-tickW * 0.5f, -innerR + tickTopOffset, tickW, tickLen, tickW * 0.35f);
    tick.applyTransform(juce::AffineTransform::rotation(angle).translated(cx, cy));
    g.setColour(Palette::ink());
    g.fillPath(tick);
}

void TramiLookAndFeel::drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto r = juce::Rectangle<float>(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f);
    g.setColour(findColour(juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle(r, 4.0f);

    g.setColour(findColour(juce::TooltipWindow::outlineColourId));
    g.drawRoundedRectangle(r, 4.0f, 1.0f);

    g.setColour(findColour(juce::TooltipWindow::textColourId));
    g.setFont(Typography::small(true));
    g.drawFittedText(text, 8, 2, width - 16, height - 4, juce::Justification::centred, 1);
}

juce::Rectangle<int> TramiLookAndFeel::getTooltipBounds(const juce::String& text, juce::Point<int> screenPos,
                                                       juce::Rectangle<int> parentArea)
{
    const juce::Font font(Typography::small(true));
    const int textW = juce::roundToInt(font.getStringWidthFloat(text));
    const int w = textW + 20;
    constexpr int h = 24;

    return juce::Rectangle<int>(screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 16,
                               screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 8)  : screenPos.y + 16,
                               w, h)
        .constrainedWithin(parentArea);
}

juce::Font TramiLookAndFeel::getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&)
{
    return juce::Font(Typography::body(false));
}

int TramiLookAndFeel::getMenuBarItemWidth(juce::MenuBarComponent& menuBar, int itemIndex, const juce::String& itemText)
{
    const auto font = getMenuBarFont(menuBar, itemIndex, itemText);
    return juce::roundToInt(font.getStringWidthFloat(itemText)) + Typography::scaledPx(20);
}

void TramiLookAndFeel::drawMenuBarBackground(juce::Graphics& g, int width, int height, bool, juce::MenuBarComponent&)
{
    g.fillAll(Palette::topBarBackground);
    g.setColour(Palette::gridLine.withAlpha(0.9f));
    g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
}

void TramiLookAndFeel::drawMenuBarItem(juce::Graphics& g, int width, int height, int itemIndex,
                                       const juce::String& itemText, bool isMouseOverItem, bool isMenuOpen,
                                       bool /*isMouseOverBar*/, juce::MenuBarComponent& menuBar)
{
    const auto pill = juce::Rectangle<float>(2.0f, 3.0f, static_cast<float>(width - 4), static_cast<float>(height - 6));
    if (isMenuOpen)
    {
        g.setColour(Palette::accent.withAlpha(0.24f));
        g.fillRoundedRectangle(pill, Style::kCompactRadius);
        g.setColour(Palette::accent.withAlpha(0.65f));
        g.drawRoundedRectangle(pill, Style::kCompactRadius, 1.0f);
    }
    else if (isMouseOverItem)
    {
        g.setColour(Palette::ink().withAlpha(0.09f));
        g.fillRoundedRectangle(pill, Style::kCompactRadius);
    }

    g.setFont(getMenuBarFont(menuBar, itemIndex, itemText));
    g.setColour(isMenuOpen ? Palette::accent.brighter(0.2f) : (isMouseOverItem ? Palette::ink() : Palette::text));
    g.drawText(itemText, 0, 0, width, height - 1, juce::Justification::centred, false);
}

} // namespace trami
