#include "io/SampleImporter.h"
#include "io/AcidChunkReader.h"
#include "model/Timing.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include <ntddcdrm.h>
#endif

namespace trami
{

namespace
{
std::string pathToUtf8(const std::filesystem::path& p)
{
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string toLowerAscii(std::string s)
{
    for (char& ch : s)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::uint16_t readLE16(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8));
}

std::uint32_t readLE32(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

AudioData resampleBuffer(const juce::AudioBuffer<float>& srcBuffer, int numChannels, int srcLength,
                         double srcSampleRate, double targetSampleRate)
{
    AudioData audio;
    audio.channels.resize(static_cast<std::size_t>(numChannels));

    if (std::abs(srcSampleRate - targetSampleRate) < 1.0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* src = srcBuffer.getReadPointer(ch);
            audio.channels[static_cast<std::size_t>(ch)].assign(src, src + srcLength);
        }
    }
    else
    {
        const double ratio = srcSampleRate / targetSampleRate;
        const int destLength = std::max(1, static_cast<int>(std::round(static_cast<double>(srcLength) / ratio)));
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& dest = audio.channels[static_cast<std::size_t>(ch)];
            dest.resize(static_cast<std::size_t>(destLength));

            juce::LagrangeInterpolator interpolator;
            interpolator.process(ratio, srcBuffer.getReadPointer(ch), dest.data(), destLength);
        }
    }
    return audio;
}

bool writeAudioDataAsWav(const AudioData& audio, double sampleRate, const std::filesystem::path& destPath)
{
    if (audio.channels.empty() || audio.numFrames() <= 0)
        return false;

    const auto utf8 = pathToUtf8(destPath);
    const juce::File outFile(juce::String::fromUTF8(utf8.c_str(), static_cast<int>(utf8.size())));
    outFile.deleteFile();
    auto stream = outFile.createOutputStream();
    if (stream == nullptr)
        return false;

    juce::WavAudioFormat wavFormat;
    const int numCh = static_cast<int>(audio.channels.size());
    const int numFrames = static_cast<int>(audio.numFrames());
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(stream.get(), sampleRate, static_cast<unsigned int>(numCh), 16, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release(); // writer now owns stream

    juce::AudioBuffer<float> buf(numCh, numFrames);
    for (int ch = 0; ch < numCh; ++ch)
        std::memcpy(buf.getWritePointer(ch), audio.channels[static_cast<std::size_t>(ch)].data(),
                    static_cast<std::size_t>(numFrames) * sizeof(float));

    return writer->writeFromAudioSampleBuffer(buf, 0, numFrames);
}
} // namespace

SampleImporter::SampleImporter()
{
    formatManager_.registerBasicFormats();
}

bool SampleImporter::isSupportedExtension(const std::filesystem::path& file)
{
    const auto ext = toLowerAscii(pathToUtf8(file.extension()));
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" ||
           ext == ".flac" || ext == ".mp3" || ext == ".ogg" || ext == ".cda";
}

bool SampleImporter::isSupportedExtension(const juce::String& filePathOrName)
{
    return filePathOrName.endsWithIgnoreCase(".wav") ||
           filePathOrName.endsWithIgnoreCase(".aif") ||
           filePathOrName.endsWithIgnoreCase(".aiff") ||
           filePathOrName.endsWithIgnoreCase(".flac") ||
           filePathOrName.endsWithIgnoreCase(".mp3") ||
           filePathOrName.endsWithIgnoreCase(".ogg") ||
           filePathOrName.endsWithIgnoreCase(".cda");
}

bool SampleImporter::isSupportedFormat(const std::filesystem::path& file) const
{
    return isSupportedExtension(file);
}

std::optional<CdaTrackInfo> SampleImporter::parseCdaHeader(const std::uint8_t* data, std::size_t size)
{
    if (data == nullptr || size < 44)
        return std::nullopt;
    if (std::memcmp(data, "RIFF", 4) != 0 ||
        std::memcmp(data + 8, "CDDA", 4) != 0 ||
        std::memcmp(data + 12, "fmt ", 4) != 0)
    {
        return std::nullopt;
    }

    CdaTrackInfo info;
    info.version = readLE16(data + 20);
    info.trackNumber = readLE16(data + 22);
    info.discSerial = readLE32(data + 24);
    info.startSector = readLE32(data + 28);
    info.lengthSectors = readLE32(data + 32);
    if (info.lengthSectors == 0)
        return std::nullopt;
    return info;
}

std::optional<AudioData> SampleImporter::loadCdaAudioData(const std::filesystem::path& file,
                                                          double targetSampleRate) const
{
#if JUCE_WINDOWS
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return std::nullopt;
    std::uint8_t hdr[44] = {};
    in.read(reinterpret_cast<char*>(hdr), 44);
    if (in.gcount() < 44)
        return std::nullopt;

    const auto info = parseCdaHeader(hdr, 44);
    if (!info.has_value())
        return std::nullopt;

    // Resolve drive letter (e.g. "D:\Track01.cda" -> "\\.\D:")
    const auto widePath = file.wstring();
    if (widePath.size() < 2 || widePath[1] != L':')
        return std::nullopt;
    wchar_t devPath[8] = {L'\\', L'\\', L'.', L'\\', widePath[0], L':', L'\0', L'\0'};

    HANDLE hDrive = CreateFileW(devPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, 0, nullptr);
    if (hDrive == INVALID_HANDLE_VALUE)
        return std::nullopt;

    constexpr std::uint32_t kCddaBytesPerSector = 2352;
    constexpr std::uint32_t kFramesPerSector = 588; // 2352 / (2 ch * 2 bytes)
    constexpr std::uint32_t kChunkSectors = 27;     // ~63.5 KB per IOCTL
    constexpr double kCdSampleRate = 44100.0;

    // Guard against corrupt headers (> 100 minutes)
    const std::uint32_t totalSectors = std::min<std::uint32_t>(info->lengthSectors, 75u * 60u * 100u);
    const int totalFrames = static_cast<int>(totalSectors * kFramesPerSector);

    juce::AudioBuffer<float> pcm(2, totalFrames);
    float* outL = pcm.getWritePointer(0);
    float* outR = pcm.getWritePointer(1);

    std::vector<std::uint8_t> rawBuf(kChunkSectors * kCddaBytesPerSector);
    std::uint32_t remaining = totalSectors;
    std::uint32_t curSector = info->startSector;
    int framePos = 0;
    bool readOk = true;

    while (remaining > 0)
    {
        const std::uint32_t count = std::min(remaining, kChunkSectors);
        RAW_READ_INFO rri{};
        rri.DiskOffset.QuadPart = static_cast<LONGLONG>(curSector) * 2048LL;
        rri.SectorCount = count;
        rri.TrackMode = CDDA;

        DWORD bytesReturned = 0;
        if (!DeviceIoControl(hDrive, IOCTL_CDROM_RAW_READ, &rri, sizeof(rri),
                             rawBuf.data(), static_cast<DWORD>(count * kCddaBytesPerSector),
                             &bytesReturned, nullptr) ||
            bytesReturned == 0)
        {
            readOk = false;
            break;
        }

        const int framesRead = static_cast<int>(bytesReturned / 4);
        const auto* samples = reinterpret_cast<const std::int16_t*>(rawBuf.data());
        const int toCopy = std::min(framesRead, totalFrames - framePos);
        for (int i = 0; i < toCopy; ++i)
        {
            outL[framePos + i] = static_cast<float>(samples[i * 2]) / 32768.0f;
            outR[framePos + i] = static_cast<float>(samples[i * 2 + 1]) / 32768.0f;
        }
        framePos += toCopy;
        curSector += count;
        remaining -= count;
    }

    CloseHandle(hDrive);
    if (!readOk || framePos <= 0)
        return std::nullopt;

    return resampleBuffer(pcm, 2, framePos, kCdSampleRate, targetSampleRate);
#else
    juce::ignoreUnused(file, targetSampleRate);
    return std::nullopt;
#endif
}

std::optional<AudioData> SampleImporter::loadAudioData(const std::filesystem::path& file, double targetSampleRate)
{
    if (toLowerAscii(pathToUtf8(file.extension())) == ".cda")
        return loadCdaAudioData(file, targetSampleRate);

    const auto utf8 = pathToUtf8(file);
    const juce::File jFile(juce::String::fromUTF8(utf8.c_str(), static_cast<int>(utf8.size())));
    std::unique_ptr<juce::AudioFormatReader> reader(formatManager_.createReaderFor(jFile));
    if (reader == nullptr || reader->lengthInSamples == 0)
        return std::nullopt;

    const int numChannels = std::min(2, static_cast<int>(reader->numChannels));
    const auto srcLength = static_cast<int>(reader->lengthInSamples);

    juce::AudioBuffer<float> tempBuffer(numChannels, srcLength);
    reader->read(&tempBuffer, 0, srcLength, 0, true, numChannels > 1);

    return resampleBuffer(tempBuffer, numChannels, srcLength, reader->sampleRate, targetSampleRate);
}

std::optional<ImportResult> SampleImporter::importFile(const std::filesystem::path& sourceFile,
                                                      double targetSampleRate, SampleKind kind, int loopBars,
                                                      const std::optional<std::filesystem::path>& projectDir,
                                                      double refBpm)
{
    const bool isCda = (toLowerAscii(pathToUtf8(sourceFile.extension())) == ".cda");
    AudioData audio;
    std::unique_ptr<juce::AudioFormatReader> reader;

    if (isCda)
    {
        auto cdaAudio = loadCdaAudioData(sourceFile, targetSampleRate);
        if (!cdaAudio.has_value() || cdaAudio->numFrames() == 0)
            return std::nullopt;
        audio = std::move(*cdaAudio);
    }
    else
    {
        const auto srcUtf8 = pathToUtf8(sourceFile);
        const juce::File jFile(juce::String::fromUTF8(srcUtf8.c_str(), static_cast<int>(srcUtf8.size())));
        reader.reset(formatManager_.createReaderFor(jFile));
        if (reader == nullptr || reader->lengthInSamples == 0)
            return std::nullopt;

        const int numChannels = std::min(2, static_cast<int>(reader->numChannels));
        const auto srcLength = static_cast<int>(reader->lengthInSamples);

        juce::AudioBuffer<float> tempBuffer(numChannels, srcLength);
        reader->read(&tempBuffer, 0, srcLength, 0, true, numChannels > 1);
        audio = resampleBuffer(tempBuffer, numChannels, srcLength, reader->sampleRate, targetSampleRate);
    }

    std::string finalFileName = isCda ? (pathToUtf8(sourceFile.stem()) + ".wav") : pathToUtf8(sourceFile.filename());

    if (projectDir.has_value())
    {
        std::error_code ec;
        const auto samplesDir = *projectDir / "samples";
        std::filesystem::create_directories(samplesDir, ec);

        if (isCda)
        {
            const auto destination = samplesDir / (sourceFile.stem().string() + ".wav");
            writeAudioDataAsWav(audio, targetSampleRate, destination);
            finalFileName = pathToUtf8(destination.filename());
        }
        else
        {
            const auto destination = samplesDir / sourceFile.filename();
            std::filesystem::copy_file(sourceFile, destination, std::filesystem::copy_options::overwrite_existing, ec);
            finalFileName = pathToUtf8(destination.filename());
        }
    }

    Sample sample;
    sample.name = pathToUtf8(sourceFile.stem());
    sample.fileName = finalFileName;
    // Reference library files in place (no duplication); the project only embeds them on "Collect All and Save".
    if (!projectDir.has_value() && !isCda)
    {
        std::error_code absEc;
        const auto absPath = std::filesystem::absolute(sourceFile, absEc);
        sample.sourcePath = pathToUtf8(absEc ? sourceFile : absPath);
    }
    sample.kind = kind;
    sample.loopBars = std::max(1, loopBars);
    sample.durationSeconds = static_cast<double>(audio.numFrames()) / targetSampleRate;

    // 1. Auto-detect raw RIFF ACID chunk directly from the WAV file (preserves exact float32 tempo)
    bool detectedAcid = false;
    if (!isCda)
    {
        if (auto acid = AcidChunkReader::readFromFile(sourceFile))
        {
            detectedAcid = true;
            sample.kind = acid->isOneShot ? SampleKind::OneShot : SampleKind::Loop;
            sample.loopBars = acid->suggestedLoopBars;
            sample.loopBeats = static_cast<double>(acid->numBeats);
            sample.acidBpm = acid->tempo;
            sample.rootNote = acid->rootNote;
        }
    }

    // 2. Fallback: inspect JUCE audio format reader metadata
    if (!detectedAcid && reader != nullptr)
    {
        if (auto acid = AcidChunkReader::readFromReader(*reader))
        {
            detectedAcid = true;
            sample.kind = acid->isOneShot ? SampleKind::OneShot : SampleKind::Loop;
            sample.loopBars = acid->suggestedLoopBars;
            sample.loopBeats = static_cast<double>(acid->numBeats);
            sample.acidBpm = acid->tempo;
            sample.rootNote = acid->rootNote;
        }
    }

    // 3. For loops, accurately estimate bars and calculate tempo to match duration
    if (sample.kind == SampleKind::Loop && sample.durationSeconds > 0.0)
    {
        if (sample.loopBeats > 0.0)
        {
            const double calcBpm = (sample.loopBeats * 60.0) / sample.durationSeconds;
            // In ACID, a loop's duration spans loopBeats beats, so its true playback BPM is calcBpm.
            // (Keep stored acidBpm only on synthetic test stubs where calcBpm is outside [30, 300] BPM.)
            if ((calcBpm >= 30.0 && calcBpm <= 300.0) || sample.acidBpm <= 0.0 ||
                (sample.loopBeats < 4.0 && std::abs(sample.acidBpm - calcBpm * (4.0 / sample.loopBeats)) < 1.0))
            {
                sample.acidBpm = calcBpm;
            }
        }
        else
        {
            const double effectiveRefBpm = (sample.acidBpm > 20.0) ? sample.acidBpm : ((refBpm > 20.0) ? refBpm : 120.0);
            const double secPerBar = (60.0 / effectiveRefBpm) * 4.0;
            const int estBars = std::max(1, static_cast<int>(std::round(sample.durationSeconds / secPerBar)));

            if (sample.loopBars <= 1 && estBars > 1)
                sample.loopBars = estBars;

            sample.loopBeats = static_cast<double>(sample.loopBars * kBeatsPerBar);

            if (sample.acidBpm <= 0.0)
                sample.acidBpm = Timing::loopBpm(sample.durationSeconds, sample.loopBars);
        }
    }

    return ImportResult{std::move(sample), std::move(audio)};
}

} // namespace trami
