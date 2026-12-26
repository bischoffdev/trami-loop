#pragma once

#include "engine/BuiltInFx.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace trami
{

/// Built-in chromatic single-sample instrument with drag-and-drop waveform display,
/// start/end trim, forward looping, resonant SVF filter, AR envelope, and user presets.
class TramiSamplerInstrument final : public BuiltInEffectPlugin
{
public:
    struct SampleBuffer
    {
        std::vector<float> left;
        std::vector<float> right;
        double sampleRate = 44100.0;
        juce::String filePath;
        juce::String displayName;
    };

    static BuiltInFxMeta meta() noexcept;

    TramiSamplerInstrument();
    ~TramiSamplerInstrument() override = default;

    bool loadSampleFile(const juce::File& file);
    void clearSample();
    std::shared_ptr<const SampleBuffer> currentSample() const;
    float activePlayheadNorm() const noexcept { return playheadNorm_.load(std::memory_order_relaxed); }

    double getTailLengthSeconds() const override { return 4.0; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    bool saveUserPreset(const juce::String& presetName, const juce::File& customDir = {}) override;
    bool loadUserPreset(const juce::String& presetName, const juce::File& customDir = {}) override;

protected:
    void prepareDsp(double sampleRate, int maxBlockSize) override;
    void resetDsp() override;
    void processDsp(float* left, float* right, int numSamples) override;
    void processDspWithMidi(float* left, float* right, int numSamples, const juce::MidiBuffer& midi) override;

private:
    enum class Stage { Attack, Sustain, Release };
    struct Voice
    {
        bool active = false;
        bool heldBySustain = false;
        int note = 60;
        float velocity = 0.8f;
        Stage stage = Stage::Attack;
        float env = 0.0f;
        double pos = 0.0;
        float ic1L = 0.0f, ic2L = 0.0f, ic1R = 0.0f, ic2R = 0.0f;
        std::uint64_t age = 0;
    };

    void handleMidiMessage(const juce::MidiMessage& msg, bool monoMode, double startFrame) noexcept;

    mutable juce::SpinLock sampleLock_;
    std::shared_ptr<const SampleBuffer> sample_;
    std::atomic<float> playheadNorm_{-1.0f};

    static constexpr int kMaxVoices = 16;
    std::array<Voice, kMaxVoices> voices_{};
    bool sustainHeld_ = false;
    double pitchBendSemis_ = 0.0;
    std::uint64_t voiceAge_ = 0;
};

} // namespace trami
