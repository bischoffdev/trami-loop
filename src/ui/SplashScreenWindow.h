#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace trami
{

/// Frameless startup splash screen showing the TramiLoop icon, version,
/// live startup status, and a smooth progress bar + fade-out.
class SplashScreenWindow final : public juce::Component, private juce::Timer
{
public:
    explicit SplashScreenWindow(const juce::String& versionString);
    ~SplashScreenWindow() override;

    void setStatus(const juce::String& statusText, float progress01);

    /// Schedules a smooth fade-out after a brief minimum display time, then invokes onFinished.
    void finishAndFadeOut(int minDisplayMs = 1100, std::function<void()> onFinished = {});

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;

private:
    void timerCallback() override;
    void beginFadeOut();

    juce::String versionString_;
    juce::String statusText_{"Starting..."};
    juce::Image icon_;

    double createdMs_ = 0.0;
    float progress_ = 0.1f;
    float targetProgress_ = 0.1f;
    float animPhase_ = 0.0f;

    bool finishRequested_ = false;
    int minDisplayMs_ = 1100;
    bool fadingOut_ = false;
    float alpha_ = 1.0f;
    std::function<void()> onFinished_;
    juce::ComponentDragger dragger_;
};

} // namespace trami
