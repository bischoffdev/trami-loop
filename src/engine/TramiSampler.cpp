#include "engine/TramiSampler.h"
#include "ui/TramiLookAndFeel.h"
#include "ui/VirtualMidiKeyboardWindow.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>

namespace trami
{

namespace
{

constexpr double kPi = 3.14159265358979323846;

inline float dbToLinear(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

inline float hermiteSample(const std::vector<float>& buf, double pos, int minIdx, int maxIdx) noexcept
{
    const int n = static_cast<int>(buf.size());
    if (n <= 0)
        return 0.0f;
    const int i1 = std::clamp(static_cast<int>(std::floor(pos)), minIdx, maxIdx);
    const float t = static_cast<float>(pos - std::floor(pos));
    const int i0 = std::max(minIdx, i1 - 1);
    const int i2 = std::min(maxIdx, i1 + 1);
    const int i3 = std::min(maxIdx, i1 + 2);

    const float y0 = buf[static_cast<std::size_t>(i0)];
    const float y1 = buf[static_cast<std::size_t>(i1)];
    const float y2 = buf[static_cast<std::size_t>(i2)];
    const float y3 = buf[static_cast<std::size_t>(i3)];

    const float c0 = y1;
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

juce::String midiNoteName(int note)
{
    static constexpr const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const int clamped = std::clamp(note, 0, 127);
    const int oct = (clamped / 12) - 1;
    return juce::String(kNames[clamped % 12]) + juce::String(oct);
}

bool isSupportedAudioFile(const juce::File& f)
{
    const auto ext = f.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".ogg" || ext == ".mp3";
}

// ============================================================================
// Custom TramiLoop-styled Editor for Trami Sampler (Waveform + Drop + Presets)
// ============================================================================
class TramiSamplerEditor final : public juce::AudioProcessorEditor,
                                 public juce::FileDragAndDropTarget,
                                 private juce::Timer
{
public:
    explicit TramiSamplerEditor(TramiSamplerInstrument& plugin)
        : juce::AudioProcessorEditor(&plugin), plugin_(plugin)
    {
        const auto& specs = plugin_.paramSpecs();
        const juce::Colour accent(plugin_.fxMeta().accentArgb);

        resetBtn_.setButtonText("Reset");
        resetBtn_.setTooltip("Reset all parameters to default");
        resetBtn_.setWantsKeyboardFocus(false);
        resetBtn_.onClick = [this]()
        {
            plugin_.resetAllParametersToDefault();
            syncSlidersFromParams();
            refreshPresetList();
            repaint();
        };
        addAndMakeVisible(resetBtn_);

        presetLabel_.setText("Preset:", juce::dontSendNotification);
        presetLabel_.setFont(Typography::small(true));
        presetLabel_.setColour(juce::Label::textColourId, Palette::textDim);
        presetLabel_.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(presetLabel_);

        presetCombo_.setTooltip("Load a saved user preset (shared across all songs)");
        presetCombo_.setWantsKeyboardFocus(false);
        presetCombo_.onChange = [this]()
        {
            if (updatingPresets_)
                return;
            const int selId = presetCombo_.getSelectedId();
            if (selId == 1)
            {
                plugin_.resetAllParametersToDefault();
                syncSlidersFromParams();
                updatePresetButtons();
                repaint();
            }
            else if (selId >= 2)
            {
                const int idx = selId - 2;
                if (idx >= 0 && idx < presetNames_.size())
                {
                    if (plugin_.loadUserPreset(presetNames_[idx]))
                        syncSlidersFromParams();
                    updatePresetButtons();
                    repaint();
                }
            }
        };
        addAndMakeVisible(presetCombo_);

        savePresetBtn_.setButtonText("Save");
        savePresetBtn_.setTooltip("Save current sampler settings & sample path as a user preset");
        savePresetBtn_.setWantsKeyboardFocus(false);
        savePresetBtn_.onClick = [this]() { promptSavePreset(); };
        addAndMakeVisible(savePresetBtn_);

        deletePresetBtn_.setButtonText("Del");
        deletePresetBtn_.setTooltip("Delete the selected user preset");
        deletePresetBtn_.setWantsKeyboardFocus(false);
        deletePresetBtn_.onClick = [this]() { promptDeletePreset(); };
        addAndMakeVisible(deletePresetBtn_);

        loadSampleBtn_.setButtonText("Load Sample...");
        loadSampleBtn_.setTooltip("Load a WAV, AIFF, FLAC, OGG, or MP3 sample (or drag & drop onto the waveform)");
        loadSampleBtn_.setWantsKeyboardFocus(false);
        loadSampleBtn_.onClick = [this]() { browseForSample(); };
        addAndMakeVisible(loadSampleBtn_);

        clearSampleBtn_.setButtonText("Clear");
        clearSampleBtn_.setTooltip("Unload the current sample");
        clearSampleBtn_.setWantsKeyboardFocus(false);
        clearSampleBtn_.onClick = [this]()
        {
            plugin_.clearSample();
            repaint();
        };
        addAndMakeVisible(clearSampleBtn_);

        knobs_.reserve(specs.size());
        for (std::size_t i = 0; i < specs.size(); ++i)
        {
            const auto& sp = specs[i];
            auto knob = std::make_unique<KnobSlot>();
            knob->spec = sp;
            knob->param = plugin_.paramAt(i);
            knob->isRootNote = (std::strcmp(sp.id, "root") == 0);

            knob->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob->slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            knob->slider.setWantsKeyboardFocus(false);
            const double interval = (!sp.choiceLabels.empty() || knob->isRootNote) ? 1.0 : 0.0;
            knob->slider.setRange(sp.minVal, sp.maxVal, interval);
            if (sp.choiceLabels.empty() && !knob->isRootNote && std::abs(sp.skew - 1.0f) > 0.001f)
                knob->slider.setSkewFactor(sp.skew);
            knob->slider.setDoubleClickReturnValue(true, sp.defaultVal);
            knob->slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
            knob->slider.setColour(juce::Slider::thumbColourId, Palette::ink());
            knob->slider.setColour(juce::Slider::rotarySliderOutlineColourId, Palette::gridLine);
            knob->slider.setTooltip(juce::String(sp.name) + " (double-click to reset)");

            auto* rawKnob = knob.get();
            knob->slider.onValueChange = [this, rawKnob]()
            {
                if (rawKnob->param != nullptr)
                {
                    const float val = static_cast<float>(rawKnob->slider.getValue());
                    rawKnob->param->setValueNotifyingHost(rawKnob->param->convertTo0to1(val));
                }
                rawKnob->updateValueLabel();
                repaint(waveRect_);
            };

            knob->nameLabel.setText(sp.name, juce::dontSendNotification);
            knob->nameLabel.setFont(Typography::small(true));
            knob->nameLabel.setColour(juce::Label::textColourId, Palette::textDim);
            knob->nameLabel.setJustificationType(juce::Justification::centred);

            knob->valueLabel.setFont(Typography::small(true));
            knob->valueLabel.setColour(juce::Label::textColourId, Palette::text);
            knob->valueLabel.setJustificationType(juce::Justification::centred);

            addAndMakeVisible(knob->slider);
            addAndMakeVisible(knob->nameLabel);
            addAndMakeVisible(knob->valueLabel);
            knobs_.push_back(std::move(knob));
        }

        syncSlidersFromParams();
        refreshPresetList();

        setSize(720, 326);
        setWantsKeyboardFocus(true);
        startTimerHz(25);
    }

    ~TramiSamplerEditor() override
    {
        stopTimer();
    }

    // --- FileDragAndDropTarget ----------------------------------------------
    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        for (const auto& f : files)
            if (isSupportedAudioFile(juce::File(f)))
                return true;
        return false;
    }

    void fileDragEnter(const juce::StringArray&, int, int) override
    {
        dragHover_ = true;
        repaint(waveRect_);
    }

    void fileDragExit(const juce::StringArray&) override
    {
        dragHover_ = false;
        repaint(waveRect_);
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        dragHover_ = false;
        for (const auto& f : files)
        {
            const juce::File file(f);
            if (isSupportedAudioFile(file) && plugin_.loadSampleFile(file))
                break;
        }
        repaint();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto mods = key.getModifiers();
        if (!mods.isCommandDown() && !mods.isCtrlDown() && !mods.isAltDown())
        {
            if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr && vkb->isVisible())
                if (vkb->handleForwardedKeyPressed(key))
                    return true;
        }
        return juce::AudioProcessorEditor::keyPressed(key);
    }

    bool keyStateChanged(bool isKeyDown) override
    {
        if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr && vkb->isVisible())
            if (vkb->handleForwardedKeyStateChanged(isKeyDown))
                return true;
        return juce::AudioProcessorEditor::keyStateChanged(isKeyDown);
    }

    void paint(juce::Graphics& g) override
    {
        const auto b = getLocalBounds();
        const juce::Colour accent(plugin_.fxMeta().accentArgb);

        g.fillAll(Palette::background);

        // Top accent bar & header
        g.setColour(accent);
        g.fillRect(0, 0, b.getWidth(), 3);

        auto hdr = b.withHeight(40).withTrimmedTop(3);
        g.setColour(Palette::panelHeader);
        g.fillRect(hdr);
        g.setColour(Palette::gridLine);
        g.drawHorizontalLine(hdr.getBottom(), 0.0f, static_cast<float>(b.getWidth()));

        g.setColour(Palette::ink());
        g.setFont(Typography::bold(15.0f));
        g.drawText(plugin_.fxMeta().name, 14, 6, 200, 30, juce::Justification::centredLeft, false);

        const juce::String badge = "SAMPLER  |  BUILT-IN";
        g.setFont(Typography::micro(true));
        const int badgeW = std::max(106, static_cast<int>(badge.length()) * 6 + 14);
        const auto badgeRect = juce::Rectangle<float>(static_cast<float>(b.getWidth() - 78 - badgeW), 12.0f,
                                                      static_cast<float>(badgeW), 18.0f);
        g.setColour(accent.withAlpha(0.18f));
        g.fillRoundedRectangle(badgeRect, 4.0f);
        g.setColour(accent.withAlpha(0.60f));
        g.drawRoundedRectangle(badgeRect, 4.0f, 1.0f);
        g.setColour(accent);
        g.drawText(badge, badgeRect.toNearestInt(), juce::Justification::centred, false);

        // Waveform display box
        const auto wf = waveRect_.toFloat();
        g.setColour(Palette::tone(0xff14161a));
        g.fillRoundedRectangle(wf, 6.0f);

        const auto smp = plugin_.currentSample();
        if (smp != nullptr && !smp->left.empty())
        {
            const int numSamples = static_cast<int>(smp->left.size());
            const int w = std::max(1, waveRect_.getWidth() - 4);
            const float midY = wf.getCentreY();
            const float halfH = wf.getHeight() * 0.42f;

            g.setColour(accent.withAlpha(0.82f));
            for (int px = 0; px < w; ++px)
            {
                const int s0 = static_cast<int>(static_cast<std::int64_t>(px) * numSamples / w);
                const int s1 = std::max(s0 + 1, static_cast<int>(static_cast<std::int64_t>(px + 1) * numSamples / w));
                float pk = 0.0f;
                const int step = std::max(1, (s1 - s0) / 32);
                for (int i = s0; i < s1 && i < numSamples; i += step)
                {
                    const float m = 0.5f * (std::abs(smp->left[static_cast<std::size_t>(i)])
                                          + std::abs(smp->right[static_cast<std::size_t>(i)]));
                    if (m > pk) pk = m;
                }
                const float h = std::max(1.0f, std::min(1.0f, pk) * halfH);
                const float x = wf.getX() + 2.0f + static_cast<float>(px);
                g.drawVerticalLine(static_cast<int>(x), midY - h, midY + h);
            }

            // Start / End trim shading
            const float startNorm = (plugin_.paramAt(1) != nullptr) ? std::clamp(plugin_.paramAt(1)->get() * 0.01f, 0.0f, 0.95f) : 0.0f;
            const float endNorm   = (plugin_.paramAt(2) != nullptr) ? std::clamp(plugin_.paramAt(2)->get() * 0.01f, startNorm + 0.01f, 1.0f) : 1.0f;
            const float sx = wf.getX() + startNorm * wf.getWidth();
            const float ex = wf.getX() + endNorm * wf.getWidth();

            g.setColour(juce::Colours::black.withAlpha(0.45f));
            if (sx > wf.getX())
                g.fillRect(wf.getX(), wf.getY(), sx - wf.getX(), wf.getHeight());
            if (ex < wf.getRight())
                g.fillRect(ex, wf.getY(), wf.getRight() - ex, wf.getHeight());

            g.setColour(accent);
            g.drawVerticalLine(static_cast<int>(sx), wf.getY(), wf.getBottom());
            g.drawVerticalLine(static_cast<int>(ex), wf.getY(), wf.getBottom());

            // Live playhead indicator
            const float ph = plugin_.activePlayheadNorm();
            if (ph >= 0.0f && ph <= 1.0f)
            {
                const float px = wf.getX() + ph * wf.getWidth();
                g.setColour(juce::Colours::white.withAlpha(0.90f));
                g.drawVerticalLine(static_cast<int>(px), wf.getY() + 2.0f, wf.getBottom() - 2.0f);
            }

            // Sample filename + duration badge
            const double sec = static_cast<double>(numSamples) / std::max(8000.0, smp->sampleRate);
            const juce::String info = smp->displayName + "  (" + juce::String(sec, 2) + " s)";
            g.setFont(Typography::small(true));
            g.setColour(Palette::ink().withAlpha(0.88f));
            g.drawText(info, waveRect_.reduced(8, 4), juce::Justification::topLeft, true);
        }
        else
        {
            g.setColour(Palette::textDim);
            g.setFont(Typography::body(false));
            g.drawText("Drop a WAV / AIFF / FLAC / MP3 sample here or click \"Load Sample...\"",
                       waveRect_.reduced(8), juce::Justification::centred, true);
        }

        g.setColour(dragHover_ ? accent : Palette::gridLine);
        g.drawRoundedRectangle(wf, 6.0f, dragHover_ ? 2.0f : 1.0f);

        // Recessed control deck
        const auto deck = deckRect_.toFloat();
        g.setColour(Palette::surface);
        g.fillRoundedRectangle(deck, 7.0f);
        g.setColour(Palette::gridLine);
        g.drawRoundedRectangle(deck, 7.0f, 1.0f);

        // Live OUT meter on the right
        auto drawMeter = [&](juce::Rectangle<float> r, float level, const char* lbl)
        {
            g.setColour(Palette::tone(0xff14161a));
            g.fillRoundedRectangle(r, 3.0f);
            const float norm = std::clamp(std::sqrt(std::clamp(level, 0.0f, 1.5f) / 1.15f), 0.0f, 1.0f);
            const float fillH = r.getHeight() * norm;
            if (fillH > 1.0f)
            {
                const juce::Colour col = (level > 1.0f) ? juce::Colour(0xffef4444) : accent;
                g.setColour(col.withAlpha(0.85f));
                g.fillRoundedRectangle(r.withTop(r.getBottom() - fillH), 2.5f);
            }
            g.setColour(Palette::textDim);
            g.setFont(Typography::micro(true));
            g.drawText(lbl, static_cast<int>(r.getX()) - 4, static_cast<int>(r.getBottom()) + 2,
                       static_cast<int>(r.getWidth()) + 8, 12, juce::Justification::centred, false);
        };

        const float meterTop = deck.getY() + 6.0f;
        const float meterH = std::max(30.0f, deck.getHeight() - 22.0f);
        drawMeter({deck.getRight() + 10.0f, meterTop, 8.0f, meterH}, smoothedIn_, "IN");
        drawMeter({deck.getRight() + 24.0f, meterTop, 8.0f, meterH}, smoothedOut_, "OUT");
    }

    void resized() override
    {
        resetBtn_.setBounds(getWidth() - 68, 9, 56, 22);

        auto presetRow = getLocalBounds().withTrimmedTop(46).removeFromTop(26).reduced(12, 0);
        presetLabel_.setBounds(presetRow.removeFromLeft(48));
        presetRow.removeFromLeft(4);
        deletePresetBtn_.setBounds(presetRow.removeFromRight(42));
        presetRow.removeFromRight(4);
        savePresetBtn_.setBounds(presetRow.removeFromRight(50));
        presetRow.removeFromRight(6);
        clearSampleBtn_.setBounds(presetRow.removeFromRight(50));
        presetRow.removeFromRight(4);
        loadSampleBtn_.setBounds(presetRow.removeFromRight(104));
        presetRow.removeFromRight(8);
        presetCombo_.setBounds(presetRow);

        waveRect_ = getLocalBounds().withTrimmedTop(80).removeFromTop(92).reduced(12, 0);
        deckRect_ = getLocalBounds().withTrimmedTop(180).reduced(12, 8).withTrimmedRight(36);

        auto inner = deckRect_.reduced(6, 8);
        if (knobs_.empty())
            return;
        const int slotW = inner.getWidth() / static_cast<int>(knobs_.size());
        for (auto& k : knobs_)
        {
            auto col = inner.removeFromLeft(slotW);
            k->nameLabel.setBounds(col.removeFromTop(18));
            k->valueLabel.setBounds(col.removeFromBottom(18));
            k->slider.setBounds(col.reduced(2, 2));
        }
    }

private:
    struct KnobSlot
    {
        BuiltInParamSpec spec;
        juce::AudioParameterFloat* param = nullptr;
        bool isRootNote = false;
        juce::Slider slider;
        juce::Label nameLabel;
        juce::Label valueLabel;

        void updateValueLabel()
        {
            const double v = slider.getValue();
            if (isRootNote)
            {
                valueLabel.setText(midiNoteName(static_cast<int>(std::llround(v))), juce::dontSendNotification);
                return;
            }
            if (!spec.choiceLabels.empty())
            {
                const int idx = std::clamp(static_cast<int>(std::llround(v)),
                                           0, static_cast<int>(spec.choiceLabels.size()) - 1);
                valueLabel.setText(spec.choiceLabels[static_cast<std::size_t>(idx)], juce::dontSendNotification);
                return;
            }
            juce::String txt = juce::String(v, spec.decimals);
            if (spec.unit != nullptr && spec.unit[0] != '\0')
                txt += " " + juce::String(spec.unit);
            valueLabel.setText(txt, juce::dontSendNotification);
        }
    };

    void syncSlidersFromParams()
    {
        for (auto& k : knobs_)
        {
            if (k->param != nullptr)
                k->slider.setValue(k->param->get(), juce::dontSendNotification);
            k->updateValueLabel();
        }
    }

    void refreshPresetList()
    {
        updatingPresets_ = true;
        presetCombo_.clear(juce::dontSendNotification);
        presetNames_ = plugin_.availablePresetNames();
        presetCombo_.addItem("Default", 1);
        int selectedId = 1;
        for (int i = 0; i < presetNames_.size(); ++i)
        {
            const int id = i + 2;
            presetCombo_.addItem(presetNames_[i], id);
            if (presetNames_[i] == plugin_.currentPresetName())
                selectedId = id;
        }
        presetCombo_.setSelectedId(selectedId, juce::dontSendNotification);
        updatingPresets_ = false;
        updatePresetButtons();
    }

    void updatePresetButtons()
    {
        deletePresetBtn_.setEnabled(presetCombo_.getSelectedId() >= 2);
    }

    void browseForSample()
    {
        fileChooser_ = std::make_unique<juce::FileChooser>(
            "Load Sample into Trami Sampler",
            juce::File::getSpecialLocation(juce::File::userMusicDirectory),
            "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3", true);
        juce::Component::SafePointer<TramiSamplerEditor> safeThis(this);
        fileChooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safeThis](const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (safeThis != nullptr && f.existsAsFile())
                {
                    safeThis->plugin_.loadSampleFile(f);
                    safeThis->repaint();
                }
            });
    }

    void promptSavePreset()
    {
        auto* aw = new juce::AlertWindow("Save Preset",
                                         "Enter a name for this Trami Sampler preset:",
                                         juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor("name", plugin_.currentPresetName(), "Preset Name:");
        aw->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        if (auto* ed = aw->getTextEditor("name"))
            ed->selectAll();

        juce::Component::SafePointer<TramiSamplerEditor> safeThis(this);
        aw->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, aw](int result)
        {
            if (result == 1 && safeThis != nullptr)
            {
                const juce::String name = aw->getTextEditorContents("name").trim();
                if (name.isNotEmpty() && !name.equalsIgnoreCase("Default"))
                {
                    safeThis->plugin_.saveUserPreset(name);
                    safeThis->refreshPresetList();
                }
            }
            delete aw;
        }), false);
    }

    void promptDeletePreset()
    {
        const int selId = presetCombo_.getSelectedId();
        if (selId < 2)
            return;
        const int idx = selId - 2;
        if (idx < 0 || idx >= presetNames_.size())
            return;
        const juce::String targetName = presetNames_[idx];

        juce::Component::SafePointer<TramiSamplerEditor> safeThis(this);
        juce::AlertWindow::showOkCancelBox(
            juce::MessageBoxIconType::WarningIcon,
            "Delete Preset",
            "Delete saved preset \"" + targetName + "\"?",
            "Delete",
            "Cancel",
            this,
            juce::ModalCallbackFunction::create([safeThis, targetName](int result)
            {
                if (result == 1 && safeThis != nullptr)
                {
                    safeThis->plugin_.deleteUserPreset(targetName);
                    safeThis->refreshPresetList();
                }
            }));
    }

    void timerCallback() override
    {
        const float inP = plugin_.inputPeak();
        const float outP = plugin_.outputPeak();
        smoothedIn_ = std::max(inP, smoothedIn_ * 0.80f);
        smoothedOut_ = std::max(outP, smoothedOut_ * 0.80f);
        if (smoothedIn_ < 0.001f) smoothedIn_ = 0.0f;
        if (smoothedOut_ < 0.001f) smoothedOut_ = 0.0f;
        repaint(getWidth() - 52, 178, 52, getHeight() - 178);

        const float ph = plugin_.activePlayheadNorm();
        if (ph >= 0.0f || lastPlayhead_ >= 0.0f)
        {
            lastPlayhead_ = ph;
            repaint(waveRect_);
        }
    }

    TramiSamplerInstrument& plugin_;
    juce::TextButton resetBtn_;
    juce::Label presetLabel_;
    juce::ComboBox presetCombo_;
    juce::TextButton savePresetBtn_;
    juce::TextButton deletePresetBtn_;
    juce::TextButton loadSampleBtn_;
    juce::TextButton clearSampleBtn_;
    juce::StringArray presetNames_;
    bool updatingPresets_ = false;
    bool dragHover_ = false;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    juce::Rectangle<int> waveRect_;
    juce::Rectangle<int> deckRect_;
    std::vector<std::unique_ptr<KnobSlot>> knobs_;
    float smoothedIn_ = 0.0f;
    float smoothedOut_ = 0.0f;
    float lastPlayhead_ = -1.0f;
};

} // namespace

// ============================================================================
// TramiSamplerInstrument Implementation
// ============================================================================
BuiltInFxMeta TramiSamplerInstrument::meta() noexcept
{
    return {"builtin://trami-sampler", "Trami Sampler", "Sampler", 0xff38bdf8, true};
}

TramiSamplerInstrument::TramiSamplerInstrument()
    : BuiltInEffectPlugin(meta(), {
          {"root",    "Root",    "",   24.0f, 96.0f,     60.0f, 1.0f,  0},
          {"start",   "Start",   "%",   0.0f, 95.0f,      0.0f, 1.0f,  1},
          {"end",     "End",     "%",   5.0f, 100.0f,   100.0f, 1.0f,  1},
          {"loop",    "Loop",    "",    0.0f, 1.0f,       0.0f, 1.0f,  0, {"One-Shot", "Loop"}},
          {"cutoff",  "Cutoff",  "Hz", 100.0f, 20000.0f, 20000.0f, 0.30f, 0},
          {"reso",    "Reso",    "%",   0.0f, 90.0f,      0.0f, 1.0f,  0},
          {"attack",  "Attack",  "ms",  0.0f, 2000.0f,    2.0f, 0.35f, 1},
          {"release", "Release", "ms", 10.0f, 4000.0f,  180.0f, 0.35f, 0},
          {"mode",    "Mode",    "",    0.0f, 1.0f,       0.0f, 1.0f,  0, {"Poly", "Mono"}},
          {"gain",    "Gain",    "dB", -18.0f, 12.0f,     0.0f, 1.0f,  1},
      })
{
}

bool TramiSamplerInstrument::loadSampleFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    // Cap at 60 seconds at source sample rate to keep memory reasonable for a one-shot/melodic sampler
    const int maxSamples = static_cast<int>(std::min<juce::int64>(
        reader->lengthInSamples, static_cast<juce::int64>(std::max(8000.0, reader->sampleRate) * 60.0)));
    const int numCh = std::max(1, static_cast<int>(reader->numChannels));

    juce::AudioBuffer<float> tmp(numCh, maxSamples);
    if (!reader->read(&tmp, 0, maxSamples, 0, true, numCh > 1))
        return false;

    auto buf = std::make_shared<SampleBuffer>();
    buf->sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
    buf->filePath = file.getFullPathName();
    buf->displayName = file.getFileName();
    buf->left.assign(tmp.getReadPointer(0), tmp.getReadPointer(0) + maxSamples);
    if (numCh > 1)
        buf->right.assign(tmp.getReadPointer(1), tmp.getReadPointer(1) + maxSamples);
    else
        buf->right = buf->left;

    {
        const juce::SpinLock::ScopedLockType lk(sampleLock_);
        sample_ = std::move(buf);
    }
    resetDsp();
    return true;
}

void TramiSamplerInstrument::clearSample()
{
    {
        const juce::SpinLock::ScopedLockType lk(sampleLock_);
        sample_.reset();
    }
    resetDsp();
}

std::shared_ptr<const TramiSamplerInstrument::SampleBuffer> TramiSamplerInstrument::currentSample() const
{
    const juce::SpinLock::ScopedLockType lk(sampleLock_);
    return sample_;
}

juce::AudioProcessorEditor* TramiSamplerInstrument::createEditor()
{
    return new TramiSamplerEditor(*this);
}

void TramiSamplerInstrument::getStateInformation(juce::MemoryBlock& destData)
{
    juce::XmlElement xml("TramiBuiltInFxState");
    xml.setAttribute("id", fxMeta().identifier);
    if (currentPresetName().isNotEmpty())
        xml.setAttribute("presetName", currentPresetName());
    if (auto smp = currentSample(); smp != nullptr && smp->filePath.isNotEmpty())
        xml.setAttribute("samplePath", smp->filePath);

    const auto& specs = paramSpecs();
    for (std::size_t i = 0; i < specs.size(); ++i)
    {
        if (auto* p = paramAt(i))
            xml.setAttribute(specs[i].id, static_cast<double>(p->get()));
    }
    copyXmlToBinary(xml, destData);
}

void TramiSamplerInstrument::setStateInformation(const void* data, int sizeInBytes)
{
    BuiltInEffectPlugin::setStateInformation(data, sizeInBytes);
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        const juce::String path = xml->getStringAttribute("samplePath");
        if (path.isNotEmpty())
        {
            const juce::File f(path);
            if (f.existsAsFile())
                loadSampleFile(f);
        }
    }
}

bool TramiSamplerInstrument::saveUserPreset(const juce::String& presetName, const juce::File& customDir)
{
    if (!BuiltInEffectPlugin::saveUserPreset(presetName, customDir))
        return false;

    auto smp = currentSample();
    if (smp == nullptr || smp->filePath.isEmpty())
        return true;

    const juce::File dir = (customDir != juce::File{}) ? customDir : presetDirectoryForPlugin(fxMeta().identifier);
    const juce::File targetFile = dir.getChildFile(juce::File::createLegalFileName(presetName.trim()) + ".json");
    if (auto parsed = juce::JSON::parse(targetFile); parsed.isObject())
    {
        if (auto* obj = parsed.getDynamicObject())
        {
            obj->setProperty("samplePath", smp->filePath);
            targetFile.replaceWithText(juce::JSON::toString(parsed, false));
        }
    }
    return true;
}

bool TramiSamplerInstrument::loadUserPreset(const juce::String& presetName, const juce::File& customDir)
{
    if (!BuiltInEffectPlugin::loadUserPreset(presetName, customDir))
        return false;

    const juce::File dir = (customDir != juce::File{}) ? customDir : presetDirectoryForPlugin(fxMeta().identifier);
    const juce::File targetFile = dir.getChildFile(juce::File::createLegalFileName(presetName.trim()) + ".json");
    if (auto parsed = juce::JSON::parse(targetFile); parsed.isObject())
    {
        const juce::String path = parsed.getProperty("samplePath", "").toString();
        if (path.isNotEmpty())
        {
            const juce::File f(path);
            if (f.existsAsFile())
                loadSampleFile(f);
        }
    }
    return true;
}

void TramiSamplerInstrument::prepareDsp(double sr, int)
{
    currentSampleRate_ = std::max(8000.0, sr);
    resetDsp();
}

void TramiSamplerInstrument::resetDsp()
{
    for (auto& v : voices_)
        v = Voice{};
    sustainHeld_ = false;
    pitchBendSemis_ = 0.0;
    playheadNorm_.store(-1.0f, std::memory_order_relaxed);
}

void TramiSamplerInstrument::processDsp(float* left, float* right, int numSamples)
{
    juce::MidiBuffer empty;
    processDspWithMidi(left, right, numSamples, empty);
}

void TramiSamplerInstrument::processDspWithMidi(float* left, float* right, int numSamples, const juce::MidiBuffer& midi)
{
    std::fill(left, left + numSamples, 0.0f);
    std::fill(right, right + numSamples, 0.0f);

    std::shared_ptr<const SampleBuffer> smp;
    {
        const juce::SpinLock::ScopedTryLockType lk(sampleLock_);
        if (!lk.isLocked())
            return;
        smp = sample_;
    }
    if (smp == nullptr || smp->left.size() < 2)
    {
        playheadNorm_.store(-1.0f, std::memory_order_relaxed);
        return;
    }

    const int totalFrames = static_cast<int>(smp->left.size());
    const float rootNote = std::clamp(paramValue(0), 24.0f, 96.0f);
    const float startNorm = std::clamp(paramValue(1) * 0.01f, 0.0f, 0.95f);
    const float endNorm = std::clamp(paramValue(2) * 0.01f, startNorm + 0.01f, 1.0f);
    const bool loopEnabled = static_cast<int>(std::llround(paramValue(3))) >= 1;
    const float cutoffHz = std::clamp(paramValue(4), 100.0f, static_cast<float>(currentSampleRate_ * 0.45));
    const float reso = std::clamp(paramValue(5) * 0.01f, 0.0f, 0.90f);
    const float attSec = std::max(0.0005f, paramValue(6) * 0.001f);
    const float relSec = std::max(0.01f, paramValue(7) * 0.001f);
    const bool monoMode = static_cast<int>(std::llround(paramValue(8))) >= 1;
    const float outGain = dbToLinear(paramValue(9)) * 0.65f;

    const int startIdx = std::clamp(static_cast<int>(std::floor(startNorm * (totalFrames - 1))), 0, totalFrames - 2);
    const int endIdx = std::clamp(static_cast<int>(std::ceil(endNorm * (totalFrames - 1))), startIdx + 1, totalFrames - 1);
    const double loopLen = static_cast<double>(endIdx - startIdx);

    const float sr = static_cast<float>(currentSampleRate_);
    const float attInc = 1.0f / std::max(1.0f, attSec * sr);
    const float relMul = std::exp(-5.0f / std::max(1.0f, relSec * sr));
    const double rateScale = smp->sampleRate / currentSampleRate_;

    const bool filterActive = (cutoffHz < sr * 0.43f || reso > 0.02f);
    const float k = 2.0f * (1.0f - reso * 0.90f);
    const float g = std::tan(static_cast<float>(kPi) * cutoffHz / sr);
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    float newestPlayhead = -1.0f;
    std::uint64_t newestAge = 0;

    auto renderSpan = [&](int start, int end)
    {
        for (int i = start; i < end; ++i)
        {
            float sumL = 0.0f;
            float sumR = 0.0f;

            for (auto& v : voices_)
            {
                if (!v.active)
                    continue;

                if (v.stage == Stage::Attack)
                {
                    v.env += attInc;
                    if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Stage::Sustain; }
                }
                else if (v.stage == Stage::Release)
                {
                    v.env *= relMul;
                    if (v.env < 1e-4f) { v.active = false; continue; }
                }

                if (v.pos >= static_cast<double>(endIdx))
                {
                    if (loopEnabled && loopLen > 1.0)
                    {
                        v.pos = static_cast<double>(startIdx) + std::fmod(v.pos - static_cast<double>(startIdx), loopLen);
                    }
                    else
                    {
                        v.active = false;
                        continue;
                    }
                }

                float sL = hermiteSample(smp->left, v.pos, startIdx, endIdx);
                float sR = hermiteSample(smp->right, v.pos, startIdx, endIdx);

                if (filterActive)
                {
                    const float v3L = sL - v.ic2L;
                    const float v1L = a1 * v.ic1L + a2 * v3L;
                    const float v2L = v.ic2L + a2 * v.ic1L + a3 * v3L;
                    v.ic1L = 2.0f * v1L - v.ic1L;
                    v.ic2L = 2.0f * v2L - v.ic2L;
                    sL = v2L;

                    const float v3R = sR - v.ic2R;
                    const float v1R = a1 * v.ic1R + a2 * v3R;
                    const float v2R = v.ic2R + a2 * v.ic1R + a3 * v3R;
                    v.ic1R = 2.0f * v1R - v.ic1R;
                    v.ic2R = 2.0f * v2R - v.ic2R;
                    sR = v2R;
                }

                const float amp = v.env * v.velocity;
                sumL += sL * amp;
                sumR += sR * amp;

                const double pitchSemi = static_cast<double>(v.note) - static_cast<double>(rootNote) + pitchBendSemis_;
                const double inc = std::pow(2.0, pitchSemi / 12.0) * rateScale;
                v.pos += inc;

                if (v.age >= newestAge)
                {
                    newestAge = v.age;
                    newestPlayhead = static_cast<float>(v.pos / static_cast<double>(totalFrames - 1));
                }
            }

            left[i]  = sumL * outGain;
            right[i] = sumR * outGain;
        }
    };

    int cursor = 0;
    for (const auto metadata : midi)
    {
        const int samplePos = std::clamp(metadata.samplePosition, cursor, numSamples);
        if (samplePos > cursor)
        {
            renderSpan(cursor, samplePos);
            cursor = samplePos;
        }
        handleMidiMessage(metadata.getMessage(), monoMode, static_cast<double>(startIdx));
    }
    if (cursor < numSamples)
        renderSpan(cursor, numSamples);

    playheadNorm_.store(newestPlayhead, std::memory_order_relaxed);
}

void TramiSamplerInstrument::handleMidiMessage(const juce::MidiMessage& msg, bool monoMode, double startFrame) noexcept
{
    if (msg.isNoteOn() && msg.getVelocity() > 0)
    {
        const int note = msg.getNoteNumber();
        const float vel = msg.getFloatVelocity();

        if (monoMode)
        {
            for (auto& v : voices_)
                if (v.active)
                    v.stage = Stage::Release;
        }

        Voice* slot = nullptr;
        for (auto& v : voices_)
        {
            if (!v.active || (v.note == note && v.stage == Stage::Release))
            {
                slot = &v;
                break;
            }
        }
        if (slot == nullptr)
        {
            slot = &voices_[0];
            for (auto& v : voices_)
                if (v.age < slot->age)
                    slot = &v;
        }
        slot->active = true;
        slot->heldBySustain = false;
        slot->note = note;
        slot->velocity = vel;
        slot->stage = Stage::Attack;
        slot->env = 0.0f;
        slot->pos = startFrame;
        slot->ic1L = slot->ic2L = slot->ic1R = slot->ic2R = 0.0f;
        slot->age = ++voiceAge_;
    }
    else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
    {
        const int note = msg.getNoteNumber();
        for (auto& v : voices_)
        {
            if (v.active && v.note == note && v.stage != Stage::Release)
            {
                if (sustainHeld_)
                    v.heldBySustain = true;
                else
                    v.stage = Stage::Release;
            }
        }
    }
    else if (msg.isSustainPedalOn())
    {
        sustainHeld_ = true;
    }
    else if (msg.isSustainPedalOff())
    {
        sustainHeld_ = false;
        for (auto& v : voices_)
            if (v.active && v.heldBySustain)
            {
                v.heldBySustain = false;
                v.stage = Stage::Release;
            }
    }
    else if (msg.isPitchWheel())
    {
        pitchBendSemis_ = (static_cast<double>(msg.getPitchWheelValue() - 8192) / 8192.0) * 2.0;
    }
    else if (msg.isAllNotesOff() || msg.isAllSoundOff())
    {
        sustainHeld_ = false;
        for (auto& v : voices_)
            if (v.active)
                v.stage = Stage::Release;
    }
}

} // namespace trami
