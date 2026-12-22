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

    /// Returns the canonical project file path for a project directory (e.g. MySong/MySong.trami).
    static std::filesystem::path projectFilePath(const std::filesystem::path& projectDir);

    /// Resolves a project directory or .trami file path to the actual .trami file on disk
    /// (supports both <FolderName>.trami and legacy project.trami). Returns empty path if none found.
    static std::filesystem::path resolveProjectFile(const std::filesystem::path& path);

    /// Renames a saved project folder and its inner .trami file to `newName`.
    /// Returns the new project directory path on success, or std::nullopt if invalid/already exists.
    static std::optional<std::filesystem::path> renameProject(const std::filesystem::path& currentDir,
                                                              const std::string& newName);

    /// Loads a project from projectDir/<Name>.trami (or legacy project.trami) and decodes audio files in projectDir/samples/.
    static std::optional<Song> loadProject(const std::filesystem::path& projectDir, StretchCache& stretchCache,
                                          SampleImporter& importer, double sampleRate);

    /// Exports a self-contained portable project archive (.trami-zip) bundling the .trami file
    /// and all referenced audio samples inside a single zip file for sharing across machines.
    static bool exportPortableArchive(const Song& song, const StretchCache& stretchCache,
                                      const std::filesystem::path& zipPath);

    struct PortableImportResult
    {
        Song song;
        std::filesystem::path extractedProjectDir;
    };

    /// Extracts a portable .trami-zip archive into `extractDir` and loads the contained project.
    static std::optional<PortableImportResult> importPortableArchive(const std::filesystem::path& zipPath,
                                                                     const std::filesystem::path& extractDir,
                                                                     StretchCache& stretchCache,
                                                                     SampleImporter& importer,
                                                                     double sampleRate);
};

} // namespace trami
