#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace trami
{

/// Central colour palette. All UI colours come from here.
namespace Palette
{
/// 32 curated DAW track/clip colors (4 rows x 8 columns)
inline constexpr std::array<std::uint32_t, 32> kTrackColors = {
    // Row 1: Warm Reds / Oranges / Yellows
    0xffef4444, 0xfff87171, 0xfff97316, 0xfffb923c, 0xfff59e0b, 0xfffbbf24, 0xffeab308, 0xfffde047,
    // Row 2: Greens / Teals
    0xff84cc16, 0xffa3e635, 0xff22c55e, 0xff4ade80, 0xff10b981, 0xff34d399, 0xff14b8a6, 0xff2dd4bf,
    // Row 3: Cyans / Blues / Indigos
    0xff06b6d4, 0xff22d3ee, 0xff0ea5e9, 0xff38bdf8, 0xff3b82f6, 0xff60a5fa, 0xff6366f1, 0xff818cf8,
    // Row 4: Purples / Pinks / Neutrals
    0xff8b5cf6, 0xffa78bfa, 0xffa855f7, 0xffd946ef, 0xffec4899, 0xfff472b6, 0xff94a3b8, 0xffcbd5e1
};
enum class Theme
{
    Dark,
    Light
};

inline Theme currentTheme = Theme::Dark;
inline bool isLight() noexcept { return currentTheme == Theme::Light; }

/// Perceptually inverts lightness (HSL) while keeping hue/saturation/alpha.
/// Self-inverse: calling twice restores the original colour.
inline juce::Colour invertLightness(juce::Colour c) noexcept
{
    const float r = c.getFloatRed(), g = c.getFloatGreen(), b = c.getFloatBlue();
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    const float l = (mx + mn) * 0.5f;
    const float d = mx - mn;
    float h = 0.0f, s = 0.0f;
    if (d > 1e-6f)
    {
        s = d / (1.0f - std::abs(2.0f * l - 1.0f));
        if (mx == r)
            h = std::fmod((g - b) / d, 6.0f);
        else if (mx == g)
            h = (b - r) / d + 2.0f;
        else
            h = (r - g) / d + 4.0f;
        h /= 6.0f;
        if (h < 0.0f)
            h += 1.0f;
    }
    return juce::Colour::fromHSL(h, std::min(1.0f, s), 1.0f - l, c.getFloatAlpha());
}

/// Maps a colour designed for the dark theme into the active theme. Dark: unchanged.
/// Light: perceptually inverts lightness (HSL) while keeping hue/saturation/alpha, so dark
/// panels become light panels and light text becomes dark text.
inline juce::Colour tone(juce::Colour c) noexcept
{
    return isLight() ? invertLightness(c) : c;
}
inline juce::Colour tone(std::uint32_t argb) noexcept { return tone(juce::Colour(argb)); }

/// Relative luminance (WCAG) of a colour, 0..1.
inline float relativeLuminance(juce::Colour c) noexcept
{
    auto lin = [](float v) { return v <= 0.03928f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.getFloatRed()) + 0.7152f * lin(c.getFloatGreen()) + 0.0722f * lin(c.getFloatBlue());
}

/// Strong foreground (replaces Colours::white for text/icons drawn on UI chrome).
inline juce::Colour ink() noexcept { return isLight() ? juce::Colour(0xff0f1115) : juce::Colours::white; }

/// Text/icon colour with the best contrast on an arbitrary (e.g. track-coloured) fill.
inline juce::Colour onColour(juce::Colour bg) noexcept
{
    const juce::Colour dark(0xff111318);
    const float L = relativeLuminance(bg.withAlpha(1.0f));
    const float whiteContrast = 1.05f / (L + 0.05f);
    const float darkContrast = (L + 0.05f) / (relativeLuminance(dark) + 0.05f);
    return whiteContrast >= darkContrast ? juce::Colours::white : dark;
}

#define TRAMI_PALETTE(X) \
    X(background, 0xff1c1c1f) \
    X(surface, 0xff2a2a2f) \
    X(panelBackground, 0xff222226) \
    X(panelHeader, 0xff2f2f35) \
    X(trackHeaderSurface, 0xff28282d) \
    X(topBarBackground, 0xff2b2b30) \
    X(transportBackground, 0xff2b2b30) \
    X(gridFloor, 0xff252529) \
    X(gridLaneAlt, 0xff2b2b30) \
    X(gridLine, 0xff323238) \
    X(gridBeatLine, 0xff3a3a42) \
    X(gridBarLine, 0xff4a4a54) \
    X(text, 0xfff0f0f5) \
    X(textDim, 0xffa4a4b0) \
    X(accent, 0xff5ac8fa) \
    X(loopRegion, 0xff5ac8fa) \
    X(danger, 0xffe53935) \
    X(patternAccent, 0xff5ac8fa) \
    X(patternHeaderBg, 0xff2d2d33) \
    X(patternTrackSurface, 0xff26262b) \
    X(patternTrackAlt, 0xff2c2c32) \
    X(arrangerAccent, 0xffb388ff) \
    X(arrangerHeaderBg, 0xff2a2634) \
    X(arrangerTrackSurface, 0xff25222e) \
    X(arrangerTrackAlt, 0xff2b2736) \
    X(sidebarBackground, 0xff1e1e22) \
    X(sidebarHeader, 0xff2a2a30)

#define TRAMI_DECLARE_COLOUR(name, argb) inline juce::Colour name{argb};
TRAMI_PALETTE(TRAMI_DECLARE_COLOUR)
#undef TRAMI_DECLARE_COLOUR

/// Switches every palette colour to the given theme.
inline void setTheme(Theme t) noexcept
{
    currentTheme = t;
#define TRAMI_ASSIGN_COLOUR(name, argb) name = tone(juce::Colour(argb));
    TRAMI_PALETTE(TRAMI_ASSIGN_COLOUR)
#undef TRAMI_ASSIGN_COLOUR
    if (t == Theme::Light)
    {
        accent = juce::Colour(0xff0a7ac2);
        loopRegion = accent;
        patternAccent = accent;
        arrangerAccent = juce::Colour(0xff7043d6);
        danger = juce::Colour(0xffc62828);
    }
}
} // namespace Palette

/// Consistent, modern, readable typography scale derived from a single base font size.
/// All UI text scales proportionally when the user changes the base font size.
namespace Typography
{
inline constexpr float kDefaultBaseSize = 12.0f;
inline constexpr float kMinBaseSize     = 10.0f;
inline constexpr float kMaxBaseSize     = 16.0f;

inline float currentBaseSize = kDefaultBaseSize;

inline float baseSize() noexcept { return currentBaseSize; }
inline float scale() noexcept { return currentBaseSize / kDefaultBaseSize; }
inline void setBaseSize(float pt) noexcept
{
    currentBaseSize = std::clamp(pt, kMinBaseSize, kMaxBaseSize);
}

// Dynamic tier sizes derived from baseSize() (at default 12pt: 10.5, 11.5, 12, 13, 14, 17)
inline float microSize() noexcept   { return std::max(10.0f, currentBaseSize - 1.5f); }
inline float smallSize() noexcept   { return std::max(10.5f, currentBaseSize - 0.5f); }
inline float bodySize() noexcept    { return currentBaseSize; }
inline float labelSize() noexcept   { return currentBaseSize + 1.0f; }
inline float headingSize() noexcept { return currentBaseSize + 2.0f; }
inline float displaySize() noexcept { return currentBaseSize + 5.0f; }
inline int scaledPx(int designPx) noexcept
{
    return std::max(1, juce::roundToInt(static_cast<float>(designPx) * scale()));
}

inline juce::FontOptions regularRaw(float px)
{
    return juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), px, juce::Font::plain);
}

inline juce::FontOptions boldRaw(float px)
{
    return juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), px, juce::Font::bold);
}

inline juce::FontOptions regular(float designSize = kDefaultBaseSize)
{
    return regularRaw(designSize * scale());
}

inline juce::FontOptions bold(float designSize = kDefaultBaseSize)
{
    return boldRaw(designSize * scale());
}

inline juce::FontOptions micro(bool isBold = false)   { return isBold ? boldRaw(microSize())   : regularRaw(microSize()); }
inline juce::FontOptions small(bool isBold = false)   { return isBold ? boldRaw(smallSize())   : regularRaw(smallSize()); }
inline juce::FontOptions body(bool isBold = false)    { return isBold ? boldRaw(bodySize())    : regularRaw(bodySize()); }
inline juce::FontOptions label(bool isBold = false)   { return isBold ? boldRaw(labelSize())   : regularRaw(labelSize()); }
inline juce::FontOptions heading(bool isBold = true)  { return isBold ? boldRaw(headingSize()) : regularRaw(headingSize()); }
inline juce::FontOptions display(bool isBold = true)  { return isBold ? boldRaw(displaySize()) : regularRaw(displaySize()); }
} // namespace Typography

/// Shared geometry and chrome helpers for consistent button / control rendering.
namespace Style
{
inline constexpr float kControlRadius = 4.5f;  // Standard buttons, IconButton, ComboBox
inline constexpr float kCompactRadius = 3.5f;  // Small badges, checkboxes, M/S, tooltips, menus

/// Paints the unified brushed-bevel control surface used by TextButton, IconButton, and ComboBox.
void drawBevelControl(juce::Graphics& g,
                      juce::Rectangle<float> bounds,
                      float radius,
                      juce::Colour baseColour,
                      bool isDefaultSurface,
                      bool isToggled,
                      bool isHighlighted,
                      bool isDown,
                      juce::Colour accentColour = Palette::accent);
} // namespace Style

/// Minimal dark look-and-feel for the whole application.
class TramiLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TramiLookAndFeel();

    /// Re-applies all palette-derived colours (call after Palette::setTheme()).
    void refreshColours();

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                   int& idealWidth, int& idealHeight) override;

    juce::Font getMenuBarFont(juce::MenuBarComponent&, int itemIndex, const juce::String& itemText) override;
    int getMenuBarItemWidth(juce::MenuBarComponent&, int itemIndex, const juce::String& itemText) override;
    void drawMenuBarBackground(juce::Graphics&, int width, int height, bool isMouseOverBar,
                               juce::MenuBarComponent&) override;
    void drawMenuBarItem(juce::Graphics&, int width, int height, int itemIndex, const juce::String& itemText,
                         bool isMouseOverItem, bool isMenuOpen, bool isMouseOverBar,
                         juce::MenuBarComponent&) override;
    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;
    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                            bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                            const juce::Drawable* icon, const juce::Colour* textColour) override;

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box) override;
    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;
    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawScrollbar(juce::Graphics& g, juce::ScrollBar& scrollbar, int x, int y, int width, int height,
                       bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver,
                       bool isMouseDown) override;

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider& slider) override;

    void drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) override;
    juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int> screenPos,
                                          juce::Rectangle<int> parentArea) override;
};

} // namespace trami
