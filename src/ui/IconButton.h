#pragma once

#include "ui/TramiLookAndFeel.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace trami
{

/// A modern button featuring a visual vector icon on top with a text label underneath.
class IconButton : public juce::Button
{
public:
    enum class Icon
    {
        Play,
        Stop,
        Record,
        Rewind,
        Loop,
        Metronome,
        Swing,
        Browser,
        PatternMode,
        ArrangerMode,
        Undo,
        Redo,
        New,
        Save,
        SaveAs,
        Open,
        Export,
        Settings,
        Plus,
        Duplicate,
        Delete,
        Edit,
        ZoomIn,
        ZoomOut,
        ZoomReset,
        Follow,
        SelectTool,
        PaintTool,
        EraseTool,
        SplitTool,
        JoinClips,
        Marker,
        Crossfade,
        EnvelopeLock,
        RippleEdit,
        Keyboard
    };

    IconButton(const juce::String& buttonName, Icon icon, const juce::String& label);

    void setIcon(Icon icon);
    Icon getIcon() const noexcept { return icon_; }

    void setLabel(const juce::String& label);
    const juce::String& getLabel() const noexcept { return label_; }

    void setActiveColour(juce::Colour colour);
    void setFlat(bool flat) noexcept { flat_ = flat; repaint(); }

    /// Optional split-button dropdown callback. When set, a right-hand chevron zone (16 px)
    /// opens the dropdown menu (also triggered on right-click), while clicking the main body runs `onClick`.
    void setOnDropdownClick(std::function<void(juce::Rectangle<int> screenBounds)> cb);

    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    void drawIcon(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour);

    bool isInDropdownZone(int x) const noexcept;

    Icon icon_;
    juce::String label_;
    juce::Colour activeColour_{Palette::accent};
    bool flat_ = false;
    bool hoverDropdown_ = false;
    bool suppressNextClick_ = false;
    std::function<void(juce::Rectangle<int>)> onDropdownClick_;
};

} // namespace trami

