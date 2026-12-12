#include "ui/SplashScreenWindow.h"

#include "BinaryData.h"
#include "ui/TramiLookAndFeel.h"

#include <algorithm>
#include <cmath>

namespace trami
{

SplashScreenWindow::SplashScreenWindow(const juce::String& versionString)
    : versionString_(versionString),
      icon_(juce::ImageCache::getFromMemory(BinaryData::icon128_png, BinaryData::icon128_pngSize)),
      createdMs_(juce::Time::getMillisecondCounterHiRes())
{
    setOpaque(false);
    setAlwaysOnTop(true);
    setSize(460, 240);
    addToDesktop(juce::ComponentPeer::windowHasDropShadow | juce::ComponentPeer::windowIsTemporary);
    centreWithSize(460, 240);
    setVisible(true);
    toFront(false);
    startTimerHz(60);
}

SplashScreenWindow::~SplashScreenWindow()
{
    stopTimer();
    removeFromDesktop();
}

void SplashScreenWindow::setStatus(const juce::String& statusText, float progress01)
{
    statusText_ = statusText;
    targetProgress_ = std::clamp(progress01, 0.0f, 1.0f);
    repaint();
}

void SplashScreenWindow::finishAndFadeOut(int minDisplayMs, std::function<void()> onFinished)
{
    minDisplayMs_ = std::max(0, minDisplayMs);
    onFinished_ = std::move(onFinished);
    finishRequested_ = true;
    targetProgress_ = 1.0f;
    statusText_ = "Ready";
    repaint();
}

void SplashScreenWindow::beginFadeOut()
{
    fadingOut_ = true;
}

void SplashScreenWindow::mouseDown(const juce::MouseEvent&)
{
    if (finishRequested_ && !fadingOut_)
        beginFadeOut();
}

void SplashScreenWindow::timerCallback()
{
    animPhase_ += 0.055f;
    progress_ += (targetProgress_ - progress_) * 0.22f;
    if (std::abs(targetProgress_ - progress_) < 0.005f)
        progress_ = targetProgress_;

    if (finishRequested_ && !fadingOut_)
    {
        const double elapsed = juce::Time::getMillisecondCounterHiRes() - createdMs_;
        if (elapsed >= static_cast<double>(minDisplayMs_) && progress_ >= 0.99f)
            beginFadeOut();
    }

    if (fadingOut_)
    {
        alpha_ = std::max(0.0f, alpha_ - 0.08f);
        setAlpha(alpha_);
        if (alpha_ <= 0.001f)
        {
            stopTimer();
            setVisible(false);
            auto cb = std::move(onFinished_);
            if (cb)
                cb();
            return;
        }
    }

    repaint();
}

void SplashScreenWindow::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    constexpr float kRadius = 12.0f;

    juce::Path clip;
    clip.addRoundedRectangle(bounds, kRadius);
    g.reduceClipRegion(clip);

    // Background studio gradient
    const juce::Colour bgTop = Palette::isLight() ? juce::Colour(0xfff4f6fa) : juce::Colour(0xff1c2029);
    const juce::Colour bgBot = Palette::isLight() ? juce::Colour(0xffe4e9f2) : juce::Colour(0xff11141a);
    g.setGradientFill(juce::ColourGradient(bgTop, 0.0f, 0.0f, bgBot, 0.0f, bounds.getBottom(), false));
    g.fillRect(bounds);

    // Subtle ambient accent glow behind icon area
    {
        juce::ColourGradient glow(Palette::accent.withAlpha(Palette::isLight() ? 0.16f : 0.22f),
                                  76.0f, 96.0f,
                                  Palette::accent.withAlpha(0.0f),
                                  220.0f, 96.0f, true);
        g.setGradientFill(glow);
        g.fillEllipse(-40.0f, -20.0f, 260.0f, 240.0f);
    }

    // Subtle decorative waveform bars across the right side
    {
        const float waveY = 160.0f;
        const int numBars = 42;
        const float startX = 24.0f;
        const float barSpacing = (bounds.getWidth() - 48.0f) / static_cast<float>(numBars);
        for (int i = 0; i < numBars; ++i)
        {
            const float norm = static_cast<float>(i) / static_cast<float>(numBars - 1);
            const float env = std::sin(norm * juce::MathConstants<float>::pi);
            const float wave = 0.45f + 0.55f * std::abs(std::sin(norm * 11.5f + animPhase_ * 0.45f));
            const float h = std::max(3.0f, env * wave * 28.0f);
            const float x = startX + static_cast<float>(i) * barSpacing;
            const bool lit = (norm <= progress_);
            g.setColour(lit ? Palette::accent.withAlpha(0.55f) : Palette::ink().withAlpha(0.10f));
            g.fillRoundedRectangle(x, waveY - h * 0.5f, std::max(2.5f, barSpacing * 0.48f), h, 1.5f);
        }
    }

    // App Icon
    if (icon_.isValid())
    {
        const juce::Rectangle<float> iconRect(30.0f, 40.0f, 76.0f, 76.0f);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(icon_, iconRect, juce::RectanglePlacement::centred);
    }

    // Title + Version badge
    const int textX = 122;
    g.setColour(Palette::ink());
    g.setFont(Typography::bold(28.0f));
    g.drawText("TramiLoop", textX, 42, 220, 34, juce::Justification::centredLeft, false);

    // Version pill next to title
    {
        const juce::String verText = "v" + versionString_;
        g.setFont(Typography::small(true));
        const int pillW = std::max(54, static_cast<int>(verText.length()) * 7 + 16);
        const juce::Rectangle<float> pillRect(static_cast<float>(textX + 158), 49.0f, static_cast<float>(pillW), 21.0f);
        g.setColour(Palette::accent.withAlpha(0.22f));
        g.fillRoundedRectangle(pillRect, 5.0f);
        g.setColour(Palette::accent.withAlpha(0.65f));
        g.drawRoundedRectangle(pillRect, 5.0f, 1.0f);
        g.setColour(Palette::accent.brighter(Palette::isLight() ? -0.15f : 0.25f));
        g.drawText(verText, pillRect.toNearestInt(), juce::Justification::centred, false);
    }

    // Tagline & author credit
    g.setColour(Palette::textDim);
    g.setFont(Typography::regular(13.0f));
    g.drawText("Multitrack Audio & MIDI Loop DAW", textX, 80, 310, 20, juce::Justification::centredLeft, false);

    g.setColour(Palette::textDim.withAlpha(0.80f));
    g.setFont(Typography::small(false));
    g.drawText("by Benjamin Bischoff (bischoffdev)", textX, 101, 310, 18, juce::Justification::centredLeft, false);

    // Status text above progress bar
    g.setColour(Palette::textDim);
    g.setFont(Typography::regular(11.0f));
    g.drawText(statusText_, 24, static_cast<int>(bounds.getHeight()) - 34,
               static_cast<int>(bounds.getWidth()) - 48, 16, juce::Justification::centredLeft, true);

    // Progress bar trough + accent fill along bottom
    const juce::Rectangle<float> barTrack(24.0f, bounds.getHeight() - 14.0f, bounds.getWidth() - 48.0f, 4.0f);
    g.setColour(Palette::ink().withAlpha(0.10f));
    g.fillRoundedRectangle(barTrack, 2.0f);

    const float fillW = std::max(6.0f, barTrack.getWidth() * std::clamp(progress_, 0.0f, 1.0f));
    g.setColour(Palette::accent);
    g.fillRoundedRectangle(barTrack.withWidth(fillW), 2.0f);

    // Crisp outer border
    g.setColour(Palette::ink().withAlpha(0.16f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), kRadius, 1.0f);
}

} // namespace trami
