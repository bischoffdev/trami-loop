#pragma once

#include "engine/PluginHost.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace trami
{

/// Reusable searchable VST3 / AudioUnit plugin picker designed to live inside a juce::CallOutBox.
/// Supports both MIDI Instrument selection (with optional "Share from Track N" rows) and FX insertion.
class PluginPickerPopover final : public juce::Component,
                                  private juce::ListBoxModel,
                                  private juce::Timer
{
public:
    enum class Mode
    {
        Instruments,
        Effects
    };

    struct SharedHostOption
    {
        int trackIndex = -1;
        juce::String label; ///< e.g. "Share from T2: Kontakt 7"
        bool active = false;
    };

    struct Callbacks
    {
        std::function<void(const juce::PluginDescription&)> onPluginChosen;
        std::function<void(int hostTrackIndex)> onShareHostChosen;
        std::function<void()> onOpenCurrentUi;
        std::function<void()> onRemoveCurrent;
        std::function<void()> onScanRequested;
    };

    PluginPickerPopover(PluginHost& pluginHost,
                        Mode mode,
                        const juce::String& title,
                        const std::string& currentIdentifier,
                        bool hasCurrentPlugin,
                        std::vector<SharedHostOption> sharedHosts,
                        Callbacks callbacks);
    ~PluginPickerPopover() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    // juce::ListBoxModel
    int getNumRows() override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void listBoxItemClicked(int rowNumber, const juce::MouseEvent& e) override;
    void listBoxItemDoubleClicked(int rowNumber, const juce::MouseEvent& e) override;
    void returnKeyPressed(int lastRowSelected) override;

private:
    struct Entry
    {
        bool isSharedHost = false;
        SharedHostOption shared;
        juce::PluginDescription desc;
    };

    void rebuildFilteredList();
    void activateRow(int row);
    void dismissCallOut();
    void toggleInlineScan();
    void updateStatusLabel();
    void timerCallback() override;

    PluginHost& pluginHost_;
    Mode mode_;
    juce::String title_;
    std::string currentIdentifier_;
    bool hasCurrentPlugin_ = false;
    bool inlineScanning_ = false;
    int scanSkipped_ = 0;
    std::vector<SharedHostOption> sharedHosts_;
    Callbacks callbacks_;

    juce::Array<juce::PluginDescription> allPlugins_;
    std::vector<Entry> filtered_;
    int formatFilter_ = 0; // 0 = All, 1 = VST3, 2 = AU

    juce::Label titleLabel_;
    juce::TextEditor searchBox_;
    juce::TextButton filterAllBtn_{"All"};
    juce::TextButton filterVst3Btn_{"VST3"};
    juce::TextButton filterAuBtn_{"AU"};
    juce::TextButton openUiBtn_{"Open UI"};
    juce::TextButton removeBtn_{"Remove"};
    juce::Label statusLabel_;
    juce::TextButton scanBtn_{"Rescan"};
    juce::ListBox listBox_;
};

} // namespace trami
