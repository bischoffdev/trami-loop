#include "engine/MidiInputQueue.h"
#include "engine/Sequencer.h"
#include "engine/SnapshotBuilder.h"
#include "engine/SnapshotExchange.h"
#include "engine/StretchCache.h"
#include "io/ProjectSerializer.h"
#include "io/SampleImporter.h"
#include "model/Song.h"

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
