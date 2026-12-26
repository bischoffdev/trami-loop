#include "engine/BuiltInFxPack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace trami
{

namespace
{

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

inline float dbToLinear(float db) noexcept
{
    return std::pow(10.0f, db * 0.05f);
}

inline float polyBlep(float t, float dt) noexcept
{
    if (t < dt)
    {
        const float x = t / dt;
        return x + x - x * x - 1.0f;
    }
    if (t > 1.0f - dt)
    {
        const float x = (t - 1.0f) / dt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}

inline void addPluginDesc(juce::Array<juce::PluginDescription>& list, const BuiltInFxMeta& m)
{
    juce::PluginDescription d;
    d.name = m.name;
    d.descriptiveName = m.name;
    d.pluginFormatName = BuiltInFx::kFormatName;
    d.category = m.category;
    d.manufacturerName = "TramiLoop";
    d.version = "1.0";
    d.fileOrIdentifier = m.identifier;
    d.uniqueId = static_cast<int>(juce::String(m.identifier).hashCode());
    d.deprecatedUid = d.uniqueId;
    d.isInstrument = m.isInstrument;
    d.numInputChannels = m.isInstrument ? 0 : 2;
    d.numOutputChannels = 2;
    list.add(d);
}

// ============================================================================
// 1. Trami Saturator (Tape / Tube / Soft Clip / Hard)
// ============================================================================
class TramiSaturatorEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-saturator", "Trami Saturator", "Distortion", 0xfff97316, false};
    }

    TramiSaturatorEffect()
        : BuiltInEffectPlugin(meta(), {
              {"mode",   "Mode",   "",   0.0f, 3.0f,     0.0f, 1.0f, 0, {"Tape", "Tube", "Soft", "Hard"}},
              {"drive",  "Drive",  "dB", 0.0f, 30.0f,    6.0f, 1.0f, 1},
              {"tone",   "Tone",   "Hz", 600.0f, 16000.0f, 10000.0f, 0.35f, 0},
              {"output", "Output", "dB", -18.0f, 12.0f,  0.0f, 1.0f, 1},
              {"mix",    "Mix",    "%",  0.0f, 100.0f, 100.0f, 1.0f, 0},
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
        dcInL_ = dcInR_ = dcOutL_ = dcOutR_ = 0.0f;
        lpL_ = lpR_ = 0.0f;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        const int mode = std::clamp(static_cast<int>(std::llround(paramValue(0))), 0, 3);
        const float driveDb = paramValue(1);
        const float driveLin = dbToLinear(driveDb);
        const float comp = 1.0f / std::max(1.0f, std::pow(driveLin, 0.42f));
        const float toneHz = std::clamp(paramValue(2), 600.0f, static_cast<float>(currentSampleRate_ * 0.45));
        const float outGain = dbToLinear(paramValue(3));
        const float mix = std::clamp(paramValue(4) * 0.01f, 0.0f, 1.0f);

        const float lpAlpha = 1.0f - std::exp(-static_cast<float>(kTwoPi) * toneHz / static_cast<float>(currentSampleRate_));
        constexpr float dcR = 0.995f;

        auto shape = [mode](float x) noexcept -> float
        {
            switch (mode)
            {
                case 0: // Tape: warm smooth tanh with slight even-harmonic bias
                    return std::tanh(x + 0.08f * x * x) - 0.04f;
                case 1: // Tube: asymmetric triode curve
                    return (x >= 0.0f) ? std::tanh(x * 1.15f) : (x / (1.0f + std::abs(x) * 0.85f));
                case 2: // Soft clip (cubic / arctan)
                    return (2.0f / static_cast<float>(kPi)) * std::atan(x * 1.4f);
                case 3: // Hard clip with tiny knee
                default:
                    return std::clamp(x, -0.95f, 0.95f);
            }
        };

        for (int i = 0; i < numSamples; ++i)
        {
            const float dryL = left[i];
            const float dryR = right[i];

            float wetL = shape(dryL * driveLin) * comp;
            float wetR = shape(dryR * driveLin) * comp;

            // DC blocker (important for asymmetric Tape/Tube modes)
            const float dcL = wetL - dcInL_ + dcR * dcOutL_;
            dcInL_ = wetL;
            dcOutL_ = dcL;
            const float dcRVal = wetR - dcInR_ + dcR * dcOutR_;
            dcInR_ = wetR;
            dcOutR_ = dcRVal;

            // 1-pole tone low-pass
            lpL_ += lpAlpha * (dcL - lpL_);
            lpR_ += lpAlpha * (dcRVal - lpR_);

            left[i]  = (dryL * (1.0f - mix) + lpL_ * mix) * outGain;
            right[i] = (dryR * (1.0f - mix) + lpR_ * mix) * outGain;
        }
    }

private:
    float dcInL_ = 0.0f, dcInR_ = 0.0f, dcOutL_ = 0.0f, dcOutR_ = 0.0f;
    float lpL_ = 0.0f, lpR_ = 0.0f;
};

// ============================================================================
// 2. Trami Chorus (Stereo 2/4-Voice Modulated Delay)
// ============================================================================
class TramiChorusEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-chorus", "Trami Chorus", "Modulation", 0xff22d3ee, false};
    }

    TramiChorusEffect()
        : BuiltInEffectPlugin(meta(), {
              {"rate",     "Rate",     "Hz", 0.05f, 6.0f,   0.8f, 0.45f, 2},
              {"depth",    "Depth",    "%",  0.0f, 100.0f, 45.0f, 1.0f,  0},
              {"delay",    "Delay",    "ms", 2.0f, 25.0f,   9.0f, 1.0f,  1},
              {"feedback", "Feedback", "%", -60.0f, 60.0f, 15.0f, 1.0f,  0},
              {"voices",   "Voices",   "",   0.0f, 1.0f,    0.0f, 1.0f,  0, {"2 Voices", "4 Voices"}},
              {"mix",      "Mix",      "%",  0.0f, 100.0f, 50.0f, 1.0f,  0},
          })
    {
    }

    double getTailLengthSeconds() const override { return 0.25; }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        const std::size_t bufSize = static_cast<std::size_t>(std::ceil(currentSampleRate_ * 0.08)) + 64;
        bufL_.assign(bufSize, 0.0f);
        bufR_.assign(bufSize, 0.0f);
        writePos_ = 0;
        lfoPhase_ = 0.0;
    }

    void resetDsp() override
    {
        std::fill(bufL_.begin(), bufL_.end(), 0.0f);
        std::fill(bufR_.begin(), bufR_.end(), 0.0f);
        writePos_ = 0;
        lfoPhase_ = 0.0;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        if (bufL_.empty())
            return;

        const double rate = std::clamp<double>(paramValue(0), 0.05, 6.0);
        const float depthMs = std::clamp(paramValue(1) * 0.01f, 0.0f, 1.0f) * 6.5f;
        const float baseDelayMs = std::clamp(paramValue(2), 2.0f, 25.0f);
        const float fb = std::clamp(paramValue(3) * 0.01f, -0.60f, 0.60f);
        const bool quad = static_cast<int>(std::llround(paramValue(4))) >= 1;
        const float mix = std::clamp(paramValue(5) * 0.01f, 0.0f, 1.0f);

        const float srMs = static_cast<float>(currentSampleRate_ * 0.001);
        const double phaseInc = rate / currentSampleRate_;
        const int sz = static_cast<int>(bufL_.size());

        auto readInterp = [sz](const std::vector<float>& buf, int wp, float delaySamples) noexcept -> float
        {
            const float clamped = std::clamp(delaySamples, 1.0f, static_cast<float>(sz - 3));
            float rPos = static_cast<float>(wp) - clamped;
            while (rPos < 0.0f) rPos += static_cast<float>(sz);
            const int i0 = static_cast<int>(rPos) % sz;
            const int i1 = (i0 + 1) % sz;
            const float frac = rPos - std::floor(rPos);
            return buf[static_cast<std::size_t>(i0)] + frac * (buf[static_cast<std::size_t>(i1)] - buf[static_cast<std::size_t>(i0)]);
        };

        for (int i = 0; i < numSamples; ++i)
        {
            const float dryL = left[i];
            const float dryR = right[i];

            const float s0 = std::sin(static_cast<float>(lfoPhase_ * kTwoPi));
            const float c0 = std::cos(static_cast<float>(lfoPhase_ * kTwoPi));

            const float dL1 = (baseDelayMs + depthMs * s0) * srMs;
            const float dR1 = (baseDelayMs + depthMs * c0) * srMs;
            float wetL = readInterp(bufL_, writePos_, dL1);
            float wetR = readInterp(bufR_, writePos_, dR1);

            if (quad)
            {
                const float dL2 = (baseDelayMs * 1.35f - depthMs * c0 * 0.85f) * srMs;
                const float dR2 = (baseDelayMs * 1.35f - depthMs * s0 * 0.85f) * srMs;
                wetL = 0.55f * (wetL + readInterp(bufL_, writePos_, dL2));
                wetR = 0.55f * (wetR + readInterp(bufR_, writePos_, dR2));
            }

            bufL_[static_cast<std::size_t>(writePos_)] = dryL + wetL * fb;
            bufR_[static_cast<std::size_t>(writePos_)] = dryR + wetR * fb;
            if (++writePos_ >= sz)
                writePos_ = 0;

            lfoPhase_ += phaseInc;
            if (lfoPhase_ >= 1.0)
                lfoPhase_ -= 1.0;

            left[i]  = dryL * (1.0f - mix) + wetL * mix;
            right[i] = dryR * (1.0f - mix) + wetR * mix;
        }
    }

private:
    std::vector<float> bufL_;
    std::vector<float> bufR_;
    int writePos_ = 0;
    double lfoPhase_ = 0.0;
};

// ============================================================================
// 3. Trami Filter (Resonant ZDF SVF LP / HP / BP / Notch + Drive + LFO)
// ============================================================================
class TramiFilterEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-filter", "Trami Filter", "Filter", 0xffa855f7, false};
    }

    TramiFilterEffect()
        : BuiltInEffectPlugin(meta(), {
              {"type",     "Type",     "",   0.0f, 3.0f,       0.0f, 1.0f,  0, {"LowPass", "HighPass", "BandPass", "Notch"}},
              {"cutoff",   "Cutoff",   "Hz", 40.0f, 18000.0f, 2400.0f, 0.30f, 0},
              {"reso",     "Reso",     "%",  0.0f, 95.0f,     20.0f, 1.0f,  0},
              {"drive",    "Drive",    "%",  0.0f, 100.0f,     0.0f, 1.0f,  0},
              {"lfoRate",  "LFO Rate", "Hz", 0.05f, 12.0f,     1.0f, 0.40f, 2},
              {"lfoDepth", "LFO Amt",  "%",  0.0f, 100.0f,     0.0f, 1.0f,  0},
              {"mix",      "Mix",      "%",  0.0f, 100.0f,   100.0f, 1.0f,  0},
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
        ic1L_ = ic2L_ = ic1R_ = ic2R_ = 0.0f;
        lfoPhase_ = 0.0;
        smoothCutoff_ = 2400.0f;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        const int type = std::clamp(static_cast<int>(std::llround(paramValue(0))), 0, 3);
        const float targetCutoff = std::clamp(paramValue(1), 40.0f, static_cast<float>(currentSampleRate_ * 0.45));
        const float reso = std::clamp(paramValue(2) * 0.01f, 0.0f, 0.95f);
        const float drive = 1.0f + std::clamp(paramValue(3) * 0.01f, 0.0f, 1.0f) * 5.0f;
        const double lfoRate = std::clamp<double>(paramValue(4), 0.05, 12.0);
        const float lfoDepth = std::clamp(paramValue(5) * 0.01f, 0.0f, 1.0f);
        const float mix = std::clamp(paramValue(6) * 0.01f, 0.0f, 1.0f);

        const float sr = static_cast<float>(currentSampleRate_);
        const float k = 2.0f * (1.0f - reso * 0.94f);
        const double lfoInc = lfoRate / currentSampleRate_;
        const float maxHz = sr * 0.45f;

        for (int i = 0; i < numSamples; ++i)
        {
            smoothCutoff_ += 0.004f * (targetCutoff - smoothCutoff_);
            const float lfoMod = std::sin(static_cast<float>(lfoPhase_ * kTwoPi)) * lfoDepth * 2.5f;
            const float fc = std::clamp(smoothCutoff_ * std::pow(2.0f, lfoMod), 30.0f, maxHz);

            const float g = std::tan(static_cast<float>(kPi) * fc / sr);
            const float a1 = 1.0f / (1.0f + g * (g + k));
            const float a2 = g * a1;
            const float a3 = g * a2;

            auto runSvf = [&](float x, float& ic1, float& ic2) noexcept -> float
            {
                const float in = (drive > 1.001f) ? (std::tanh(x * drive) / std::tanh(drive)) : x;
                const float v3 = in - ic2;
                const float v1 = a1 * ic1 + a2 * v3;
                const float v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;

                switch (type)
                {
                    case 0: return v2;                      // LowPass
                    case 1: return in - k * v1 - v2;        // HighPass
                    case 2: return v1;                      // BandPass
                    case 3:
                    default: return in - k * v1;            // Notch
                }
            };

            const float dryL = left[i];
            const float dryR = right[i];
            const float wetL = runSvf(dryL, ic1L_, ic2L_);
            const float wetR = runSvf(dryR, ic1R_, ic2R_);

            left[i]  = dryL * (1.0f - mix) + wetL * mix;
            right[i] = dryR * (1.0f - mix) + wetR * mix;

            lfoPhase_ += lfoInc;
            if (lfoPhase_ >= 1.0)
                lfoPhase_ -= 1.0;
        }
    }

private:
    float ic1L_ = 0.0f, ic2L_ = 0.0f, ic1R_ = 0.0f, ic2R_ = 0.0f;
    float smoothCutoff_ = 2400.0f;
    double lfoPhase_ = 0.0;
};

// ============================================================================
// 4. Trami Utility (Gain, Stereo Width, Bass Mono, Pan, Phase Invert)
// ============================================================================
class TramiUtilityEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-utility", "Trami Utility", "Utility", 0xff64748b, false};
    }

    TramiUtilityEffect()
        : BuiltInEffectPlugin(meta(), {
              {"gain",     "Gain",      "dB", -24.0f, 24.0f,   0.0f, 1.0f, 1},
              {"width",    "Width",     "%",    0.0f, 200.0f, 100.0f, 1.0f, 0},
              {"bassMono", "Bass Mono", "Hz",   0.0f, 300.0f,  0.0f, 1.0f, 0},
              {"pan",      "Pan",       "%", -100.0f, 100.0f,  0.0f, 1.0f, 0},
              {"phaseL",   "Phase L",   "",     0.0f, 1.0f,    0.0f, 1.0f, 0, {"Norm", "Inv"}},
              {"phaseR",   "Phase R",   "",     0.0f, 1.0f,    0.0f, 1.0f, 0, {"Norm", "Inv"}},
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
        sideLp1_ = sideLp2_ = 0.0f;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        const float gain = dbToLinear(paramValue(0));
        const float width = std::clamp(paramValue(1) * 0.01f, 0.0f, 2.0f);
        const float bassMonoHz = std::clamp(paramValue(2), 0.0f, 300.0f);
        const float pan = std::clamp(paramValue(3) * 0.01f, -1.0f, 1.0f);
        const float signL = (static_cast<int>(std::llround(paramValue(4))) >= 1) ? -1.0f : 1.0f;
        const float signR = (static_cast<int>(std::llround(paramValue(5))) >= 1) ? -1.0f : 1.0f;

        const float panL = (pan > 0.0f) ? (1.0f - pan) : 1.0f;
        const float panR = (pan < 0.0f) ? (1.0f + pan) : 1.0f;
        const float bmAlpha = (bassMonoHz > 1.0f)
            ? (1.0f - std::exp(-static_cast<float>(kTwoPi) * bassMonoHz / static_cast<float>(currentSampleRate_)))
            : 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = left[i] * signL;
            const float inR = right[i] * signR;

            const float mid = 0.5f * (inL + inR);
            float side = 0.5f * (inL - inR) * width;

            if (bmAlpha > 0.0f)
            {
                // 2-pole low-pass on Side channel, then subtract so frequencies below bassMonoHz are mono
                sideLp1_ += bmAlpha * (side - sideLp1_);
                sideLp2_ += bmAlpha * (sideLp1_ - sideLp2_);
                side -= sideLp2_;
            }

            left[i]  = (mid + side) * gain * panL;
            right[i] = (mid - side) * gain * panR;
        }
    }

private:
    float sideLp1_ = 0.0f;
    float sideLp2_ = 0.0f;
};

// ============================================================================
// 5. Trami Gate (Noise Gate with Hold, Floor, Hysteresis & Sidechain HPF)
// ============================================================================
class TramiGateEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-gate", "Trami Gate", "Dynamics", 0xff10b981, false};
    }

    TramiGateEffect()
        : BuiltInEffectPlugin(meta(), {
              {"thresh",  "Thresh",  "dB", -80.0f, 0.0f,   -40.0f, 1.0f,  1},
              {"attack",  "Attack",  "ms",   0.2f, 50.0f,    2.0f, 0.45f, 1},
              {"hold",    "Hold",    "ms",   0.0f, 500.0f,  40.0f, 0.50f, 0},
              {"release", "Release", "ms",  10.0f, 1000.0f, 140.0f, 0.45f, 0},
              {"floor",   "Floor",   "dB", -80.0f, 0.0f,   -60.0f, 1.0f,  0},
              {"scHpf",   "SC HPF",  "Hz",  20.0f, 500.0f,  80.0f, 0.45f, 0},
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
        gateGain_ = 1.0f;
        holdCounter_ = 0;
        isOpen_ = false;
        scLpL_ = scLpR_ = 0.0f;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        const float openThresh = dbToLinear(paramValue(0));
        const float closeThresh = openThresh * 0.707f; // ~3 dB hysteresis
        const float attMs = std::max(0.2f, paramValue(1));
        const int holdSamples = static_cast<int>(std::max(0.0f, paramValue(2)) * 0.001f * static_cast<float>(currentSampleRate_));
        const float relMs = std::max(10.0f, paramValue(3));
        const float floorGain = (paramValue(4) <= -79.5f) ? 0.0f : dbToLinear(paramValue(4));
        const float scHz = std::clamp(paramValue(5), 20.0f, 500.0f);

        const float sr = static_cast<float>(currentSampleRate_);
        const float attCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, attMs * 0.001f * sr));
        const float relCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, relMs * 0.001f * sr));
        const float scAlpha = 1.0f - std::exp(-static_cast<float>(kTwoPi) * scHz / sr);

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = left[i];
            const float inR = right[i];

            // High-pass sidechain detector
            scLpL_ += scAlpha * (inL - scLpL_);
            scLpR_ += scAlpha * (inR - scLpR_);
            const float det = std::max(std::abs(inL - scLpL_), std::abs(inR - scLpR_));

            if (det >= openThresh)
            {
                isOpen_ = true;
                holdCounter_ = holdSamples;
            }
            else if (isOpen_)
            {
                if (det >= closeThresh)
                    holdCounter_ = holdSamples;
                else if (holdCounter_ > 0)
                    --holdCounter_;
                else
                    isOpen_ = false;
            }

            const float target = isOpen_ ? 1.0f : floorGain;
            const float coeff = (target > gateGain_) ? attCoeff : relCoeff;
            gateGain_ += coeff * (target - gateGain_);

            left[i]  = inL * gateGain_;
            right[i] = inR * gateGain_;
        }
    }

private:
    float gateGain_ = 1.0f;
    int holdCounter_ = 0;
    bool isOpen_ = false;
    float scLpL_ = 0.0f;
    float scLpR_ = 0.0f;
};

// ============================================================================
// 6. Trami Lo-Fi (Bitcrusher, Sample-Rate Reducer, Tone & Vinyl Noise)
// ============================================================================
class TramiLoFiEffect final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-lofi", "Trami Lo-Fi", "Distortion", 0xffec4899, false};
    }

    TramiLoFiEffect()
        : BuiltInEffectPlugin(meta(), {
              {"bits",   "Bits",   "bit", 2.0f, 16.0f,      8.0f, 1.0f,  1},
              {"down",   "Crush",  "x",   1.0f, 32.0f,      4.0f, 0.50f, 1},
              {"tone",   "Tone",   "Hz",  600.0f, 18000.0f, 6500.0f, 0.35f, 0},
              {"noise",  "Noise",  "%",   0.0f, 100.0f,     6.0f, 1.0f,  0},
              {"mix",    "Mix",    "%",   0.0f, 100.0f,   100.0f, 1.0f,  0},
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
        holdL_ = holdR_ = 0.0f;
        lpL_ = lpR_ = 0.0f;
        phaseAccum_ = 0.0f;
    }

    void processDsp(float* left, float* right, int numSamples) override
    {
        const float bits = std::clamp(paramValue(0), 2.0f, 16.0f);
        const float step = std::pow(2.0f, bits - 1.0f);
        const float invStep = 1.0f / step;
        const float downsample = std::clamp(paramValue(1), 1.0f, 32.0f);
        const float toneHz = std::clamp(paramValue(2), 600.0f, static_cast<float>(currentSampleRate_ * 0.45));
        const float noiseAmt = std::clamp(paramValue(3) * 0.01f, 0.0f, 1.0f) * 0.025f;
        const float mix = std::clamp(paramValue(4) * 0.01f, 0.0f, 1.0f);

        const float lpAlpha = 1.0f - std::exp(-static_cast<float>(kTwoPi) * toneHz / static_cast<float>(currentSampleRate_));

        for (int i = 0; i < numSamples; ++i)
        {
            const float dryL = left[i];
            const float dryR = right[i];

            phaseAccum_ += 1.0f;
            if (phaseAccum_ >= downsample)
            {
                phaseAccum_ -= downsample;
                holdL_ = std::round(std::clamp(dryL, -1.0f, 1.0f) * step) * invStep;
                holdR_ = std::round(std::clamp(dryR, -1.0f, 1.0f) * step) * invStep;
            }

            float wetL = holdL_;
            float wetR = holdR_;
            if (noiseAmt > 1e-6f)
            {
                rng_ = rng_ * 1664525u + 1013904223u;
                const float nL = (static_cast<float>(static_cast<std::int32_t>(rng_)) / 2147483648.0f) * noiseAmt;
                rng_ = rng_ * 1664525u + 1013904223u;
                const float nR = (static_cast<float>(static_cast<std::int32_t>(rng_)) / 2147483648.0f) * noiseAmt;
                wetL += nL;
                wetR += nR;
            }

            lpL_ += lpAlpha * (wetL - lpL_);
            lpR_ += lpAlpha * (wetR - lpR_);

            left[i]  = dryL * (1.0f - mix) + lpL_ * mix;
            right[i] = dryR * (1.0f - mix) + lpR_ * mix;
        }
    }

private:
    float holdL_ = 0.0f, holdR_ = 0.0f;
    float lpL_ = 0.0f, lpR_ = 0.0f;
    float phaseAccum_ = 0.0f;
    std::uint32_t rng_ = 0x13579bdfu;
};

// ============================================================================
// 7. Trami Keys (16-Voice FM E-Piano / Wurlitzer / FM Bell / Organ + Tremolo)
// ============================================================================
class TramiKeysInstrument final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-keys", "Trami Keys", "Synth", 0xfff59e0b, true};
    }

    TramiKeysInstrument()
        : BuiltInEffectPlugin(meta(), {
              {"patch",     "Patch",     "",   0.0f, 3.0f,       0.0f, 1.0f,  0, {"Rhodes", "Wurlitzer", "FM Bell", "Organ"}},
              {"bright",    "Bright",    "%",  0.0f, 100.0f,    55.0f, 1.0f,  0},
              {"decay",     "Decay",     "ms", 80.0f, 4000.0f, 1400.0f, 0.40f, 0},
              {"release",   "Release",   "ms", 30.0f, 2500.0f,  320.0f, 0.40f, 0},
              {"tremRate",  "Trem Rate", "Hz", 0.5f, 10.0f,      4.2f, 0.50f, 1},
              {"tremDepth", "Tremolo",   "%",  0.0f, 100.0f,    25.0f, 1.0f,  0},
              {"gain",      "Gain",      "dB", -18.0f, 12.0f,    0.0f, 1.0f,  1},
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
        tremPhase_ = 0.0;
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

        const int patch = std::clamp(static_cast<int>(std::llround(paramValue(0))), 0, 3);
        const float bright = std::clamp(paramValue(1) * 0.01f, 0.0f, 1.0f);
        const float decSec = std::max(0.08f, paramValue(2) * 0.001f);
        const float relSec = std::max(0.03f, paramValue(3) * 0.001f);
        const double tremRate = std::clamp<double>(paramValue(4), 0.5, 10.0);
        const float tremDepth = std::clamp(paramValue(5) * 0.01f, 0.0f, 1.0f);
        const float outGain = dbToLinear(paramValue(6)) * 0.32f;

        const float sr = static_cast<float>(currentSampleRate_);
        const float attInc = 1.0f / std::max(1.0f, 0.0035f * sr);
        const float decMul = std::exp(-3.5f / std::max(1.0f, decSec * sr));
        const float modDecMul = std::exp(-6.0f / std::max(1.0f, (decSec * 0.35f) * sr));
        const float relMul = std::exp(-5.0f / std::max(1.0f, relSec * sr));
        const double tremInc = tremRate / currentSampleRate_;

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
                        if (v.env >= 1.0f) { v.env = 1.0f; v.stage = Stage::Decay; }
                    }
                    else if (v.stage == Stage::Decay)
                    {
                        if (patch == 3) // Organ sustains full until NoteOff
                            v.env = 0.92f + (v.env - 0.92f) * decMul;
                        else
                        {
                            v.env *= decMul;
                            if (v.env < 1e-4f) { v.active = false; continue; }
                        }
                    }
                    else
                    {
                        v.env *= relMul;
                        if (v.env < 1e-4f) { v.active = false; continue; }
                    }
                    v.modEnv *= modDecMul;

                    const double freq = 440.0 * std::pow(2.0, (static_cast<double>(v.note) + pitchBendSemis_ - 69.0) / 12.0);
                    const float dt = static_cast<float>(freq / currentSampleRate_);
                    v.phaseC += dt;
                    if (v.phaseC >= 1.0f) v.phaseC -= 1.0f;

                    float s = 0.0f;
                    if (patch == 0) // Rhodes: 1:1 warm tine + 14:1 bell attack
                    {
                        v.phaseM1 += dt * 1.0f;  if (v.phaseM1 >= 1.0f) v.phaseM1 -= 1.0f;
                        v.phaseM2 += dt * 14.0f; if (v.phaseM2 >= 1.0f) v.phaseM2 -= 1.0f;
                        const float idx1 = (0.5f + bright * 1.6f) * v.velocity * (0.35f + 0.65f * v.modEnv);
                        const float idx2 = bright * 0.55f * v.velocity * v.modEnv * v.modEnv;
                        const float mod = idx1 * std::sin(v.phaseM1 * static_cast<float>(kTwoPi))
                                        + idx2 * std::sin(v.phaseM2 * static_cast<float>(kTwoPi));
                        s = std::sin(v.phaseC * static_cast<float>(kTwoPi) + mod);
                    }
                    else if (patch == 1) // Wurlitzer: 2:1 barky reed
                    {
                        v.phaseM1 += dt * 2.0f; if (v.phaseM1 >= 1.0f) v.phaseM1 -= 1.0f;
                        v.phaseM2 += dt * 4.0f; if (v.phaseM2 >= 1.0f) v.phaseM2 -= 1.0f;
                        const float idx1 = (0.7f + bright * 2.1f) * v.velocity * (0.25f + 0.75f * v.modEnv);
                        const float mod = idx1 * std::sin(v.phaseM1 * static_cast<float>(kTwoPi))
                                        + 0.35f * bright * v.modEnv * std::sin(v.phaseM2 * static_cast<float>(kTwoPi));
                        s = std::tanh(std::sin(v.phaseC * static_cast<float>(kTwoPi) + mod) * 1.25f);
                    }
                    else if (patch == 2) // FM Bell: 3.5:1 glassy metallic
                    {
                        v.phaseM1 += dt * 3.5f; if (v.phaseM1 >= 1.0f) v.phaseM1 -= 1.0f;
                        v.phaseM2 += dt * 7.0f; if (v.phaseM2 >= 1.0f) v.phaseM2 -= 1.0f;
                        const float idx = (1.0f + bright * 3.2f) * v.velocity * v.modEnv;
                        const float mod = idx * std::sin(v.phaseM1 * static_cast<float>(kTwoPi))
                                        + idx * 0.3f * std::sin(v.phaseM2 * static_cast<float>(kTwoPi));
                        s = std::sin(v.phaseC * static_cast<float>(kTwoPi) + mod);
                    }
                    else // Organ: additive drawbars (16', 8', 5 1/3', 4', 2')
                    {
                        v.phaseM1 += dt * 2.0f; if (v.phaseM1 >= 1.0f) v.phaseM1 -= 1.0f;
                        v.phaseM2 += dt * 3.0f; if (v.phaseM2 >= 1.0f) v.phaseM2 -= 1.0f;
                        const float p = v.phaseC * static_cast<float>(kTwoPi);
                        s = 0.55f * std::sin(p)
                          + 0.35f * std::sin(v.phaseM1 * static_cast<float>(kTwoPi))
                          + (0.18f + 0.25f * bright) * std::sin(v.phaseM2 * static_cast<float>(kTwoPi))
                          + (0.08f + 0.22f * bright) * std::sin(p * 4.0f);
                        s *= 0.72f;
                    }

                    // Gentle keyboard stereo spread (low notes slightly left, high notes slightly right)
                    const float pan = std::clamp((static_cast<float>(v.note) - 60.0f) * 0.012f, -0.35f, 0.35f);
                    const float amp = s * v.env * v.velocity;
                    sumL += amp * (1.0f - pan);
                    sumR += amp * (1.0f + pan);
                }

                // Classic Rhodes stereo auto-pan / tremolo
                const float tremSin = std::sin(static_cast<float>(tremPhase_ * kTwoPi));
                const float gainL = 1.0f - tremDepth * (0.5f + 0.5f * tremSin);
                const float gainR = 1.0f - tremDepth * (0.5f - 0.5f * tremSin);
                tremPhase_ += tremInc;
                if (tremPhase_ >= 1.0)
                    tremPhase_ -= 1.0;

                left[i]  = sumL * outGain * gainL;
                right[i] = sumR * outGain * gainR;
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
            handleMidiMessage(metadata.getMessage());
        }
        if (cursor < numSamples)
            renderSpan(cursor, numSamples);
    }

private:
    enum class Stage { Attack, Decay, Release };
    struct Voice
    {
        bool active = false;
        bool heldBySustain = false;
        int note = 60;
        float velocity = 0.8f;
        Stage stage = Stage::Attack;
        float env = 0.0f;
        float modEnv = 1.0f;
        float phaseC = 0.0f;
        float phaseM1 = 0.0f;
        float phaseM2 = 0.0f;
        std::uint64_t age = 0;
    };

    void handleMidiMessage(const juce::MidiMessage& msg) noexcept
    {
        if (msg.isNoteOn() && msg.getVelocity() > 0)
        {
            const int note = msg.getNoteNumber();
            const float vel = msg.getFloatVelocity();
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
            slot->modEnv = 1.0f;
            slot->phaseC = slot->phaseM1 = slot->phaseM2 = 0.0f;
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

    static constexpr int kMaxVoices = 16;
    std::array<Voice, kMaxVoices> voices_{};
    bool sustainHeld_ = false;
    double pitchBendSemis_ = 0.0;
    double tremPhase_ = 0.0;
    std::uint64_t voiceAge_ = 0;
};

// ============================================================================
// 8. Trami Bass (Monophonic Legato Sub / 808 / Acid Saw / Reese with Glide)
// ============================================================================
class TramiBassInstrument final : public BuiltInEffectPlugin
{
public:
    static BuiltInFxMeta meta() noexcept
    {
        return {"builtin://trami-bass", "Trami Bass", "Synth", 0xffef4444, true};
    }

    TramiBassInstrument()
        : BuiltInEffectPlugin(meta(), {
              {"mode",     "Mode",      "",   0.0f, 3.0f,       1.0f, 1.0f,  0, {"Sub", "808", "Acid Saw", "Reese"}},
              {"glide",    "Glide",     "ms", 0.0f, 300.0f,    20.0f, 0.45f, 0},
              {"pitchEnv", "Pitch Env", "st", 0.0f, 36.0f,     12.0f, 1.0f,  0},
              {"pitchDec", "Pitch Dec", "ms", 10.0f, 400.0f,   65.0f, 0.45f, 0},
              {"cutoff",   "Cutoff",    "Hz", 80.0f, 16000.0f, 1800.0f, 0.30f, 0},
              {"reso",     "Reso",      "%",  0.0f, 90.0f,     25.0f, 1.0f,  0},
              {"drive",    "Drive",     "%",  0.0f, 100.0f,    20.0f, 1.0f,  0},
              {"release",  "Release",   "ms", 10.0f, 2000.0f, 220.0f, 0.40f, 0},
          })
    {
    }

    double getTailLengthSeconds() const override { return 2.2; }

protected:
    void prepareDsp(double sr, int) override
    {
        currentSampleRate_ = std::max(8000.0, sr);
        resetDsp();
    }

    void resetDsp() override
    {
        active_ = false;
        heldNoteCount_ = 0;
        sustainHeld_ = false;
        env_ = 0.0f;
        pitchEnvVal_ = 0.0f;
        phase_ = phase2_ = subPhase_ = 0.0f;
        ic1L_ = ic2L_ = ic1R_ = ic2R_ = 0.0f;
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

        const int mode = std::clamp(static_cast<int>(std::llround(paramValue(0))), 0, 3);
        const float glideSec = std::max(0.0f, paramValue(1) * 0.001f);
        const float pitchAmt = std::clamp(paramValue(2), 0.0f, 36.0f);
        const float pitchDecSec = std::max(0.01f, paramValue(3) * 0.001f);
        const float cutoffHz = std::clamp(paramValue(4), 80.0f, static_cast<float>(currentSampleRate_ * 0.44));
        const float reso = std::clamp(paramValue(5) * 0.01f, 0.0f, 0.90f);
        const float drive = 1.0f + std::clamp(paramValue(6) * 0.01f, 0.0f, 1.0f) * 5.0f;
        const float relSec = std::max(0.01f, paramValue(7) * 0.001f);

        const float sr = static_cast<float>(currentSampleRate_);
        const float attInc = 1.0f / std::max(1.0f, 0.002f * sr);
        const float relMul = std::exp(-5.0f / std::max(1.0f, relSec * sr));
        const float pDecMul = std::exp(-5.0f / std::max(1.0f, pitchDecSec * sr));
        const float glideAlpha = (glideSec > 0.0005f)
            ? (1.0f - std::exp(-1.0f / std::max(1.0f, glideSec * sr)))
            : 1.0f;
        const float k = 2.0f * (1.0f - reso * 0.90f);
        const float maxHz = sr * 0.44f;

        auto renderSpan = [&](int start, int end)
        {
            for (int i = start; i < end; ++i)
            {
                if (!active_)
                    continue;

                if (stage_ == Stage::Attack)
                {
                    env_ += attInc;
                    if (env_ >= 1.0f) { env_ = 1.0f; stage_ = Stage::Sustain; }
                }
                else if (stage_ == Stage::Release)
                {
                    env_ *= relMul;
                    if (env_ < 1e-4f) { active_ = false; continue; }
                }
                pitchEnvVal_ *= pDecMul;

                currentNote_ += glideAlpha * (targetNote_ - currentNote_);
                const double noteSemi = static_cast<double>(currentNote_) + pitchBendSemis_
                                      + static_cast<double>(pitchAmt * pitchEnvVal_);
                const double freq = 440.0 * std::pow(2.0, (noteSemi - 69.0) / 12.0);
                const float dt = static_cast<float>(std::clamp(freq / currentSampleRate_, 1e-6, 0.45));

                phase_ += dt;
                if (phase_ >= 1.0f) phase_ -= 1.0f;

                float sL = 0.0f;
                float sR = 0.0f;
                if (mode == 0) // Pure Sub (Sine + warm 2nd harmonic)
                {
                    const float p = phase_ * static_cast<float>(kTwoPi);
                    sL = sR = 0.85f * std::sin(p) + 0.15f * std::sin(p * 2.0f);
                }
                else if (mode == 1) // 808 (punchy sine + subtle triangle saturation)
                {
                    const float p = phase_ * static_cast<float>(kTwoPi);
                    const float tri = 4.0f * std::abs(phase_ - 0.5f) - 1.0f;
                    sL = sR = std::tanh((0.80f * std::sin(p) + 0.25f * tri) * (1.2f + 0.4f * pitchEnvVal_));
                }
                else if (mode == 2) // Acid Saw + Sub octave
                {
                    subPhase_ += dt * 0.5f;
                    if (subPhase_ >= 1.0f) subPhase_ -= 1.0f;
                    const float saw = (2.0f * phase_ - 1.0f) - polyBlep(phase_, dt);
                    const float sub = std::sin(subPhase_ * static_cast<float>(kTwoPi));
                    sL = sR = 0.72f * saw + 0.35f * sub;
                }
                else // Reese (detuned stereo saws + mono sub)
                {
                    const float dt2 = dt * 1.012f;
                    phase2_ += dt2;
                    if (phase2_ >= 1.0f) phase2_ -= 1.0f;
                    subPhase_ += dt * 0.5f;
                    if (subPhase_ >= 1.0f) subPhase_ -= 1.0f;
                    const float saw1 = (2.0f * phase_ - 1.0f) - polyBlep(phase_, dt);
                    const float saw2 = (2.0f * phase2_ - 1.0f) - polyBlep(phase2_, dt2);
                    const float sub = std::sin(subPhase_ * static_cast<float>(kTwoPi));
                    sL = 0.50f * saw1 + 0.35f * saw2 + 0.35f * sub;
                    sR = 0.35f * saw1 + 0.50f * saw2 + 0.35f * sub;
                }

                // ZDF SVF LowPass with subtle pitch-env filter punch
                const float fc = std::clamp(cutoffHz * (1.0f + pitchEnvVal_ * 0.8f), 40.0f, maxHz);
                const float g = std::tan(static_cast<float>(kPi) * fc / sr);
                const float a1 = 1.0f / (1.0f + g * (g + k));
                const float a2 = g * a1;
                const float a3 = g * a2;

                auto filterCh = [&](float x, float& ic1, float& ic2) noexcept -> float
                {
                    const float v3 = x - ic2;
                    const float v1 = a1 * ic1 + a2 * v3;
                    const float v2 = ic2 + a2 * ic1 + a3 * v3;
                    ic1 = 2.0f * v1 - ic1;
                    ic2 = 2.0f * v2 - ic2;
                    return v2;
                };

                float fL = filterCh(sL, ic1L_, ic2L_);
                float fR = filterCh(sR, ic1R_, ic2R_);
                if (drive > 1.001f)
                {
                    const float invNorm = 1.0f / std::tanh(drive);
                    fL = std::tanh(fL * drive) * invNorm;
                    fR = std::tanh(fR * drive) * invNorm;
                }

                const float amp = env_ * velocity_ * 0.55f;
                left[i]  = fL * amp;
                right[i] = fR * amp;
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
            handleMidiMessage(metadata.getMessage());
        }
        if (cursor < numSamples)
            renderSpan(cursor, numSamples);
    }

private:
    enum class Stage { Attack, Sustain, Release };

    void handleMidiMessage(const juce::MidiMessage& msg) noexcept
    {
        auto removeHeldNote = [this](int note) noexcept
        {
            int write = 0;
            for (int r = 0; r < heldNoteCount_; ++r)
                if (heldNotes_[static_cast<std::size_t>(r)] != note)
                    heldNotes_[static_cast<std::size_t>(write++)] = heldNotes_[static_cast<std::size_t>(r)];
            heldNoteCount_ = write;
        };

        if (msg.isNoteOn() && msg.getVelocity() > 0)
        {
            const int note = msg.getNoteNumber();
            const bool legato = active_ && stage_ != Stage::Release && heldNoteCount_ > 0;
            removeHeldNote(note);
            if (heldNoteCount_ < static_cast<int>(heldNotes_.size()))
                heldNotes_[static_cast<std::size_t>(heldNoteCount_++)] = note;
            else
                heldNotes_.back() = note;

            targetNote_ = static_cast<float>(note);
            if (!legato)
            {
                currentNote_ = targetNote_;
                active_ = true;
                stage_ = Stage::Attack;
                env_ = 0.0f;
                pitchEnvVal_ = 1.0f;
                velocity_ = msg.getFloatVelocity();
            }
            else
            {
                velocity_ = msg.getFloatVelocity();
                pitchEnvVal_ = 0.35f; // gentle legato re-accent
            }
        }
        else if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
        {
            const int note = msg.getNoteNumber();
            removeHeldNote(note);
            if (heldNoteCount_ > 0)
            {
                targetNote_ = static_cast<float>(heldNotes_[static_cast<std::size_t>(heldNoteCount_ - 1)]);
            }
            else if (!sustainHeld_ && active_)
            {
                stage_ = Stage::Release;
            }
        }
        else if (msg.isSustainPedalOn())
        {
            sustainHeld_ = true;
        }
        else if (msg.isSustainPedalOff())
        {
            sustainHeld_ = false;
            if (heldNoteCount_ == 0 && active_)
                stage_ = Stage::Release;
        }
        else if (msg.isPitchWheel())
        {
            pitchBendSemis_ = (static_cast<double>(msg.getPitchWheelValue() - 8192) / 8192.0) * 2.0;
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            sustainHeld_ = false;
            heldNoteCount_ = 0;
            if (active_)
                stage_ = Stage::Release;
        }
    }

    bool active_ = false;
    bool sustainHeld_ = false;
    Stage stage_ = Stage::Attack;
    float currentNote_ = 36.0f;
    float targetNote_ = 36.0f;
    float velocity_ = 0.9f;
    float env_ = 0.0f;
    float pitchEnvVal_ = 0.0f;
    float phase_ = 0.0f, phase2_ = 0.0f, subPhase_ = 0.0f;
    float ic1L_ = 0.0f, ic2L_ = 0.0f, ic1R_ = 0.0f, ic2R_ = 0.0f;
    double pitchBendSemis_ = 0.0;
    std::array<int, 16> heldNotes_{};
    int heldNoteCount_ = 0;
};

} // namespace

void BuiltInFxPack::appendEffectDescriptions(juce::Array<juce::PluginDescription>& list)
{
    addPluginDesc(list, TramiSaturatorEffect::meta());
    addPluginDesc(list, TramiChorusEffect::meta());
    addPluginDesc(list, TramiFilterEffect::meta());
    addPluginDesc(list, TramiUtilityEffect::meta());
    addPluginDesc(list, TramiGateEffect::meta());
    addPluginDesc(list, TramiLoFiEffect::meta());
}

void BuiltInFxPack::appendInstrumentDescriptions(juce::Array<juce::PluginDescription>& list)
{
    addPluginDesc(list, TramiKeysInstrument::meta());
    addPluginDesc(list, TramiBassInstrument::meta());
}

std::unique_ptr<juce::AudioPluginInstance> BuiltInFxPack::createInstance(const juce::String& fileOrIdentifier)
{
    if (fileOrIdentifier == TramiSaturatorEffect::meta().identifier)
        return std::make_unique<TramiSaturatorEffect>();
    if (fileOrIdentifier == TramiChorusEffect::meta().identifier)
        return std::make_unique<TramiChorusEffect>();
    if (fileOrIdentifier == TramiFilterEffect::meta().identifier)
        return std::make_unique<TramiFilterEffect>();
    if (fileOrIdentifier == TramiUtilityEffect::meta().identifier)
        return std::make_unique<TramiUtilityEffect>();
    if (fileOrIdentifier == TramiGateEffect::meta().identifier)
        return std::make_unique<TramiGateEffect>();
    if (fileOrIdentifier == TramiLoFiEffect::meta().identifier)
        return std::make_unique<TramiLoFiEffect>();
    if (fileOrIdentifier == TramiKeysInstrument::meta().identifier)
        return std::make_unique<TramiKeysInstrument>();
    if (fileOrIdentifier == TramiBassInstrument::meta().identifier)
        return std::make_unique<TramiBassInstrument>();
    return nullptr;
}

} // namespace trami
