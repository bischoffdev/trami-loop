#pragma once

#include "engine/BuiltInFx.h"

#include <memory>

namespace trami
{

/// Factory & metadata registry for the extended built-in DSP effects (Paket 1) and synths (Paket 2).
class BuiltInFxPack
{
public:
    static void appendEffectDescriptions(juce::Array<juce::PluginDescription>& list);
    static void appendInstrumentDescriptions(juce::Array<juce::PluginDescription>& list);
    static std::unique_ptr<juce::AudioPluginInstance> createInstance(const juce::String& fileOrIdentifier);
};

} // namespace trami
