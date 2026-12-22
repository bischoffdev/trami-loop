#pragma once

#include "model/Pattern.h"
#include "model/Song.h"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace trami
{

struct ImportedMidiTrack
{
    std::string name;
    int channel = 0;           ///< 1..16 if all events share a channel, else 0 (omni)
    bool isDrumTrack = false;  ///< True if events are on GM drum channel 10
    double lengthSteps = 32.0; ///< Rounded clip duration in 1/32 steps
    std::vector<MidiNote> notes;
    std::vector<MidiCCEvent> ccEvents;
};

struct MidiImportResult
{
    std::optional<double> bpm;
    std::optional<std::pair<int, int>> timeSignature; ///< {numerator, denominator}
    std::vector<ImportedMidiTrack> tracks;
};

/// Standard MIDI File (.mid / .midi) importer and exporter.
class MidiFileIO
{
public:
    /// Returns true if the file path has a .mid or .midi extension.
    static bool isMidiFile(const std::filesystem::path& path);

    /// Imports a Standard MIDI File (.mid / .midi) into TramiLoop tracks/notes/CCs.
    static std::optional<MidiImportResult> importMidiFile(const std::filesystem::path& path);

    /// Exports all MIDI tracks in `patternId` to a Standard MIDI File (Type 1, 480 PPQN).
    /// When `loopRegionOnly` is true and `loopEndStep > loopStartStep`, exports only the loop range
    /// shifted so loopStartStep becomes tick 0.
    static bool exportMidiFile(const Song& song, PatternId patternId, const std::filesystem::path& destPath,
                               bool loopRegionOnly = false, int loopStartStep = 0, int loopEndStep = 0);
};

} // namespace trami
