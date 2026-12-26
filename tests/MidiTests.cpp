#include "engine/MidiInputQueue.h"
#include "engine/MidiRemoteMapper.h"
#include "engine/Sequencer.h"
#include "engine/SnapshotBuilder.h"
#include "engine/SnapshotExchange.h"
#include "engine/StretchCache.h"
#include "io/MidiFileIO.h"
#include "io/ProjectSerializer.h"
#include "io/SampleImporter.h"
#include "model/Song.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <vector>

using namespace trami;

namespace
{
class MockMidiInstrumentProcessor : public AudioPluginProcessor
{
public:
    struct RecordedEvent
    {
        int track = 0;
        int blockStartSample = 0;
        MidiBlockEvent ev;
    };

    void processClip(std::uint32_t, float*, float*, int) noexcept override {}
    void processTrack(int, float*, float*, int) noexcept override {}
    void processMaster(float*, float*, int) noexcept override {}

    void processMidiTrack(int trackIndex, const MidiBlockEvent* events, int numEvents,
                          float* left, float* right, int numSamples) noexcept override
    {
        for (int i = 0; i < numEvents; ++i)
            recorded.push_back({trackIndex, currentBlockStart, events[i]});

        // Emit a simple non-zero DC pulse when a NoteOn was seen so we can verify track gain/mute/metering
        if (emitTestAudio && numEvents > 0)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                left[i] = 0.5f;
                right[i] = 0.5f;
            }
        }
    }

    int trackLatencySamples(int trackIndex) const noexcept override
    {
        return (trackIndex == latencyTrack) ? mockLatency : 0;
    }

    std::vector<RecordedEvent> recorded;
    int currentBlockStart = 0;
    bool emitTestAudio = false;
    int latencyTrack = -1;
    int mockLatency = 0;
};
} // namespace

TEST_CASE("MidiInputQueue lock-free push/pop and overflow safety", "[midi]")
{
    MidiInputQueue q;
    REQUIRE(q.empty());

    REQUIRE(q.push({0x90, 60, 100, -1}));
    REQUIRE(q.push({0x80, 60, 0, -1}));
    REQUIRE_FALSE(q.empty());

    LiveMidiMessage out{};
    REQUIRE(q.pop(out));
    REQUIRE(out.status == 0x90);
    REQUIRE(out.data1 == 60);
    REQUIRE(out.data2 == 100);

    REQUIRE(q.pop(out));
    REQUIRE(out.status == 0x80);
    REQUIRE(q.empty());

    // Overflow must never block or crash
    int pushed = 0;
    for (int i = 0; i < 2000; ++i)
        if (q.push({0x90, static_cast<std::uint8_t>(i & 127), 100, 0}))
            ++pushed;
    REQUIRE(pushed == static_cast<int>(MidiInputQueue::kCapacity - 1));
    q.clear();
    REQUIRE(q.empty());
}

TEST_CASE("SnapshotBuilder emits sorted sample-accurate PlaybackMidiEvents with NoteOff before NoteOn on ties", "[midi]")
{
    Song song;
    song.setBpm(120.0);
    const auto pid = song.addPattern("MIDI Pattern", 1);
    const int midiTrack = song.addMidiTrackToPattern(pid, "Synth");
    REQUIRE(midiTrack == 1);

    auto clipId = song.placeMidiClip(pid, midiTrack, 0.0, 16.0);
    REQUIRE(clipId.has_value());

    // Back-to-back repeated C4 notes: [0..4) and [4..8), plus a Mod Wheel CC at step 2
    REQUIRE(song.setClipMidiNotes(pid, *clipId, {
        {60, 100, 1, 0.0, 4.0},
        {60, 110, 1, 4.0, 4.0}
    }));
    REQUIRE(song.setClipMidiCC(pid, *clipId, {
        {1, 64, 1, 2.0}
    }));

    SampleBank bank;
    auto snap = SnapshotBuilder::buildPattern(song, pid, bank, 48000.0);
    REQUIRE(snap != nullptr);
    REQUIRE(snap->trackMixes[static_cast<std::size_t>(midiTrack)].isMidi);
    REQUIRE(snap->midiEvents.size() == 5);

    // At 120 BPM, 48000 Hz: 1 beat = 24000 samples, kStepsPerBeat = 8 -> 1 step = 3000 samples
    REQUIRE(snap->midiEvents[0].samplePosition == 0);
    REQUIRE(snap->midiEvents[0].status == 0x90);
    REQUIRE(snap->midiEvents[0].data1 == 60);
    REQUIRE(snap->midiEvents[0].data2 == 100);

    // CC at step 2 = 6000 samples
    REQUIRE(snap->midiEvents[1].samplePosition == 6000);
    REQUIRE(snap->midiEvents[1].status == 0xB0);
    REQUIRE(snap->midiEvents[1].data1 == 1);
    REQUIRE(snap->midiEvents[1].data2 == 64);

    // At step 4 = 12000 samples: NoteOff MUST precede NoteOn
    REQUIRE(snap->midiEvents[2].samplePosition == 12000);
    REQUIRE(snap->midiEvents[2].status == 0x80);
    REQUIRE(snap->midiEvents[3].samplePosition == 12000);
    REQUIRE(snap->midiEvents[3].status == 0x90);
    REQUIRE(snap->midiEvents[3].data2 == 110);

    // Final NoteOff at step 8 = 24000 samples
    REQUIRE(snap->midiEvents[4].samplePosition == 24000);
    REQUIRE(snap->midiEvents[4].status == 0x80);
}

TEST_CASE("Sequencer delivers MIDI events to AudioPluginProcessor, routes live MIDI when stopped, and sends All-Notes-Off on stop", "[midi]")
{
    Song song;
    song.setBpm(120.0);
    const auto pid = song.addPattern("Live MIDI", 1);
    const int midiTrack = song.addMidiTrackToPattern(pid, "Lead");
    REQUIRE_FALSE(song.findPattern(pid)->tracks[static_cast<std::size_t>(midiTrack)].armed);
    song.findPattern(pid)->tracks[static_cast<std::size_t>(midiTrack)].armed = true;
    auto clipId = song.placeMidiClip(pid, midiTrack, 0.0, 16.0);
    REQUIRE(clipId.has_value());
    REQUIRE(song.setClipMidiNotes(pid, *clipId, {{64, 96, 1, 0.0, 8.0}}));

    SampleBank bank;
    auto snap = SnapshotBuilder::buildPattern(song, pid, bank, 48000.0);

    SnapshotExchange exchange;
    exchange.publish(std::move(snap));

    Sequencer seq(exchange, 48000.0);
    MockMidiInstrumentProcessor mock;
    mock.emitTestAudio = true;
    MidiInputQueue liveQueue;
    seq.setPluginProcessor(&mock);
    seq.setMidiInputQueue(&liveQueue);

    std::vector<float> left(512, 0.0f);
    std::vector<float> right(512, 0.0f);

    // 1. Live MIDI audition while stopped (must stay held across multiple audio blocks without premature All-Notes-Off)
    liveQueue.push({0x90, 67, 120, -1});
    seq.process(left.data(), right.data(), 512);
    REQUIRE(mock.recorded.size() == 1);
    REQUIRE(mock.recorded[0].track == midiTrack);
    REQUIRE(mock.recorded[0].ev.status == 0x90);
    REQUIRE(mock.recorded[0].ev.data1 == 67);
    REQUIRE(left[0] > 0.1f); // Mock instrument audio flowed to master output

    // Subsequent stopped blocks must NOT send All-Notes-Off while note is held
    mock.recorded.clear();
    seq.process(left.data(), right.data(), 512);
    seq.process(left.data(), right.data(), 512);
    REQUIRE(mock.recorded.empty());

    // Releasing the live note delivers NoteOff cleanly
    liveQueue.push({0x80, 67, 0, -1});
    seq.process(left.data(), right.data(), 512);
    REQUIRE(mock.recorded.size() == 1);
    REQUIRE(mock.recorded[0].ev.status == 0x80);
    REQUIRE(mock.recorded[0].ev.data1 == 67);

    // 2. Live MIDI recording captures timestamped events while playing
    mock.recorded.clear();
    seq.startMidiRecording(midiTrack);
    seq.requestPlaying(true);
    liveQueue.push({0x90, 62, 105, -1});
    seq.process(left.data(), right.data(), 512);
    liveQueue.push({0x80, 62, 0, -1});
    seq.process(left.data(), right.data(), 512);
    auto recordedMidi = seq.stopMidiRecording();
    REQUIRE(recordedMidi.size() == 2);
    REQUIRE(recordedMidi[0].status == 0x90);
    REQUIRE(recordedMidi[0].data1 == 62);
    REQUIRE(recordedMidi[0].samplePosition == 0);
    REQUIRE(recordedMidi[1].status == 0x80);
    REQUIRE(recordedMidi[1].data1 == 62);
    REQUIRE(recordedMidi[1].samplePosition == 512);

    // 3. Rewind & start playback -> receives scheduled NoteOn at sample 0
    mock.recorded.clear();
    seq.requestRewind();
    seq.requestPlaying(true);
    std::fill(left.begin(), left.end(), 0.0f);
    std::fill(right.begin(), right.end(), 0.0f);
    seq.process(left.data(), right.data(), 512);
    bool sawScheduledNoteOn = false;
    for (const auto& r : mock.recorded)
    {
        if (r.ev.status == 0x90 && r.ev.data1 == 64 && r.ev.sampleOffset == 0)
            sawScheduledNoteOn = true;
    }
    REQUIRE(sawScheduledNoteOn);

    // 3. Stop transport -> must emit Sustain Off (CC 64) + All Notes Off (CC 123)
    mock.recorded.clear();
    seq.requestStop();
    seq.process(left.data(), right.data(), 512);
    bool sawAllNotesOff = false;
    for (const auto& r : mock.recorded)
        if ((r.ev.status & 0xF0) == 0xB0 && r.ev.data1 == 123 && r.ev.data2 == 0)
            sawAllNotesOff = true;
    REQUIRE(sawAllNotesOff);
}

TEST_CASE("ProjectSerializer round-trips MIDI tracks, notes, CC, and instrument slot", "[midi]")
{
    Song song;
    song.setBpm(128.0);
    const auto pid = song.addPattern("MIDI Song", 2);
    const int midiTrack = song.addMidiTrackToPattern(pid, "Bass Synth");

    PluginSlot inst;
    inst.name = "TestSynth";
    inst.format = "AudioUnit";
    inst.fileOrIdentifier = "au:TestSynth";
    inst.identifierString = "AudioUnit-TestSynth";
    inst.latencySamples = 128;
    inst.stateBase64 = "AQIDBA==";
    REQUIRE(song.setTrackInstrument(pid, midiTrack, inst));
    REQUIRE(song.setPatternTrackMidiInput(pid, midiTrack, "iac-bus-1", 3, false));
    REQUIRE(song.setPatternTrackDrumMode(pid, midiTrack, true));
    REQUIRE(song.patternTrackDrumMode(pid, midiTrack) == true);

    auto clipId = song.placeMidiClip(pid, midiTrack, 4.0, 12.0);
    REQUIRE(clipId.has_value());
    REQUIRE(song.setClipMidiNotes(pid, *clipId, {
        {36, 115, 2, 0.0, 2.0},
        {43, 90, 2, 4.0, 1.5}
    }));
    REQUIRE(song.setClipMidiCC(pid, *clipId, {{74, 100, 2, 1.0}}));

    const auto tmpDir = std::filesystem::temp_directory_path() / "trami_midi_roundtrip_test";
    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);

    StretchCache cache;
    REQUIRE(ProjectSerializer::saveProject(song, cache, tmpDir));

    StretchCache loadedCache;
    SampleImporter importer;
    auto loadedOpt = ProjectSerializer::loadProject(tmpDir, loadedCache, importer, 44100.0);
    std::filesystem::remove_all(tmpDir, ec);

    REQUIRE(loadedOpt.has_value());
    const Song& loaded = *loadedOpt;
    REQUIRE(loaded.patterns().size() == 1);
    const auto& pat = loaded.patterns().front();
    REQUIRE(pat.tracks.size() == 2);
    REQUIRE(pat.tracks[0].type == TrackType::Audio);

    const auto& trk = pat.tracks[1];
    REQUIRE(trk.isMidi());
    REQUIRE(trk.name == "Bass Synth");
    REQUIRE(trk.midiInputDeviceId == "iac-bus-1");
    REQUIRE(trk.midiInputChannel == 3);
    REQUIRE(trk.midiMonitor == false);
    REQUIRE(trk.drumMode == true);
    REQUIRE(trk.instrument.has_value());
    REQUIRE(trk.instrument->name == "TestSynth");
    REQUIRE(trk.instrument->latencySamples == 128);
    REQUIRE(trk.instrument->stateBase64 == "AQIDBA==");

    REQUIRE(trk.clips.size() == 1);
    const auto& c = trk.clips.front();
    REQUIRE(c.isMidi());
    REQUIRE(c.startStep == 4.0);
    REQUIRE(c.lengthSteps == 12.0);
    REQUIRE(c.midiNotes.size() == 2);
    REQUIRE(c.midiNotes[0].note == 36);
    REQUIRE(c.midiNotes[0].velocity == 115);
    REQUIRE(c.midiNotes[0].channel == 2);
    REQUIRE(c.midiNotes[1].note == 43);
    REQUIRE(c.midiCC.size() == 1);
    REQUIRE(c.midiCC[0].controller == 74);
    REQUIRE(c.midiCC[0].value == 100);
}

TEST_CASE("Shared MIDI instrument tracks route notes and live MIDI on custom output channels and persist")
{
    constexpr double rate = 44100.0;
    Song song;
    song.setBpm(120.0);
    const auto pat = song.addPattern("KontaktMulti", 1);

    const int t0 = song.addMidiTrackToPattern(pat, "Kontakt Piano");
    PluginSlot inst;
    inst.name = "Kontakt 7";
    inst.format = "VST3";
    inst.identifierString = "kontakt-7-id";
    REQUIRE(song.setTrackInstrument(pat, t0, inst));

    // Duplicate sharing instrument -> defaults to the same MIDI channel as the source track
    const int t1 = song.duplicateTrackInPattern(pat, t0, true);
    REQUIRE(t1 == t0 + 1);
    const auto* patPtr = song.findPattern(pat);
    REQUIRE(patPtr != nullptr);
    REQUIRE(patPtr->tracks[static_cast<std::size_t>(t1)].instrumentTargetTrack == t0);
    REQUIRE_FALSE(patPtr->tracks[static_cast<std::size_t>(t1)].instrument.has_value());
    REQUIRE(patPtr->tracks[static_cast<std::size_t>(t1)].midiOutputChannel == 0);

    // User explicitly sets output channel to Ch 2 (e.g. for multi-timbral Kontakt)
    REQUIRE(song.setTrackMidiOutputChannel(pat, t1, 2));
    REQUIRE(patPtr->tracks[static_cast<std::size_t>(t1)].midiOutputChannel == 2);

    // Place a note on t1 (stored on ch 1) -> must be emitted to host track t0 on MIDI ch 2 (status 0x91)
    auto clipId = song.placeMidiClip(pat, t1, 0.0, 16.0);
    REQUIRE(clipId.has_value());
    REQUIRE(song.setClipMidiNotes(pat, *clipId, {{64, 100, 1, 0.0, 4.0}}));

    SampleBank emptyBank;
    auto snap = SnapshotBuilder::buildPattern(song, pat, emptyBank, rate);
    REQUIRE(snap != nullptr);
    bool foundCh2OnHost = false;
    for (const auto& ev : snap->midiEvents)
    {
        if (ev.track == t0 && ev.status == 0x91 && ev.data1 == 64 && ev.data2 == 100)
            foundCh2OnHost = true;
    }
    REQUIRE(foundCh2OnHost);

    // Round-trip through ProjectSerializer
    const auto tempDir = std::filesystem::temp_directory_path() / "trami_test_shared_midi_inst";
    std::filesystem::remove_all(tempDir);
    StretchCache cache;
    REQUIRE(ProjectSerializer::saveProject(song, cache, tempDir));
    StretchCache loadedCache;
    SampleImporter importer;
    auto loaded = ProjectSerializer::loadProject(tempDir, loadedCache, importer, rate);
    REQUIRE(loaded.has_value());
    const auto& lp = loaded->patterns().front();
    REQUIRE(lp.tracks[static_cast<std::size_t>(t1)].instrumentTargetTrack == t0);
    REQUIRE(lp.tracks[static_cast<std::size_t>(t1)].midiOutputChannel == 2);
    std::filesystem::remove_all(tempDir);
}


TEST_CASE("MIDI clip split, join, reverse, and track-type move compatibility", "[midi][clip]")
{
    Song song;
    const PatternId pat = song.addPattern("Test", 4); // 64 steps (at 16 steps/bar) or 128 steps
    const int midiT0 = song.addMidiTrackToPattern(pat, "MIDI 1");
    const int midiT1 = song.addMidiTrackToPattern(pat, "MIDI 2");
    const int audioT = song.addTrackToPattern(pat);
    REQUIRE(midiT0 >= 0);
    REQUIRE(midiT1 >= 0);
    REQUIRE(audioT >= 0);

    // 1. Track-type move compatibility
    const auto clipIdOpt = song.placeMidiClip(pat, midiT0, 0.0, 16.0);
    REQUIRE(clipIdOpt.has_value());
    const ClipId cid = *clipIdOpt;

    // Cannot move MIDI clip to an Audio track
    REQUIRE_FALSE(song.moveClip(pat, cid, audioT, 0.0));
    // Can move MIDI clip to another MIDI track and back
    REQUIRE(song.moveClip(pat, cid, midiT1, 4.0));
    REQUIRE(song.moveClip(pat, cid, midiT0, 0.0));

    // Populate 3 notes: left-only [0, 4), spanning cut [6, 10), right-only [12, 14)
    std::vector<MidiNote> notes;
    notes.push_back({60, 100, 1, 0.0, 4.0});
    notes.push_back({64, 90, 1, 6.0, 4.0});
    notes.push_back({67, 80, 1, 12.0, 2.0});
    REQUIRE(song.setClipMidiNotes(pat, cid, notes));
    REQUIRE(song.setClipMidiCC(pat, cid, {{64, 127, 1, 2.0}, {64, 0, 1, 10.0}}));

    // 2. MIDI clip reverse (and involution back to original)
    REQUIRE(song.setClipReversed(pat, cid, true));
    {
        const Clip* c = song.findClip(pat, cid);
        REQUIRE(c != nullptr);
        REQUIRE(c->reversed);
        REQUIRE(c->midiNotes.size() == 3);
        // [12, 14) -> [2, 4), [6, 10) -> [6, 10), [0, 4) -> [12, 16)
        REQUIRE(c->midiNotes[0].note == 67);
        REQUIRE(c->midiNotes[0].startStep == Catch::Approx(2.0));
        REQUIRE(c->midiNotes[0].lengthSteps == Catch::Approx(2.0));
        REQUIRE(c->midiNotes[1].note == 64);
        REQUIRE(c->midiNotes[1].startStep == Catch::Approx(6.0));
        REQUIRE(c->midiNotes[2].note == 60);
        REQUIRE(c->midiNotes[2].startStep == Catch::Approx(12.0));
        REQUIRE(c->midiCC.size() == 2);
        REQUIRE(c->midiCC[0].step == Catch::Approx(6.0));
        REQUIRE(c->midiCC[1].step == Catch::Approx(14.0));
    }
    REQUIRE(song.setClipReversed(pat, cid, false));
    {
        const Clip* c = song.findClip(pat, cid);
        REQUIRE(c != nullptr);
        REQUIRE_FALSE(c->reversed);
        REQUIRE(c->midiNotes[0].note == 60);
        REQUIRE(c->midiNotes[0].startStep == Catch::Approx(0.0));
        REQUIRE(c->midiNotes[2].note == 67);
        REQUIRE(c->midiNotes[2].startStep == Catch::Approx(12.0));
    }

    // 3. MIDI clip split at step 8.0
    const auto splitRes = song.splitClip(pat, cid, 8.0);
    REQUIRE(splitRes.has_value());
    const ClipId leftId = splitRes->first;
    const ClipId rightId = splitRes->second;
    {
        const Clip* left = song.findClip(pat, leftId);
        const Clip* right = song.findClip(pat, rightId);
        REQUIRE(left != nullptr);
        REQUIRE(right != nullptr);
        REQUIRE(left->lengthSteps == Catch::Approx(8.0));
        REQUIRE(right->startStep == Catch::Approx(8.0));
        REQUIRE(right->lengthSteps == Catch::Approx(8.0));
        REQUIRE(left->offsetSteps == Catch::Approx(0.0));
        REQUIRE(right->offsetSteps == Catch::Approx(0.0));

        // Left has note 60 [0, 4) and trimmed note 64 [6, 8)
        REQUIRE(left->midiNotes.size() == 2);
        REQUIRE(left->midiNotes[0].note == 60);
        REQUIRE(left->midiNotes[1].note == 64);
        REQUIRE(left->midiNotes[1].startStep == Catch::Approx(6.0));
        REQUIRE(left->midiNotes[1].lengthSteps == Catch::Approx(2.0));
        REQUIRE(left->midiCC.size() == 1);
        REQUIRE(left->midiCC[0].step == Catch::Approx(2.0));

        // Right has continued note 64 [0, 2) and note 67 [4, 6)
        REQUIRE(right->midiNotes.size() == 2);
        REQUIRE(right->midiNotes[0].note == 64);
        REQUIRE(right->midiNotes[0].startStep == Catch::Approx(0.0));
        REQUIRE(right->midiNotes[0].lengthSteps == Catch::Approx(2.0));
        REQUIRE(right->midiNotes[1].note == 67);
        REQUIRE(right->midiNotes[1].startStep == Catch::Approx(4.0));
        REQUIRE(right->midiNotes[1].lengthSteps == Catch::Approx(2.0));
        REQUIRE(right->midiCC.size() == 1);
        REQUIRE(right->midiCC[0].step == Catch::Approx(2.0));
    }

    // 4. MIDI clip join merges both halves' notes & CCs back together
    const auto joinedOpt = song.joinClips(pat, {leftId, rightId});
    REQUIRE(joinedOpt.has_value());
    {
        const Clip* joined = song.findClip(pat, *joinedOpt);
        REQUIRE(joined != nullptr);
        REQUIRE(joined->startStep == Catch::Approx(0.0));
        REQUIRE(joined->lengthSteps == Catch::Approx(16.0));
        REQUIRE(joined->midiNotes.size() == 4); // 60, 64(left), 64(right), 67
        REQUIRE(joined->midiNotes.back().note == 67);
        REQUIRE(joined->midiNotes.back().startStep == Catch::Approx(12.0));
        REQUIRE(joined->midiCC.size() == 2);
        REQUIRE(joined->midiCC[0].step == Catch::Approx(2.0));
        REQUIRE(joined->midiCC[1].step == Catch::Approx(10.0));
    }
}


TEST_CASE("Duplicating a track inserts directly below it, preserves folder, and shifts shared instrument indices", "[song][midi]")
{
    Song song;
    const PatternId pat = song.addPattern("DupOrder", 2);
    const int t0 = song.addMidiTrackToPattern(pat, "First");
    const int t1 = song.addMidiTrackToPattern(pat, "Host");
    const int t2 = song.addMidiTrackToPattern(pat, "Client");
    REQUIRE(t0 >= 0);
    REQUIRE(t1 == t0 + 1);
    REQUIRE(t2 == t0 + 2);

    PluginSlot inst;
    inst.name = "Synth";
    inst.format = "VST3";
    inst.identifierString = "synth-id";
    REQUIRE(song.setTrackInstrument(pat, t1, inst));
    REQUIRE(song.setTrackInstrumentTarget(pat, t2, t1));

    // Put t0 into a folder
    const int folderId = song.createTrackFolder(pat, "Drums", {t0});
    REQUIRE(folderId > 0);

    // Duplicate t0 -> must land at t0 + 1, stay in folderId, and shift t2's instrumentTargetTrack from t1 -> t1 + 1
    const int dupIdx = song.duplicateTrackInPattern(pat, t0, false);
    REQUIRE(dupIdx == t0 + 1);

    const auto* p = song.findPattern(pat);
    REQUIRE(p != nullptr);
    REQUIRE(p->tracks[static_cast<std::size_t>(dupIdx)].name == "First");
    REQUIRE(p->tracks[static_cast<std::size_t>(dupIdx)].folderId == folderId);
    // Original t1 (Host) moved to t1 + 1, and original t2 (Client) moved to t2 + 1
    REQUIRE(p->tracks[static_cast<std::size_t>(t2 + 1)].name == "Client");
    REQUIRE(p->tracks[static_cast<std::size_t>(t2 + 1)].instrumentTargetTrack == t1 + 1);
}

TEST_CASE("Multi-track move and delete preserve relative order, folders, and shared instrument indices", "[song][tracks]")
{
    Song song;
    const PatternId pat = song.addPattern("Multi", 4);
    // Start with 1 default track (index 0) and add 4 named MIDI tracks -> indices 1..4
    REQUIRE(song.renamePatternTrack(pat, 0, "T0"));
    const int t1 = song.addMidiTrackToPattern(pat, "T1");
    const int t2 = song.addMidiTrackToPattern(pat, "T2");
    const int t3 = song.addMidiTrackToPattern(pat, "T3");
    const int t4 = song.addMidiTrackToPattern(pat, "T4");
    REQUIRE(t1 == 1);
    REQUIRE(t4 == 4);

    // T4 shares instrument hosted on T2
    PluginSlot inst;
    inst.name = "Organ";
    inst.format = "VST3";
    inst.identifierString = "organ-id";
    REQUIRE(song.setTrackInstrument(pat, t2, inst));
    REQUIRE(song.setTrackInstrumentTarget(pat, t4, t2));

    const int folderId = song.createTrackFolder(pat, "Keys", {});
    REQUIRE(folderId > 0);

    // 1. Move non-contiguous tracks {1, 3} into folder at index 0 -> order becomes [T1, T3, T0, T2, T4]
    const auto movedIndices = song.movePatternTracks(pat, {t3, t1}, folderId, 0);
    REQUIRE(movedIndices == std::vector<int>{0, 1});
    {
        const auto* p = song.findPattern(pat);
        REQUIRE(p != nullptr);
        REQUIRE(p->tracks[0].name == "T1");
        REQUIRE(p->tracks[1].name == "T3");
        REQUIRE(p->tracks[2].name == "T0");
        REQUIRE(p->tracks[3].name == "T2");
        REQUIRE(p->tracks[4].name == "T4");
        REQUIRE(p->tracks[0].folderId == folderId);
        REQUIRE(p->tracks[1].folderId == folderId);
        // T2 moved from index 2 -> 3, so T4's instrumentTargetTrack must remap to 3
        REQUIRE(p->tracks[4].instrumentTargetTrack == 3);
    }

    // 2. Move {0, 1} down by 1 step (insertAt = back + 2 = 3) -> [T0, T1, T3, T2, T4]
    const auto movedDown = song.movePatternTracks(pat, {0, 1}, -1, 3);
    REQUIRE(movedDown == std::vector<int>{1, 2});
    {
        const auto* p = song.findPattern(pat);
        REQUIRE(p->tracks[0].name == "T0");
        REQUIRE(p->tracks[1].name == "T1");
        REQUIRE(p->tracks[2].name == "T3");
        REQUIRE(p->tracks[1].folderId == folderId); // preserved because targetFolderId == -1
        REQUIRE(p->tracks[2].folderId == folderId);
    }

    // 3. Delete multiple tracks {0, 2} (T0 and T3) -> remaining: [T1, T2, T4], and T4's target remaps 3 -> 1
    REQUIRE(song.removeTracksFromPattern(pat, {0, 2}));
    {
        const auto* p = song.findPattern(pat);
        REQUIRE(p->tracks.size() == 3);
        REQUIRE(p->tracks[0].name == "T1");
        REQUIRE(p->tracks[1].name == "T2");
        REQUIRE(p->tracks[2].name == "T4");
        REQUIRE(p->tracks[2].instrumentTargetTrack == 1);
    }

    // 4. Deleting all remaining tracks still keeps at least 1 cleared track
    REQUIRE(song.removeTracksFromPattern(pat, {0, 1, 2}));
    {
        const auto* p = song.findPattern(pat);
        REQUIRE(p->tracks.size() == 1);
    }
}

TEST_CASE("MidiRemoteMapper handles MMC SysEx, MIDI Learn, button releases, continuous CC, and 1-to-1 reassignment", "[midi][remote]")
{
    MidiRemoteMapper mapper;

    // 1. Out-of-the-box Universal MMC SysEx (both raw F0..F7 and JUCE stripped payload)
    const std::uint8_t mmcRecordRaw[] = {0xF0, 0x7F, 0x7F, 0x06, 0x06, 0xF7};
    const std::uint8_t mmcPlayStripped[] = {0x7F, 0x00, 0x06, 0x02};
    const std::uint8_t mmcStopRaw[] = {0xF0, 0x7F, 0x01, 0x06, 0x01, 0xF7};

    REQUIRE(mapper.processSysEx(mmcRecordRaw, 6));
    REQUIRE(mapper.processSysEx(mmcPlayStripped, 4));
    REQUIRE(mapper.processSysEx(mmcStopRaw, 6));

    MidiRemoteEvent ev{};
    REQUIRE(mapper.popPendingEvent(ev));
    REQUIRE(ev.action == MidiRemoteAction::RecordToggle);
    REQUIRE(mapper.popPendingEvent(ev));
    REQUIRE(ev.action == MidiRemoteAction::Play);
    REQUIRE(mapper.popPendingEvent(ev));
    REQUIRE(ev.action == MidiRemoteAction::Stop);
    REQUIRE_FALSE(mapper.popPendingEvent(ev));

    // Disabling MMC ignores MMC SysEx
    mapper.setMmcEnabled(false);
    REQUIRE_FALSE(mapper.processSysEx(mmcRecordRaw, 6));
    mapper.setMmcEnabled(true);

    // 2. MIDI Learn on momentary CC button (e.g. CC 119 on Channel 1 for Record)
    mapper.armLearn(MidiRemoteAction::RecordToggle);
    REQUIRE(mapper.learningAction() == MidiRemoteAction::RecordToggle);

    // CC 119 = 127 on Ch 1 (status 0xB0) learns the binding without firing the action yet
    REQUIRE(mapper.processChannelMessage(0xB0, 119, 127));
    REQUIRE_FALSE(mapper.learningAction().has_value());
    REQUIRE_FALSE(mapper.popPendingEvent(ev));

    const auto recBinding = mapper.bindingFor(MidiRemoteAction::RecordToggle);
    REQUIRE(recBinding.has_value());
    REQUIRE(recBinding->statusType == 0xB0);
    REQUIRE(recBinding->channel == 1);
    REQUIRE(recBinding->number == 119);
    REQUIRE(MidiRemoteMapper::formatBindingLabel(*recBinding) == "CC 119 (Ch 1)");

    // Button release (CC 119 = 0) is consumed (doesn't leak to synths) and does NOT double-trigger
    REQUIRE(mapper.processChannelMessage(0xB0, 119, 0));
    REQUIRE_FALSE(mapper.popPendingEvent(ev));

    // Next button press (CC 119 = 127) fires RecordToggle once!
    REQUIRE(mapper.processChannelMessage(0xB0, 119, 127));
    REQUIRE(mapper.popPendingEvent(ev));
    REQUIRE(ev.action == MidiRemoteAction::RecordToggle);

    // Unmapped notes/CCs pass straight through (returns false)
    REQUIRE_FALSE(mapper.processChannelMessage(0x90, 60, 100));

    // 3. MIDI Learn on Note pad (Note 36 on Ch 10 for PlayToggle) swallows both Note-On and Note-Off
    mapper.armLearn(MidiRemoteAction::PlayToggle);
    REQUIRE(mapper.processChannelMessage(0x99, 36, 110)); // Ch 10 Note-On 36
    REQUIRE(mapper.processChannelMessage(0x89, 36, 0));   // Ch 10 Note-Off 36 consumed without firing
    REQUIRE_FALSE(mapper.popPendingEvent(ev));

    REQUIRE(mapper.processChannelMessage(0x99, 36, 100)); // Press triggers PlayToggle
    REQUIRE(mapper.popPendingEvent(ev));
    REQUIRE(ev.action == MidiRemoteAction::PlayToggle);
    REQUIRE(mapper.processChannelMessage(0x99, 36, 0));   // Vel-0 Note-Off consumed without firing
    REQUIRE_FALSE(mapper.popPendingEvent(ev));

    // 4. Continuous fader (CC 7 on Ch 1 -> MasterVolume) emits normalized [0..1] on every CC value including 0
    mapper.setBinding({MidiRemoteAction::MasterVolume, 0xB0, 1, 7});
    REQUIRE(mapper.processChannelMessage(0xB0, 7, 0));
    REQUIRE(mapper.popPendingEvent(ev));
    REQUIRE(ev.action == MidiRemoteAction::MasterVolume);
    REQUIRE(ev.value == Catch::Approx(0.0f));

    REQUIRE(mapper.processChannelMessage(0xB0, 7, 127));
    REQUIRE(mapper.popPendingEvent(ev));
    REQUIRE(ev.value == Catch::Approx(1.0f));

    // 5. Reassigning CC 119 (Ch 1) to Stop automatically unassigns RecordToggle (1-to-1 invariant)
    mapper.setBinding({MidiRemoteAction::Stop, 0xB0, 1, 119});
    REQUIRE_FALSE(mapper.bindingFor(MidiRemoteAction::RecordToggle).has_value());
    REQUIRE(mapper.bindingFor(MidiRemoteAction::Stop).has_value());

    // 6. Action ID serialization round-trip
    for (int i = 0; i < MidiRemoteMapper::kNumActions; ++i)
    {
        const auto act = static_cast<MidiRemoteAction>(i);
        const auto parsed = MidiRemoteMapper::actionFromId(MidiRemoteMapper::actionId(act));
        REQUIRE(parsed == act);
    }
}

TEST_CASE("Multi-channel shared MIDI instrument never leaves stuck notes on channel switch or live edit")
{
    Song song;
    song.setBpm(120.0);
    const PatternId pat = song.addPattern("KontaktMulti", 2);
    const int ch1Track = song.addMidiTrackToPattern(pat, "Kontakt Ch1");
    REQUIRE(ch1Track >= 0);

    PluginSlot kontakt;
    kontakt.name = "Kontakt 8";
    kontakt.identifierString = "VST3-Kontakt8";
    REQUIRE(song.setTrackInstrument(pat, ch1Track, kontakt));
    REQUIRE(song.setTrackMidiOutputChannel(pat, ch1Track, 1));

    const int ch2Track = song.duplicateTrackInPattern(pat, ch1Track, true);
    const int ch3Track = song.duplicateTrackInPattern(pat, ch2Track, true);
    REQUIRE(ch2Track >= 0);
    REQUIRE(ch3Track >= 0);
    REQUIRE(song.setTrackMidiOutputChannel(pat, ch2Track, 2));
    REQUIRE(song.setTrackMidiOutputChannel(pat, ch3Track, 3));

    // Place a long sequenced note on Ch 2 and Ch 3
    const auto clip2 = song.placeMidiClip(pat, ch2Track, 0.0, 16.0);
    const auto clip3 = song.placeMidiClip(pat, ch3Track, 0.0, 16.0);
    REQUIRE(clip2.has_value());
    REQUIRE(clip3.has_value());
    song.setClipMidiNotes(pat, *clip2, {{64, 100, 1, 0.0, 16.0}});
    song.setClipMidiNotes(pat, *clip3, {{67, 100, 1, 0.0, 16.0}});

    SampleBank emptyBank;
    SnapshotExchange exchange;
    Sequencer seq(exchange, 48000.0);
    MidiInputQueue liveQueue;
    seq.setMidiInputQueue(&liveQueue);

    struct CaptureProc : AudioPluginProcessor
    {
        int hostTrack = 0;
        std::vector<MidiBlockEvent> hostEvents;
        void processClip(std::uint32_t, float*, float*, int) noexcept override {}
        void processTrack(int, float*, float*, int) noexcept override {}
        void processMidiTrack(int trackIndex, const MidiBlockEvent* events, int numEvents,
                              float*, float*, int) noexcept override
        {
            if (trackIndex == hostTrack && events != nullptr)
                for (int i = 0; i < numEvents; ++i)
                    hostEvents.push_back(events[i]);
        }
        void processBus(int, float*, float*, int) noexcept override {}
        void processMaster(float*, float*, int) noexcept override {}
    } proc;
    proc.hostTrack = ch1Track;
    seq.setPluginProcessor(&proc);

    // Publish initial snapshot
    exchange.publish(SnapshotBuilder::buildPattern(song, pat, emptyBank, 48000.0));
    std::vector<float> bufL(512, 0.0f), bufR(512, 0.0f);

    // 1. Live note held on Ch 1, then user switches selected track to Ch 2 BEFORE releasing key:
    //    NoteOff MUST still be sent to Ch 1 (status 0x80) so Ch 1 never sticks!
    seq.setSelectedTrack(ch1Track);
    liveQueue.push({0x90, 60, 100, -1});
    seq.process(bufL.data(), bufR.data(), 512);

    seq.setSelectedTrack(ch2Track);
    liveQueue.push({0x80, 60, 0, -1});
    seq.process(bufL.data(), bufR.data(), 512);

    bool sawCh1NoteOn = false;
    bool sawCh1NoteOff = false;
    for (const auto& e : proc.hostEvents)
    {
        if (e.status == 0x90 && e.data1 == 60 && e.data2 > 0) sawCh1NoteOn = true;
        if (e.status == 0x80 && e.data1 == 60) sawCh1NoteOff = true;
    }
    REQUIRE(sawCh1NoteOn);
    REQUIRE(sawCh1NoteOff);

    // 2. Start playback so Ch 2 (note 64) and Ch 3 (note 67) start sounding, then delete Ch 2's clip mid-playback:
    //    Snapshot swap MUST immediately emit NoteOff on Ch 2 (status 0x81, note 64) while leaving Ch 3 ringing!
    proc.hostEvents.clear();
    seq.requestPlaying(true);
    seq.process(bufL.data(), bufR.data(), 512);

    bool sawCh2On = false, sawCh3On = false;
    for (const auto& e : proc.hostEvents)
    {
        if (e.status == 0x91 && e.data1 == 64 && e.data2 > 0) sawCh2On = true;
        if (e.status == 0x92 && e.data1 == 67 && e.data2 > 0) sawCh3On = true;
    }
    REQUIRE(sawCh2On);
    REQUIRE(sawCh3On);

    proc.hostEvents.clear();
    song.removeClip(pat, *clip2);
    exchange.publish(SnapshotBuilder::buildPattern(song, pat, emptyBank, 48000.0));
    seq.process(bufL.data(), bufR.data(), 512);

    bool sawCh2OrphanOff = false;
    bool sawCh3PrematureOff = false;
    for (const auto& e : proc.hostEvents)
    {
        if (e.status == 0x81 && e.data1 == 64) sawCh2OrphanOff = true;
        if (e.status == 0x82 && e.data1 == 67) sawCh3PrematureOff = true;
    }
    REQUIRE(sawCh2OrphanOff);
    REQUIRE_FALSE(sawCh3PrematureOff);
}

TEST_CASE("MidiFileIO exports and imports Standard MIDI Files (.mid) with tempo, time signature, notes, and CC", "[midi][io]")
{
    Song song;
    song.setBpm(124.0);
    song.setTimeSignature(3, 4);
    const auto pat = song.addPattern("MidiRoundTrip", 2);

    const int leadTrk = song.addMidiTrackToPattern(pat, "Lead Synth");
    song.setTrackMidiOutputChannel(pat, leadTrk, 2);
    auto leadClipId = song.placeMidiClip(pat, leadTrk, 0, 24.0);
    REQUIRE(leadClipId.has_value());
    if (Clip* c = song.findClip(pat, *leadClipId))
    {
        c->midiNotes.push_back(MidiNote{60, 110, 2, 0.0, 4.0});
        c->midiNotes.push_back(MidiNote{64, 95, 2, 8.0, 6.0});
        c->midiCC.push_back(MidiCCEvent{64, 127, 2, 0.0});
        c->midiCC.push_back(MidiCCEvent{64, 0, 2, 12.0});
    }

    const int drumTrk = song.addMidiTrackToPattern(pat, "Drums");
    song.setTrackMidiOutputChannel(pat, drumTrk, 10);
    auto drumClipId = song.placeMidiClip(pat, drumTrk, 0, 24.0);
    REQUIRE(drumClipId.has_value());
    if (Clip* c = song.findClip(pat, *drumClipId))
    {
        c->midiNotes.push_back(MidiNote{36, 120, 10, 0.0, 2.0});
        c->midiNotes.push_back(MidiNote{38, 105, 10, 8.0, 2.0});
    }

    const auto tmpDir = std::filesystem::temp_directory_path() / "trami_test_midi_io";
    std::filesystem::remove_all(tmpDir);
    std::filesystem::create_directories(tmpDir);
    const auto midPath = tmpDir / "roundtrip.mid";

    REQUIRE(MidiFileIO::isMidiFile(midPath));
    REQUIRE(MidiFileIO::exportMidiFile(song, pat, midPath));
    REQUIRE(std::filesystem::exists(midPath));

    auto imp = MidiFileIO::importMidiFile(midPath);
    REQUIRE(imp.has_value());
    REQUIRE(imp->bpm.has_value());
    REQUIRE(*imp->bpm == Catch::Approx(124.0).margin(0.1));
    REQUIRE(imp->timeSignature.has_value());
    REQUIRE(imp->timeSignature->first == 3);
    REQUIRE(imp->timeSignature->second == 4);
    REQUIRE(imp->tracks.size() == 2);

    const auto& t0 = imp->tracks[0];
    REQUIRE(t0.name == "Lead Synth");
    REQUIRE(t0.channel == 2);
    REQUIRE_FALSE(t0.isDrumTrack);
    REQUIRE(t0.notes.size() == 2);
    REQUIRE(t0.notes[0].note == 60);
    REQUIRE(t0.notes[0].velocity == 110);
    REQUIRE(t0.notes[0].startStep == Catch::Approx(0.0).margin(0.05));
    REQUIRE(t0.notes[0].lengthSteps == Catch::Approx(4.0).margin(0.05));
    REQUIRE(t0.notes[1].note == 64);
    REQUIRE(t0.notes[1].startStep == Catch::Approx(8.0).margin(0.05));
    REQUIRE(t0.ccEvents.size() == 2);
    REQUIRE(t0.ccEvents[0].controller == 64);
    REQUIRE(t0.ccEvents[0].value == 127);

    const auto& t1 = imp->tracks[1];
    REQUIRE(t1.name == "Drums");
    REQUIRE(t1.channel == 10);
    REQUIRE(t1.isDrumTrack);
    REQUIRE(t1.notes.size() == 2);

    std::filesystem::remove_all(tmpDir);
}

TEST_CASE("MidiDeviceProfile prefers stable endpoint IDs over display names with legacy fallback", "[midi]")
{
    MidiDeviceProfile modern;
    modern.deviceId = "coremidi:12345678";
    modern.deviceName = "KeyLab Essential 49";
    REQUIRE(modern.storageKey() == "coremidi:12345678");

    // Matches even after the user renames the endpoint in Audio MIDI Setup / Windows MIDI Settings
    REQUIRE(modern.matchesEndpoint("coremidi:12345678", "Studio Master Keyboard"));
    // Does not collide with a second identical hardware unit sharing the same display name
    REQUIRE_FALSE(modern.matchesEndpoint("coremidi:99999999", "KeyLab Essential 49"));

    // Legacy saved profile (name-only, empty deviceId) still matches by name until migrated
    MidiDeviceProfile legacy;
    legacy.deviceName = "KeyLab Essential 49";
    REQUIRE(legacy.storageKey() == "KeyLab Essential 49");
    REQUIRE(legacy.matchesEndpoint("coremidi:12345678", "KeyLab Essential 49"));
    REQUIRE_FALSE(legacy.matchesEndpoint("coremidi:12345678", "Other Controller"));
}
