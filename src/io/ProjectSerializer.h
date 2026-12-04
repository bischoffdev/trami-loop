#pragma once

#include "engine/StretchCache.h"
#include "io/SampleImporter.h"
#include "model/Song.h"

#include <filesystem>
#include <optional>
#include <string>

namespace trami
{

class ProjectSerializer
{
public:
    /// Saves the song document. Audio owned by the project (recordings, edits, slices, or library
    /// files that no longer exist) is written to projectDir/samples/; external library files are
    /// only referenced by path (see Sample::sourcePath).
    static bool saveProject(const Song& song, const StretchCache& stretchCache,
                            const std::filesystem::path& projectDir);

    /// Recursively searches searchRoot for audio files matching the names of missing samples and
    /// reloads them. Returns the number of samples relinked.
    static int relinkMissingSamples(Song& song, StretchCache& stretchCache, SampleImporter& importer,
                                    double sampleRate, const std::filesystem::path& searchRoot);

    /// Loads a project from projectDir/project.trami and decodes audio files in projectDir/samples/.
    static std::optional<Song> loadProject(const std::filesystem::path& projectDir, StretchCache& stretchCache,
                                          SampleImporter& importer, double sampleRate);
};

} // namespace trami
