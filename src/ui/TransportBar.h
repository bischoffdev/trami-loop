#pragma once

#include "engine/AudioEngine.h"
#include "model/Song.h"
#include "ui/TramiLookAndFeel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace trami
{

class TransportBar : public juce::Component, private juce::Timer
{
public:
    using ActionCallback = std::function<void()>;

    TransportBar(Song& song, AudioEngine& engine,
                 ActionCallback onModelModified,
                 ActionCallback onRecordToggle);
    ~TransportBar() override;

    void setLooping(bool looping);
    bool isLooping() const noexcept { return isLooping_; }
    void setCountInEnabled(bool enabled);
    bool isCountInEnabled() const noexcept { return isCountIn_; }

    enum class DockMode
    {
        Bottom = 0,
        TopBelowToolbar = 1,
        Floating = 2
    };

    void setDockMode(DockMode mode) noexcept { dockMode_ = mode; repaint(); }
    DockMode dockMode() const noexcept { return dockMode_; }
    void setOnDockModeRequested(std::function<void(DockMode)> cb) { onDockModeRequested_ = std::move(cb); }

    void setLoopRange(int start, int end, bool isBars);
    void setOnLoopRangeChanged(std::function<void(int start, int end)> callback) { onLoopRangeChanged_ = std::move(callback); }
    void setOnShowToast(std::function<void(const juce::String&)> cb) { onShowToast_ = std::move(cb); }
    void setOnSwingChanged(std::function<void(double)> cb) { onSwingChanged_ = std::move(cb); }
    void setOnTimeSignatureChanged(std::function<void()> cb) { onTimeSignatureChanged_ = std::move(cb); }
    void setOnOpenAudioSettings(std::function<void()> cb) { onOpenAudioSettings_ = std::move(cb); }
    void setOnOpenMidiSettings(std::function<void()> cb) { onOpenMidiSettings_ = std::move(cb); }
    void setOnRemoteBindingsEdited(std::function<void()> cb) { onRemoteBindingsEdited_ = std::move(cb); }

    // Programmatic / MIDI Remote triggers
    void triggerRecordToggle();
    void triggerPlayToggle();
    void triggerPlay();
    void triggerStop();
    void triggerRewind();
    void triggerLoopToggle();
    void triggerMetronomeToggle();
    void triggerCountInToggle();

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

    void updateDisplay();

    static constexpr int kHeight = 60;

private:
    enum class TransportIcon
    {
        Record,
        Play,
        Rewind,
        Stop,
        Loop,
        CountIn,
        Metronome,
        Groove,
        Dock
    };

    class TransportButton : public juce::Button
    {
    public:
        TransportButton(TransportIcon icon, const juce::String& tooltipText = {});
        void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
        void mouseDown(const juce::MouseEvent& e) override;

        TransportIcon icon() const noexcept { return icon_; }
        void setBorderSides(bool left, bool right) { borderLeft_ = left; borderRight_ = right; }
        void setLearningHighlight(bool active) noexcept { if (learning_ != active) { learning_ = active; repaint(); } }
        std::function<void(juce::Point<int> screenPos)> onRightClick;

    private:
        TransportIcon icon_;
        bool borderLeft_ = false;
        bool borderRight_ = false;
        bool learning_ = false;
    };

    class StepperButton : public juce::Button
    {
    public:
        explicit StepperButton(bool isUp);
        void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    private:
        bool isUp_;
    };

    class TimeSigButton : public juce::Button
    {
    public:
        TimeSigButton();
        void setTimeSignature(int numerator, int denominator);
        void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    private:
        int numerator_ = 4;
        int denominator_ = 4;
    };

    void timerCallback() override;

    Song& song_;
    AudioEngine& engine_;
    ActionCallback onModelModified_;
    ActionCallback onRecordToggle_;

    bool isLooping_ = false;
    bool isCountIn_ = false;
    bool showSeconds_ = false;

    int loopStart_ = 0;
    int loopEnd_ = 4;
    bool loopIsBars_ = true;
    void showButtonMidiLearnMenu(MidiRemoteAction action, juce::Point<int> screenPos);

    void showDockMenu(juce::Point<int> screenPos);

    std::function<void(int start, int end)> onLoopRangeChanged_;
    std::function<void(const juce::String&)> onShowToast_;
    std::function<void(double)> onSwingChanged_;
    std::function<void()> onTimeSignatureChanged_;
    std::function<void()> onOpenAudioSettings_;
    std::function<void()> onOpenMidiSettings_;
    std::function<void()> onRemoteBindingsEdited_;
    std::function<void(DockMode)> onDockModeRequested_;
    DockMode dockMode_ = DockMode::Bottom;

    // Transport buttons cluster
    TransportButton recordButton_{TransportIcon::Record, "Record (R)"};
    TransportButton playButton_{TransportIcon::Play, "Play / Pause (Space)"};
    TransportButton rewindButton_{TransportIcon::Rewind, "Return to Zero / Rewind (Return / Home)"};
    TransportButton stopButton_{TransportIcon::Stop, "Stop Playback (Space / 0)"};
    TransportButton loopButton_{TransportIcon::Loop, "Toggle Loop / Cycle (/)"};
    TransportButton countInButton_{TransportIcon::CountIn, "Toggle Pre-count / Count-in (1 Bar)"};
    TransportButton dockButton_{TransportIcon::Dock, "Transport Bar Position (Bottom / Below Toolbar / Floating)"};

    // Position display
    juce::Label positionLabel_;

    // Mode button
    juce::TextButton modeButton_{"Measure"};

    // Tempo cluster (draggable / scrollable / editable BPM label)
    class TempoLabel;
    std::unique_ptr<TempoLabel> tempoLabel_;
    StepperButton tempoUp_{true};
    StepperButton tempoDown_{false};

    // Metronome
    TransportButton metroButton_{TransportIcon::Metronome, "Toggle Metronome Click (C)"};

    // Time Signature button
    TimeSigButton timeSigButton_;

    // Swing cluster
    class SwingLabel;
    std::unique_ptr<SwingLabel> swingLabel_;
    class SwingSlider;
    std::unique_ptr<SwingSlider> swingSlider_;

    // Master Project Key selector
    juce::ComboBox keyCombo_;

    // Real-time System / Audio Performance indicator (CPU & Voice/Disk load bars)
    class PerformanceIndicator;
    std::unique_ptr<PerformanceIndicator> performanceIndicator_;

    // Real-time MIDI Input activity indicator (next to Performance)
    class MidiIndicator;
    std::unique_ptr<MidiIndicator> midiIndicator_;

    // Cached 3-zone layout rects (computed in resized(), shared by paint() & mouseDown())
    juce::Rectangle<int> musicPillRect_;
    juce::Rectangle<int> bpmSlotRect_;
    juce::Rectangle<int> swingSlotRect_;
    juce::Rectangle<int> transportPillRect_;
    juce::Rectangle<int> lcdRect_;
    juce::Rectangle<int> modeChipRect_;
    juce::Rectangle<int> loopRangeRect_;
    juce::Rectangle<int> clickPillRect_;
    juce::Rectangle<int> dockPillRect_;
};

} // namespace trami
