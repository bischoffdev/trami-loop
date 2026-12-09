#pragma once

#include "model/Arrangement.h"
#include "model/Pattern.h"
#include "model/Sample.h"
#include "model/Timing.h"

#include <optional>
#include <string>
#include <vector>

namespace trami
{

/// The complete document. All edits go through these methods, which keep the
/// song consistent (valid references, clips inside patterns, no overlapping
/// blocks). Methods return false / nullopt when an edit is rejected.
class Song
{
public:
    // --- Global settings -----------------------------------------------------
    double bpm() const noexcept { return bpm_; }
    double swing() const noexcept { return swing_; }
    GroovePreset groovePreset() const noexcept { return groovePreset_; }
    float masterVolume() const noexcept { return masterVolume_; }
    int projectRootNote() const noexcept { return projectRootNote_; }
    int timeSigNumerator() const noexcept { return timeSigNumerator_; }
    int timeSigDenominator() const noexcept { return timeSigDenominator_; }
    int stepsPerBeat() const noexcept { return std::max(1, 32 / timeSigDenominator_); }
    int stepsPerBar() const noexcept { return timeSigNumerator_ * stepsPerBeat(); }
    bool autoCrossfadeEnabled() const noexcept { return autoCrossfadeEnabled_; }
    bool envelopeLockEnabled() const noexcept { return envelopeLockEnabled_; }
    bool rippleEditEnabled() const noexcept { return rippleEditEnabled_; }
    bool pdcEnabled() const noexcept { return pdcEnabled_; }
    int projectLatencySamples() const noexcept { return projectLatencySamples_; }

    void setBpm(double bpm) noexcept;
    void setSwing(double swing) noexcept;
    void setGroovePreset(GroovePreset preset) noexcept;
    void setMasterVolume(float volume) noexcept;
    void setProjectRootNote(int rootNote) noexcept;
    void setTimeSignature(int numerator, int denominator) noexcept;
    void setAutoCrossfadeEnabled(bool enabled) noexcept { autoCrossfadeEnabled_ = enabled; }
    void setEnvelopeLockEnabled(bool enabled) noexcept { envelopeLockEnabled_ = enabled; }
    void setRippleEditEnabled(bool enabled) noexcept { rippleEditEnabled_ = enabled; }
    void setPdcEnabled(bool enabled) noexcept { pdcEnabled_ = enabled; }
    void setProjectLatencySamples(int samples) noexcept { projectLatencySamples_ = std::max(0, samples); }

    // --- Plugin Delay Compensation (PDC) & Latency Queries -------------------
    bool setPatternTrackLatency(PatternId pattern, int trackIndex, int latencySamples);
    int patternTrackLatency(PatternId pattern, int trackIndex) const noexcept;
    int channelLatencySamples(PatternId pattern, int trackIndex) const noexcept;
    int maxChannelLatencySamples(PatternId pattern) const noexcept;
    int channelCompensationSamples(PatternId pattern, int trackIndex) const noexcept;
    int masterLatencySamples(PatternId pattern) const noexcept;
    int totalProjectLatencySamples(PatternId pattern) const noexcept;

    /// Returns total transpose in semitones combining master project key conforming (for Loops with a rootNote)
    /// and the clip's individual transposeSemitones.
    int effectiveClipTranspose(const Sample* sample, int clipTransposeSemitones, SampleKind trackKind) const noexcept;
    double defaultClipSpanSteps(const Clip& clip, int trackIndex, PatternId patternId) const noexcept;

    // --- Samples -------------------------------------------------------------
    SampleId addSample(Sample sample);
    bool removeSample(SampleId id); ///< Also removes all clips using it.
    const Sample* findSample(SampleId id) const noexcept;
    Sample* findSample(SampleId id) noexcept;
    const std::vector<Sample>& samples() const noexcept { return samples_; }

    // --- Patterns ------------------------------------------------------------
    PatternId addPattern(std::string name, int lengthBars);
    std::optional<PatternId> duplicatePattern(PatternId id);
    bool renamePattern(PatternId id, std::string name);
    bool setPatternLength(PatternId id, int lengthBars); ///< Drops clips beyond the new end.
    bool removePattern(PatternId id);                    ///< Also removes its blocks.
    const Pattern* findPattern(PatternId id) const noexcept;
    Pattern* findPattern(PatternId id) noexcept;
    const std::vector<Pattern>& patterns() const noexcept { return patterns_; }
    std::vector<Pattern>& patterns() noexcept { return patterns_; }

    // --- Clips ---------------------------------------------------------------
    std::optional<ClipId> placeClip(PatternId pattern, int track, SampleId sample, double startStep,
                                    double lengthSteps = 0.0, double offsetSteps = 0.0);
    std::optional<ClipId> placeMidiClip(PatternId pattern, int track, double startStep,
                                        double lengthSteps = static_cast<double>(kStepsPerBar));
    bool setClipMidiNotes(PatternId pattern, ClipId clip, std::vector<MidiNote> notes);
    bool setClipMidiCC(PatternId pattern, ClipId clip, std::vector<MidiCCEvent> cc);
    bool resizeClip(PatternId pattern, ClipId clip, double newStartStep, double newLengthSteps, double newOffsetSteps);
    bool setClipEnvelope(PatternId pattern, ClipId clip, float gain, float fadeInSteps, float fadeOutSteps);
    bool setClipVolumeEnvelope(PatternId pattern, ClipId clip, std::vector<EnvelopePoint> points);
    bool setClipPanEnvelope(PatternId pattern, ClipId clip, std::vector<EnvelopePoint> points);
    bool setClipReversed(PatternId pattern, ClipId clip, bool reversed);
    bool isClipReversed(PatternId pattern, ClipId clip) const noexcept;
    bool setClipTranspose(PatternId pattern, ClipId clip, int semitones);
    int clipTranspose(PatternId pattern, ClipId clip) const noexcept;
    const Clip* findClip(PatternId pattern, ClipId clip) const noexcept;
    Clip* findClip(PatternId pattern, ClipId clip) noexcept;
    bool moveClip(PatternId pattern, ClipId clip, int newTrack, double newStartStep);
    bool moveClipBetweenPatterns(PatternId fromPattern, PatternId toPattern, ClipId clip, double newStartStep);
    bool removeClip(PatternId pattern, ClipId clip);
    std::optional<std::pair<ClipId, ClipId>> splitClip(PatternId pattern, ClipId clip, double splitStep);
    std::optional<ClipId> joinClips(PatternId pattern, const std::vector<ClipId>& clipIds);
    bool setTrackAutomation(PatternId pattern, int trackIndex, TrackEnvelopeType type, std::vector<EnvelopePoint> points);
    bool setTrackFxSend(PatternId pattern, int trackIndex, float fxSend);
    bool setMasterAutomation(PatternId pattern, std::vector<EnvelopePoint> points);
    bool setClipFxChain(PatternId pattern, ClipId clip, std::vector<PluginSlot> chain);
    bool setTrackFxChain(PatternId pattern, int trackIndex, std::vector<PluginSlot> chain);
    bool setTrackInstrument(PatternId pattern, int trackIndex, std::optional<PluginSlot> instrument);
    bool setPatternTrackColor(PatternId pattern, int trackIndex, std::uint32_t colorArgb);
    bool setPatternTrackDrumMode(PatternId pattern, int trackIndex, bool drumMode);
    bool patternTrackDrumMode(PatternId pattern, int trackIndex) const noexcept;
    bool setMasterFxChain(PatternId pattern, std::vector<PluginSlot> chain);
    int addMarker(PatternId pattern, double step, std::string name);
    bool moveMarker(PatternId pattern, int markerId, double newStep);
    bool renameMarker(PatternId pattern, int markerId, std::string newName);
    bool removeMarker(PatternId pattern, int markerId);
    bool setPatternTrackSample(PatternId pattern, int track, SampleId sample);
    bool replaceTrackSample(PatternId pattern, int track, SampleId newSampleId);
    SampleId patternTrackSample(PatternId pattern, int track) const noexcept;
    int addTrackToPattern(PatternId pattern, SampleId sample = {});
    int addMidiTrackToPattern(PatternId pattern, std::string name = {});
    bool removeTrackFromPattern(PatternId pattern, int trackIndex);
    bool removeTracksFromPattern(PatternId pattern, const std::vector<int>& trackIndices);
    int duplicateTrackInPattern(PatternId pattern, int trackIndex, bool shareInstrument = false);
    bool setTrackInstrumentTarget(PatternId pattern, int trackIndex, int targetTrack);
    bool setTrackMidiOutputChannel(PatternId pattern, int trackIndex, int channel);
    int nextAvailableMidiChannelForInstrument(PatternId pattern, int hostTrackIndex) const noexcept;
    bool movePatternTrack(PatternId pattern, int fromIndex, int toIndex);
    /// Moves a set of tracks together (preserving their relative order) to insertAtTrackIndex
    /// and optionally assigns targetFolderId (>= 0 assigns folder, < 0 preserves each track's folderId).
    /// Returns the new indices of the moved tracks, or empty on failure.
    std::vector<int> movePatternTracks(PatternId pattern, const std::vector<int>& trackIndices,
                                       int targetFolderId = -1, int insertAtTrackIndex = -1);
    bool renamePatternTrack(PatternId pattern, int trackIndex, std::string name);
    std::string patternTrackName(PatternId pattern, int trackIndex) const;
    bool setPatternTrackKind(PatternId pattern, int trackIndex, SampleKind kind);
    SampleKind patternTrackKind(PatternId pattern, int trackIndex) const;
    bool setPatternTrackInput(PatternId pattern, int trackIndex, int inputChannel, bool stereo);
    int patternTrackInputChannel(PatternId pattern, int trackIndex) const noexcept;
    bool patternTrackInputStereo(PatternId pattern, int trackIndex) const noexcept;
    bool setPatternTrackMidiInput(PatternId pattern, int trackIndex, std::string deviceId, int channel, bool monitor);

    // --- Bus Channels --------------------------------------------------------
    int addBusToPattern(PatternId pattern, std::string name = {});
    bool removeBusFromPattern(PatternId pattern, int busIndex);
    bool renameBus(PatternId pattern, int busIndex, std::string name);
    bool setBusColor(PatternId pattern, int busIndex, std::uint32_t colorArgb);
    bool setBusMix(PatternId pattern, int busIndex, float volume, float pan);
    bool setBusMuted(PatternId pattern, int busIndex, bool muted);
    bool setBusSolo(PatternId pattern, int busIndex, bool solo);
    bool setBusFxChain(PatternId pattern, int busIndex, std::vector<PluginSlot> chain);
    bool setTrackOutputBus(PatternId pattern, int trackIndex, int busIndex);
    int trackOutputBus(PatternId pattern, int trackIndex) const noexcept;
    int busLatencySamples(PatternId pattern, int busIndex) const noexcept;

    // --- Track Folders -------------------------------------------------------
    int createTrackFolder(PatternId pattern, const std::string& name, const std::vector<int>& trackIndices = {});
    bool setTrackFolder(PatternId pattern, int trackIndex, int targetFolderId, int insertAtTrackIndex = -1);
    bool renameTrackFolder(PatternId pattern, int folderId, std::string name);
    bool setTrackFolderCollapsed(PatternId pattern, int folderId, bool collapsed);
    bool setTrackFolderColor(PatternId pattern, int folderId, std::uint32_t colorArgb);
    bool ungroupTrackFolder(PatternId pattern, int folderId);
    bool deleteTrackFolderWithTracks(PatternId pattern, int folderId);

    // --- Arrangement ---------------------------------------------------------
    std::optional<BlockId> placeBlock(int arrangerTrack, PatternId pattern, int startBar);
    bool moveBlock(BlockId block, int newTrack, int newStartBar);
    bool removeBlock(BlockId block);
    bool moveArrangerTrack(int fromIndex, int toIndex);
    bool deleteArrangerTrack(int trackIndex);
    int addArrangerTrack(PatternId patternId = {});
    int numArrangerTracks() const noexcept;
    bool renameArrangerTrack(int trackIndex, std::string name);
    std::string arrangerTrackName(int trackIndex) const;
    PatternId arrangerTrackPattern(int trackIndex) const;
    bool setArrangerTrackPattern(int trackIndex, PatternId patternId);
    int findTrackForPattern(PatternId patternId) const;
    const Arrangement& arrangement() const noexcept { return arrangement_; }
    ArrangerTrack* arrangerTrack(int index) noexcept;

    // --- Zoom State ----------------------------------------------------------
    float patternZoomX() const noexcept { return patternZoomX_; }
    float patternZoomY() const noexcept { return patternZoomY_; }
    void setPatternZoom(float x, float y) noexcept { patternZoomX_ = x; patternZoomY_ = y; }

    float arrangerZoomX() const noexcept { return arrangerZoomX_; }
    float arrangerZoomY() const noexcept { return arrangerZoomY_; }
    void setArrangerZoom(float x, float y) noexcept { arrangerZoomX_ = x; arrangerZoomY_ = y; }

    int loopStartStep() const noexcept { return loopStartStep_; }
    int loopEndStep() const noexcept { return loopEndStep_; }
    void setLoopRange(int startStep, int endStep) noexcept
    {
        loopStartStep_ = startStep < 0 ? 0 : startStep;
        loopEndStep_ = endStep;
    }
    bool loopEnabled() const noexcept { return loopEnabled_; }
    void setLoopEnabled(bool enabled) noexcept { loopEnabled_ = enabled; }

    /// Length of the song in bars (end of the last block).
    int lengthBars() const noexcept;

private:
    static constexpr int kMaxBars = 9999;

    bool blockFits(int track, int startBar, int lengthBars, BlockId ignore) const noexcept;
    int patternLength(PatternId id) const noexcept;

    double bpm_ = 120.0;
    double swing_ = 0.0;
    GroovePreset groovePreset_ = GroovePreset::Straight;
    float masterVolume_ = 1.0f;
    int projectRootNote_ = -1; ///< -1 = None / No master key, 0..127 = MIDI note / pitch class.
    int timeSigNumerator_ = 4;
    int timeSigDenominator_ = 4;
    bool autoCrossfadeEnabled_ = true;
    bool envelopeLockEnabled_ = true;
    bool rippleEditEnabled_ = false;
    bool pdcEnabled_ = true;
    int projectLatencySamples_ = 0;
    float patternZoomX_ = 1.0f;
    float patternZoomY_ = 1.0f;
    float arrangerZoomX_ = 1.0f;
    float arrangerZoomY_ = 1.0f;
    int loopStartStep_ = 0;
    int loopEndStep_ = -1;
    bool loopEnabled_ = true;

    std::vector<Sample> samples_;
    std::vector<Pattern> patterns_;
    Arrangement arrangement_{};

    IdGenerator<SampleId> sampleIds_;
    IdGenerator<PatternId> patternIds_;
    IdGenerator<ClipId> clipIds_;
    IdGenerator<BlockId> blockIds_;
};

} // namespace trami
