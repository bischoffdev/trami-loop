#include "io/SampleImporter.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>

using namespace trami;

TEST_CASE("SampleImporter recognizes audio extensions")
{
    SampleImporter importer;
    REQUIRE(importer.isSupportedFormat("kick.wav"));
    REQUIRE(importer.isSupportedFormat("beat.WAV"));
    REQUIRE(importer.isSupportedFormat("song.mp3"));
    REQUIRE(importer.isSupportedFormat("track.MP3"));
    REQUIRE(importer.isSupportedFormat("loop.flac"));
    REQUIRE(importer.isSupportedFormat("loop.FLAC"));
    REQUIRE(importer.isSupportedFormat("synth.ogg"));
    REQUIRE(importer.isSupportedFormat("synth.OGG"));
    REQUIRE(importer.isSupportedFormat("cdtrack.aiff"));
    REQUIRE(importer.isSupportedFormat("cdtrack.aif"));
    REQUIRE(importer.isSupportedFormat("Track01.cda"));
    REQUIRE(importer.isSupportedFormat("Track02.CDA"));
    REQUIRE(SampleImporter::isSupportedExtension(juce::String("sample.flac")));
    REQUIRE(SampleImporter::isSupportedExtension(juce::String("sample.ogg")));
    REQUIRE(SampleImporter::isSupportedExtension(juce::String("Track01.cda")));
    REQUIRE_FALSE(importer.isSupportedFormat("notes.txt"));
    REQUIRE_FALSE(importer.isSupportedFormat("image.png"));
}

TEST_CASE("SampleImporter imports synthetic WAV file with resampling")
{
    // Create a temporary WAV file at 44.1 kHz
    juce::File tempWav = juce::File::createTempFile(".wav");
    juce::WavAudioFormat wavFormat;

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(tempWav);
    auto writer = wavFormat.createWriterFor(
        stream, juce::AudioFormatWriterOptions{}.withSampleRate(44100.0).withNumChannels(1).withBitsPerSample(16));
    REQUIRE(writer != nullptr);

    juce::AudioBuffer<float> buffer(1, 44100);
    buffer.clear();
    // Fill half a second of noise
    for (int i = 0; i < 22050; ++i)
        buffer.setSample(0, i, 0.5f);
    writer->writeFromAudioSampleBuffer(buffer, 0, 44100);
    writer.reset();

    // Now import at 48.0 kHz
    SampleImporter importer;
    const std::filesystem::path p(tempWav.getFullPathName().toStdString());

    auto result = importer.importFile(p, 48000.0, SampleKind::Loop, 1);
    REQUIRE(result.has_value());
    REQUIRE(result->sample.kind == SampleKind::Loop);
    REQUIRE(result->sample.loopBars == 1);
    REQUIRE(result->audio.numChannels() == 1);
    // 1 second of 44.1kHz resampled to 48kHz is ~48000 frames
    REQUIRE(result->audio.numFrames() > 47000);
    REQUIRE(result->audio.numFrames() < 49000);

    tempWav.deleteFile();
}

TEST_CASE("SampleImporter imports FLAC and OGG audio files")
{
    juce::AudioBuffer<float> buffer(2, 24000);
    for (int i = 0; i < 24000; ++i)
    {
        const float v = 0.4f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        buffer.setSample(0, i, v);
        buffer.setSample(1, i, v);
    }

    SampleImporter importer;

    // 1. FLAC round-trip
    {
        juce::File tempFlac = juce::File::createTempFile(".flac");
        juce::FlacAudioFormat flacFormat;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(tempFlac);
        auto writer = flacFormat.createWriterFor(
            stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000.0).withNumChannels(2).withBitsPerSample(16));
        REQUIRE(writer != nullptr);
        REQUIRE(writer->writeFromAudioSampleBuffer(buffer, 0, 24000));
        writer.reset();

        auto result = importer.importFile(std::filesystem::path(tempFlac.getFullPathName().toStdString()),
                                          48000.0, SampleKind::OneShot);
        REQUIRE(result.has_value());
        REQUIRE(result->audio.numChannels() == 2);
        REQUIRE(result->audio.numFrames() == 24000);
        tempFlac.deleteFile();
    }

    // 2. OGG Vorbis round-trip
    {
        juce::File tempOgg = juce::File::createTempFile(".ogg");
        juce::OggVorbisAudioFormat oggFormat;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(tempOgg);
        auto writer = oggFormat.createWriterFor(
            stream, juce::AudioFormatWriterOptions{}.withSampleRate(48000.0).withNumChannels(2).withBitsPerSample(16));
        REQUIRE(writer != nullptr);
        REQUIRE(writer->writeFromAudioSampleBuffer(buffer, 0, 24000));
        writer.reset();

        auto result = importer.importFile(std::filesystem::path(tempOgg.getFullPathName().toStdString()),
                                          48000.0, SampleKind::OneShot);
        REQUIRE(result.has_value());
        REQUIRE(result->audio.numChannels() == 2);
        REQUIRE(result->audio.numFrames() >= 23500);
        REQUIRE(result->audio.numFrames() <= 24500);
        tempOgg.deleteFile();
    }
}

TEST_CASE("SampleImporter parses Windows RIFF/CDDA .cda headers")
{
    std::array<std::uint8_t, 44> hdr{};
    std::memcpy(hdr.data(), "RIFF", 4);
    const std::uint32_t riffSize = 36;
    std::memcpy(hdr.data() + 4, &riffSize, 4);
    std::memcpy(hdr.data() + 8, "CDDA", 4);
    std::memcpy(hdr.data() + 12, "fmt ", 4);
    const std::uint32_t fmtSize = 24;
    std::memcpy(hdr.data() + 16, &fmtSize, 4);
    const std::uint16_t version = 1;
    const std::uint16_t trackNo = 3;
    const std::uint32_t serial = 0x12345678u;
    const std::uint32_t startSector = 1500;
    const std::uint32_t lengthSectors = 750; // 10.0 seconds @ 75 sectors/sec
    std::memcpy(hdr.data() + 20, &version, 2);
    std::memcpy(hdr.data() + 22, &trackNo, 2);
    std::memcpy(hdr.data() + 24, &serial, 4);
    std::memcpy(hdr.data() + 28, &startSector, 4);
    std::memcpy(hdr.data() + 32, &lengthSectors, 4);

    const auto parsed = SampleImporter::parseCdaHeader(hdr.data(), hdr.size());
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->version == 1);
    REQUIRE(parsed->trackNumber == 3);
    REQUIRE(parsed->discSerial == 0x12345678u);
    REQUIRE(parsed->startSector == 1500u);
    REQUIRE(parsed->lengthSectors == 750u);
    REQUIRE(parsed->durationSeconds() == Catch::Approx(10.0));

    // Reject truncated or invalid headers
    REQUIRE_FALSE(SampleImporter::parseCdaHeader(hdr.data(), 20).has_value());
    hdr[8] = 'W'; // corrupt "CDDA"
    REQUIRE_FALSE(SampleImporter::parseCdaHeader(hdr.data(), hdr.size()).has_value());
}
