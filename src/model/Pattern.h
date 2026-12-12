#pragma once

#include "model/Ids.h"
#include "model/Sample.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace trami
{

inline constexpr int kTracksPerPattern = 32;
inline constexpr int kMaxBuses = 16;

/// Returns a monotonically increasing runtime-only track identity so live hosted
/// plugin/instrument instances follow their owning track across deletions, insertions,
/// duplications, and reorders without resetting plugin state.
inline std::uint64_t nextTrackRuntimeId() noexcept
{
    static std::atomic<std::uint64_t> counter{1};
    return counter.fetch_add(1, std::memory_order_relaxed);
}

/// Segment interpolation curve for multi-point ACID-style breakpoint envelopes.
enum class EnvelopeCurve
{
    Linear = 0,
    Fast = 1, ///< Logarithmic / fast attack
    Slow = 2  ///< Exponential / slow attack
};

/// A single breakpoint node on a clip or track envelope.
struct EnvelopePoint
{
    double position = 0.0; ///< Normalized [0.0 .. 1.0] on a Clip, or step position [0 .. lengthSteps] on a Track.
    float value = 1.0f;    ///< Gain [0.0 .. 2.0], Pan [-1.0 .. +1.0], or FX Send [0.0 .. 1.0].
    EnvelopeCurve curve = EnvelopeCurve::Linear;
};

enum class TrackEnvelopeType
{
    None = 0,
    Volume = 1,
    Pan = 2,
    FxSend = 3
};

/// Evaluates a sorted breakpoint envelope at `pos`, returning `defaultVal` if `points` is empty.
float evaluateEnvelope(const std::vector<EnvelopePoint>& points, double pos, float defaultVal) noexcept;

/// Reverses a multi-point envelope horizontally across `[minPos, maxPos]`,
/// reflecting node positions (`minPos + maxPos - pos`) and inverting segment curves (`Fast <-> Slow`).
std::vector<EnvelopePoint> reverseEnvelope(const std::vector<EnvelopePoint>& points,
                                           double minPos = 0.0, double maxPos = 1.0);

/// Serializable descriptor for an external VST3 / AU audio effect plugin slot.
struct PluginSlot
{
    std::string name;             ///< Display name (e.g. "ValhallaSupermassive")
    std::string format;           ///< "VST3" or "AudioUnit"
    std::string fileOrIdentifier; ///< JUCE PluginDescription::fileOrIdentifier
    std::string identifierString; ///< JUCE PluginDescription::createIdentifierString()
    bool bypassed = false;
    int latencySamples = 0;       ///< Reported processing latency in samples (for PDC & project persistence)
    std::string stateBase64;      ///< Persisted plugin chunk state (Base64)
};

/// Returns the total latency in samples of all active (non-bypassed) plugin slots in `chain`.
int activeChainLatencySamples(const std::vector<PluginSlot>& chain) noexcept;

/// Named timeline marker / section anchor on a song ruler.
struct TimelineMarker
{
    int id = 0;
    double step = 0.0;
    std::string name;
};

/// Track domain: Audio (sample/recording clips) or MIDI (MIDI clips + VST3/AU instrument).
enum class TrackType
{
    Audio = 0,
    Midi = 1
};

/// A single MIDI note event relative to its parent Clip's startStep.
struct MidiNote
{
    std::uint8_t note = 60;      ///< MIDI note number 0..127 (60 = C4)
    std::uint8_t velocity = 100; ///< 1..127
    std::uint8_t channel = 1;    ///< MIDI channel 1..16
    double startStep = 0.0;      ///< Relative to clip start (in 16th-note steps)
    double lengthSteps = 1.0;    ///< Duration in 16th-note steps (> 0)
};

/// A single MIDI Continuous Controller (CC) event relative to its parent Clip's startStep.
struct MidiCCEvent
{
    std::uint8_t controller = 1; ///< 0..127 (e.g. 1=Mod Wheel, 64=Sustain)
    std::uint8_t value = 0;      ///< 0..127
    std::uint8_t channel = 1;    ///< MIDI channel 1..16
    double step = 0.0;           ///< Relative to clip start (in 16th-note steps)
};

/// A sample or MIDI clip placed on a song track at a grid step (supports fractional steps for unconstrained resizing/moving).
struct Clip
{
    ClipId id;
    SampleId sampleId;
    double startStep = 0.0;
    double lengthSteps = 0.0; ///< Custom length in steps. 0 = default/natural duration.
    double offsetSteps = 0.0; ///< Start offset in steps into the audio or MIDI clip.
    float gain = 1.0f;           ///< Linear gain multiplier, 0..2 (default 1.0 = 0 dB).
    float fadeInSteps = 0.0f;    ///< Fade-in duration in steps (0 = no fade).
    float fadeOutSteps = 0.0f;   ///< Fade-out duration in steps (0 = no fade).
    bool reversed = false;       ///< When true, audio plays in reverse.
    int transposeSemitones = 0;  ///< Transposition in semitones (-48 .. +48).
    std::vector<EnvelopePoint> volumeEnvelope; ///< Optional multi-point volume envelope across [0..1] of clip.
    std::vector<EnvelopePoint> panEnvelope;    ///< Optional multi-point pan envelope [-1..+1] across [0..1] of clip.
    std::vector<PluginSlot> fxChain;           ///< Optional per-clip / per-event VST3/AU plugin chain.
    std::vector<MidiNote> midiNotes;           ///< MIDI notes (used when placed on a TrackType::Midi track).
    std::vector<MidiCCEvent> midiCC;           ///< MIDI CC events (used when placed on a TrackType::Midi track).

    bool isMidi() const noexcept { return !sampleId.isValid(); }
};

/// Temporary clip override state during real-time dragging, resizing, or envelope adjustments.
struct DragClipOverride
{
    ClipId clipId;
    int originalTrack = 0;
    double originalStartStep = 0.0;
    double originalLengthSteps = 0.0;
    double originalOffsetSteps = 0.0;
    float originalGain = 1.0f;
    float originalFadeIn = 0.0f;
    float originalFadeOut = 0.0f;

    int currentTrack = 0;
    double currentStartStep = 0.0;
    double currentLengthSteps = 0.0;
    double currentOffsetSteps = 0.0;
    float currentGain = 1.0f;
    float currentFadeIn = 0.0f;
    float currentFadeOut = 0.0f;
};

/// Effective fade-in and fade-out durations (in steps) resulting from explicit envelope settings
/// combined with automatic crossfades from overlapping clips.
struct ClipCrossfade
{
    float fadeInSteps = 0.0f;
    float fadeOutSteps = 0.0f;
};

struct TrackClipSpan
{
    ClipId id;
    double startStep = 0.0;
    double spanSteps = 0.0;
    float explicitFadeIn = 0.0f;
    float explicitFadeOut = 0.0f;
};

/// Computes effective crossfades for overlapping clips on a track.
/// Any overlapping clips receive an automatic crossfade across the overlap duration
/// (unless their explicit manual fade is already larger).
std::unordered_map<std::uint32_t, ClipCrossfade> computeTrackCrossfades(std::vector<TrackClipSpan> clips);

/// Mixer settings shared by pattern and arranger tracks.
struct TrackMix
{
    float volume = 1.0f; ///< Linear gain, 0..2.
    float pan = 0.0f;    ///< -1 (left) .. +1 (right).
};

struct PatternTrack
{
    std::uint64_t runtimeId = nextTrackRuntimeId(); ///< Runtime-only unique track identity (not serialized).
    std::string name;
    TrackType type = TrackType::Audio;
    TrackMix mix;
    bool muted = false;
    bool solo = false;
    bool armed = false;
    int inputChannel = 0;    ///< 0-based hardware audio input channel index (0 = Input 1, or Input 1-2 in stereo).
    bool inputStereo = true; ///< True = Stereo input pair (ch, ch+1); False = Mono single channel (ch).
    std::string midiInputDeviceId; ///< Empty = "All MIDI Inputs"; otherwise JUCE MidiDeviceInfo::identifier.
    int midiInputChannel = 0;      ///< 0 = Omni (all channels); 1..16 = filter to specific MIDI channel.
    int midiOutputChannel = 0;     ///< 0 = Keep note channel (default Ch 1); 1..16 = remap outgoing MIDI to channel 1..16.
    int instrumentTargetTrack = -1; ///< -1 = own instrument; >= 0 = route MIDI to that track's hosted VST3/AU instrument.
    bool midiMonitor = true;       ///< When true and armed, live MIDI input plays the track's instrument.
    bool drumMode = false;         ///< Remembers whether this MIDI track opens in Drum Editor mode.
    float fxSend = 0.0f; ///< Aux FX send level [0.0 .. 1.0].
    TrackEnvelopeType visibleEnvelope = TrackEnvelopeType::None;
    std::vector<EnvelopePoint> volumeAutomation; ///< Position in steps.
    std::vector<EnvelopePoint> panAutomation;    ///< Position in steps.
    std::vector<EnvelopePoint> fxAutomation;     ///< Position in steps.
    SampleId sampleId;
    std::optional<SampleKind> kindOverride;
    std::uint32_t colorArgb = 0;       ///< 0 = automatic color from sample; otherwise 0xFFRRGGBB custom track color.
    int latencySamples = 0;            ///< Per-channel latency in samples (manual/additional channel delay for PDC).
    int outputBus = -1;                ///< Output routing: -1 = Master, 0..buses.size()-1 = Bus channel index.
    int folderId = 0;                  ///< 0 = top-level track; > 0 = TrackFolder::id this track belongs to.
    std::optional<PluginSlot> instrument; ///< Dedicated VST3/AU instrument slot (TrackType::Midi only).
    std::vector<PluginSlot> fxChain;   ///< Track-level VST3/AU plugin chain.
    std::vector<Clip> clips;

    bool isMidi() const noexcept { return type == TrackType::Midi; }
};

/// Submix / Group Bus channel that sums tracks routed to it, applies bus FX/mix/mute/solo, and feeds Master.
struct BusChannel
{
    std::string name;
    TrackMix mix;
    bool muted = false;
    bool solo = false;
    std::uint32_t colorArgb = 0xff14b8a6; ///< Default teal bus accent color.
    int latencySamples = 0;               ///< Optional manual bus latency in samples for PDC.
    std::vector<PluginSlot> fxChain;      ///< Bus-level VST3/AU plugin chain.
};

/// Collapsible visual folder grouping tracks in the timeline.
struct TrackFolder
{
    int id = 0;
    std::string name = "Folder";
    bool collapsed = false;
    std::uint32_t colorArgb = 0xff3b82f6;
};

/// Unified visual row entry shared by TrackHeaderList and PatternGrid so folder rows and
/// expanded/collapsed tracks stay pixel-aligned.
struct VisualTrackRow
{
    bool isFolder = false;
    int folderId = 0;   ///< Folder ID when isFolder == true, or parent folder ID when track is in a folder.
    int trackIndex = -1; ///< Pattern::tracks index when isFolder == false.
    int topY = 0;       ///< Cumulative Y offset from top of track area (below ruler).
    int heightPx = 66;
};

/// A song representing tracks with mixer settings, clips, markers, buses, folders, and master bus automation/FX.
struct Pattern
{
    PatternId id;
    std::string name;
    int lengthBars = 1;
    int stepsPerBar = kStepsPerBar;
    std::vector<PatternTrack> tracks{1};
    std::vector<TrackFolder> folders;
    std::vector<BusChannel> buses;
    std::vector<TimelineMarker> markers;
    std::vector<EnvelopePoint> masterVolumeAutomation; ///< Master bus volume automation (position in steps).
    std::vector<PluginSlot> masterFxChain;             ///< Master bus VST3/AU plugin chain.

    int lengthSteps() const noexcept;
    const TrackFolder* findFolder(int folderId) const noexcept;
    TrackFolder* findFolder(int folderId) noexcept;
    /// Returns the track index whose volume/pan controls this track's audio output
    /// (for a MIDI track sharing another track's instrument, returns that host track index).
    int resolveMixTrack(int trackIndex) const noexcept
    {
        if (trackIndex < 0 || trackIndex >= static_cast<int>(tracks.size()))
            return trackIndex;
        const auto& trk = tracks[static_cast<std::size_t>(trackIndex)];
        if (trk.isMidi() && trk.instrumentTargetTrack >= 0 &&
            trk.instrumentTargetTrack < static_cast<int>(tracks.size()) &&
            trk.instrumentTargetTrack != trackIndex &&
            tracks[static_cast<std::size_t>(trk.instrumentTargetTrack)].isMidi())
        {
            return trk.instrumentTargetTrack;
        }
        return trackIndex;
    }
    PatternTrack& track() noexcept { return tracks.front(); }
    const PatternTrack& track() const noexcept { return tracks.front(); }
};

/// Builds the ordered list of visible rows (folder headers + non-collapsed tracks) for a Pattern.
std::vector<VisualTrackRow> buildVisualTrackRows(const Pattern& pat, int trackHeight, int folderHeight = 36);

} // namespace trami
