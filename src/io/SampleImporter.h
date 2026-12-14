#pragma once

#include "engine/AudioData.h"
#include "model/Sample.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace trami
{

struct ImportResult
{
    Sample sample;
    AudioData audio;
};

/// Parsed metadata from a 44-byte Windows Audio CD (.cda) RIFF/CDDA track stub.
struct CdaTrackInfo
{
    std::uint16_t version = 0;
    std::uint16_t trackNumber = 0;
    std::uint32_t discSerial = 0;
    std::uint32_t startSector = 0;   ///< HSG / LBA start sector (1 sector = 588 stereo frames @ 44.1 kHz).
    std::uint32_t lengthSectors = 0; ///< Number of CD-DA sectors.

    double durationSeconds() const noexcept
    {
        return static_cast<double>(lengthSectors) / 75.0;
    }
};

class SampleImporter
{
public:
    SampleImporter();

    /// Reads an audio file (WAV, AIFF, FLAC, MP3, OGG, or Windows CDA), resamples to targetSampleRate
    /// if necessary, and optionally copies (or renders for CDA) it into targetFolder/samples/.
    std::optional<ImportResult> importFile(const std::filesystem::path& sourceFile, double targetSampleRate,
                                          SampleKind kind, int loopBars = 1,
                                          const std::optional<std::filesystem::path>& projectDir = std::nullopt,
                                          double refBpm = 120.0);

    /// Decodes an audio file into an AudioData buffer at targetSampleRate without copying.
    std::optional<AudioData> loadAudioData(const std::filesystem::path& file, double targetSampleRate);

    bool isSupportedFormat(const std::filesystem::path& file) const;

    /// Case-insensitive check for supported sample extensions (.wav, .aif, .aiff, .flac, .mp3, .ogg, .cda).
    static bool isSupportedExtension(const std::filesystem::path& file);
    static bool isSupportedExtension(const juce::String& filePathOrName);

    /// Parses a 44-byte RIFF/CDDA .cda file header.
    static std::optional<CdaTrackInfo> parseCdaHeader(const std::uint8_t* data, std::size_t size);

private:
    std::optional<AudioData> loadCdaAudioData(const std::filesystem::path& file, double targetSampleRate) const;
    juce::AudioFormatManager formatManager_;
};

} // namespace trami
