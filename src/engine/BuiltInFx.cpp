#include "engine/BuiltInFx.h"
#include "engine/BuiltInFxPack.h"
#include "engine/TramiSampler.h"
#include "ui/TramiLookAndFeel.h"
#include "ui/VirtualMidiKeyboardWindow.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace trami
{

namespace
{

constexpr double kPi = 3.14159265358979323846;

inline float dbToLinear(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

inline float linearToDb(float lin) noexcept
{
    return (lin > 1e-6f) ? (20.0f * std::log10(lin)) : -120.0f;
}

struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    void reset() noexcept { z1 = z2 = 0.0; }

    float process(float x) noexcept
    {
        const double in = static_cast<double>(x);
        const double out = b0 * in + z1;
        z1 = b1 * in - a1 * out + z2;
        z2 = b2 * in - a2 * out;
        return static_cast<float>(out);
    }

    void setLowShelf(double sr, double freq, double gainDb, double slope = 0.707) noexcept
    {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
        const double cosW = std::cos(w0);
        const double sinW = std::sin(w0);
        const double alpha = sinW / 2.0 * std::sqrt((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

        const double a0 = (A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha;
        b0 = (A * ((A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha)) / a0;
        b1 = (2.0 * A * ((A - 1.0) - (A + 1.0) * cosW)) / a0;
        b2 = (A * ((A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha)) / a0;
        a1 = (-2.0 * ((A - 1.0) + (A + 1.0) * cosW)) / a0;
        a2 = ((A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha) / a0;
    }

    void setHighShelf(double sr, double freq, double gainDb, double slope = 0.707) noexcept
    {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
        const double cosW = std::cos(w0);
        const double sinW = std::sin(w0);
        const double alpha = sinW / 2.0 * std::sqrt((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        const double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;

        const double a0 = (A + 1.0) - (A - 1.0) * cosW + twoSqrtAAlpha;
        b0 = (A * ((A + 1.0) + (A - 1.0) * cosW + twoSqrtAAlpha)) / a0;
        b1 = (-2.0 * A * ((A - 1.0) + (A + 1.0) * cosW)) / a0;
        b2 = (A * ((A + 1.0) + (A - 1.0) * cosW - twoSqrtAAlpha)) / a0;
        a1 = (2.0 * ((A - 1.0) - (A + 1.0) * cosW)) / a0;
        a2 = ((A + 1.0) - (A - 1.0) * cosW - twoSqrtAAlpha) / a0;
    }

    void setPeak(double sr, double freq, double gainDb, double q = 1.0) noexcept
    {
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * kPi * std::clamp(freq, 20.0, sr * 0.45) / sr;
        const double cosW = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * std::max(0.1, q));

        const double a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0;
        b1 = (-2.0 * cosW) / a0;
        b2 = (1.0 - alpha * A) / a0;
        a1 = (-2.0 * cosW) / a0;
        a2 = (1.0 - alpha / A) / a0;
    }
};

// ============================================================================
// Shared TramiLoop-styled Editor for all Built-in Stock Effects
// ============================================================================
class BuiltInFxEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BuiltInFxEditor(BuiltInEffectPlugin& plugin)
        : juce::AudioProcessorEditor(&plugin), plugin_(plugin)
    {
        const auto& specs = plugin_.paramSpecs();
        const int numParams = static_cast<int>(specs.size());
        const juce::Colour accent(plugin_.fxMeta().accentArgb);

        resetBtn_.setButtonText("Reset");
        resetBtn_.setTooltip("Reset all parameters to default");
        resetBtn_.setWantsKeyboardFocus(false);
        resetBtn_.onClick = [this]()
        {
            plugin_.resetAllParametersToDefault();
            syncSlidersFromParams();
            refreshPresetList();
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
            }
            else if (selId >= 2)
            {
                const int idx = selId - 2;
                if (idx >= 0 && idx < presetNames_.size())
                {
                    if (plugin_.loadUserPreset(presetNames_[idx]))
                        syncSlidersFromParams();
                    updatePresetButtons();
                }
            }
        };
        addAndMakeVisible(presetCombo_);

        savePresetBtn_.setButtonText("Save");
        savePresetBtn_.setTooltip("Save current settings as a reusable user preset");
        savePresetBtn_.setWantsKeyboardFocus(false);
        savePresetBtn_.onClick = [this]() { promptSavePreset(); };
        addAndMakeVisible(savePresetBtn_);

        deletePresetBtn_.setButtonText("Del");
        deletePresetBtn_.setTooltip("Delete the selected user preset");
        deletePresetBtn_.setWantsKeyboardFocus(false);
        deletePresetBtn_.onClick = [this]() { promptDeletePreset(); };
        addAndMakeVisible(deletePresetBtn_);

        knobs_.reserve(specs.size());
        for (std::size_t i = 0; i < specs.size(); ++i)
        {
            const auto& sp = specs[i];
            auto knob = std::make_unique<KnobSlot>();
            knob->spec = sp;
            knob->param = plugin_.paramAt(i);

            knob->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            knob->slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            knob->slider.setWantsKeyboardFocus(false);
            const double interval = sp.choiceLabels.empty() ? 0.0 : 1.0;
            knob->slider.setRange(sp.minVal, sp.maxVal, interval);
            if (sp.choiceLabels.empty() && std::abs(sp.skew - 1.0f) > 0.001f)
                knob->slider.setSkewFactor(sp.skew);
            knob->slider.setDoubleClickReturnValue(true, sp.defaultVal);
            knob->slider.setColour(juce::Slider::rotarySliderFillColourId, accent);
            knob->slider.setColour(juce::Slider::thumbColourId, Palette::ink());
            knob->slider.setColour(juce::Slider::rotarySliderOutlineColourId, Palette::gridLine);
            knob->slider.setTooltip(juce::String(sp.name) + " (double-click to reset)");

            auto* rawKnob = knob.get();
            knob->slider.onValueChange = [rawKnob]()
            {
                if (rawKnob->param != nullptr)
                {
                    const float val = static_cast<float>(rawKnob->slider.getValue());
                    rawKnob->param->setValueNotifyingHost(rawKnob->param->convertTo0to1(val));
                }
                rawKnob->updateValueLabel();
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

        const int width = std::max(400, numParams * 84 + 68);
        setSize(width, 228);
        setWantsKeyboardFocus(true);
        startTimerHz(25);
    }

    ~BuiltInFxEditor() override
    {
        stopTimer();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto mods = key.getModifiers();
        if (!mods.isCommandDown() && !mods.isCtrlDown() && !mods.isAltDown())
        {
            if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr && vkb->isVisible())
            {
                if (vkb->handleForwardedKeyPressed(key))
                    return true;
            }
        }
        return juce::AudioProcessorEditor::keyPressed(key);
    }

    bool keyStateChanged(bool isKeyDown) override
    {
        if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr && vkb->isVisible())
        {
            if (vkb->handleForwardedKeyStateChanged(isKeyDown))
                return true;
        }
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

        // Category & Built-in badge
        const juce::String badge = juce::String(plugin_.fxMeta().category).toUpperCase() + "  |  BUILT-IN";
        g.setFont(Typography::micro(true));
        const int badgeW = std::max(96, static_cast<int>(badge.length()) * 6 + 14);
        const auto badgeRect = juce::Rectangle<float>(static_cast<float>(b.getWidth() - 78 - badgeW), 12.0f,
                                                      static_cast<float>(badgeW), 18.0f);
        g.setColour(accent.withAlpha(0.18f));
        g.fillRoundedRectangle(badgeRect, 4.0f);
        g.setColour(accent.withAlpha(0.60f));
        g.drawRoundedRectangle(badgeRect, 4.0f, 1.0f);
        g.setColour(accent);
        g.drawText(badge, badgeRect.toNearestInt(), juce::Justification::centred, false);

        // Subtle recessed control deck
        const auto deck = b.withTrimmedTop(82).reduced(12, 8).withTrimmedRight(36).toFloat();
        g.setColour(Palette::surface);
        g.fillRoundedRectangle(deck, 7.0f);
        g.setColour(Palette::gridLine);
        g.drawRoundedRectangle(deck, 7.0f, 1.0f);

        // Compact live IN / OUT meters on the right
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
        presetCombo_.setBounds(presetRow);

        auto deck = getLocalBounds().withTrimmedTop(82).reduced(12, 8).withTrimmedRight(36).reduced(8, 8);
        if (knobs_.empty())
            return;

        const int slotW = deck.getWidth() / static_cast<int>(knobs_.size());
        for (auto& k : knobs_)
        {
            auto col = deck.removeFromLeft(slotW);
            k->nameLabel.setBounds(col.removeFromTop(18));
            k->valueLabel.setBounds(col.removeFromBottom(18));
            k->slider.setBounds(col.reduced(4, 2));
        }
    }

private:
    struct KnobSlot
    {
        BuiltInParamSpec spec;
        juce::AudioParameterFloat* param = nullptr;
        juce::Slider slider;
        juce::Label nameLabel;
        juce::Label valueLabel;

        void updateValueLabel()
        {
            const double v = slider.getValue();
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

    void promptSavePreset()
    {
        auto* aw = new juce::AlertWindow("Save Preset",
                                         "Enter a name for this " + juce::String(plugin_.fxMeta().name) + " preset:",
                                         juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor("name", plugin_.currentPresetName(), "Preset Name:");
        aw->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        if (auto* ed = aw->getTextEditor("name"))
            ed->selectAll();

        juce::Component::SafePointer<BuiltInFxEditor> safeThis(this);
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

        juce::Component::SafePointer<BuiltInFxEditor> safeThis(this);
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
        repaint(getWidth() - 52, 80, 52, getHeight() - 80);
    }

    BuiltInEffectPlugin& plugin_;
    juce::TextButton resetBtn_;
    juce::Label presetLabel_;
    juce::ComboBox presetCombo_;
    juce::TextButton savePresetBtn_;
    juce::TextButton deletePresetBtn_;
    juce::StringArray presetNames_;
    bool updatingPresets_ = false;
    std::vector<std::unique_ptr<KnobSlot>> knobs_;
    float smoothedIn_ = 0.0f;
    float smoothedOut_ = 0.0f;
};

// ============================================================================
// 1. Trami EQ (3-Band Shelf + Sweepable Mid Bell + Output)
// ============================================================================
class TramiEqEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-eq", "Trami EQ", "EQ", 0xff38bdf8};
    }

    TramiEqEffect()
        : BuiltInEffectPlugin(meta(), {
              {"lowGain",  "Low",      "dB", -12.0f, 12.0f,   0.0f, 1.0f, 1},
              {"midGain",  "Mid",      "dB", -12.0f, 12.0f,   0.0f, 1.0f, 1},
              {"midFreq",  "Mid Freq", "Hz", 250.0f, 6000.0f, 1000.0f, 0.4f, 0},
              {"highGain", "High",     "dB", -12.0f, 12.0f,   0.0f, 1.0f, 1},
              {"output",   "Output",   "dB", -12.0f, 12.0f,   0.0f, 1.0f, 1},
          })
    {
    }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        resetDsp();
    }

    void resetDsp() override
    {
        lowL_.reset(); lowR_.reset();
        midL_.reset(); midR_.reset();
        highL_.reset(); highR_.reset();
    }

    void processDsp(float* L, float* R, int numSamples) override
    {
        const float lowDb = paramValue(0);
        const float midDb = paramValue(1);
        const float midFreq = paramValue(2);
        const float highDb = paramValue(3);
        const float outGain = dbToLinear(paramValue(4));

        lowL_.setLowShelf(currentSampleRate_, 100.0, lowDb);
        lowR_.setLowShelf(currentSampleRate_, 100.0, lowDb);
        midL_.setPeak(currentSampleRate_, midFreq, midDb, 1.0);
        midR_.setPeak(currentSampleRate_, midFreq, midDb, 1.0);
        highL_.setHighShelf(currentSampleRate_, 8000.0, highDb);
        highR_.setHighShelf(currentSampleRate_, 8000.0, highDb);

        for (int i = 0; i < numSamples; ++i)
        {
            L[i] = highL_.process(midL_.process(lowL_.process(L[i]))) * outGain;
            R[i] = highR_.process(midR_.process(lowR_.process(R[i]))) * outGain;
        }
    }

private:
    Biquad lowL_, lowR_, midL_, midR_, highL_, highR_;
};

// ============================================================================
// 2. Trami Compressor (Stereo VCA Dynamics)
// ============================================================================
class TramiCompEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-comp", "Trami Compressor", "Dynamics", 0xfff59e0b};
    }

    TramiCompEffect()
        : BuiltInEffectPlugin(meta(), {
              {"thresh",  "Threshold", "dB", -40.0f,  0.0f, -16.0f, 1.0f, 1},
              {"ratio",   "Ratio",     ":1",   1.0f, 12.0f,   4.0f, 0.5f, 1},
              {"attack",  "Attack",    "ms",   1.0f, 100.0f, 10.0f, 0.4f, 1},
              {"release", "Release",   "ms",  20.0f, 500.0f, 120.0f, 0.5f, 0},
              {"makeup",  "Makeup",    "dB",   0.0f,  18.0f,   0.0f, 1.0f, 1},
              {"mix",     "Mix",       "%",    0.0f, 100.0f, 100.0f, 1.0f, 0},
          })
    {
    }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        resetDsp();
    }

    void resetDsp() override { env_ = 0.0f; }

    void processDsp(float* L, float* R, int numSamples) override
    {
        const float threshDb = paramValue(0);
        const float ratio = std::max(1.0f, paramValue(1));
        const float attSec = std::max(0.001f, paramValue(2) * 0.001f);
        const float relSec = std::max(0.010f, paramValue(3) * 0.001f);
        const float makeup = dbToLinear(paramValue(4));
        const float wet = std::clamp(paramValue(5) * 0.01f, 0.0f, 1.0f);
        const float dry = 1.0f - wet;

        const float attCoeff = std::exp(-1.0f / (attSec * static_cast<float>(currentSampleRate_)));
        const float relCoeff = std::exp(-1.0f / (relSec * static_cast<float>(currentSampleRate_)));

        for (int i = 0; i < numSamples; ++i)
        {
            const float det = std::max(std::abs(L[i]), std::abs(R[i]));
            const float coeff = (det > env_) ? attCoeff : relCoeff;
            env_ = coeff * env_ + (1.0f - coeff) * det;

            const float envDb = linearToDb(env_);
            float gainDb = 0.0f;
            if (envDb > threshDb)
                gainDb = (threshDb - envDb) * (1.0f - 1.0f / ratio);

            const float g = dbToLinear(gainDb) * makeup;
            L[i] = L[i] * dry + (L[i] * g) * wet;
            R[i] = R[i] * dry + (R[i] * g) * wet;
        }
    }

private:
    float env_ = 0.0f;
};

// ============================================================================
// 3. Trami Reverb (Stereo Room/Hall Reverb)
// ============================================================================
class TramiReverbEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-reverb", "Trami Reverb", "Reverb", 0xffa855f7};
    }

    TramiReverbEffect()
        : BuiltInEffectPlugin(meta(), {
              {"size",  "Room Size", "%", 0.0f, 100.0f, 55.0f, 1.0f, 0},
              {"damp",  "Damping",   "%", 0.0f, 100.0f, 45.0f, 1.0f, 0},
              {"width", "Width",     "%", 0.0f, 100.0f, 90.0f, 1.0f, 0},
              {"mix",   "Mix",       "%", 0.0f, 100.0f, 28.0f, 1.0f, 0},
          })
    {
    }

    double getTailLengthSeconds() const override { return 3.0; }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        reverb_.setSampleRate(currentSampleRate_);
        reverb_.reset();
    }

    void resetDsp() override { reverb_.reset(); }

    void processDsp(float* L, float* R, int numSamples) override
    {
        juce::Reverb::Parameters p;
        p.roomSize = std::clamp(paramValue(0) * 0.01f, 0.0f, 1.0f);
        p.damping = std::clamp(paramValue(1) * 0.01f, 0.0f, 1.0f);
        p.width = std::clamp(paramValue(2) * 0.01f, 0.0f, 1.0f);
        const float wet = std::clamp(paramValue(3) * 0.01f, 0.0f, 1.0f);
        p.wetLevel = wet;
        p.dryLevel = 1.0f - wet * 0.65f;
        p.freezeMode = 0.0f;
        reverb_.setParameters(p);
        reverb_.processStereo(L, R, numSamples);
    }

private:
    juce::Reverb reverb_;
};

// ============================================================================
// 4. Trami Delay (Stereo / Ping-Pong Feedback Delay with Tone Filter)
// ============================================================================
class TramiDelayEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-delay", "Trami Delay", "Delay", 0xff14b8a6};
    }

    TramiDelayEffect()
        : BuiltInEffectPlugin(meta(), {
              {"time",     "Time",      "ms",  20.0f, 1200.0f, 320.0f, 0.5f, 0},
              {"feedback", "Feedback",  "%",    0.0f,   90.0f,  38.0f, 1.0f, 0},
              {"tone",     "Tone",      "Hz", 800.0f, 16000.0f, 6500.0f, 0.4f, 0},
              {"pingpong", "Ping-Pong", "%",    0.0f,  100.0f,  35.0f, 1.0f, 0},
              {"mix",      "Mix",       "%",    0.0f,  100.0f,  25.0f, 1.0f, 0},
          })
    {
    }

    double getTailLengthSeconds() const override { return 3.0; }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        const std::size_t maxSamples = static_cast<std::size_t>(currentSampleRate_ * 1.5) + 16;
        bufL_.assign(maxSamples, 0.0f);
        bufR_.assign(maxSamples, 0.0f);
        writePos_ = 0;
        lpL_ = lpR_ = 0.0f;
    }

    void resetDsp() override
    {
        std::fill(bufL_.begin(), bufL_.end(), 0.0f);
        std::fill(bufR_.begin(), bufR_.end(), 0.0f);
        writePos_ = 0;
        lpL_ = lpR_ = 0.0f;
    }

    void processDsp(float* L, float* R, int numSamples) override
    {
        if (bufL_.empty())
            return;

        const std::size_t bufSize = bufL_.size();
        const float delaySamples = std::clamp(paramValue(0) * 0.001f * static_cast<float>(currentSampleRate_),
                                              1.0f, static_cast<float>(bufSize - 2));
        const float fb = std::clamp(paramValue(1) * 0.01f, 0.0f, 0.92f);
        const float toneHz = std::clamp(paramValue(2), 200.0f, static_cast<float>(currentSampleRate_ * 0.45));
        const float pp = std::clamp(paramValue(3) * 0.01f, 0.0f, 1.0f);
        const float wet = std::clamp(paramValue(4) * 0.01f, 0.0f, 1.0f);
        const float dry = 1.0f - wet * 0.5f;

        const float lpAlpha = 1.0f - std::exp(-2.0f * static_cast<float>(kPi) * toneHz / static_cast<float>(currentSampleRate_));

        for (int i = 0; i < numSamples; ++i)
        {
            const float rPos = static_cast<float>(writePos_) - delaySamples;
            const float wrapped = (rPos < 0.0f) ? (rPos + static_cast<float>(bufSize)) : rPos;
            const std::size_t i0 = static_cast<std::size_t>(wrapped) % bufSize;
            const std::size_t i1 = (i0 + 1) % bufSize;
            const float frac = wrapped - std::floor(wrapped);

            const float tapL = bufL_[i0] + frac * (bufL_[i1] - bufL_[i0]);
            const float tapR = bufR_[i0] + frac * (bufR_[i1] - bufR_[i0]);

            lpL_ += lpAlpha * (tapL - lpL_);
            lpR_ += lpAlpha * (tapR - lpR_);

            const float fbL = lpL_ * (1.0f - pp) + lpR_ * pp;
            const float fbR = lpR_ * (1.0f - pp) + lpL_ * pp;

            bufL_[writePos_] = L[i] + fbL * fb;
            bufR_[writePos_] = R[i] + fbR * fb;
            writePos_ = (writePos_ + 1) % bufSize;

            L[i] = L[i] * dry + lpL_ * wet;
            R[i] = R[i] * dry + lpR_ * wet;
        }
    }

private:
    std::vector<float> bufL_;
    std::vector<float> bufR_;
    std::size_t writePos_ = 0;
    float lpL_ = 0.0f;
    float lpR_ = 0.0f;
};

// ============================================================================
// 5. Trami Limiter (Transparent Peak Brickwall Limiter)
// ============================================================================
class TramiLimiterEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-limiter", "Trami Limiter", "Mastering", 0xffef4444};
    }

    TramiLimiterEffect()
        : BuiltInEffectPlugin(meta(), {
              {"drive",   "Drive",   "dB",  0.0f,  18.0f,  0.0f, 1.0f, 1},
              {"ceiling", "Ceiling", "dB", -6.0f,   0.0f, -0.3f, 1.0f, 1},
              {"release", "Release", "ms", 10.0f, 300.0f, 80.0f, 0.5f, 0},
          })
    {
    }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        resetDsp();
    }

    void resetDsp() override { gainEnv_ = 1.0f; }

    void processDsp(float* L, float* R, int numSamples) override
    {
        const float drive = dbToLinear(paramValue(0));
        const float ceiling = dbToLinear(paramValue(1));
        const float relSec = std::max(0.010f, paramValue(2) * 0.001f);
        const float relCoeff = std::exp(-1.0f / (relSec * static_cast<float>(currentSampleRate_)));

        for (int i = 0; i < numSamples; ++i)
        {
            const float xL = L[i] * drive;
            const float xR = R[i] * drive;
            const float peak = std::max(std::abs(xL), std::abs(xR));
            const float targetGain = (peak > ceiling && peak > 1e-6f) ? (ceiling / peak) : 1.0f;

            if (targetGain < gainEnv_)
                gainEnv_ = targetGain; // Instant attack
            else
                gainEnv_ = relCoeff * gainEnv_ + (1.0f - relCoeff) * targetGain;

            L[i] = std::clamp(xL * gainEnv_, -ceiling, ceiling);
            R[i] = std::clamp(xR * gainEnv_, -ceiling, ceiling);
        }
    }

private:
    float gainEnv_ = 1.0f;
};

// ============================================================================
// 6. Trami Synth (16-Voice Polyphonic Virtual Analog Synthesizer)
// ============================================================================
class TramiSynthInstrument final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-synth", "Trami Synth", "Synth", 0xff22d3ee, true};
    }

    TramiSynthInstrument()
        : BuiltInEffectPlugin(meta(), {
              {"wave",    "Wave",      "",   0.0f,     4.0f,    1.0f, 1.0f, 0,
               {"Sine", "Saw", "Square", "Triangle", "SuperSaw"}},
              {"cutoff",  "Cutoff",    "Hz", 120.0f, 16000.0f, 4200.0f, 0.35f, 0},
              {"reso",    "Reso",      "%",  0.0f,    85.0f,   18.0f, 1.0f, 0},
              {"attack",  "Attack",    "ms", 1.0f,  1500.0f,   12.0f, 0.35f, 0},
              {"decay",   "Decay",     "ms", 10.0f, 2000.0f,  260.0f, 0.4f, 0},
              {"sustain", "Sustain",   "%",  0.0f,   100.0f,   72.0f, 1.0f, 0},
              {"release", "Release",   "ms", 10.0f, 3000.0f,  240.0f, 0.4f, 0},
              {"gain",    "Gain",      "dB", -24.0f,   6.0f,   -6.0f, 1.0f, 1},
          })
    {
    }

    double getTailLengthSeconds() const override { return 3.0; }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        resetDsp();
    }

    void resetDsp() override
    {
        for (auto& v : voices_)
            v = Voice{};
        sustainHeld_ = false;
        pitchBendSemis_ = 0.0;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        juce::MidiBuffer empty;
        processDspWithMidi(left, right, numSamples, empty);
    }

    void processDspWithMidi(float* left, float* right, int numSamples, const juce::MidiBuffer& midi) override
    {
        std::fill(left, left + numSamples, 0.0f);
        std::fill(right, right + numSamples, 0.0f);

        const int wave = std::clamp(static_cast<int>(std::llround(paramValue(0))), 0, 4);
        const float cutoffHz = std::clamp(paramValue(1), 80.0f, static_cast<float>(currentSampleRate_ * 0.44));
        const float reso = std::clamp(paramValue(2) * 0.01f, 0.0f, 0.88f);
        const float attSec = std::max(0.001f, paramValue(3) * 0.001f);
        const float decSec = std::max(0.010f, paramValue(4) * 0.001f);
        const float susLvl = std::clamp(paramValue(5) * 0.01f, 0.0f, 1.0f);
        const float relSec = std::max(0.010f, paramValue(6) * 0.001f);
        const float outGain = dbToLinear(paramValue(7)) * 0.35f;

        const float sr = static_cast<float>(currentSampleRate_);
        const float attInc = 1.0f / std::max(1.0f, attSec * sr);
        const float decMul = std::exp(-4.0f / std::max(1.0f, decSec * sr));
        const float relMul = std::exp(-5.0f / std::max(1.0f, relSec * sr));
        const float svfF = std::min(1.4f, 2.0f * std::sin(static_cast<float>(kPi) * cutoffHz / sr));
        const float svfQ = std::max(0.12f, 1.0f - reso * 0.88f);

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

                    // ADSR envelope
                    switch (v.stage)
                    {
                        case Stage::Attack:
                            v.env += attInc;
                            if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Stage::Decay; }
                            break;
                        case Stage::Decay:
                            v.env = susLvl + (v.env - susLvl) * decMul;
                            break;
                        case Stage::Release:
                            v.env *= relMul;
                            if (v.env < 1e-4f) { v.active = false; continue; }
                            break;
                    }

                    const double freq = 440.0 * std::pow(2.0, (static_cast<double>(v.note) + pitchBendSemis_ - 69.0) / 12.0);
                    const float dt = static_cast<float>(freq / currentSampleRate_);
                    v.phase += dt;
                    if (v.phase >= 1.0f) v.phase -= 1.0f;

                    auto polyBlep = [](float t, float d) noexcept -> float
                    {
                        if (t < d)
                        {
                            const float x = t / d;
                            return x + x - x * x - 1.0f;
                        }
                        if (t > 1.0f - d)
                        {
                            const float x = (t - 1.0f) / d;
                            return x * x + x + x + 1.0f;
                        }
                        return 0.0f;
                    };

                    float sL = 0.0f;
                    float sR = 0.0f;
                    if (wave == 0) // Sine
                    {
                        sL = sR = std::sin(v.phase * 2.0f * static_cast<float>(kPi));
                    }
                    else if (wave == 1) // Band-limited Saw
                    {
                        const float s = (2.0f * v.phase - 1.0f) - polyBlep(v.phase, dt);
                        sL = sR = s;
                    }
                    else if (wave == 2) // Band-limited Square
                    {
                        float s = (v.phase < 0.5f) ? 1.0f : -1.0f;
                        s += polyBlep(v.phase, dt);
                        const float p2 = (v.phase >= 0.5f) ? (v.phase - 0.5f) : (v.phase + 0.5f);
                        s -= polyBlep(p2, dt);
                        sL = sR = s * 0.75f;
                    }
                    else if (wave == 3) // Triangle
                    {
                        const float tri = 4.0f * std::abs(v.phase - 0.5f) - 1.0f;
                        sL = sR = tri;
                    }
                    else // SuperSaw (3 detuned stereo saws)
                    {
                        const float dt2 = dt * 1.007f;
                        const float dt3 = dt * 0.993f;
                        v.phase2 += dt2; if (v.phase2 >= 1.0f) v.phase2 -= 1.0f;
                        v.phase3 += dt3; if (v.phase3 >= 1.0f) v.phase3 -= 1.0f;
                        const float c = (2.0f * v.phase - 1.0f) - polyBlep(v.phase, dt);
                        const float u = (2.0f * v.phase2 - 1.0f) - polyBlep(v.phase2, dt2);
                        const float d = (2.0f * v.phase3 - 1.0f) - polyBlep(v.phase3, dt3);
                        sL = (c * 0.50f + u * 0.45f + d * 0.25f) * 0.75f;
                        sR = (c * 0.50f + d * 0.45f + u * 0.25f) * 0.75f;
                    }

                    // Per-voice Chamberlin State-Variable Low-Pass Filter (L/R)
                    v.lpL += svfF * v.bpL;
                    const float hpL = sL - v.lpL - svfQ * v.bpL;
                    v.bpL += svfF * hpL;

                    v.lpR += svfF * v.bpR;
                    const float hpR = sR - v.lpR - svfQ * v.bpR;
                    v.bpR += svfF * hpR;

                    const float amp = v.env * v.velocity * outGain;
                    sumL += v.lpL * amp;
                    sumR += v.lpR * amp;
                }
                left[i] = std::clamp(sumL, -1.5f, 1.5f);
                right[i] = std::clamp(sumR, -1.5f, 1.5f);
            }
        };

        int sampleCursor = 0;
        for (const auto metadata : midi)
        {
            const int evSample = std::clamp(metadata.samplePosition, sampleCursor, numSamples);
            if (evSample > sampleCursor)
            {
                renderSpan(sampleCursor, evSample);
                sampleCursor = evSample;
            }
            handleMidiMessage(metadata.getMessage());
        }
        if (sampleCursor < numSamples)
            renderSpan(sampleCursor, numSamples);
    }

private:
    enum class Stage { Attack, Decay, Release };

    struct Voice
    {
        bool active = false;
        bool heldByKey = false;
        int note = 60;
        float velocity = 1.0f;
        float phase = 0.0f;
        float phase2 = 0.33f;
        float phase3 = 0.67f;
        float env = 0.0f;
        float lpL = 0.0f, bpL = 0.0f;
        float lpR = 0.0f, bpR = 0.0f;
        Stage stage = Stage::Attack;
        std::uint64_t age = 0;
    };

    void handleMidiMessage(const juce::MidiMessage& msg) noexcept
    {
        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            const float vel = std::clamp(msg.getFloatVelocity(), 0.05f, 1.0f);
            Voice* slot = nullptr;
            for (auto& v : voices_)
            {
                if (v.active && v.note == note) { slot = &v; break; }
            }
            if (slot == nullptr)
            {
                for (auto& v : voices_)
                {
                    if (!v.active) { slot = &v; break; }
                }
            }
            if (slot == nullptr)
            {
                slot = &voices_[0];
                for (auto& v : voices_)
                    if (v.age < slot->age)
                        slot = &v;
            }
            *slot = Voice{};
            slot->active = true;
            slot->heldByKey = true;
            slot->note = note;
            slot->velocity = vel;
            slot->stage = Stage::Attack;
            slot->age = ++voiceAge_;
        }
        else if (msg.isNoteOff())
        {
            const int note = msg.getNoteNumber();
            for (auto& v : voices_)
            {
                if (v.active && v.note == note)
                {
                    v.heldByKey = false;
                    if (!sustainHeld_)
                        v.stage = Stage::Release;
                }
            }
        }
        else if (msg.isController())
        {
            const int cc = msg.getControllerNumber();
            const int val = msg.getControllerValue();
            if (cc == 64)
            {
                sustainHeld_ = (val >= 64);
                if (!sustainHeld_)
                {
                    for (auto& v : voices_)
                        if (v.active && !v.heldByKey)
                            v.stage = Stage::Release;
                }
            }
            else if (cc == 120 || cc == 123)
            {
                sustainHeld_ = false;
                for (auto& v : voices_)
                {
                    v.heldByKey = false;
                    if (cc == 120) v.active = false;
                    else if (v.active) v.stage = Stage::Release;
                }
            }
        }
        else if (msg.isPitchWheel())
        {
            const double norm = (static_cast<double>(msg.getPitchWheelValue()) - 8192.0) / 8192.0;
            pitchBendSemis_ = norm * 2.0;
        }
    }

    static constexpr int kMaxVoices = 16;
    std::array<Voice, kMaxVoices> voices_{};
    std::uint64_t voiceAge_ = 0;
    bool sustainHeld_ = false;
    double pitchBendSemis_ = 0.0;
};

// ============================================================================
// 7. Trami Drums (GM-Mapped Pure C++ Drum Synthesizer — Zero External Samples)
// ============================================================================
class TramiDrumsInstrument final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-drums", "Trami Drums", "Drums", 0xfff97316, true};
    }

    TramiDrumsInstrument()
        : BuiltInEffectPlugin(meta(), {
              {"punch", "Punch", "%",   0.0f, 100.0f,  60.0f, 1.0f, 0},
              {"tone",  "Tone",  "%",   0.0f, 100.0f,  55.0f, 1.0f, 0},
              {"decay", "Decay", "%",  20.0f, 200.0f, 100.0f, 1.0f, 0},
              {"drive", "Drive", "dB",  0.0f,  15.0f,   2.0f, 1.0f, 1},
              {"gain",  "Gain",  "dB", -18.0f,  6.0f,   0.0f, 1.0f, 1},
          })
    {
    }

    double getTailLengthSeconds() const override { return 1.5; }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        resetDsp();
    }

    void resetDsp() override
    {
        for (auto& v : voices_)
            v = DrumVoice{};
        rng_ = 0x12345678u;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        juce::MidiBuffer empty;
        processDspWithMidi(left, right, numSamples, empty);
    }

    void processDspWithMidi(float* left, float* right, int numSamples, const juce::MidiBuffer& midi) override
    {
        std::fill(left, left + numSamples, 0.0f);
        std::fill(right, right + numSamples, 0.0f);

        const float punch = std::clamp(paramValue(0) * 0.01f, 0.0f, 1.0f);
        const float tone = std::clamp(paramValue(1) * 0.01f, 0.0f, 1.0f);
        const float decayScale = std::clamp(paramValue(2) * 0.01f, 0.2f, 2.0f);
        const float drive = dbToLinear(paramValue(3));
        const float outGain = dbToLinear(paramValue(4)) * 0.75f;
        const float sr = static_cast<float>(currentSampleRate_);

        auto nextNoise = [&]() noexcept -> float
        {
            rng_ = rng_ * 1664525u + 1013904223u;
            return static_cast<float>(static_cast<std::int32_t>(rng_)) * (1.0f / 2147483648.0f);
        };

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

                    const float t = static_cast<float>(v.sampleIdx) / sr;
                    ++v.sampleIdx;
                    const float dur = v.baseDecay * decayScale;
                    if (t > dur * 4.5f)
                    {
                        v.active = false;
                        continue;
                    }

                    float s = 0.0f;
                    switch (v.kind)
                    {
                        case DrumKind::Kick:
                        {
                            const float pitchEnv = std::exp(-t * (28.0f + punch * 24.0f));
                            const float freq = v.baseFreq + (120.0f + punch * 140.0f) * pitchEnv;
                            v.phase += freq / sr;
                            if (v.phase >= 1.0f) v.phase -= 1.0f;
                            const float ampEnv = std::exp(-t / std::max(0.03f, dur));
                            const float click = (t < 0.004f) ? (nextNoise() * punch * 0.45f * (1.0f - t / 0.004f)) : 0.0f;
                            s = (std::sin(v.phase * 2.0f * static_cast<float>(kPi)) * ampEnv + click) * 1.15f;
                            break;
                        }
                        case DrumKind::Snare:
                        {
                            const float bodyFreq = v.baseFreq + 90.0f * std::exp(-t * 45.0f);
                            v.phase += bodyFreq / sr;
                            if (v.phase >= 1.0f) v.phase -= 1.0f;
                            const float body = std::sin(v.phase * 2.0f * static_cast<float>(kPi)) * std::exp(-t * 18.0f) * (0.45f + punch * 0.35f);
                            const float rawN = nextNoise();
                            v.hpState = 0.82f * v.hpState + 0.18f * rawN;
                            const float snappy = (rawN - v.hpState) * std::exp(-t / std::max(0.025f, dur)) * (0.55f + tone * 0.55f);
                            s = body + snappy;
                            break;
                        }
                        case DrumKind::Clap:
                        {
                            // Multi-tap burst envelope (classic 808/909 handclap)
                            float burst = 0.0f;
                            if (t < 0.010f) burst = std::exp(-t * 280.0f);
                            else if (t < 0.020f) burst = std::exp(-(t - 0.010f) * 280.0f);
                            else if (t < 0.030f) burst = std::exp(-(t - 0.020f) * 280.0f);
                            else burst = std::exp(-(t - 0.030f) / std::max(0.03f, dur)) * 0.85f;
                            const float rawN = nextNoise();
                            v.hpState = 0.72f * v.hpState + 0.28f * rawN;
                            const float bp = (rawN - v.hpState);
                            s = bp * burst * (0.75f + tone * 0.4f);
                            break;
                        }
                        case DrumKind::HatClosed:
                        case DrumKind::HatOpen:
                        case DrumKind::Cymbal:
                        {
                            // Inharmonic metallic cluster + high-pass noise
                            const float metal = std::sin(t * 2.0f * static_cast<float>(kPi) * 3210.0f) * 0.25f +
                                                std::sin(t * 2.0f * static_cast<float>(kPi) * 4730.0f) * 0.25f +
                                                std::sin(t * 2.0f * static_cast<float>(kPi) * 6890.0f) * 0.20f;
                            const float rawN = nextNoise();
                            v.hpState = 0.90f * v.hpState + 0.10f * rawN;
                            const float hpN = rawN - v.hpState;
                            const float env = std::exp(-t / std::max(0.012f, dur));
                            s = (hpN * (0.65f + tone * 0.35f) + metal * 0.35f) * env * 0.75f;
                            break;
                        }
                        case DrumKind::Tom:
                        {
                            const float freq = v.baseFreq + v.baseFreq * 0.65f * std::exp(-t * 22.0f);
                            v.phase += freq / sr;
                            if (v.phase >= 1.0f) v.phase -= 1.0f;
                            const float env = std::exp(-t / std::max(0.04f, dur));
                            s = std::sin(v.phase * 2.0f * static_cast<float>(kPi)) * env * 0.95f;
                            break;
                        }
                        case DrumKind::Rim:
                        {
                            v.phase += (1450.0f + tone * 600.0f) / sr;
                            if (v.phase >= 1.0f) v.phase -= 1.0f;
                            const float env = std::exp(-t / std::max(0.008f, dur));
                            s = (std::sin(v.phase * 2.0f * static_cast<float>(kPi)) + nextNoise() * 0.3f) * env * 0.85f;
                            break;
                        }
                        case DrumKind::Cowbell:
                        {
                            const float f1 = 540.0f * (0.9f + tone * 0.2f);
                            const float f2 = 800.0f * (0.9f + tone * 0.2f);
                            const float sq1 = (std::sin(t * 2.0f * static_cast<float>(kPi) * f1) >= 0.0f) ? 1.0f : -1.0f;
                            const float sq2 = (std::sin(t * 2.0f * static_cast<float>(kPi) * f2) >= 0.0f) ? 1.0f : -1.0f;
                            const float env = std::exp(-t / std::max(0.04f, dur));
                            s = (sq1 + sq2) * 0.30f * env;
                            break;
                        }
                    }

                    // Soft saturation drive + stereo pan
                    const float driven = std::tanh(s * drive * v.velocity);
                    sumL += driven * v.panL;
                    sumR += driven * v.panR;
                }
                left[i] = std::clamp(sumL * outGain, -1.5f, 1.5f);
                right[i] = std::clamp(sumR * outGain, -1.5f, 1.5f);
            }
        };

        int sampleCursor = 0;
        for (const auto metadata : midi)
        {
            const int evSample = std::clamp(metadata.samplePosition, sampleCursor, numSamples);
            if (evSample > sampleCursor)
            {
                renderSpan(sampleCursor, evSample);
                sampleCursor = evSample;
            }
            const auto msg = metadata.getMessage();
            if (msg.isNoteOn())
                triggerNote(msg.getNoteNumber(), std::clamp(msg.getFloatVelocity(), 0.05f, 1.0f));
            else if (msg.isController() && (msg.getControllerNumber() == 120 || msg.getControllerNumber() == 123))
                resetDsp();
        }
        if (sampleCursor < numSamples)
            renderSpan(sampleCursor, numSamples);
    }

private:
    enum class DrumKind { Kick, Snare, Clap, HatClosed, HatOpen, Tom, Rim, Cymbal, Cowbell };

    struct DrumVoice
    {
        bool active = false;
        DrumKind kind = DrumKind::Kick;
        int sampleIdx = 0;
        float velocity = 1.0f;
        float baseFreq = 52.0f;
        float baseDecay = 0.22f;
        float phase = 0.0f;
        float hpState = 0.0f;
        float panL = 1.0f;
        float panR = 1.0f;
        std::uint64_t age = 0;
    };

    void triggerNote(int note, float vel) noexcept
    {
        DrumKind kind = DrumKind::Kick;
        float freq = 52.0f;
        float dec = 0.20f;
        float pan = 0.0f;

        switch (note)
        {
            case 35: case 36: kind = DrumKind::Kick;      freq = (note == 35 ? 46.0f : 54.0f); dec = 0.22f; pan = 0.0f;  break;
            case 37:          kind = DrumKind::Rim;       freq = 1500.0f; dec = 0.020f; pan = -0.15f; break;
            case 38: case 40: kind = DrumKind::Snare;     freq = (note == 38 ? 185.0f : 210.0f); dec = 0.14f; pan = 0.0f; break;
            case 39:          kind = DrumKind::Clap;      freq = 1000.0f; dec = 0.13f; pan = 0.10f;  break;
            case 42: case 44: kind = DrumKind::HatClosed; freq = 6000.0f; dec = (note == 42 ? 0.032f : 0.065f); pan = 0.22f; break;
            case 46:          kind = DrumKind::HatOpen;   freq = 6000.0f; dec = 0.26f;  pan = 0.24f;  break;
            case 41: case 43: kind = DrumKind::Tom;       freq = (note == 41 ? 82.0f : 98.0f);  dec = 0.24f; pan = -0.35f; break;
            case 45: case 47: kind = DrumKind::Tom;       freq = (note == 45 ? 118.0f : 138.0f); dec = 0.20f; pan = 0.0f;   break;
            case 48: case 50: kind = DrumKind::Tom;       freq = (note == 48 ? 165.0f : 196.0f); dec = 0.17f; pan = 0.35f;  break;
            case 49: case 51: case 52: case 55: case 57: case 59:
                              kind = DrumKind::Cymbal;    freq = 5000.0f; dec = (note == 51 ? 0.42f : 0.65f); pan = (note == 49 ? -0.30f : 0.30f); break;
            case 56:          kind = DrumKind::Cowbell;   freq = 540.0f;  dec = 0.14f;  pan = -0.20f; break;
            default:
                // Map any other MIDI note into a pitched tom/percussion hit so every key makes sound
                kind = DrumKind::Tom;
                freq = static_cast<float>(std::clamp(440.0 * std::pow(2.0, (note - 69) / 12.0), 55.0, 600.0));
                dec = 0.16f;
                break;
        }

        // Hi-Hat choke group: Closed/Pedal Hat chokes any ringing Open Hat
        if (kind == DrumKind::HatClosed)
        {
            for (auto& v : voices_)
                if (v.active && v.kind == DrumKind::HatOpen)
                    v.active = false;
        }

        DrumVoice* slot = nullptr;
        for (auto& v : voices_)
            if (!v.active) { slot = &v; break; }
        if (slot == nullptr)
        {
            slot = &voices_[0];
            for (auto& v : voices_)
                if (v.age < slot->age)
                    slot = &v;
        }

        *slot = DrumVoice{};
        slot->active = true;
        slot->kind = kind;
        slot->velocity = vel;
        slot->baseFreq = freq;
        slot->baseDecay = dec;
        slot->panL = std::clamp(1.0f - std::max(0.0f, pan), 0.2f, 1.0f);
        slot->panR = std::clamp(1.0f + std::min(0.0f, pan), 0.2f, 1.0f);
        slot->age = ++voiceAge_;
    }

    static constexpr int kMaxVoices = 16;
    std::array<DrumVoice, kMaxVoices> voices_{};
    std::uint64_t voiceAge_ = 0;
    std::uint32_t rng_ = 0x12345678u;
};

} // namespace

// ============================================================================
// BuiltInEffectPlugin Base Implementation
// ============================================================================
BuiltInEffectPlugin::BuiltInEffectPlugin(BuiltInFxMeta meta, std::vector<BuiltInParamSpec> specs)
    : juce::AudioPluginInstance(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
              .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      meta_(meta),
      specs_(std::move(specs))
{
    params_.reserve(specs_.size());
    for (const auto& sp : specs_)
    {
        juce::NormalisableRange<float> range(sp.minVal, sp.maxVal, 0.0f, sp.skew);
        auto* p = new juce::AudioParameterFloat(juce::ParameterID{sp.id, 1}, sp.name, range, sp.defaultVal);
        juce::AudioProcessor::addParameter(p);
        params_.push_back(p);
    }
}

void BuiltInEffectPlugin::resetAllParametersToDefault()
{
    for (std::size_t i = 0; i < params_.size() && i < specs_.size(); ++i)
    {
        if (params_[i] != nullptr)
            params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(specs_[i].defaultVal));
    }
    currentPresetName_.clear();
}

juce::File BuiltInEffectPlugin::presetDirectoryForPlugin(const juce::String& pluginIdentifier)
{
    juce::String slug = pluginIdentifier;
    if (slug.startsWithIgnoreCase(BuiltInFx::kIdPrefix))
        slug = slug.substring(static_cast<int>(std::strlen(BuiltInFx::kIdPrefix)));
    slug = juce::File::createLegalFileName(slug.trim());
    if (slug.isEmpty())
        slug = "default";
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("TramiLoop")
        .getChildFile("presets")
        .getChildFile(slug);
}

juce::StringArray BuiltInEffectPlugin::availablePresetNames(const juce::File& customDir) const
{
    const juce::File dir = (customDir != juce::File{}) ? customDir : presetDirectoryForPlugin(meta_.identifier);
    juce::StringArray names;
    if (!dir.isDirectory())
        return names;

    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.json"))
    {
        juce::String displayName = f.getFileNameWithoutExtension();
        if (const auto parsed = juce::JSON::parse(f); parsed.isObject())
        {
            const juce::String savedName = parsed.getProperty("name", "").toString().trim();
            if (savedName.isNotEmpty())
                displayName = savedName;
        }
        if (displayName.isNotEmpty())
            names.addIfNotAlreadyThere(displayName);
    }
    names.sort(true);
    return names;
}

bool BuiltInEffectPlugin::saveUserPreset(const juce::String& presetName, const juce::File& customDir)
{
    const juce::String trimmed = presetName.trim();
    if (trimmed.isEmpty())
        return false;
    const juce::String fileStem = juce::File::createLegalFileName(trimmed);
    if (fileStem.isEmpty())
        return false;

    const juce::File dir = (customDir != juce::File{}) ? customDir : presetDirectoryForPlugin(meta_.identifier);
    if (!dir.createDirectory())
        return false;

    auto* root = new juce::DynamicObject();
    root->setProperty("version", 1);
    root->setProperty("pluginId", juce::String(meta_.identifier));
    root->setProperty("name", trimmed);

    auto* paramsObj = new juce::DynamicObject();
    for (std::size_t i = 0; i < params_.size() && i < specs_.size(); ++i)
    {
        if (params_[i] != nullptr)
            paramsObj->setProperty(specs_[i].id, static_cast<double>(params_[i]->get()));
    }
    root->setProperty("params", juce::var(paramsObj));

    const juce::File targetFile = dir.getChildFile(fileStem + ".json");
    if (!targetFile.replaceWithText(juce::JSON::toString(juce::var(root), false)))
        return false;

    currentPresetName_ = trimmed;
    return true;
}

bool BuiltInEffectPlugin::loadUserPreset(const juce::String& presetName, const juce::File& customDir)
{
    const juce::String trimmed = presetName.trim();
    if (trimmed.isEmpty())
        return false;
    const juce::File dir = (customDir != juce::File{}) ? customDir : presetDirectoryForPlugin(meta_.identifier);
    if (!dir.isDirectory())
        return false;

    juce::File targetFile = dir.getChildFile(juce::File::createLegalFileName(trimmed) + ".json");
    if (!targetFile.existsAsFile())
    {
        // Fallback: search by stored JSON "name" field in case legal filename differs slightly
        for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.json"))
        {
            if (const auto parsed = juce::JSON::parse(f); parsed.isObject())
            {
                if (parsed.getProperty("name", "").toString().trim() == trimmed)
                {
                    targetFile = f;
                    break;
                }
            }
        }
    }
    if (!targetFile.existsAsFile())
        return false;

    const auto parsed = juce::JSON::parse(targetFile);
    if (!parsed.isObject())
        return false;
    const auto paramsVar = parsed.getProperty("params", {});
    if (!paramsVar.isObject())
        return false;

    for (std::size_t i = 0; i < params_.size() && i < specs_.size(); ++i)
    {
        if (params_[i] != nullptr && paramsVar.hasProperty(specs_[i].id))
        {
            const float val = static_cast<float>(static_cast<double>(paramsVar.getProperty(specs_[i].id, specs_[i].defaultVal)));
            params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(val));
        }
    }
    currentPresetName_ = parsed.getProperty("name", trimmed).toString().trim();
    return true;
}

bool BuiltInEffectPlugin::deleteUserPreset(const juce::String& presetName, const juce::File& customDir)
{
    const juce::String trimmed = presetName.trim();
    if (trimmed.isEmpty())
        return false;
    const juce::File dir = (customDir != juce::File{}) ? customDir : presetDirectoryForPlugin(meta_.identifier);
    if (!dir.isDirectory())
        return false;

    juce::File targetFile = dir.getChildFile(juce::File::createLegalFileName(trimmed) + ".json");
    if (!targetFile.existsAsFile())
    {
        for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.json"))
        {
            if (const auto parsed = juce::JSON::parse(f); parsed.isObject())
            {
                if (parsed.getProperty("name", "").toString().trim() == trimmed)
                {
                    targetFile = f;
                    break;
                }
            }
        }
    }
    if (!targetFile.existsAsFile())
        return false;

    const bool ok = targetFile.deleteFile();
    if (ok && currentPresetName_ == trimmed)
        currentPresetName_.clear();
    return ok;
}

void BuiltInEffectPlugin::fillInPluginDescription(juce::PluginDescription& d) const
{
    d.name = meta_.name;
    d.descriptiveName = meta_.name;
    d.pluginFormatName = BuiltInFx::kFormatName;
    d.category = meta_.category;
    d.manufacturerName = "TramiLoop";
    d.version = "1.0";
    d.fileOrIdentifier = meta_.identifier;
    d.uniqueId = static_cast<int>(juce::String(meta_.identifier).hashCode());
    d.deprecatedUid = d.uniqueId;
    d.isInstrument = meta_.isInstrument;
    d.numInputChannels = meta_.isInstrument ? 0 : 2;
    d.numOutputChannels = 2;
}

void BuiltInEffectPlugin::prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock)
{
    currentSampleRate_ = std::max(8000.0, sampleRate);
    prepareDsp(currentSampleRate_, std::max(1, maximumExpectedSamplesPerBlock));
}

void BuiltInEffectPlugin::releaseResources()
{
    resetDsp();
}

void BuiltInEffectPlugin::reset()
{
    resetDsp();
    inPeak_.store(0.0f, std::memory_order_relaxed);
    outPeak_.store(0.0f, std::memory_order_relaxed);
}

void BuiltInEffectPlugin::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() <= 0)
        return;

    float* left = buffer.getWritePointer(0);
    float* right = (buffer.getNumChannels() > 1) ? buffer.getWritePointer(1) : left;

    float pIn = 0.0f;
    if (!meta_.isInstrument)
    {
        for (int i = 0; i < numSamples; ++i)
            pIn = std::max(pIn, std::max(std::abs(left[i]), std::abs(right[i])));
    }
    inPeak_.store(pIn, std::memory_order_relaxed);

    processDspWithMidi(left, right, numSamples, midiMessages);

    float pOut = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        pOut = std::max(pOut, std::max(std::abs(left[i]), std::abs(right[i])));
    outPeak_.store(pOut, std::memory_order_relaxed);
}

juce::AudioProcessorEditor* BuiltInEffectPlugin::createEditor()
{
    return new BuiltInFxEditor(*this);
}

void BuiltInEffectPlugin::getStateInformation(juce::MemoryBlock& destData)
{
    juce::XmlElement xml("TramiBuiltInFxState");
    xml.setAttribute("id", meta_.identifier);
    if (currentPresetName_.isNotEmpty())
        xml.setAttribute("presetName", currentPresetName_);
    for (std::size_t i = 0; i < params_.size() && i < specs_.size(); ++i)
    {
        if (params_[i] != nullptr)
            xml.setAttribute(specs_[i].id, static_cast<double>(params_[i]->get()));
    }
    copyXmlToBinary(xml, destData);
}

void BuiltInEffectPlugin::setStateInformation(const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        currentPresetName_ = xml->getStringAttribute("presetName");
        for (std::size_t i = 0; i < params_.size() && i < specs_.size(); ++i)
        {
            if (params_[i] != nullptr && xml->hasAttribute(specs_[i].id))
            {
                const float val = static_cast<float>(xml->getDoubleAttribute(specs_[i].id, specs_[i].defaultVal));
                params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(val));
            }
        }
    }
}

// ============================================================================
// BuiltInFx Factory / Registry
// ============================================================================
bool BuiltInFx::isBuiltIn(const juce::String& fileOrIdentifier) noexcept
{
    return fileOrIdentifier.startsWithIgnoreCase(kIdPrefix);
}

bool BuiltInFx::isBuiltIn(const std::string& fileOrIdentifier) noexcept
{
    return fileOrIdentifier.rfind(kIdPrefix, 0) == 0;
}

juce::Array<juce::PluginDescription> BuiltInFx::allDescriptions()
{
    juce::Array<juce::PluginDescription> list;
    auto addMeta = [&](const BuiltInFxMeta& m)
    {
        juce::PluginDescription d;
        d.name = m.name;
        d.descriptiveName = m.name;
        d.pluginFormatName = kFormatName;
        d.category = m.category;
        d.manufacturerName = "TramiLoop";
        d.version = "1.0";
        d.fileOrIdentifier = m.identifier;
        d.uniqueId = static_cast<int>(juce::String(m.identifier).hashCode());
        d.deprecatedUid = d.uniqueId;
        d.isInstrument = false;
        d.numInputChannels = 2;
        d.numOutputChannels = 2;
        list.add(d);
    };

    addMeta(TramiEqEffect::meta());
    addMeta(TramiCompEffect::meta());
    addMeta(TramiReverbEffect::meta());
    addMeta(TramiDelayEffect::meta());
    addMeta(TramiLimiterEffect::meta());
    BuiltInFxPack::appendEffectDescriptions(list);
    return list;
}

juce::Array<juce::PluginDescription> BuiltInFx::allInstrumentDescriptions()
{
    juce::Array<juce::PluginDescription> list;
    auto addInst = [&](const BuiltInFxMeta& m)
    {
        juce::PluginDescription d;
        d.name = m.name;
        d.descriptiveName = m.name;
        d.pluginFormatName = kFormatName;
        d.category = m.category;
        d.manufacturerName = "TramiLoop";
        d.version = "1.0";
        d.fileOrIdentifier = m.identifier;
        d.uniqueId = static_cast<int>(juce::String(m.identifier).hashCode());
        d.deprecatedUid = d.uniqueId;
        d.isInstrument = true;
        d.numInputChannels = 0;
        d.numOutputChannels = 2;
        list.add(d);
    };
    addInst(TramiSynthInstrument::meta());
    addInst(TramiDrumsInstrument::meta());
    BuiltInFxPack::appendInstrumentDescriptions(list);
    addInst(TramiSamplerInstrument::meta());
    return list;
}

std::unique_ptr<juce::AudioPluginInstance> BuiltInFx::createInstance(const juce::String& fileOrIdentifier)
{
    if (fileOrIdentifier == TramiEqEffect::meta().identifier)
        return std::make_unique<TramiEqEffect>();
    if (fileOrIdentifier == TramiCompEffect::meta().identifier)
        return std::make_unique<TramiCompEffect>();
    if (fileOrIdentifier == TramiReverbEffect::meta().identifier)
        return std::make_unique<TramiReverbEffect>();
    if (fileOrIdentifier == TramiDelayEffect::meta().identifier)
        return std::make_unique<TramiDelayEffect>();
    if (fileOrIdentifier == TramiLimiterEffect::meta().identifier)
        return std::make_unique<TramiLimiterEffect>();
    if (fileOrIdentifier == TramiSynthInstrument::meta().identifier)
        return std::make_unique<TramiSynthInstrument>();
    if (fileOrIdentifier == TramiDrumsInstrument::meta().identifier)
        return std::make_unique<TramiDrumsInstrument>();
    if (fileOrIdentifier == TramiSamplerInstrument::meta().identifier)
        return std::make_unique<TramiSamplerInstrument>();
    return BuiltInFxPack::createInstance(fileOrIdentifier);
}


} // namespace trami
