#include "io/MidiFileIO.h"
#include "model/Timing.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace trami
{

bool MidiFileIO::isMidiFile(const std::filesystem::path& path)
{
    const auto ext = juce::String::fromUTF8(path.extension().string().c_str()).toLowerCase();
    return ext == ".mid" || ext == ".midi";
}

std::optional<MidiImportResult> MidiFileIO::importMidiFile(const std::filesystem::path& path)
{
    const juce::File file(juce::String::fromUTF8(path.string().c_str()));
    if (!file.existsAsFile())
        return std::nullopt;

    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return std::nullopt;

    juce::MidiFile midiFile;
    if (!midiFile.readFrom(stream))
        return std::nullopt;

    const short timeFormat = midiFile.getTimeFormat();
    const bool isPpqn = (timeFormat > 0);
    double ticksPerBeat = isPpqn ? static_cast<double>(timeFormat) : 480.0;

    if (!isPpqn)
        midiFile.convertTimestampTicksToSeconds();

    MidiImportResult result;
    double detectedBpm = 120.0;

    // First pass: extract global tempo & time signature meta events from any track
    for (int t = 0; t < midiFile.getNumTracks(); ++t)
    {
        const auto* seq = midiFile.getTrack(t);
        if (seq == nullptr)
            continue;
        for (int i = 0; i < seq->getNumEvents(); ++i)
        {
            const auto& msg = seq->getEventPointer(i)->message;
            if (!result.bpm.has_value() && msg.isTempoMetaEvent())
            {
                const double secPerBeat = msg.getTempoSecondsPerQuarterNote();
                if (secPerBeat > 0.0)
                {
                    const double bpm = std::clamp(60.0 / secPerBeat, 20.0, 300.0);
                    result.bpm = bpm;
                    detectedBpm = bpm;
                }
            }
            if (!result.timeSignature.has_value() && msg.isTimeSignatureMetaEvent())
            {
                int num = 4;
                int den = 4;
                msg.getTimeSignatureInfo(num, den);
                if (num >= 1 && num <= 16 && (den == 2 || den == 4 || den == 8 || den == 16))
                    result.timeSignature = {num, den};
            }
        }
    }

    auto timestampToSteps = [&](double ts) -> double
    {
        if (isPpqn)
            return (ts / ticksPerBeat) * static_cast<double>(kStepsPerBeat);
        const double beats = ts * (detectedBpm / 60.0);
        return beats * static_cast<double>(kStepsPerBeat);
    };

    const int stepsPerBar = result.timeSignature.has_value()
                                ? std::max(1, static_cast<int>(std::round(
                                                  static_cast<double>(result.timeSignature->first) *
                                                  (4.0 / static_cast<double>(result.timeSignature->second)) *
                                                  static_cast<double>(kStepsPerBeat))))
                                : kStepsPerBar;

    // Second pass: extract tracks containing notes or CC events
    for (int t = 0; t < midiFile.getNumTracks(); ++t)
    {
        const auto* origSeq = midiFile.getTrack(t);
        if (origSeq == nullptr)
            continue;

        juce::MidiMessageSequence seq(*origSeq);
        seq.updateMatchedPairs();

        ImportedMidiTrack track;
        std::set<int> usedChannels;
        double maxEndStep = 0.0;

        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            const auto* holder = seq.getEventPointer(i);
            const auto& msg = holder->message;

            if (msg.isTrackNameEvent() && track.name.empty())
            {
                track.name = msg.getTextFromTextMetaEvent().trim().toStdString();
            }
            else if (msg.isNoteOn() && msg.getVelocity() > 0)
            {
                const double startStep = std::max(0.0, timestampToSteps(msg.getTimeStamp()));
                double endStep = startStep + 2.0; // default 1/16 note if unmatched
                if (holder->noteOffObject != nullptr)
                    endStep = std::max(startStep + 0.25, timestampToSteps(holder->noteOffObject->message.getTimeStamp()));

                MidiNote n;
                n.note = static_cast<std::uint8_t>(std::clamp(msg.getNoteNumber(), 0, 127));
                n.velocity = static_cast<std::uint8_t>(std::clamp(static_cast<int>(msg.getVelocity()), 1, 127));
                n.channel = static_cast<std::uint8_t>(std::clamp(msg.getChannel(), 1, 16));
                n.startStep = startStep;
                n.lengthSteps = std::max(0.25, endStep - startStep);

                usedChannels.insert(n.channel);
                maxEndStep = std::max(maxEndStep, n.startStep + n.lengthSteps);
                track.notes.push_back(n);
            }
            else if (msg.isController())
            {
                MidiCCEvent cc;
                cc.controller = static_cast<std::uint8_t>(std::clamp(msg.getControllerNumber(), 0, 127));
                cc.value = static_cast<std::uint8_t>(std::clamp(msg.getControllerValue(), 0, 127));
                cc.channel = static_cast<std::uint8_t>(std::clamp(msg.getChannel(), 1, 16));
                cc.step = std::max(0.0, timestampToSteps(msg.getTimeStamp()));

                usedChannels.insert(cc.channel);
                maxEndStep = std::max(maxEndStep, cc.step + 0.25);
                track.ccEvents.push_back(cc);
            }
        }

        if (track.notes.empty() && track.ccEvents.empty())
            continue;

        if (track.name.empty())
        {
            const std::string stem = path.stem().string();
            track.name = (midiFile.getNumTracks() <= 2 && !stem.empty())
                             ? stem
                             : ("MIDI " + std::to_string(result.tracks.size() + 1));
        }

        if (usedChannels.size() == 1)
            track.channel = *usedChannels.begin();
        track.isDrumTrack = (usedChannels.size() == 1 && *usedChannels.begin() == 10);

        const int bars = std::max(1, static_cast<int>(std::ceil((maxEndStep - 1e-4) / static_cast<double>(stepsPerBar))));
        track.lengthSteps = static_cast<double>(bars * stepsPerBar);

        result.tracks.push_back(std::move(track));
    }

    return result;
}

bool MidiFileIO::exportMidiFile(const Song& song, PatternId patternId, const std::filesystem::path& destPath,
                                bool loopRegionOnly, int loopStartStep, int loopEndStep)
{
    const Pattern* pat = song.findPattern(patternId);
    if (pat == nullptr)
        return false;

    constexpr int kPpqn = 480;
    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote(kPpqn);

    const bool useRange = loopRegionOnly && (loopEndStep > loopStartStep);
    const double rangeStart = useRange ? static_cast<double>(loopStartStep) : 0.0;
    const double rangeEnd = useRange ? static_cast<double>(loopEndStep) : static_cast<double>(pat->lengthSteps());

    auto stepToTick = [&](double step) -> double
    {
        return std::max(0.0, (step - rangeStart) / static_cast<double>(kStepsPerBeat) * static_cast<double>(kPpqn));
    };

    // Track 0: Conductor track (tempo + time signature + song name)
    {
        juce::MidiMessageSequence conductor;
        const std::string title = pat->name.empty() ? "TramiLoop" : pat->name;
        conductor.addEvent(juce::MidiMessage::textMetaEvent(3, juce::String::fromUTF8(title.c_str())), 0.0);

        const double bpm = std::clamp(song.bpm(), 20.0, 300.0);
        const int microsPerQuarter = static_cast<int>(std::llround(60'000'000.0 / bpm));
        conductor.addEvent(juce::MidiMessage::tempoMetaEvent(microsPerQuarter), 0.0);
        conductor.addEvent(
            juce::MidiMessage::timeSignatureMetaEvent(song.timeSigNumerator(), song.timeSigDenominator()), 0.0);
        conductor.sort();
        midiFile.addTrack(conductor);
    }

    // One MIDI track per MIDI track in the pattern
    int exportedTracks = 0;
    for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
    {
        const auto& trk = pat->tracks[static_cast<std::size_t>(t)];
        if (!trk.isMidi())
            continue;

        juce::MidiMessageSequence seq;
        const std::string trkName = trk.name.empty() ? ("MIDI " + std::to_string(t + 1)) : trk.name;
        seq.addEvent(juce::MidiMessage::textMetaEvent(3, juce::String::fromUTF8(trkName.c_str())), 0.0);

        bool hasEvents = false;
        const int defaultCh = std::clamp(trk.midiOutputChannel, 1, 16);

        for (const auto& clip : trk.clips)
        {
            if (!clip.isMidi())
                continue;

            const double clipStart = clip.startStep;
            const double clipLen = (clip.lengthSteps > 0.0) ? clip.lengthSteps : static_cast<double>(kStepsPerBar);
            const double clipEnd = clipStart + clipLen;
            if (clipEnd <= rangeStart || clipStart >= rangeEnd)
                continue;

            for (const auto& n : clip.midiNotes)
            {
                const double relStart = n.startStep - clip.offsetSteps;
                const double relEnd = relStart + std::max(0.25, n.lengthSteps);
                if (relEnd <= 0.0 || relStart >= clipLen)
                    continue;

                const double absStart = clipStart + std::max(0.0, relStart);
                const double absEnd = clipStart + std::min(clipLen, relEnd);
                if (absEnd <= rangeStart || absStart >= rangeEnd)
                    continue;

                const double clampedStart = std::max(rangeStart, absStart);
                const double clampedEnd = std::min(rangeEnd, absEnd);
                if (clampedEnd <= clampedStart + 1e-4)
                    continue;

                const int ch = (n.channel >= 1 && n.channel <= 16) ? static_cast<int>(n.channel) : defaultCh;
                const int noteNum = std::clamp(static_cast<int>(n.note), 0, 127);
                const std::uint8_t vel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(n.velocity), 1, 127));

                seq.addEvent(juce::MidiMessage::noteOn(ch, noteNum, vel), stepToTick(clampedStart));
                seq.addEvent(juce::MidiMessage::noteOff(ch, noteNum), stepToTick(clampedEnd));
                hasEvents = true;
            }

            for (const auto& cc : clip.midiCC)
            {
                const double relStep = cc.step - clip.offsetSteps;
                if (relStep < 0.0 || relStep >= clipLen)
                    continue;
                const double absStep = clipStart + relStep;
                if (absStep < rangeStart || absStep >= rangeEnd)
                    continue;

                const int ch = (cc.channel >= 1 && cc.channel <= 16) ? static_cast<int>(cc.channel) : defaultCh;
                seq.addEvent(juce::MidiMessage::controllerEvent(ch, cc.controller, cc.value), stepToTick(absStep));
                hasEvents = true;
            }
        }

        if (hasEvents)
        {
            seq.sort();
            midiFile.addTrack(seq);
            ++exportedTracks;
        }
    }

    if (exportedTracks == 0)
        return false;

    const juce::File outFile(juce::String::fromUTF8(destPath.string().c_str()));
    outFile.getParentDirectory().createDirectory();
    outFile.deleteFile();
    juce::FileOutputStream outStream(outFile);
    if (!outStream.openedOk())
        return false;

    return midiFile.writeTo(outStream);
}

} // namespace trami
