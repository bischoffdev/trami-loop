#include "model/Song.h"

#include <algorithm>

namespace trami
{
namespace
{

constexpr double kMinBpm = 20.0;
constexpr double kMaxBpm = 300.0;
constexpr int kMaxPatternBars = 9999;

bool isValidTrack(int index, int count) noexcept
{
    return index >= 0 && index < count;
}

template <typename T, typename IdType>
T* findById(std::vector<T>& items, IdType id) noexcept
{
    auto it = std::find_if(items.begin(), items.end(), [id](const T& item) { return item.id == id; });
    return it != items.end() ? &*it : nullptr;
}

} // namespace

// --- Global settings ---------------------------------------------------------

void Song::setBpm(double bpm) noexcept
{
    bpm_ = std::clamp(bpm, kMinBpm, kMaxBpm);
}

void Song::setSwing(double swing) noexcept
{
    swing_ = std::clamp(swing, 0.0, 1.0);
}

void Song::setGroovePreset(GroovePreset preset) noexcept
{
    groovePreset_ = preset;
    swing_ = groovePresetSwing(preset);
}

void Song::setMasterVolume(float volume) noexcept
{
    masterVolume_ = std::clamp(volume, 0.0f, 2.0f);
}

void Song::setProjectRootNote(int rootNote) noexcept
{
    projectRootNote_ = (rootNote < 0) ? -1 : std::clamp(rootNote, 0, 127);
}

int Song::effectiveClipTranspose(const Sample* sample, int clipTransposeSemitones, SampleKind trackKind) const noexcept
{
    int total = clipTransposeSemitones;
    if (trackKind == SampleKind::Loop && projectRootNote_ >= 0 && sample != nullptr && sample->rootNote >= 0)
    {
        total += Sample::keyConformSemitones(sample->rootNote, projectRootNote_);
    }
    return std::clamp(total, -48, 48);
}

double Song::defaultClipSpanSteps(const Clip& clip, int trackIndex, PatternId patternId) const noexcept
{
    if (clip.lengthSteps > 0.0)
        return clip.lengthSteps;

    if (clip.isMidi())
        return static_cast<double>(stepsPerBar());

    const Sample* sample = findSample(clip.sampleId);
    if (sample == nullptr)
        return static_cast<double>(kStepsPerBeat);

    const SampleKind kind = (trackIndex >= 0) ? patternTrackKind(patternId, trackIndex) : sample->kind;
    if (kind == SampleKind::Loop)
    {
        if (sample->loopCycleSteps() > 0.0)
            return sample->loopCycleSteps();
        return static_cast<double>(std::max(1, sample->loopBars) * kStepsPerBar);
    }

    const double stepSec = 60.0 / std::max(20.0, bpm_) / static_cast<double>(kStepsPerBeat);
    return std::max(1.0, sample->durationSeconds / stepSec);
}

// --- Samples -----------------------------------------------------------------

SampleId Song::addSample(Sample sample)
{
    sample.id = sampleIds_.next();
    sample.loopBars = std::max(1, sample.loopBars);
    if (sample.loopBeats <= 0.0)
        sample.loopBeats = static_cast<double>(sample.loopBars * kBeatsPerBar);
    samples_.push_back(std::move(sample));
    return samples_.back().id;
}

bool Song::removeSample(SampleId id)
{
    const auto removed = std::erase_if(samples_, [id](const Sample& s) { return s.id == id; });
    if (removed == 0)
        return false;

    for (auto& pattern : patterns_)
    {
        for (auto& track : pattern.tracks)
        {
            if (track.sampleId == id)
                track.sampleId = {};
            std::erase_if(track.clips, [id](const Clip& c) { return c.sampleId == id; });
        }
    }
    return true;
}

const Sample* Song::findSample(SampleId id) const noexcept
{
    return const_cast<Song*>(this)->findSample(id);
}

Sample* Song::findSample(SampleId id) noexcept
{
    return findById(samples_, id);
}

// --- Patterns ----------------------------------------------------------------

void Song::setTimeSignature(int numerator, int denominator) noexcept
{
    timeSigNumerator_ = std::clamp(numerator, 1, 16);
    if (denominator == 2 || denominator == 4 || denominator == 8 || denominator == 16)
        timeSigDenominator_ = denominator;
    else
        timeSigDenominator_ = 4;

    const int spb = stepsPerBar();
    for (auto& pat : patterns_)
        pat.stepsPerBar = spb;
}

PatternId Song::addPattern(std::string name, int lengthBars)
{
    Pattern pattern;
    pattern.id = patternIds_.next();
    pattern.name = std::move(name);
    pattern.lengthBars = std::clamp(lengthBars, 1, kMaxPatternBars);
    pattern.stepsPerBar = stepsPerBar();
    patterns_.push_back(std::move(pattern));
    return patterns_.back().id;
}

std::optional<PatternId> Song::duplicatePattern(PatternId id)
{
    const Pattern* source = findPattern(id);
    if (source == nullptr)
        return std::nullopt;

    Pattern copy = *source;
    copy.id = patternIds_.next();
    copy.name += " copy";
    for (auto& track : copy.tracks)
    {
        track.runtimeId = nextTrackRuntimeId();
        for (auto& clip : track.clips)
            clip.id = clipIds_.next();
    }

    patterns_.push_back(std::move(copy));
    return patterns_.back().id;
}

bool Song::renamePattern(PatternId id, std::string name)
{
    Pattern* pattern = findPattern(id);
    if (pattern == nullptr)
        return false;
    pattern->name = std::move(name);
    return true;
}

bool Song::setPatternLength(PatternId id, int lengthBars)
{
    Pattern* pattern = findPattern(id);
    if (pattern == nullptr || lengthBars < 1 || lengthBars > kMaxPatternBars)
        return false;

    // Growing a pattern must not make blocks overlap in the arranger.
    for (int t = 0; t < kArrangerTracks; ++t)
        for (const auto& block : arrangement_[t].blocks)
            if (block.patternId == id && !blockFits(t, block.startBar, lengthBars, block.id))
                return false;

    pattern->lengthBars = lengthBars;
    const int endStep = pattern->lengthSteps();
    for (auto& track : pattern->tracks)
        std::erase_if(track.clips, [endStep](const Clip& c) { return c.startStep >= endStep; });
    return true;
}

bool Song::removePattern(PatternId id)
{
    const auto removed = std::erase_if(patterns_, [id](const Pattern& p) { return p.id == id; });
    if (removed == 0)
        return false;

    for (auto& track : arrangement_)
    {
        std::erase_if(track.blocks, [id](const PatternBlock& b) { return b.patternId == id; });
        if (track.patternId == id)
            track.patternId = {};
    }
    return true;
}

const Pattern* Song::findPattern(PatternId id) const noexcept
{
    return const_cast<Song*>(this)->findPattern(id);
}

Pattern* Song::findPattern(PatternId id) noexcept
{
    return findById(patterns_, id);
}

// --- Clips -------------------------------------------------------------------

std::optional<ClipId> Song::placeClip(PatternId patternId, int track, SampleId sample, double startStep,
                                      double lengthSteps, double offsetSteps)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || findSample(sample) == nullptr || !isValidTrack(track, kTracksPerPattern) ||
        startStep < 0.0 || startStep >= pattern->lengthSteps() || lengthSteps < 0.0 || offsetSteps < 0.0)
        return std::nullopt;

    if (track >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(track + 1));

    const Clip clip{clipIds_.next(), sample, startStep, lengthSteps, offsetSteps};
    auto& trackObj = pattern->tracks[static_cast<std::size_t>(track)];
    trackObj.clips.push_back(clip);
    trackObj.sampleId = sample;
    return clip.id;
}

std::optional<ClipId> Song::placeMidiClip(PatternId patternId, int track, double startStep, double lengthSteps)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(track, kTracksPerPattern) ||
        startStep < 0.0 || startStep >= pattern->lengthSteps())
        return std::nullopt;

    if (track >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(track + 1));

    auto& trackObj = pattern->tracks[static_cast<std::size_t>(track)];
    if (!trackObj.isMidi())
        return std::nullopt;

    const double maxLen = static_cast<double>(pattern->lengthSteps()) - startStep;
    const double effLen = std::clamp(lengthSteps > 0.0 ? lengthSteps : static_cast<double>(stepsPerBar()), 0.25, maxLen);

    Clip clip;
    clip.id = clipIds_.next();
    clip.sampleId = {};
    clip.startStep = startStep;
    clip.lengthSteps = effLen;
    trackObj.clips.push_back(std::move(clip));
    return trackObj.clips.back().id;
}

bool Song::setClipMidiNotes(PatternId patternId, ClipId clipId, std::vector<MidiNote> notes)
{
    Clip* clip = findClip(patternId, clipId);
    if (clip == nullptr || !clip->isMidi())
        return false;

    for (auto& n : notes)
    {
        n.note = std::min<std::uint8_t>(n.note, 127);
        n.velocity = std::clamp<std::uint8_t>(n.velocity, 1, 127);
        n.channel = std::clamp<std::uint8_t>(n.channel, 1, 16);
        n.startStep = std::max(0.0, n.startStep);
        n.lengthSteps = std::max(0.0625, n.lengthSteps);
    }
    std::stable_sort(notes.begin(), notes.end(), [](const MidiNote& a, const MidiNote& b) {
        if (a.startStep != b.startStep)
            return a.startStep < b.startStep;
        return a.note < b.note;
    });
    clip->midiNotes = std::move(notes);
    return true;
}

bool Song::setClipMidiCC(PatternId patternId, ClipId clipId, std::vector<MidiCCEvent> cc)
{
    Clip* clip = findClip(patternId, clipId);
    if (clip == nullptr || !clip->isMidi())
        return false;

    for (auto& e : cc)
    {
        e.controller = std::min<std::uint8_t>(e.controller, 127);
        e.value = std::min<std::uint8_t>(e.value, 127);
        e.channel = std::clamp<std::uint8_t>(e.channel, 1, 16);
        e.step = std::max(0.0, e.step);
    }
    std::stable_sort(cc.begin(), cc.end(), [](const MidiCCEvent& a, const MidiCCEvent& b) {
        return a.step < b.step;
    });
    clip->midiCC = std::move(cc);
    return true;
}

bool Song::resizeClip(PatternId patternId, ClipId clipId, double newStartStep, double newLengthSteps, double newOffsetSteps)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || newStartStep < 0.0 || newStartStep >= pattern->lengthSteps() ||
        newLengthSteps <= 0.0 || newOffsetSteps < 0.0)
        return false;

    const double maxAllowedLen = static_cast<double>(pattern->lengthSteps()) - newStartStep;
    newLengthSteps = std::min(newLengthSteps, maxAllowedLen);
    if (newLengthSteps <= 0.0)
        return false;

    for (auto& track : pattern->tracks)
    {
        for (auto& clip : track.clips)
        {
            if (clip.id == clipId)
            {
                clip.startStep = newStartStep;
                clip.lengthSteps = newLengthSteps;
                clip.offsetSteps = newOffsetSteps;
                return true;
            }
        }
    }
    return false;
}

bool Song::setClipEnvelope(PatternId patternId, ClipId clipId, float gain, float fadeInSteps, float fadeOutSteps)
{
    Clip* clip = findClip(patternId, clipId);
    if (clip == nullptr)
        return false;

    clip->gain = std::clamp(gain, 0.0f, 2.0f);
    clip->fadeInSteps = std::max(0.0f, fadeInSteps);
    clip->fadeOutSteps = std::max(0.0f, fadeOutSteps);
    return true;
}

namespace
{
void sortAndClampEnvelope(std::vector<EnvelopePoint>& pts, double minPos, double maxPos, float minVal, float maxVal)
{
    for (auto& p : pts)
    {
        p.position = std::clamp(p.position, minPos, maxPos);
        p.value = std::clamp(p.value, minVal, maxVal);
    }
    std::stable_sort(pts.begin(), pts.end(), [](const EnvelopePoint& a, const EnvelopePoint& b) {
        return a.position < b.position;
    });
}

std::vector<EnvelopePoint> sliceNormalizedEnvelope(const std::vector<EnvelopePoint>& src, double r0, double r1, float defaultVal)
{
    if (src.empty() || r1 <= r0 + 1e-6)
        return {};
    std::vector<EnvelopePoint> out;
    out.push_back({0.0, evaluateEnvelope(src, r0, defaultVal), EnvelopeCurve::Linear});
    for (const auto& pt : src)
    {
        if (pt.position > r0 + 1e-5 && pt.position < r1 - 1e-5)
        {
            out.push_back({(pt.position - r0) / (r1 - r0), pt.value, pt.curve});
        }
    }
    out.push_back({1.0, evaluateEnvelope(src, r1, defaultVal), EnvelopeCurve::Linear});
    return out;
}
} // namespace

bool Song::setClipVolumeEnvelope(PatternId patternId, ClipId clipId, std::vector<EnvelopePoint> points)
{
    Clip* clip = findClip(patternId, clipId);
    if (clip == nullptr)
        return false;
    sortAndClampEnvelope(points, 0.0, 1.0, 0.0f, 2.0f);
    clip->volumeEnvelope = std::move(points);
    return true;
}

bool Song::setClipPanEnvelope(PatternId patternId, ClipId clipId, std::vector<EnvelopePoint> points)
{
    Clip* clip = findClip(patternId, clipId);
    if (clip == nullptr)
        return false;
    sortAndClampEnvelope(points, 0.0, 1.0, -1.0f, 1.0f);
    clip->panEnvelope = std::move(points);
    return true;
}

bool Song::setClipReversed(PatternId patternId, ClipId clipId, bool reversed)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;

    for (std::size_t t = 0; t < pattern->tracks.size(); ++t)
    {
        auto& track = pattern->tracks[t];
        for (auto& clip : track.clips)
        {
            if (clip.id != clipId)
                continue;

            const bool directionChanged = (clip.reversed != reversed);
            clip.reversed = reversed;

            if (directionChanged && clip.isMidi())
            {
                const double span = defaultClipSpanSteps(clip, static_cast<int>(t), patternId);
                if (span > 1e-6)
                {
                    const double visStart = clip.offsetSteps;
                    const double visEnd = visStart + span;
                    for (auto& note : clip.midiNotes)
                    {
                        const double nEnd = note.startStep + note.lengthSteps;
                        note.startStep = visStart + (visEnd - nEnd);
                    }
                    std::stable_sort(clip.midiNotes.begin(), clip.midiNotes.end(),
                                     [](const MidiNote& a, const MidiNote& b)
                                     {
                                         if (std::abs(a.startStep - b.startStep) > 1e-6)
                                             return a.startStep < b.startStep;
                                         return a.note < b.note;
                                     });
                    for (auto& cc : clip.midiCC)
                        cc.step = visStart + (visEnd - cc.step);
                    std::stable_sort(clip.midiCC.begin(), clip.midiCC.end(),
                                     [](const MidiCCEvent& a, const MidiCCEvent& b)
                                     {
                                         if (std::abs(a.step - b.step) > 1e-6)
                                             return a.step < b.step;
                                         return a.controller < b.controller;
                                     });
                }
            }

            if (directionChanged && envelopeLockEnabled_)
            {
                if (!clip.volumeEnvelope.empty())
                    clip.volumeEnvelope = reverseEnvelope(clip.volumeEnvelope, 0.0, 1.0);
                if (!clip.panEnvelope.empty())
                    clip.panEnvelope = reverseEnvelope(clip.panEnvelope, 0.0, 1.0);
                std::swap(clip.fadeInSteps, clip.fadeOutSteps);

                // Also reverse any track-level automation points lying within this clip's step span
                const double span = defaultClipSpanSteps(clip, static_cast<int>(t), patternId);
                const double cStart = clip.startStep;
                const double cEnd = cStart + span;
                auto reverseTrackPointsInSpan = [&](std::vector<EnvelopePoint>& autoPts)
                {
                    if (autoPts.empty() || span <= 1e-6)
                        return;
                    std::vector<std::size_t> inSpanIndices;
                    for (std::size_t i = 0; i < autoPts.size(); ++i)
                    {
                        if (autoPts[i].position >= cStart - 1e-4 && autoPts[i].position <= cEnd + 1e-4)
                            inSpanIndices.push_back(i);
                    }
                    if (inSpanIndices.empty())
                        return;
                    std::vector<EnvelopePoint> sub;
                    sub.reserve(inSpanIndices.size());
                    for (std::size_t idx : inSpanIndices)
                        sub.push_back(autoPts[idx]);
                    auto revSub = reverseEnvelope(sub, cStart, cEnd);
                    for (std::size_t k = 0; k < inSpanIndices.size(); ++k)
                        autoPts[inSpanIndices[k]] = revSub[k];
                    std::stable_sort(autoPts.begin(), autoPts.end(), [](const EnvelopePoint& a, const EnvelopePoint& b) {
                        return a.position < b.position;
                    });
                };
                reverseTrackPointsInSpan(track.volumeAutomation);
                reverseTrackPointsInSpan(track.panAutomation);
                reverseTrackPointsInSpan(track.fxAutomation);
            }
            return true;
        }
    }
    return false;
}

bool Song::isClipReversed(PatternId patternId, ClipId clipId) const noexcept
{
    const Clip* clip = findClip(patternId, clipId);
    return clip != nullptr && clip->reversed;
}

bool Song::setClipTranspose(PatternId patternId, ClipId clipId, int semitones)
{
    Clip* clip = findClip(patternId, clipId);
    if (clip == nullptr)
        return false;

    clip->transposeSemitones = std::clamp(semitones, -48, 48);
    return true;
}

int Song::clipTranspose(PatternId patternId, ClipId clipId) const noexcept
{
    const Clip* clip = findClip(patternId, clipId);
    return clip != nullptr ? clip->transposeSemitones : 0;
}

const Clip* Song::findClip(PatternId patternId, ClipId clipId) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return nullptr;

    for (const auto& track : pattern->tracks)
    {
        for (const auto& clip : track.clips)
        {
            if (clip.id == clipId)
                return &clip;
        }
    }
    return nullptr;
}

Clip* Song::findClip(PatternId patternId, ClipId clipId) noexcept
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return nullptr;

    for (auto& track : pattern->tracks)
    {
        for (auto& clip : track.clips)
        {
            if (clip.id == clipId)
                return &clip;
        }
    }
    return nullptr;
}

bool Song::moveClip(PatternId patternId, ClipId clipId, int newTrack, double newStartStep)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(newTrack, kTracksPerPattern) || newStartStep < 0.0 ||
        newStartStep >= pattern->lengthSteps())
        return false;

    if (newTrack >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(newTrack + 1));

    const bool destIsMidi = pattern->tracks[static_cast<std::size_t>(newTrack)].isMidi();

    for (auto& track : pattern->tracks)
    {
        auto it = std::find_if(track.clips.begin(), track.clips.end(), [clipId](const Clip& c) { return c.id == clipId; });
        if (it == track.clips.end())
            continue;

        // Prevent moving a MIDI clip onto an Audio track or an Audio clip onto a MIDI track
        if (it->isMidi() != destIsMidi)
            return false;

        Clip clip = *it;
        clip.startStep = newStartStep;
        track.clips.erase(it);
        pattern->tracks[static_cast<std::size_t>(newTrack)].clips.push_back(clip);
        return true;
    }
    return false;
}

bool Song::moveClipBetweenPatterns(PatternId fromPattern, PatternId toPattern, ClipId clipId, double newStartStep)
{
    Pattern* fromP = findPattern(fromPattern);
    Pattern* toP = findPattern(toPattern);
    if (fromP == nullptr || toP == nullptr || newStartStep < 0.0 || newStartStep >= toP->lengthSteps())
        return false;

    if (toP->tracks.empty())
        toP->tracks.resize(1);

    for (auto& track : fromP->tracks)
    {
        auto it = std::find_if(track.clips.begin(), track.clips.end(), [clipId](const Clip& c) { return c.id == clipId; });
        if (it == track.clips.end())
            continue;

        Clip clip = *it;
        clip.startStep = newStartStep;
        track.clips.erase(it);
        toP->tracks[0].clips.push_back(clip);
        return true;
    }
    return false;
}

bool Song::removeClip(PatternId patternId, ClipId clipId)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;

    for (auto& track : pattern->tracks)
        if (std::erase_if(track.clips, [clipId](const Clip& c) { return c.id == clipId; }) > 0)
            return true;
    return false;
}

std::optional<std::pair<ClipId, ClipId>> Song::splitClip(PatternId patternId, ClipId clipId, double splitStep)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return std::nullopt;

    for (std::size_t t = 0; t < pattern->tracks.size(); ++t)
    {
        auto& track = pattern->tracks[t];
        for (std::size_t i = 0; i < track.clips.size(); ++i)
        {
            if (track.clips[i].id != clipId)
                continue;

            Clip orig = track.clips[i];
            const double span = defaultClipSpanSteps(orig, static_cast<int>(t), patternId);
            const double endStep = orig.startStep + span;
            if (splitStep <= orig.startStep + 0.05 || splitStep >= endStep - 0.05)
                return std::nullopt;

            const double leftLen = splitStep - orig.startStep;
            const double rightLen = endStep - splitStep;
            const double ratio = leftLen / span;

            const SampleKind kind = patternTrackKind(patternId, static_cast<int>(t));
            const Sample* sample = findSample(orig.sampleId);

            Clip leftClip = orig;
            leftClip.lengthSteps = leftLen;

            Clip rightClip = orig;
            rightClip.id = clipIds_.next();
            rightClip.startStep = splitStep;
            rightClip.lengthSteps = rightLen;

            if (orig.isMidi())
            {
                leftClip.offsetSteps = 0.0;
                rightClip.offsetSteps = 0.0;
                leftClip.midiNotes.clear();
                rightClip.midiNotes.clear();
                leftClip.midiCC.clear();
                rightClip.midiCC.clear();

                for (const auto& n : orig.midiNotes)
                {
                    const double n0 = n.startStep - orig.offsetSteps;
                    const double n1 = n0 + std::max(0.0625, n.lengthSteps);

                    const double l0 = std::max(0.0, n0);
                    const double l1 = std::min(leftLen, n1);
                    if (l1 > l0 + 1e-4)
                    {
                        MidiNote ln = n;
                        ln.startStep = l0;
                        ln.lengthSteps = l1 - l0;
                        leftClip.midiNotes.push_back(ln);
                    }

                    const double r0 = std::max(leftLen, n0);
                    const double r1 = std::min(span, n1);
                    if (r1 > r0 + 1e-4)
                    {
                        MidiNote rn = n;
                        rn.startStep = r0 - leftLen;
                        rn.lengthSteps = r1 - r0;
                        rightClip.midiNotes.push_back(rn);
                    }
                }

                for (const auto& cc : orig.midiCC)
                {
                    const double s = cc.step - orig.offsetSteps;
                    if (s >= -1e-4 && s < leftLen - 1e-4)
                    {
                        MidiCCEvent lcc = cc;
                        lcc.step = std::max(0.0, s);
                        leftClip.midiCC.push_back(lcc);
                    }
                    else if (s >= leftLen - 1e-4 && s <= span + 1e-4)
                    {
                        MidiCCEvent rcc = cc;
                        rcc.step = std::max(0.0, s - leftLen);
                        rightClip.midiCC.push_back(rcc);
                    }
                }
            }
            else
            {
                leftClip.fadeInSteps = std::min(orig.fadeInSteps, static_cast<float>(leftLen));
                leftClip.fadeOutSteps = 0.0f;
                if (!orig.volumeEnvelope.empty())
                    leftClip.volumeEnvelope = sliceNormalizedEnvelope(orig.volumeEnvelope, 0.0, ratio, orig.gain);
                if (!orig.panEnvelope.empty())
                    leftClip.panEnvelope = sliceNormalizedEnvelope(orig.panEnvelope, 0.0, ratio, 0.0f);

                if (orig.reversed)
                {
                    if (kind == SampleKind::Loop && sample != nullptr && sample->loopCycleSteps() > 0.0)
                        leftClip.offsetSteps = std::fmod(orig.offsetSteps + rightLen, sample->loopCycleSteps());
                    else
                        leftClip.offsetSteps = orig.offsetSteps + rightLen;
                    rightClip.offsetSteps = orig.offsetSteps;
                }
                else
                {
                    if (kind == SampleKind::Loop && sample != nullptr && sample->loopCycleSteps() > 0.0)
                        rightClip.offsetSteps = std::fmod(orig.offsetSteps + leftLen, sample->loopCycleSteps());
                    else
                        rightClip.offsetSteps = orig.offsetSteps + leftLen;
                }
                rightClip.fadeInSteps = 0.0f;
                rightClip.fadeOutSteps = std::min(orig.fadeOutSteps, static_cast<float>(rightLen));
                if (!orig.volumeEnvelope.empty())
                    rightClip.volumeEnvelope = sliceNormalizedEnvelope(orig.volumeEnvelope, ratio, 1.0, orig.gain);
                if (!orig.panEnvelope.empty())
                    rightClip.panEnvelope = sliceNormalizedEnvelope(orig.panEnvelope, ratio, 1.0, 0.0f);
            }

            track.clips[i] = std::move(leftClip);
            const ClipId rightId = rightClip.id;
            track.clips.insert(track.clips.begin() + static_cast<std::ptrdiff_t>(i + 1), std::move(rightClip));
            return std::make_pair(clipId, rightId);
        }
    }
    return std::nullopt;
}

std::optional<ClipId> Song::joinClips(PatternId patternId, const std::vector<ClipId>& clipIds)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || clipIds.size() < 2)
        return std::nullopt;

    std::optional<ClipId> firstJoinedId;

    for (std::size_t t = 0; t < pattern->tracks.size(); ++t)
    {
        auto& track = pattern->tracks[t];
        std::vector<Clip> matched;
        for (const auto& c : track.clips)
        {
            if (std::find(clipIds.begin(), clipIds.end(), c.id) != clipIds.end())
                matched.push_back(c);
        }

        if (matched.size() < 2)
            continue;

        std::sort(matched.begin(), matched.end(), [](const Clip& a, const Clip& b) {
            return a.startStep < b.startStep;
        });

        const double minStart = matched.front().startStep;
        double maxEnd = minStart;
        for (const auto& c : matched)
        {
            const double span = defaultClipSpanSteps(c, static_cast<int>(t), patternId);
            maxEnd = std::max(maxEnd, c.startStep + span);
        }

        const ClipId keepId = matched.front().id;
        const float endFadeOut = matched.back().fadeOutSteps;

        // If joining MIDI clips, merge all visible notes and CC events relative to minStart
        std::vector<MidiNote> mergedNotes;
        std::vector<MidiCCEvent> mergedCC;
        const bool isMidiJoin = matched.front().isMidi();
        if (isMidiJoin)
        {
            for (const auto& c : matched)
            {
                const double span = defaultClipSpanSteps(c, static_cast<int>(t), patternId);
                const double shift = c.startStep - minStart;
                for (const auto& n : c.midiNotes)
                {
                    const double n0 = n.startStep - c.offsetSteps;
                    const double n1 = n0 + std::max(0.0625, n.lengthSteps);
                    const double c0 = std::max(0.0, n0);
                    const double c1 = std::min(span, n1);
                    if (c1 > c0 + 1e-4)
                    {
                        MidiNote mn = n;
                        mn.startStep = shift + c0;
                        mn.lengthSteps = c1 - c0;
                        mergedNotes.push_back(mn);
                    }
                }
                for (const auto& cc : c.midiCC)
                {
                    const double s = cc.step - c.offsetSteps;
                    if (s >= -1e-4 && s <= span + 1e-4)
                    {
                        MidiCCEvent mcc = cc;
                        mcc.step = shift + std::max(0.0, s);
                        mergedCC.push_back(mcc);
                    }
                }
            }
            std::stable_sort(mergedNotes.begin(), mergedNotes.end(),
                             [](const MidiNote& a, const MidiNote& b)
                             {
                                 if (std::abs(a.startStep - b.startStep) > 1e-6)
                                     return a.startStep < b.startStep;
                                 return a.note < b.note;
                             });
            std::stable_sort(mergedCC.begin(), mergedCC.end(),
                             [](const MidiCCEvent& a, const MidiCCEvent& b)
                             {
                                 if (std::abs(a.step - b.step) > 1e-6)
                                     return a.step < b.step;
                                 return a.controller < b.controller;
                             });
        }

        for (auto it = track.clips.begin(); it != track.clips.end();)
        {
            if (it->id == keepId)
            {
                it->startStep = minStart;
                it->lengthSteps = maxEnd - minStart;
                if (isMidiJoin)
                {
                    it->offsetSteps = 0.0;
                    it->midiNotes = std::move(mergedNotes);
                    it->midiCC = std::move(mergedCC);
                }
                else
                {
                    it->fadeOutSteps = endFadeOut;
                }
                ++it;
            }
            else if (std::find_if(matched.begin(), matched.end(), [&](const Clip& m) { return m.id == it->id; }) != matched.end())
            {
                it = track.clips.erase(it);
            }
            else
            {
                ++it;
            }
        }

        if (!firstJoinedId.has_value())
            firstJoinedId = keepId;
    }

    return firstJoinedId;
}

bool Song::setTrackAutomation(PatternId patternId, int trackIndex, TrackEnvelopeType type, std::vector<EnvelopePoint> points)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;

    auto& track = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    const double maxSteps = static_cast<double>(pattern->lengthSteps());
    if (type == TrackEnvelopeType::Volume)
    {
        sortAndClampEnvelope(points, 0.0, maxSteps, 0.0f, 2.0f);
        track.volumeAutomation = std::move(points);
        return true;
    }
    if (type == TrackEnvelopeType::Pan)
    {
        sortAndClampEnvelope(points, 0.0, maxSteps, -1.0f, 1.0f);
        track.panAutomation = std::move(points);
        return true;
    }
    if (type == TrackEnvelopeType::FxSend)
    {
        sortAndClampEnvelope(points, 0.0, maxSteps, 0.0f, 1.0f);
        track.fxAutomation = std::move(points);
        return true;
    }
    return false;
}

bool Song::setTrackFxSend(PatternId patternId, int trackIndex, float fxSend)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    pattern->tracks[static_cast<std::size_t>(trackIndex)].fxSend = std::clamp(fxSend, 0.0f, 1.0f);
    return true;
}

bool Song::setMasterAutomation(PatternId patternId, std::vector<EnvelopePoint> points)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;
    const double maxSteps = static_cast<double>(pattern->lengthSteps());
    sortAndClampEnvelope(points, 0.0, maxSteps, 0.0f, 2.0f);
    pattern->masterVolumeAutomation = std::move(points);
    return true;
}

bool Song::setClipFxChain(PatternId patternId, ClipId clipId, std::vector<PluginSlot> chain)
{
    Clip* clip = findClip(patternId, clipId);
    if (clip == nullptr)
        return false;
    clip->fxChain = std::move(chain);
    return true;
}

bool Song::setTrackFxChain(PatternId patternId, int trackIndex, std::vector<PluginSlot> chain)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    pattern->tracks[static_cast<std::size_t>(trackIndex)].fxChain = std::move(chain);
    return true;
}

bool Song::setTrackInstrument(PatternId patternId, int trackIndex, std::optional<PluginSlot> instrument)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    pattern->tracks[static_cast<std::size_t>(trackIndex)].instrument = std::move(instrument);
    return true;
}

bool Song::setPatternTrackColor(PatternId patternId, int trackIndex, std::uint32_t colorArgb)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    pattern->tracks[static_cast<std::size_t>(trackIndex)].colorArgb = colorArgb;
    return true;
}

bool Song::setPatternTrackDrumMode(PatternId patternId, int trackIndex, bool drumMode)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    pattern->tracks[static_cast<std::size_t>(trackIndex)].drumMode = drumMode;
    return true;
}

bool Song::patternTrackDrumMode(PatternId patternId, int trackIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    return pattern->tracks[static_cast<std::size_t>(trackIndex)].drumMode;
}

bool Song::setMasterFxChain(PatternId patternId, std::vector<PluginSlot> chain)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;
    pattern->masterFxChain = std::move(chain);
    return true;
}

bool Song::setPatternTrackLatency(PatternId patternId, int trackIndex, int latencySamples)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    pattern->tracks[static_cast<std::size_t>(trackIndex)].latencySamples = std::max(0, latencySamples);
    return true;
}

int Song::patternTrackLatency(PatternId patternId, int trackIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return 0;
    return std::max(0, pattern->tracks[static_cast<std::size_t>(trackIndex)].latencySamples);
}

int Song::channelLatencySamples(PatternId patternId, int trackIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return 0;

    const auto& trk = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    int maxClipLat = 0;
    for (const auto& c : trk.clips)
        maxClipLat = std::max(maxClipLat, activeChainLatencySamples(c.fxChain));

    const int instLat = (trk.instrument.has_value() && !trk.instrument->bypassed)
        ? std::max(0, trk.instrument->latencySamples)
        : 0;

    int busLat = 0;
    if (trk.outputBus >= 0 && trk.outputBus < static_cast<int>(pattern->buses.size()))
        busLat = busLatencySamples(patternId, trk.outputBus);

    return std::max(0, trk.latencySamples) + instLat + activeChainLatencySamples(trk.fxChain) + maxClipLat + busLat;
}

int Song::maxChannelLatencySamples(PatternId patternId) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return 0;

    bool anySolo = false;
    for (const auto& trk : pattern->tracks)
    {
        if (trk.solo && !trk.muted)
        {
            anySolo = true;
            break;
        }
    }

    int maxLat = 0;
    for (std::size_t t = 0; t < pattern->tracks.size(); ++t)
    {
        const auto& trk = pattern->tracks[t];
        if (trk.muted || (anySolo && !trk.solo))
            continue;
        maxLat = std::max(maxLat, channelLatencySamples(patternId, static_cast<int>(t)));
    }
    return maxLat;
}

int Song::channelCompensationSamples(PatternId patternId, int trackIndex) const noexcept
{
    if (!pdcEnabled_)
        return 0;
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return 0;
    const int maxLat = maxChannelLatencySamples(patternId);
    const int chLat = channelLatencySamples(patternId, trackIndex);
    return std::max(0, maxLat - chLat);
}

int Song::masterLatencySamples(PatternId patternId) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return 0;
    return activeChainLatencySamples(pattern->masterFxChain);
}

int Song::totalProjectLatencySamples(PatternId patternId) const noexcept
{
    const int pdcLat = pdcEnabled_ ? (maxChannelLatencySamples(patternId) + masterLatencySamples(patternId)) : 0;
    return pdcLat + std::max(0, projectLatencySamples_);
}

int Song::addBusToPattern(PatternId patternId, std::string name)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || static_cast<int>(pattern->buses.size()) >= kMaxBuses)
        return -1;

    BusChannel bus;
    const int idx = static_cast<int>(pattern->buses.size());
    bus.name = name.empty() ? ("Bus " + std::to_string(idx + 1)) : std::move(name);
    static constexpr std::array<std::uint32_t, 8> kBusPalette = {
        0xff14b8a6, 0xfff59e0b, 0xff06b6d4, 0xffa855f7,
        0xff22c55e, 0xffec4899, 0xff3b82f6, 0xfff97316
    };
    bus.colorArgb = kBusPalette[static_cast<std::size_t>(idx) % kBusPalette.size()];
    pattern->buses.push_back(std::move(bus));
    return idx;
}

bool Song::removeBusFromPattern(PatternId patternId, int busIndex)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;

    pattern->buses.erase(pattern->buses.begin() + busIndex);
    for (auto& trk : pattern->tracks)
    {
        if (trk.outputBus == busIndex)
            trk.outputBus = -1;
        else if (trk.outputBus > busIndex)
            --trk.outputBus;
    }
    return true;
}

bool Song::renameBus(PatternId patternId, int busIndex, std::string name)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;
    pattern->buses[static_cast<std::size_t>(busIndex)].name = std::move(name);
    return true;
}

bool Song::setBusColor(PatternId patternId, int busIndex, std::uint32_t colorArgb)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;
    pattern->buses[static_cast<std::size_t>(busIndex)].colorArgb = colorArgb;
    return true;
}

bool Song::setBusMix(PatternId patternId, int busIndex, float volume, float pan)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;
    auto& b = pattern->buses[static_cast<std::size_t>(busIndex)];
    b.mix.volume = std::clamp(volume, 0.0f, 2.0f);
    b.mix.pan = std::clamp(pan, -1.0f, 1.0f);
    return true;
}

bool Song::setBusMuted(PatternId patternId, int busIndex, bool muted)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;
    pattern->buses[static_cast<std::size_t>(busIndex)].muted = muted;
    return true;
}

bool Song::setBusSolo(PatternId patternId, int busIndex, bool solo)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;
    pattern->buses[static_cast<std::size_t>(busIndex)].solo = solo;
    return true;
}

bool Song::setBusFxChain(PatternId patternId, int busIndex, std::vector<PluginSlot> chain)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;
    pattern->buses[static_cast<std::size_t>(busIndex)].fxChain = std::move(chain);
    return true;
}

bool Song::setTrackOutputBus(PatternId patternId, int trackIndex, int busIndex)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    if (busIndex < -1 || busIndex >= static_cast<int>(pattern->buses.size()))
        return false;
    pattern->tracks[static_cast<std::size_t>(trackIndex)].outputBus = busIndex;
    return true;
}

int Song::trackOutputBus(PatternId patternId, int trackIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return -1;
    const int b = pattern->tracks[static_cast<std::size_t>(trackIndex)].outputBus;
    return (b >= 0 && b < static_cast<int>(pattern->buses.size())) ? b : -1;
}

int Song::busLatencySamples(PatternId patternId, int busIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || busIndex < 0 || busIndex >= static_cast<int>(pattern->buses.size()))
        return 0;
    const auto& b = pattern->buses[static_cast<std::size_t>(busIndex)];
    return std::max(0, b.latencySamples) + activeChainLatencySamples(b.fxChain);
}

int Song::addMarker(PatternId patternId, double step, std::string name)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return -1;
    int nextId = 1;
    for (const auto& m : pattern->markers)
        nextId = std::max(nextId, m.id + 1);
    const double clampedStep = std::clamp(step, 0.0, static_cast<double>(pattern->lengthSteps()));
    if (name.empty())
        name = "Marker " + std::to_string(nextId);
    pattern->markers.push_back({nextId, clampedStep, std::move(name)});
    std::stable_sort(pattern->markers.begin(), pattern->markers.end(),
                     [](const TimelineMarker& a, const TimelineMarker& b) { return a.step < b.step; });
    return nextId;
}

bool Song::moveMarker(PatternId patternId, int markerId, double newStep)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;
    for (auto& m : pattern->markers)
    {
        if (m.id == markerId)
        {
            m.step = std::clamp(newStep, 0.0, static_cast<double>(pattern->lengthSteps()));
            std::stable_sort(pattern->markers.begin(), pattern->markers.end(),
                             [](const TimelineMarker& a, const TimelineMarker& b) { return a.step < b.step; });
            return true;
        }
    }
    return false;
}

bool Song::renameMarker(PatternId patternId, int markerId, std::string newName)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;
    for (auto& m : pattern->markers)
    {
        if (m.id == markerId)
        {
            m.name = std::move(newName);
            return true;
        }
    }
    return false;
}

bool Song::removeMarker(PatternId patternId, int markerId)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;
    return std::erase_if(pattern->markers, [markerId](const TimelineMarker& m) { return m.id == markerId; }) > 0;
}

bool Song::setPatternTrackSample(PatternId patternId, int track, SampleId sample)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(track, kTracksPerPattern))
        return false;

    if (track >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(track + 1));

    pattern->tracks[static_cast<std::size_t>(track)].sampleId = sample;
    return true;
}

bool Song::replaceTrackSample(PatternId patternId, int track, SampleId newSampleId)
{
    Pattern* pattern = findPattern(patternId);
    const Sample* newSample = findSample(newSampleId);
    if (pattern == nullptr || !isValidTrack(track, kTracksPerPattern) || newSample == nullptr)
        return false;

    if (track >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(track + 1));

    auto& t = pattern->tracks[static_cast<std::size_t>(track)];
    t.sampleId = newSampleId;
    t.kindOverride = std::nullopt;
    for (auto& clip : t.clips)
        clip.sampleId = newSampleId;
    return true;
}

SampleId Song::patternTrackSample(PatternId patternId, int track) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(track, kTracksPerPattern))
        return {};
    if (track >= static_cast<int>(pattern->tracks.size()))
        return {};
    const auto& t = pattern->tracks[static_cast<std::size_t>(track)];
    if (t.sampleId.isValid())
        return t.sampleId;
    if (!t.clips.empty())
        return t.clips.front().sampleId;
    return {};
}

int Song::addTrackToPattern(PatternId patternId, SampleId sample)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || pattern->tracks.size() >= kTracksPerPattern)
        return -1;

    PatternTrack newTrack;
    newTrack.sampleId = sample;
    pattern->tracks.push_back(std::move(newTrack));
    return static_cast<int>(pattern->tracks.size() - 1);
}

int Song::addMidiTrackToPattern(PatternId patternId, std::string name)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || pattern->tracks.size() >= kTracksPerPattern)
        return -1;

    PatternTrack newTrack;
    newTrack.type = TrackType::Midi;
    newTrack.name = name.empty() ? ("MIDI " + std::to_string(pattern->tracks.size() + 1)) : std::move(name);
    newTrack.armed = false;
    newTrack.midiMonitor = true;
    pattern->tracks.push_back(std::move(newTrack));
    return static_cast<int>(pattern->tracks.size() - 1);
}

bool Song::setPatternTrackMidiInput(PatternId patternId, int trackIndex, std::string deviceId, int channel, bool monitor)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    auto& trk = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    trk.midiInputDeviceId = std::move(deviceId);
    trk.midiInputChannel = std::clamp(channel, 0, 16);
    trk.midiMonitor = monitor;
    return true;
}

bool Song::removeTrackFromPattern(PatternId patternId, int trackIndex)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;

    // Always keep at least 1 track in the pattern
    if (pattern->tracks.size() <= 1)
    {
        pattern->tracks.front().clips.clear();
        pattern->tracks.front().sampleId = {};
        pattern->tracks.front().mix = {};
        pattern->tracks.front().muted = false;
        pattern->tracks.front().solo = false;
        pattern->tracks.front().armed = false;
        pattern->tracks.front().inputChannel = 0;
        pattern->tracks.front().inputStereo = true;
        return true;
    }

    pattern->tracks.erase(pattern->tracks.begin() + trackIndex);
    for (auto& trk : pattern->tracks)
    {
        if (trk.instrumentTargetTrack == trackIndex)
            trk.instrumentTargetTrack = -1;
        else if (trk.instrumentTargetTrack > trackIndex)
            --trk.instrumentTargetTrack;
    }
    return true;
}

bool Song::removeTracksFromPattern(PatternId patternId, const std::vector<int>& trackIndices)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndices.empty())
        return false;

    const int count = static_cast<int>(pattern->tracks.size());
    std::vector<int> unique;
    unique.reserve(trackIndices.size());
    for (int idx : trackIndices)
    {
        if (idx >= 0 && idx < count)
            unique.push_back(idx);
    }
    if (unique.empty())
        return false;

    std::sort(unique.begin(), unique.end(), std::greater<int>());
    unique.erase(std::unique(unique.begin(), unique.end()), unique.end());

    bool anyRemoved = false;
    for (int idx : unique)
    {
        if (removeTrackFromPattern(patternId, idx))
            anyRemoved = true;
    }
    return anyRemoved;
}

int Song::nextAvailableMidiChannelForInstrument(PatternId patternId, int hostTrackIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || hostTrackIndex < 0 || hostTrackIndex >= static_cast<int>(pattern->tracks.size()))
        return 1;

    std::array<bool, 17> used{};
    for (int i = 0; i < static_cast<int>(pattern->tracks.size()); ++i)
    {
        const auto& t = pattern->tracks[static_cast<std::size_t>(i)];
        if (!t.isMidi())
            continue;
        if (i == hostTrackIndex || t.instrumentTargetTrack == hostTrackIndex)
        {
            const int ch = (t.midiOutputChannel >= 1 && t.midiOutputChannel <= 16) ? t.midiOutputChannel : 1;
            used[static_cast<std::size_t>(ch)] = true;
        }
    }
    for (int ch = 1; ch <= 16; ++ch)
    {
        if (!used[static_cast<std::size_t>(ch)])
            return ch;
    }
    return 1;
}

int Song::duplicateTrackInPattern(PatternId patternId, int trackIndex, bool shareInstrument)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()) ||
        pattern->tracks.size() >= kTracksPerPattern)
        return -1;

    PatternTrack newTrack = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    newTrack.runtimeId = nextTrackRuntimeId();
    for (auto& clip : newTrack.clips)
        clip.id = clipIds_.next();

    if (shareInstrument && newTrack.isMidi())
    {
        const int rootHost = (newTrack.instrumentTargetTrack >= 0 &&
                              newTrack.instrumentTargetTrack < static_cast<int>(pattern->tracks.size()))
                                 ? newTrack.instrumentTargetTrack
                                 : trackIndex;
        newTrack.instrument = std::nullopt;
        newTrack.instrumentTargetTrack = rootHost;
        // Keep the same MIDI output channel as the source track by default (user can change Ch 1-16 anytime)
    }

    const int insertIdx = trackIndex + 1;

    // Shift any shared-instrument references pointing at or after the insertion index
    for (auto& existing : pattern->tracks)
    {
        if (existing.instrumentTargetTrack >= insertIdx)
            ++existing.instrumentTargetTrack;
    }
    if (newTrack.instrumentTargetTrack >= insertIdx)
        ++newTrack.instrumentTargetTrack;

    pattern->tracks.insert(pattern->tracks.begin() + static_cast<std::ptrdiff_t>(insertIdx), std::move(newTrack));
    return insertIdx;
}

bool Song::setTrackInstrumentTarget(PatternId patternId, int trackIndex, int targetTrack)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    auto& trk = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    if (!trk.isMidi())
        return false;

    if (targetTrack < 0)
    {
        trk.instrumentTargetTrack = -1;
        return true;
    }
    if (targetTrack >= static_cast<int>(pattern->tracks.size()) || targetTrack == trackIndex)
        return false;
    const auto& host = pattern->tracks[static_cast<std::size_t>(targetTrack)];
    if (!host.isMidi())
        return false;

    // Resolve to root host so tracks never form chains
    const int rootHost = (host.instrumentTargetTrack >= 0 &&
                          host.instrumentTargetTrack < static_cast<int>(pattern->tracks.size()) &&
                          host.instrumentTargetTrack != trackIndex)
                             ? host.instrumentTargetTrack
                             : targetTrack;
    trk.instrument = std::nullopt;
    trk.instrumentTargetTrack = rootHost;
    return true;
}

bool Song::setTrackMidiOutputChannel(PatternId patternId, int trackIndex, int channel)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return false;
    auto& trk = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    if (!trk.isMidi())
        return false;
    trk.midiOutputChannel = std::clamp(channel, 0, 16);
    return true;
}

bool Song::movePatternTrack(PatternId patternId, int fromIndex, int toIndex)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr)
        return false;
    const int count = static_cast<int>(pattern->tracks.size());
    if (fromIndex < 0 || fromIndex >= count || toIndex < 0 || toIndex >= count || fromIndex == toIndex)
        return false;

    auto remapIndex = [fromIndex, toIndex](int idx) noexcept -> int
    {
        if (idx < 0)
            return idx;
        if (idx == fromIndex)
            return toIndex;
        if (fromIndex < toIndex && idx > fromIndex && idx <= toIndex)
            return idx - 1;
        if (fromIndex > toIndex && idx >= toIndex && idx < fromIndex)
            return idx + 1;
        return idx;
    };

    auto track = std::move(pattern->tracks[static_cast<std::size_t>(fromIndex)]);
    pattern->tracks.erase(pattern->tracks.begin() + fromIndex);
    pattern->tracks.insert(pattern->tracks.begin() + toIndex, std::move(track));
    for (auto& t : pattern->tracks)
        t.instrumentTargetTrack = remapIndex(t.instrumentTargetTrack);
    return true;
}

std::vector<int> Song::movePatternTracks(PatternId patternId, const std::vector<int>& trackIndices,
                                         int targetFolderId, int insertAtTrackIndex)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndices.empty())
        return {};
    if (targetFolderId > 0 && pattern->findFolder(targetFolderId) == nullptr)
        return {};

    const int count = static_cast<int>(pattern->tracks.size());
    std::vector<int> selected;
    selected.reserve(trackIndices.size());
    for (int idx : trackIndices)
    {
        if (idx >= 0 && idx < count)
            selected.push_back(idx);
    }
    if (selected.empty())
        return {};

    std::sort(selected.begin(), selected.end());
    selected.erase(std::unique(selected.begin(), selected.end()), selected.end());

    std::vector<bool> isSelected(static_cast<std::size_t>(count), false);
    for (int idx : selected)
        isSelected[static_cast<std::size_t>(idx)] = true;

    std::vector<std::pair<int, PatternTrack>> moved;
    std::vector<std::pair<int, PatternTrack>> remaining;
    moved.reserve(selected.size());
    remaining.reserve(static_cast<std::size_t>(count) - selected.size());

    for (int i = 0; i < count; ++i)
    {
        if (isSelected[static_cast<std::size_t>(i)])
        {
            PatternTrack trk = std::move(pattern->tracks[static_cast<std::size_t>(i)]);
            if (targetFolderId >= 0)
                trk.folderId = targetFolderId;
            moved.emplace_back(i, std::move(trk));
        }
        else
        {
            remaining.emplace_back(i, std::move(pattern->tracks[static_cast<std::size_t>(i)]));
        }
    }

    int dest = insertAtTrackIndex;
    if (dest >= 0)
    {
        int removedBefore = 0;
        for (int idx : selected)
            if (idx < dest)
                ++removedBefore;
        dest -= removedBefore;
    }
    else
    {
        if (targetFolderId > 0)
        {
            int lastInFolder = -1;
            for (int t = 0; t < static_cast<int>(remaining.size()); ++t)
                if (remaining[static_cast<std::size_t>(t)].second.folderId == targetFolderId)
                    lastInFolder = t;
            dest = (lastInFolder >= 0) ? (lastInFolder + 1) : static_cast<int>(remaining.size());
        }
        else
        {
            dest = std::clamp(selected.front(), 0, static_cast<int>(remaining.size()));
        }
    }
    dest = std::clamp(dest, 0, static_cast<int>(remaining.size()));

    std::vector<int> newIndexOfOld(static_cast<std::size_t>(count), -1);
    pattern->tracks.clear();
    pattern->tracks.reserve(static_cast<std::size_t>(count));

    for (int i = 0; i < dest; ++i)
    {
        newIndexOfOld[static_cast<std::size_t>(remaining[static_cast<std::size_t>(i)].first)] =
            static_cast<int>(pattern->tracks.size());
        pattern->tracks.push_back(std::move(remaining[static_cast<std::size_t>(i)].second));
    }

    std::vector<int> newSelectedIndices;
    newSelectedIndices.reserve(moved.size());
    for (auto& [oldIdx, trk] : moved)
    {
        const int newIdx = static_cast<int>(pattern->tracks.size());
        newIndexOfOld[static_cast<std::size_t>(oldIdx)] = newIdx;
        newSelectedIndices.push_back(newIdx);
        pattern->tracks.push_back(std::move(trk));
    }

    for (int i = dest; i < static_cast<int>(remaining.size()); ++i)
    {
        newIndexOfOld[static_cast<std::size_t>(remaining[static_cast<std::size_t>(i)].first)] =
            static_cast<int>(pattern->tracks.size());
        pattern->tracks.push_back(std::move(remaining[static_cast<std::size_t>(i)].second));
    }

    for (auto& t : pattern->tracks)
    {
        if (t.instrumentTargetTrack >= 0 && t.instrumentTargetTrack < count)
            t.instrumentTargetTrack = newIndexOfOld[static_cast<std::size_t>(t.instrumentTargetTrack)];
    }

    return newSelectedIndices;
}

bool Song::renamePatternTrack(PatternId patternId, int trackIndex, std::string name)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern))
        return false;
    if (trackIndex >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(trackIndex + 1));
    pattern->tracks[static_cast<std::size_t>(trackIndex)].name = std::move(name);
    return true;
}

std::string Song::patternTrackName(PatternId patternId, int trackIndex) const
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return {};
    return pattern->tracks[static_cast<std::size_t>(trackIndex)].name;
}

bool Song::setPatternTrackKind(PatternId patternId, int trackIndex, SampleKind kind)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern))
        return false;
    if (trackIndex >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(trackIndex + 1));
    auto& track = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    track.kindOverride = kind;

    // Reset explicit length on clips so they immediately adopt the new kind's visual representation & span
    for (auto& clip : track.clips)
    {
        clip.lengthSteps = 0;
        clip.offsetSteps = 0;
    }

    if (kind == SampleKind::Loop)
    {
        SampleId sid = track.sampleId;
        if (!sid.isValid() && !track.clips.empty())
            sid = track.clips.front().sampleId;
        if (Sample* s = findSample(sid))
        {
            s->kind = SampleKind::Loop;
            if (s->durationSeconds > 0.0 && s->acidBpm <= 0.0)
            {
                const double refBpm = (bpm_ > 0.0) ? bpm_ : 120.0;
                const double secPerBar = (60.0 / refBpm) * 4.0;
                const int estBars = std::max(1, static_cast<int>(std::round(s->durationSeconds / secPerBar)));
                s->loopBars = estBars;
                s->loopBeats = static_cast<double>(estBars * kBeatsPerBar);
            }
        }
    }
    return true;
}

SampleKind Song::patternTrackKind(PatternId patternId, int trackIndex) const
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern) ||
        trackIndex >= static_cast<int>(pattern->tracks.size()))
        return SampleKind::OneShot;

    const auto& t = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    if (t.kindOverride.has_value())
        return *t.kindOverride;

    SampleId sid = t.sampleId;
    if (!sid.isValid() && !t.clips.empty())
        sid = t.clips.front().sampleId;
    if (const Sample* s = findSample(sid))
        return s->kind;

    return SampleKind::OneShot;
}

bool Song::setPatternTrackInput(PatternId patternId, int trackIndex, int inputChannel, bool stereo)
{
    Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || !isValidTrack(trackIndex, kTracksPerPattern))
        return false;
    if (trackIndex >= static_cast<int>(pattern->tracks.size()))
        pattern->tracks.resize(static_cast<std::size_t>(trackIndex + 1));

    auto& track = pattern->tracks[static_cast<std::size_t>(trackIndex)];
    track.inputChannel = std::clamp(inputChannel, 0, 31);
    track.inputStereo = stereo;
    return true;
}

int Song::patternTrackInputChannel(PatternId patternId, int trackIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return 0;
    return pattern->tracks[static_cast<std::size_t>(trackIndex)].inputChannel;
}

bool Song::patternTrackInputStereo(PatternId patternId, int trackIndex) const noexcept
{
    const Pattern* pattern = findPattern(patternId);
    if (pattern == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pattern->tracks.size()))
        return true;
    return pattern->tracks[static_cast<std::size_t>(trackIndex)].inputStereo;
}

// --- Arrangement -------------------------------------------------------------

std::optional<BlockId> Song::placeBlock(int arrangerTrack, PatternId patternId, int startBar)
{
    const int length = patternLength(patternId);
    if (length == 0 || !isValidTrack(arrangerTrack, kArrangerTracks) || startBar < 0 ||
        startBar + length > kMaxBars || !blockFits(arrangerTrack, startBar, length, BlockId{}))
        return std::nullopt;

    auto& track = arrangement_[static_cast<std::size_t>(arrangerTrack)];
    if (!track.patternId.isValid())
    {
        track.patternId = patternId;
    }
    else if (track.patternId != patternId)
    {
        // Enforce: each arranger track is dedicated to one pattern
        return std::nullopt;
    }

    const PatternBlock block{blockIds_.next(), patternId, startBar};
    track.blocks.push_back(block);
    return block.id;
}

bool Song::moveBlock(BlockId blockId, int newTrack, int newStartBar)
{
    if (!isValidTrack(newTrack, kArrangerTracks) || newStartBar < 0)
        return false;

    for (std::size_t t = 0; t < arrangement_.size(); ++t)
    {
        auto& track = arrangement_[t];
        auto it = std::find_if(track.blocks.begin(), track.blocks.end(),
                               [blockId](const PatternBlock& b) { return b.id == blockId; });
        if (it == track.blocks.end())
            continue;

        if (static_cast<int>(t) != newTrack)
        {
            auto& destTrack = arrangement_[static_cast<std::size_t>(newTrack)];
            if (destTrack.patternId.isValid() && destTrack.patternId != it->patternId)
                return false;
            if (!destTrack.patternId.isValid())
                destTrack.patternId = it->patternId;
        }

        const int length = patternLength(it->patternId);
        if (newStartBar + length > kMaxBars || !blockFits(newTrack, newStartBar, length, blockId))
            return false;

        PatternBlock block = *it;
        block.startBar = newStartBar;
        track.blocks.erase(it);
        arrangement_[static_cast<std::size_t>(newTrack)].blocks.push_back(block);
        return true;
    }
    return false;
}

bool Song::removeBlock(BlockId blockId)
{
    for (auto& track : arrangement_)
        if (std::erase_if(track.blocks, [blockId](const PatternBlock& b) { return b.id == blockId; }) > 0)
            return true;
    return false;
}

bool Song::moveArrangerTrack(int fromIndex, int toIndex)
{
    if (!isValidTrack(fromIndex, kArrangerTracks) || !isValidTrack(toIndex, kArrangerTracks) || fromIndex == toIndex)
        return false;

    ArrangerTrack trk = std::move(arrangement_[static_cast<std::size_t>(fromIndex)]);
    if (fromIndex < toIndex)
    {
        for (int i = fromIndex; i < toIndex; ++i)
            arrangement_[static_cast<std::size_t>(i)] = std::move(arrangement_[static_cast<std::size_t>(i + 1)]);
    }
    else
    {
        for (int i = fromIndex; i > toIndex; --i)
            arrangement_[static_cast<std::size_t>(i)] = std::move(arrangement_[static_cast<std::size_t>(i - 1)]);
    }
    arrangement_[static_cast<std::size_t>(toIndex)] = std::move(trk);
    return true;
}

bool Song::deleteArrangerTrack(int trackIndex)
{
    if (!isValidTrack(trackIndex, kArrangerTracks))
        return false;

    for (int i = trackIndex; i < kArrangerTracks - 1; ++i)
        arrangement_[static_cast<std::size_t>(i)] = std::move(arrangement_[static_cast<std::size_t>(i + 1)]);

    arrangement_[kArrangerTracks - 1] = ArrangerTrack{};
    return true;
}

int Song::numArrangerTracks() const noexcept
{
    int count = 0;
    for (int t = 0; t < kArrangerTracks; ++t)
    {
        const auto& trk = arrangement_[static_cast<std::size_t>(t)];
        if (trk.patternId.isValid() || !trk.blocks.empty() || !trk.name.empty())
            count = t + 1;
    }
    return std::max(1, count);
}

int Song::addArrangerTrack(PatternId patternId)
{
    int target = -1;
    for (int t = 0; t < kArrangerTracks; ++t)
    {
        const auto& trk = arrangement_[static_cast<std::size_t>(t)];
        if (!trk.patternId.isValid() && trk.blocks.empty() && trk.name.empty())
        {
            target = t;
            break;
        }
    }
    if (target < 0)
        return -1;

    if (patternId.isValid())
        setArrangerTrackPattern(target, patternId);
    else
        renameArrangerTrack(target, "Track " + std::to_string(target + 1));
    return target;
}

ArrangerTrack* Song::arrangerTrack(int index) noexcept
{
    return isValidTrack(index, kArrangerTracks) ? &arrangement_[static_cast<std::size_t>(index)] : nullptr;
}

bool Song::renameArrangerTrack(int trackIndex, std::string name)
{
    if (!isValidTrack(trackIndex, kArrangerTracks))
        return false;
    arrangement_[static_cast<std::size_t>(trackIndex)].name = std::move(name);
    return true;
}

std::string Song::arrangerTrackName(int trackIndex) const
{
    if (!isValidTrack(trackIndex, kArrangerTracks))
        return {};
    return arrangement_[static_cast<std::size_t>(trackIndex)].name;
}

PatternId Song::arrangerTrackPattern(int trackIndex) const
{
    if (!isValidTrack(trackIndex, kArrangerTracks))
        return {};
    return arrangement_[static_cast<std::size_t>(trackIndex)].patternId;
}

bool Song::setArrangerTrackPattern(int trackIndex, PatternId patternId)
{
    if (!isValidTrack(trackIndex, kArrangerTracks))
        return false;
    auto& track = arrangement_[static_cast<std::size_t>(trackIndex)];
    if (track.patternId == patternId)
        return true;

    if (track.patternId.isValid() && patternId.isValid() && track.patternId != patternId)
    {
        std::erase_if(track.blocks, [patternId](const PatternBlock& b) { return b.patternId != patternId; });
    }
    track.patternId = patternId;
    return true;
}

int Song::findTrackForPattern(PatternId patternId) const
{
    if (!patternId.isValid())
        return -1;
    for (int t = 0; t < kArrangerTracks; ++t)
    {
        if (arrangement_[static_cast<std::size_t>(t)].patternId == patternId)
            return t;
    }
    return -1;
}

int Song::lengthBars() const noexcept
{
    int end = 0;
    for (const auto& track : arrangement_)
        for (const auto& block : track.blocks)
            end = std::max(end, block.startBar + patternLength(block.patternId));
    if (end > 0)
        return end;
    if (!patterns_.empty())
        return patterns_.front().lengthBars;
    return 0;
}

// --- Helpers -----------------------------------------------------------------

bool Song::blockFits(int track, int startBar, int lengthBars, BlockId ignore) const noexcept
{
    const int endBar = startBar + lengthBars;
    for (const auto& other : arrangement_[static_cast<std::size_t>(track)].blocks)
    {
        if (other.id == ignore)
            continue;
        const int otherStart = other.startBar;
        const int otherEnd = otherStart + patternLength(other.patternId);
        if (startBar < otherEnd && otherStart < endBar)
            return false;
    }
    return true;
}

int Song::patternLength(PatternId id) const noexcept
{
    const Pattern* pattern = findPattern(id);
    return pattern != nullptr ? pattern->lengthBars : 0;
}

// --- Track Folders -----------------------------------------------------------

int Song::createTrackFolder(PatternId patternId, const std::string& name, const std::vector<int>& trackIndices)
{
    Pattern* pat = findPattern(patternId);
    if (pat == nullptr)
        return 0;

    int nextId = 1;
    for (const auto& f : pat->folders)
        nextId = std::max(nextId, f.id + 1);

    static constexpr std::uint32_t kFolderPalette[] = {
        0xff3b82f6, 0xff14b8a6, 0xfff59e0b, 0xffa855f7, 0xffec4899, 0xff22c55e
    };
    TrackFolder folder;
    folder.id = nextId;
    folder.name = name.empty() ? ("Folder " + std::to_string(nextId)) : name;
    folder.collapsed = false;
    folder.colorArgb = kFolderPalette[static_cast<std::size_t>((nextId - 1) % 6)];
    pat->folders.push_back(folder);

    if (!trackIndices.empty())
    {
        // Deduplicate & sort valid track indices
        std::vector<int> valid;
        for (int idx : trackIndices)
        {
            if (idx >= 0 && idx < static_cast<int>(pat->tracks.size()) &&
                std::find(valid.begin(), valid.end(), idx) == valid.end())
                valid.push_back(idx);
        }
        std::sort(valid.begin(), valid.end());

        if (!valid.empty())
        {
            const int insertPos = valid.front();
            std::vector<PatternTrack> grouped;
            grouped.reserve(valid.size());
            std::vector<PatternTrack> remaining;
            remaining.reserve(pat->tracks.size() - valid.size());

            for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
            {
                if (std::find(valid.begin(), valid.end(), t) != valid.end())
                {
                    auto trk = std::move(pat->tracks[static_cast<std::size_t>(t)]);
                    trk.folderId = folder.id;
                    grouped.push_back(std::move(trk));
                }
                else
                {
                    remaining.push_back(std::move(pat->tracks[static_cast<std::size_t>(t)]));
                }
            }

            const int clampedPos = std::clamp(insertPos, 0, static_cast<int>(remaining.size()));
            remaining.insert(remaining.begin() + clampedPos,
                             std::make_move_iterator(grouped.begin()),
                             std::make_move_iterator(grouped.end()));
            pat->tracks = std::move(remaining);
        }
    }

    return folder.id;
}

bool Song::setTrackFolder(PatternId patternId, int trackIndex, int targetFolderId, int insertAtTrackIndex)
{
    Pattern* pat = findPattern(patternId);
    if (pat == nullptr || trackIndex < 0 || trackIndex >= static_cast<int>(pat->tracks.size()))
        return false;
    if (targetFolderId > 0 && pat->findFolder(targetFolderId) == nullptr)
        return false;

    auto moved = std::move(pat->tracks[static_cast<std::size_t>(trackIndex)]);
    pat->tracks.erase(pat->tracks.begin() + trackIndex);
    moved.folderId = targetFolderId;

    int dest = insertAtTrackIndex;
    if (dest >= 0 && dest > trackIndex)
        --dest;

    if (dest < 0)
    {
        if (targetFolderId > 0)
        {
            // Place right after the last existing track in targetFolderId (or at end if folder is empty)
            int lastInFolder = -1;
            for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
                if (pat->tracks[static_cast<std::size_t>(t)].folderId == targetFolderId)
                    lastInFolder = t;
            dest = (lastInFolder >= 0) ? (lastInFolder + 1) : static_cast<int>(pat->tracks.size());
        }
        else
        {
            dest = std::clamp(trackIndex, 0, static_cast<int>(pat->tracks.size()));
        }
    }

    dest = std::clamp(dest, 0, static_cast<int>(pat->tracks.size()));
    pat->tracks.insert(pat->tracks.begin() + dest, std::move(moved));
    return true;
}

bool Song::renameTrackFolder(PatternId patternId, int folderId, std::string name)
{
    Pattern* pat = findPattern(patternId);
    if (pat == nullptr)
        return false;
    if (auto* f = pat->findFolder(folderId))
    {
        f->name = std::move(name);
        return true;
    }
    return false;
}

bool Song::setTrackFolderCollapsed(PatternId patternId, int folderId, bool collapsed)
{
    Pattern* pat = findPattern(patternId);
    if (pat == nullptr)
        return false;
    if (auto* f = pat->findFolder(folderId))
    {
        f->collapsed = collapsed;
        return true;
    }
    return false;
}

bool Song::setTrackFolderColor(PatternId patternId, int folderId, std::uint32_t colorArgb)
{
    Pattern* pat = findPattern(patternId);
    if (pat == nullptr)
        return false;
    if (auto* f = pat->findFolder(folderId))
    {
        f->colorArgb = colorArgb;
        return true;
    }
    return false;
}

bool Song::ungroupTrackFolder(PatternId patternId, int folderId)
{
    Pattern* pat = findPattern(patternId);
    if (pat == nullptr)
        return false;
    bool found = false;
    for (auto& trk : pat->tracks)
        if (trk.folderId == folderId)
            trk.folderId = 0;
    const auto it = std::remove_if(pat->folders.begin(), pat->folders.end(),
                                   [folderId](const TrackFolder& f) { return f.id == folderId; });
    if (it != pat->folders.end())
    {
        pat->folders.erase(it, pat->folders.end());
        found = true;
    }
    return found;
}

bool Song::deleteTrackFolderWithTracks(PatternId patternId, int folderId)
{
    Pattern* pat = findPattern(patternId);
    if (pat == nullptr || pat->findFolder(folderId) == nullptr)
        return false;

    pat->tracks.erase(
        std::remove_if(pat->tracks.begin(), pat->tracks.end(),
                       [folderId](const PatternTrack& trk) { return trk.folderId == folderId; }),
        pat->tracks.end());

    if (pat->tracks.empty())
        pat->tracks.emplace_back();

    pat->folders.erase(
        std::remove_if(pat->folders.begin(), pat->folders.end(),
                       [folderId](const TrackFolder& f) { return f.id == folderId; }),
        pat->folders.end());
    return true;
}

} // namespace trami
