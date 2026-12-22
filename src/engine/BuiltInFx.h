#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace trami
{

struct BuiltInParamSpec
{
    const char* id = "";
    const char* name = "";
    const char* unit = "";
    float minVal = 0.0f;
    float maxVal = 1.0f;
    float defaultVal = 0.0f;
    float skew = 1.0f;
    int decimals = 1;
    std::vector<const char*> choiceLabels = {}; ///< Optional discrete labels (e.g. waveforms)
};

struct BuiltInFxMeta
{
    const char* identifier = ""; ///< e.g. "builtin://trami-eq"
    const char* name = "";       ///< e.g. "Trami EQ"
    const char* category = "";   ///< e.g. "EQ", "Dynamics", "Reverb", "Delay", "Synth"
    std::uint32_t accentArgb = 0xff38bdf8;
    bool isInstrument = false;
};

/// Modular base class for all TramiLoop built-in stock effects.
/// Subclasses declare their metadata, parameter specs, and real-time DSP;
/// state persistence, metering, and the shared TramiLoop-styled UI are handled automatically.
class BuiltInEffectPlugin : public juce::AudioPluginInstance
{
public:
    BuiltInEffectPlugin(BuiltInFxMeta meta, std::vector<BuiltInParamSpec> specs);
    ~BuiltInEffectPlugin() override = default;

    const BuiltInFxMeta& fxMeta() const noexcept { return meta_; }
    const std::vector<BuiltInParamSpec>& paramSpecs() const noexcept { return specs_; }
    juce::AudioParameterFloat* paramAt(std::size_t index) const noexcept
    {
        return (index < params_.size()) ? params_[index] : nullptr;
    }

    float inputPeak() const noexcept { return inPeak_.load(std::memory_order_relaxed); }
    float outputPeak() const noexcept { return outPeak_.load(std::memory_order_relaxed); }
    void resetAllParametersToDefault();

    // juce::AudioPluginInstance overrides
    void fillInPluginDescription(juce::PluginDescription& description) const override;
    const juce::String getName() const override { return meta_.name; }
    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    double getTailLengthSeconds() const override { return 0.5; }
    bool acceptsMidi() const override { return meta_.isInstrument; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

protected:
    float paramValue(std::size_t index) const noexcept
    {
        return (index < params_.size() && params_[index] != nullptr) ? params_[index]->get() : 0.0f;
    }

    virtual void prepareDsp(double sampleRate, int maxBlockSize) = 0;
    virtual void resetDsp() = 0;
    virtual void processDsp(float* left, float* right, int numSamples) = 0;
    virtual void processDspWithMidi(float* left, float* right, int numSamples, const juce::MidiBuffer& /*midi*/)
    {
        processDsp(left, right, numSamples);
    }

    double currentSampleRate_ = 44100.0;

private:
    BuiltInFxMeta meta_;
    std::vector<BuiltInParamSpec> specs_;
    std::vector<juce::AudioParameterFloat*> params_;
    std::atomic<float> inPeak_{0.0f};
    std::atomic<float> outPeak_{0.0f};
};

/// Registry & factory for all modular built-in TramiLoop stock effects.
class BuiltInFx
{
public:
    static constexpr const char* kFormatName = "Built-in";
    static constexpr const char* kIdPrefix = "builtin://";

    static bool isBuiltIn(const juce::String& fileOrIdentifier) noexcept;
    static bool isBuiltIn(const std::string& fileOrIdentifier) noexcept;
    static juce::Array<juce::PluginDescription> allDescriptions();
    static juce::Array<juce::PluginDescription> allInstrumentDescriptions();
    static std::unique_ptr<juce::AudioPluginInstance> createInstance(const juce::String& fileOrIdentifier);
};

} // namespace trami
