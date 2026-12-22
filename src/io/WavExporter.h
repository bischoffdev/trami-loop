#pragma once

#include "engine/StretchCache.h"
#include "model/Song.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace trami
{

class AudioPluginProcessor;

enum class ExportFormat
{
    Wav = 0,
    Flac = 1,
    Aiff = 2,
    OggVorbis = 3,
    Mp3 = 4
};

enum class ExportRange
{
    FullSong = 0,
    LoopRegion = 1
};

enum class ExportMode
{
    MasterMix = 0,
    IndividualTracks = 1,
    FolderGroups = 2
};

struct ExportOptions
{
    double sampleRate = 44100.0;
    int bitsPerSample = 24;
    ExportFormat format = ExportFormat::Wav;
    int qualityOptionIndex = 6; // Used by Ogg Vorbis (0..10) / FLAC compression
    int mp3BitrateKbps = 256;   // Used by MP3 (128, 192, 256, 320)
    ExportRange range = ExportRange::FullSong;
    int loopStartStep = 0;
    int loopEndStep = 0;
    ExportMode mode = ExportMode::MasterMix;

    // Optional output metadata tags (ID3v2 for MP3, Vorbis/FLAC/RIFF tags for other formats)
    std::string title;
    std::string artist;
    std::string album;
};

class WavExporter
{
public:
    using ProgressCallback = std::function<void(float progress0to1)>;
    using StatusCallback = std::function<void(const std::string& statusText)>;

    static std::string fileExtension(ExportFormat format);

    /// Renders the complete song arrangement offline to a single file (WAV or chosen format).
    static bool exportMixdown(const Song& song, StretchCache& stretchCache, const ExportOptions& options,
                              const std::filesystem::path& outputFile,
                              ProgressCallback progress = nullptr,
                              AudioPluginProcessor* pluginProcessor = nullptr);

    /// Exports Master Mix, Individual Track Stems, or Folder-Merged Stems according to `options`.
    /// For `MasterMix`, writes `<outputDir>/<baseName>.<ext>`.
    /// For `IndividualTracks` / `FolderGroups`, writes one file per stem into `outputDir`.
    static bool exportAudio(const Song& song, StretchCache& stretchCache, const ExportOptions& options,
                            const std::filesystem::path& outputDir, const std::string& baseName,
                            ProgressCallback progress = nullptr,
                            StatusCallback status = nullptr,
                            AudioPluginProcessor* pluginProcessor = nullptr,
                            std::atomic<bool>* cancelRequested = nullptr,
                            std::vector<std::filesystem::path>* writtenFiles = nullptr);
};

} // namespace trami
