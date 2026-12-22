#include "engine/Synth.h"
#include "io/ProjectSerializer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace trami;

TEST_CASE("ProjectSerializer saves and loads a self-contained project")
{
    constexpr double rate = 44100.0;
    const auto tempDir = std::filesystem::temp_directory_path() / "trami_test_project";
    std::filesystem::remove_all(tempDir);

    Song originalSong;
    originalSong.setBpm(135.0);
    originalSong.setSwing(0.4);
    originalSong.setMasterVolume(1.5f);
    originalSong.setPatternZoom(1.75f, 1.25f);
    originalSong.setArrangerZoom(2.0f, 1.5f);

    Sample s1;
    s1.name = "Kick";
    s1.fileName = "Kick.wav";
    s1.kind = SampleKind::OneShot;
    s1.durationSeconds = 0.4;
    const auto kickId = originalSong.addSample(s1);

    Sample s2;
    s2.name = "Bass";
    s2.fileName = "Bass.wav";
    s2.kind = SampleKind::Loop;
    s2.loopBars = 2;
    s2.durationSeconds = 3.5;
    const auto bassId = originalSong.addSample(s2);

    StretchCache originalCache;
    originalCache.setRawAudio(kickId, std::make_shared<const AudioData>(synth::kick(rate)));
    originalCache.setRawAudio(bassId, std::make_shared<const AudioData>(synth::bassLoop(rate)));

    const auto pat1 = originalSong.addPattern("Verse", 2);
    originalSong.placeClip(pat1, 0, kickId, 0, 4, 1);
    originalSong.placeClip(pat1, 0, kickId, 8);
    const auto clipBassId = *originalSong.placeClip(pat1, 1, bassId, 4);
    originalSong.setClipVolumeEnvelope(pat1, clipBassId, {
        {0.0, 0.25f, EnvelopeCurve::Fast},
        {1.0, 1.5f, EnvelopeCurve::Linear}
    });
    originalSong.setClipReversed(pat1, clipBassId, true);
    originalSong.setClipTranspose(pat1, clipBassId, -5);
    originalSong.setPdcEnabled(true);
    originalSong.setProjectLatencySamples(128);
    originalSong.setPatternTrackLatency(pat1, 1, 256);
    PluginSlot fxSlot;
    fxSlot.name = "TestCompressor";
    fxSlot.format = "VST3";
    fxSlot.identifierString = "test-comp-id";
    fxSlot.latencySamples = 512;
    originalSong.setTrackFxChain(pat1, 1, {fxSlot});

    originalSong.placeBlock(0, pat1, 0);
    originalSong.placeBlock(0, pat1, 2);
    originalSong.arrangerTrack(1)->muted = true;

    // 1. Save (writes <FolderName>/<FolderName>.trami)
    const auto expectedProjFile = ProjectSerializer::projectFilePath(tempDir);
    REQUIRE(ProjectSerializer::saveProject(originalSong, originalCache, tempDir));
    REQUIRE(std::filesystem::exists(expectedProjFile));
    REQUIRE(std::filesystem::exists(tempDir / "samples" / "Kick.wav"));
    REQUIRE(std::filesystem::exists(tempDir / "samples" / "Bass.wav"));

    // 2. Load
    StretchCache loadedCache;
    SampleImporter importer;
    auto loadedSongOpt = ProjectSerializer::loadProject(tempDir, loadedCache, importer, rate);
    REQUIRE(loadedSongOpt.has_value());

    const auto& loadedSong = *loadedSongOpt;
    REQUIRE(loadedSong.bpm() == Catch::Approx(135.0));
    REQUIRE(loadedSong.swing() == Catch::Approx(0.4));
    REQUIRE(loadedSong.masterVolume() == Catch::Approx(1.5f));
    REQUIRE(loadedSong.patternZoomX() == Catch::Approx(1.75f));
    REQUIRE(loadedSong.patternZoomY() == Catch::Approx(1.25f));
    REQUIRE(loadedSong.arrangerZoomX() == Catch::Approx(2.0f));
    REQUIRE(loadedSong.arrangerZoomY() == Catch::Approx(1.5f));

    REQUIRE(loadedSong.samples().size() == 2);
    REQUIRE(loadedSong.patterns().size() == 1);
    REQUIRE(loadedSong.patterns().front().name == "Verse");
    REQUIRE(loadedSong.patterns().front().lengthBars == 2);
    REQUIRE(loadedSong.patterns().front().tracks[0].clips.size() == 2);
    REQUIRE(loadedSong.patterns().front().tracks[0].clips[0].lengthSteps == 4);
    REQUIRE(loadedSong.patterns().front().tracks[0].clips[0].offsetSteps == 1);
    REQUIRE(loadedSong.patterns().front().tracks[1].clips.size() == 1);
    REQUIRE(loadedSong.patterns().front().tracks[1].clips[0].reversed == true);
    REQUIRE(loadedSong.patterns().front().tracks[1].clips[0].transposeSemitones == -5);
    // Verify the reversed volume envelope and PDC latencies survived save & load without being re-flipped
    REQUIRE(loadedSong.patterns().front().tracks[1].clips[0].volumeEnvelope.size() == 2);
    REQUIRE(loadedSong.patterns().front().tracks[1].clips[0].volumeEnvelope[0].value == Catch::Approx(1.5f));
    REQUIRE(loadedSong.patterns().front().tracks[1].clips[0].volumeEnvelope[1].value == Catch::Approx(0.25f));
    REQUIRE(loadedSong.pdcEnabled() == true);
    REQUIRE(loadedSong.projectLatencySamples() == 128);
    REQUIRE(loadedSong.patternTrackLatency(loadedSong.patterns().front().id, 1) == 256);
    REQUIRE(loadedSong.patterns().front().tracks[1].fxChain.size() == 1);
    REQUIRE(loadedSong.patterns().front().tracks[1].fxChain[0].latencySamples == 512);
    REQUIRE(loadedSong.channelLatencySamples(loadedSong.patterns().front().id, 1) == 256 + 512);

    REQUIRE(loadedSong.arrangement()[0].blocks.size() == 2);
    REQUIRE(loadedSong.arrangement()[1].muted == true);

    // Also verify loading by passing the named .trami file directly
    StretchCache fileCache;
    auto loadedByFile = ProjectSerializer::loadProject(expectedProjFile, fileCache, importer, rate);
    REQUIRE(loadedByFile.has_value());
    REQUIRE(loadedByFile->patterns().front().tracks[1].clips[0].transposeSemitones == -5);

    // Verify audio was decoded into loaded cache
    const auto loadedKickId = loadedSong.samples()[0].id;
    const auto loadedAudio = loadedCache.getRawAudio(loadedKickId);
    REQUIRE(loadedAudio != nullptr);
    REQUIRE(loadedAudio->numFrames() > 0);

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("ProjectSerializer preserves exact 48 kHz audio duration and pitch and auto-repairs legacy 44.1 kHz headers")
{
    constexpr double kEngineRate = 48000.0;
    const auto tempDir = std::filesystem::temp_directory_path() / "trami_test_48k_project";
    std::filesystem::remove_all(tempDir);

    Song song;
    song.setBpm(120.0);

    // 2.0-second loop at 48 kHz = exactly 96,000 frames
    AudioData loopAudio = synth::bassLoop(kEngineRate);
    REQUIRE(loopAudio.numFrames() == 96000);

    Sample s;
    s.name = "Loop48k";
    s.fileName = "Loop48k.wav";
    s.kind = SampleKind::Loop;
    s.loopBars = 1;
    s.loopBeats = 4.0;
    s.acidBpm = 120.0;
    s.durationSeconds = static_cast<double>(loopAudio.numFrames()) / kEngineRate; // 2.0s
    const auto sid = song.addSample(s);

    StretchCache cache;
    cache.setRawAudio(sid, std::make_shared<const AudioData>(loopAudio));

    const auto patId = song.addPattern("Main", 4);
    song.placeClip(patId, 0, sid, 0.0, 32.0, 0.0);

    // 1. Save at 48 kHz and reload at 48 kHz: frame count must remain 96,000 (not resampled to 104,490!)
    REQUIRE(ProjectSerializer::saveProject(song, cache, tempDir));

    StretchCache loadedCache;
    SampleImporter importer;
    auto loadedOpt = ProjectSerializer::loadProject(tempDir, loadedCache, importer, kEngineRate);
    REQUIRE(loadedOpt.has_value());
    auto loadedRaw = loadedCache.getRawAudio(loadedOpt->samples().front().id);
    REQUIRE(loadedRaw != nullptr);
    REQUIRE(loadedRaw->numFrames() == 96000);

    // 2. Simulate a legacy .trami save where 96,000 48kHz frames were written with a 44,100 Hz WAV header
    // and no "sampleRate" field in project.trami
    {
        const auto wavPath = tempDir / "samples" / "Loop48k.wav";
        juce::File jWav(juce::String::fromUTF8(wavPath.string().c_str()));
        jWav.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(jWav);
        auto writer = wav.createWriterFor(
            stream, juce::AudioFormatWriterOptions{}
                        .withSampleRate(44100.0)
                        .withNumChannels(loopAudio.numChannels())
                        .withBitsPerSample(16));
        REQUIRE(writer != nullptr);
        juce::AudioBuffer<float> buf(loopAudio.numChannels(), loopAudio.numFrames());
        for (int ch = 0; ch < loopAudio.numChannels(); ++ch)
            buf.copyFrom(ch, 0, loopAudio.channels[static_cast<std::size_t>(ch)].data(), loopAudio.numFrames());
        writer->writeFromAudioSampleBuffer(buf, 0, loopAudio.numFrames());
        writer.reset();

        const auto projFile = ProjectSerializer::projectFilePath(tempDir);
        juce::File jProj(juce::String::fromUTF8(projFile.string().c_str()));
        juce::String jsonText = jProj.loadFileAsString();
        jsonText = jsonText.replace("\"sampleRate\": 48000.0,", "");
        jsonText = jsonText.replace("\"sampleRate\": 48000,", "");
        jProj.replaceWithText(jsonText);
    }

    StretchCache repairedCache;
    auto repairedOpt = ProjectSerializer::loadProject(tempDir, repairedCache, importer, kEngineRate);
    REQUIRE(repairedOpt.has_value());
    auto repairedRaw = repairedCache.getRawAudio(repairedOpt->samples().front().id);
    REQUIRE(repairedRaw != nullptr);
    REQUIRE(repairedRaw->numFrames() == 96000);

    std::filesystem::remove_all(tempDir);
}

TEST_CASE("ProjectSerializer round-trips full .trami project state: colors, names, automation, plugin chains, master curve, and loop range",
          "[io][serializer]")
{
    const auto tempDir = std::filesystem::temp_directory_path() / "trami_full_state_roundtrip_test";
    std::error_code ec;
    std::filesystem::remove_all(tempDir, ec);

    Song song;
    song.setBpm(132.0);
    song.setSwing(0.22);
    song.setMasterVolume(0.88f);
    song.setProjectRootNote(62); // D
    song.setTimeSignature(3, 4);
    song.setAutoCrossfadeEnabled(false);
    song.setEnvelopeLockEnabled(false);
    song.setRippleEditEnabled(true);
    song.setPdcEnabled(false);
    song.setLoopEnabled(false);
    song.setLoopRange(24, 96);

    AudioData raw;
    raw.channels.resize(2, std::vector<float>(4410, 0.25f));
    Sample smp;
    smp.name = "Lead Loop";
    smp.fileName = "LeadLoop.wav";
    smp.kind = SampleKind::Loop;
    smp.loopBars = 1;
    smp.durationSeconds = 0.1;
    const auto sid = song.addSample(smp);

    StretchCache cache;
    cache.setRawAudio(sid, std::make_shared<const AudioData>(raw));

    const auto pid = song.addPattern("Full Song", 4);
    song.renamePatternTrack(pid, 0, "Audio Lead");
    song.setPatternTrackColor(pid, 0, 0xff22c55e);
    song.setPatternTrackSample(pid, 0, sid);
    if (auto* pat = song.findPattern(pid))
    {
        pat->tracks[0].mix.volume = 0.77f;
        pat->tracks[0].mix.pan = -0.35f;
        pat->tracks[0].armed = true;
        pat->tracks[0].inputChannel = 2;
        pat->tracks[0].inputStereo = false;
    }

    // Track automation (volume + pan + fxSend)
    song.setTrackAutomation(pid, 0, TrackEnvelopeType::Volume,
                            {{0.0, 0.5f, EnvelopeCurve::Linear}, {24.0, 1.2f, EnvelopeCurve::Fast}});
    song.setTrackAutomation(pid, 0, TrackEnvelopeType::Pan,
                            {{0.0, -0.5f, EnvelopeCurve::Linear}, {24.0, 0.5f, EnvelopeCurve::Slow}});

    // Track FX chain
    PluginSlot trkFx;
    trkFx.name = "WarmEQ";
    trkFx.format = "VST3";
    trkFx.identifierString = "VST3-WarmEQ";
    trkFx.bypassed = true;
    trkFx.latencySamples = 64;
    trkFx.stateBase64 = "VHJhY2tGWA==";
    song.setTrackFxChain(pid, 0, {trkFx});

    // Audio clip with position, offset, gain/fades, clip envelopes, and clip FX
    auto audioClipId = song.placeClip(pid, 0, sid, 12.5, 30.0, 2.0);
    REQUIRE(audioClipId.has_value());
    song.setClipEnvelope(pid, *audioClipId, 1.15f, 4.0f, 6.0f);
    song.setClipTranspose(pid, *audioClipId, 3);
    song.setClipVolumeEnvelope(pid, *audioClipId, {{0.0, 0.8f, EnvelopeCurve::Linear}, {1.0, 1.1f, EnvelopeCurve::Linear}});
    PluginSlot clipFx = trkFx;
    clipFx.name = "ClipComp";
    clipFx.stateBase64 = "Q2xpcEZY";
    song.setClipFxChain(pid, *audioClipId, {clipFx});

    // MIDI track with color, drumMode, instrument, MIDI clip, and MIDI clip envelope/FX
    const int midiTrk = song.addMidiTrackToPattern(pid, "808 Kit");
    song.setPatternTrackColor(pid, midiTrk, 0xfff59e0b);
    song.setPatternTrackDrumMode(pid, midiTrk, true);
    auto midiClipId = song.placeMidiClip(pid, midiTrk, 8.0, 16.0);
    REQUIRE(midiClipId.has_value());
    song.setClipMidiNotes(pid, *midiClipId, {{36, 120, 1, 0.0, 1.0}});
    song.setClipEnvelope(pid, *midiClipId, 0.9f, 1.0f, 2.0f);
    song.setClipVolumeEnvelope(pid, *midiClipId, {{0.0, 0.7f, EnvelopeCurve::Linear}, {1.0, 1.0f, EnvelopeCurve::Linear}});

    // Main channel volume curve & Master FX chain & Markers
    song.setMasterAutomation(pid, {{0.0, 0.7f, EnvelopeCurve::Linear}, {48.0, 1.05f, EnvelopeCurve::Fast}});
    PluginSlot masterFx = trkFx;
    masterFx.name = "MasterLimiter";
    masterFx.bypassed = false;
    masterFx.latencySamples = 256;
    masterFx.stateBase64 = "TWFzdGVyRlg=";
    song.setMasterFxChain(pid, {masterFx});
    song.addMarker(pid, 24.0, "Chorus");

    REQUIRE(ProjectSerializer::saveProject(song, cache, tempDir));

    StretchCache loadedCache;
    SampleImporter importer;
    auto loadedOpt = ProjectSerializer::loadProject(tempDir, loadedCache, importer, 44100.0);
    std::filesystem::remove_all(tempDir, ec);

    REQUIRE(loadedOpt.has_value());
    const Song& l = *loadedOpt;
    REQUIRE(l.bpm() == Catch::Approx(132.0));
    REQUIRE(l.swing() == Catch::Approx(0.22));
    REQUIRE(l.masterVolume() == Catch::Approx(0.88f));
    REQUIRE(l.projectRootNote() == 62);
    REQUIRE(l.timeSigNumerator() == 3);
    REQUIRE(l.timeSigDenominator() == 4);
    REQUIRE(l.autoCrossfadeEnabled() == false);
    REQUIRE(l.envelopeLockEnabled() == false);
    REQUIRE(l.rippleEditEnabled() == true);
    REQUIRE(l.pdcEnabled() == false);
    REQUIRE(l.loopEnabled() == false);
    REQUIRE(l.loopStartStep() == 24);
    REQUIRE(l.loopEndStep() == 96);

    REQUIRE(l.patterns().size() == 1);
    const auto& lp = l.patterns().front();
    REQUIRE(lp.name == "Full Song");
    REQUIRE(lp.masterVolumeAutomation.size() == 2);
    REQUIRE(lp.masterVolumeAutomation[1].value == Catch::Approx(1.05f));
    REQUIRE(lp.masterFxChain.size() == 1);
    REQUIRE(lp.masterFxChain[0].name == "MasterLimiter");
    REQUIRE(lp.masterFxChain[0].stateBase64 == "TWFzdGVyRlg=");
    REQUIRE(lp.markers.size() == 1);
    REQUIRE(lp.markers[0].name == "Chorus");

    REQUIRE(lp.tracks.size() == 2);
    const auto& t0 = lp.tracks[0];
    REQUIRE(t0.name == "Audio Lead");
    REQUIRE(t0.colorArgb == 0xff22c55e);
    REQUIRE(t0.mix.volume == Catch::Approx(0.77f));
    REQUIRE(t0.mix.pan == Catch::Approx(-0.35f));
    REQUIRE(t0.armed == true);
    REQUIRE(t0.inputChannel == 2);
    REQUIRE(t0.inputStereo == false);
    REQUIRE(t0.volumeAutomation.size() == 2);
    REQUIRE(t0.panAutomation.size() == 2);
    REQUIRE(t0.fxChain.size() == 1);
    REQUIRE(t0.fxChain[0].name == "WarmEQ");
    REQUIRE(t0.fxChain[0].bypassed == true);
    REQUIRE(t0.clips.size() == 1);
    REQUIRE(t0.clips[0].startStep == Catch::Approx(12.5));
    REQUIRE(t0.clips[0].lengthSteps == Catch::Approx(30.0));
    REQUIRE(t0.clips[0].offsetSteps == Catch::Approx(2.0));
    REQUIRE(t0.clips[0].gain == Catch::Approx(1.15f));
    REQUIRE(t0.clips[0].transposeSemitones == 3);
    REQUIRE(t0.clips[0].volumeEnvelope.size() == 2);
    REQUIRE(t0.clips[0].fxChain.size() == 1);
    REQUIRE(t0.clips[0].fxChain[0].name == "ClipComp");

    const auto& t1 = lp.tracks[1];
    REQUIRE(t1.name == "808 Kit");
    REQUIRE(t1.colorArgb == 0xfff59e0b);
    REQUIRE(t1.drumMode == true);
    REQUIRE(t1.clips.size() == 1);
    REQUIRE(t1.clips[0].startStep == Catch::Approx(8.0));
    REQUIRE(t1.clips[0].gain == Catch::Approx(0.9f));
    REQUIRE(t1.clips[0].volumeEnvelope.size() == 2);
}

TEST_CASE("ProjectSerializer references external samples in place and relinks missing ones by folder search")
{
    constexpr double rate = 44100.0;
    const auto root = std::filesystem::temp_directory_path() / "trami_test_external_samples";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "library" / "deep");

    // Produce a real WAV file to act as the "library" sample.
    {
        Song seed;
        Sample s;
        s.name = "Kick";
        s.fileName = "Kick.wav";
        s.durationSeconds = 0.4;
        const auto id = seed.addSample(s);
        StretchCache seedCache;
        seedCache.setRawAudio(id, std::make_shared<const AudioData>(synth::kick(rate)));
        REQUIRE(ProjectSerializer::saveProject(seed, seedCache, root / "seed"));
        std::filesystem::copy_file(root / "seed" / "samples" / "Kick.wav", root / "library" / "deep" / "Kick.wav");
    }
    const auto libFile = root / "library" / "deep" / "Kick.wav";

    SampleImporter importer;
    auto imported = importer.importFile(libFile, rate, SampleKind::OneShot, 1);
    REQUIRE(imported.has_value());
    REQUIRE_FALSE(imported->sample.sourcePath.empty());

    Song song;
    StretchCache cache;
    const auto id = song.addSample(imported->sample);
    cache.setRawAudio(id, std::make_shared<const AudioData>(std::move(imported->audio)));
    const auto pat = song.addPattern("P", 1);
    song.placeClip(pat, 0, id, 0);

    const auto projDir = root / "proj";
    REQUIRE(ProjectSerializer::saveProject(song, cache, projDir));
    // No duplication: the library file is referenced, not copied.
    REQUIRE_FALSE(std::filesystem::exists(projDir / "samples" / "Kick.wav"));

    {
        StretchCache c2;
        auto loaded = ProjectSerializer::loadProject(projDir, c2, importer, rate);
        REQUIRE(loaded.has_value());
        REQUIRE(loaded->samples().size() == 1);
        REQUIRE_FALSE(loaded->samples()[0].missing);
        REQUIRE(c2.getRawAudio(loaded->samples()[0].id) != nullptr);
    }

    // Library file moves: sample becomes missing, then a folder search relinks it.
    const auto movedDir = root / "moved" / "somewhere";
    std::filesystem::create_directories(movedDir);
    std::filesystem::rename(libFile, movedDir / "kick.WAV");

    StretchCache c3;
    auto loaded = ProjectSerializer::loadProject(projDir, c3, importer, rate);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->samples()[0].missing);

    REQUIRE(ProjectSerializer::relinkMissingSamples(*loaded, c3, importer, rate, root / "nothing_here") == 0);
    REQUIRE(ProjectSerializer::relinkMissingSamples(*loaded, c3, importer, rate, root / "moved") == 1);
    REQUIRE_FALSE(loaded->samples()[0].missing);
    REQUIRE(c3.getRawAudio(loaded->samples()[0].id) != nullptr);

    // A sample whose library file no longer exists at save time gets embedded so nothing is lost.
    const auto projDir2 = root / "proj2";
    REQUIRE(ProjectSerializer::saveProject(song, cache, projDir2));
    REQUIRE(std::filesystem::exists(projDir2 / "samples" / "Kick.wav"));

    std::filesystem::remove_all(root);
}

TEST_CASE("ProjectSerializer round-trips Bus channels, routing, and Bus FX chains")
{
    constexpr double rate = 44100.0;
    const auto tempDir = std::filesystem::temp_directory_path() / "trami_test_buses";
    std::filesystem::remove_all(tempDir);

    Song song;
    const auto pat = song.addPattern("BusProj", 2);
    song.addTrackToPattern(pat);

    const int b0 = song.addBusToPattern(pat, "Drums Bus");
    const int b1 = song.addBusToPattern(pat, "Synth Bus");
    REQUIRE(b0 == 0);
    REQUIRE(b1 == 1);
    REQUIRE(song.setBusMix(pat, b0, 0.85f, -0.25f));
    REQUIRE(song.setBusMuted(pat, b1, true));
    REQUIRE(song.setTrackOutputBus(pat, 0, b0));
    REQUIRE(song.setTrackOutputBus(pat, 1, b1));

    PluginSlot busFx;
    busFx.name = "BusGlueComp";
    busFx.format = "VST3";
    busFx.identifierString = "bus-glue-id";
    busFx.latencySamples = 64;
    REQUIRE(song.setBusFxChain(pat, b0, {busFx}));

    StretchCache cache;
    REQUIRE(ProjectSerializer::saveProject(song, cache, tempDir));

    StretchCache loadedCache;
    SampleImporter importer;
    auto loaded = ProjectSerializer::loadProject(tempDir, loadedCache, importer, rate);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->patterns().size() == 1);
    const auto& lp = loaded->patterns().front();
    REQUIRE(lp.buses.size() == 2);
    REQUIRE(lp.buses[0].name == "Drums Bus");
    REQUIRE(lp.buses[0].mix.volume == Catch::Approx(0.85f));
    REQUIRE(lp.buses[0].mix.pan == Catch::Approx(-0.25f));
    REQUIRE(lp.buses[0].fxChain.size() == 1);
    REQUIRE(lp.buses[0].fxChain[0].name == "BusGlueComp");
    REQUIRE(lp.buses[1].name == "Synth Bus");
    REQUIRE(lp.buses[1].muted == true);
    REQUIRE(lp.tracks[0].outputBus == 0);
    REQUIRE(lp.tracks[1].outputBus == 1);

    std::filesystem::remove_all(tempDir);
}


TEST_CASE("ProjectSerializer writes named .trami files, loads legacy project.trami, and renames projects", "[serializer]")
{
    const auto baseTmp = std::filesystem::temp_directory_path() / "trami_test_rename_suite";
    std::filesystem::remove_all(baseTmp);
    std::filesystem::create_directories(baseTmp);

    const auto oldDir = baseTmp / "OriginalSong";
    Song song;
    song.setBpm(128.0);
    song.addPattern("OriginalSong", 2);

    StretchCache cache;
    REQUIRE(ProjectSerializer::saveProject(song, cache, oldDir));
    REQUIRE(std::filesystem::exists(oldDir / "OriginalSong.trami"));
    REQUIRE_FALSE(std::filesystem::exists(oldDir / "project.trami"));

    // Rename folder + .trami file together
    auto renamedOpt = ProjectSerializer::renameProject(oldDir, "RenamedSong");
    REQUIRE(renamedOpt.has_value());
    const auto newDir = *renamedOpt;
    REQUIRE(newDir == baseTmp / "RenamedSong");
    REQUIRE_FALSE(std::filesystem::exists(oldDir));
    REQUIRE(std::filesystem::exists(newDir / "RenamedSong.trami"));
    REQUIRE_FALSE(std::filesystem::exists(newDir / "OriginalSong.trami"));

    // Verify renamed project loads cleanly by directory and by file
    StretchCache loadCache;
    SampleImporter importer;
    auto loaded = ProjectSerializer::loadProject(newDir, loadCache, importer, 48000.0);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->bpm() == Catch::Approx(128.0));

    // Verify backwards-compatibility with legacy project.trami
    const auto legacyDir = baseTmp / "LegacySong";
    std::filesystem::create_directories(legacyDir);
    std::filesystem::copy_file(newDir / "RenamedSong.trami", legacyDir / "project.trami");
    auto loadedLegacy = ProjectSerializer::loadProject(legacyDir, loadCache, importer, 48000.0);
    REQUIRE(loadedLegacy.has_value());
    REQUIRE(loadedLegacy->bpm() == Catch::Approx(128.0));

    // Saving a legacy project migrates to <FolderName>.trami and removes project.trami
    REQUIRE(ProjectSerializer::saveProject(*loadedLegacy, loadCache, legacyDir));
    REQUIRE(std::filesystem::exists(legacyDir / "LegacySong.trami"));
    REQUIRE_FALSE(std::filesystem::exists(legacyDir / "project.trami"));

    std::filesystem::remove_all(baseTmp);
}

TEST_CASE("ProjectSerializer exports and imports self-contained portable .trami-zip archives")
{
    constexpr double rate = 44100.0;
    const auto baseTmp = std::filesystem::temp_directory_path() / "trami_test_portable_zip";
    std::filesystem::remove_all(baseTmp);
    std::filesystem::create_directories(baseTmp / "ext");

    // Create an external sample file outside the project
    const auto extWav = baseTmp / "ext" / "ExternalKick.wav";
    {
        Song seed;
        Sample s;
        s.name = "ExternalKick";
        s.fileName = "ExternalKick.wav";
        s.durationSeconds = 0.4;
        const auto id = seed.addSample(s);
        StretchCache seedCache;
        seedCache.setRawAudio(id, std::make_shared<const AudioData>(synth::kick(rate)));
        REQUIRE(ProjectSerializer::saveProject(seed, seedCache, baseTmp / "seed"));
        std::filesystem::copy_file(baseTmp / "seed" / "samples" / "ExternalKick.wav", extWav);
    }

    SampleImporter importer;
    auto imp = importer.importFile(extWav, rate, SampleKind::OneShot, 1);
    REQUIRE(imp.has_value());
    REQUIRE_FALSE(imp->sample.sourcePath.empty());

    Song song;
    song.setBpm(132.0);
    StretchCache cache;
    const auto sid = song.addSample(imp->sample);
    cache.setRawAudio(sid, std::make_shared<const AudioData>(std::move(imp->audio)));
    const auto pat = song.addPattern("PortableSong", 2);
    song.placeClip(pat, 0, sid, 0);

    const auto zipPath = baseTmp / "SharedMix.trami-zip";
    REQUIRE(ProjectSerializer::exportPortableArchive(song, cache, zipPath));
    REQUIRE(std::filesystem::exists(zipPath));

    // Delete the original external sample to prove the archive is 100% self-contained
    std::filesystem::remove(extWav);
    REQUIRE_FALSE(std::filesystem::exists(extWav));

    StretchCache loadCache;
    const auto extractDir = baseTmp / "extracted";
    auto result = ProjectSerializer::importPortableArchive(zipPath, extractDir, loadCache, importer, rate);
    REQUIRE(result.has_value());
    REQUIRE(result->song.bpm() == Catch::Approx(132.0));
    REQUIRE(result->song.samples().size() == 1);
    REQUIRE_FALSE(result->song.samples().front().missing);
    REQUIRE(loadCache.getRawAudio(result->song.samples().front().id) != nullptr);

    std::filesystem::remove_all(baseTmp);
}
