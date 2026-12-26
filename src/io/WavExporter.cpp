#include "io/WavExporter.h"

#include "engine/Sequencer.h"
#include "engine/SnapshotBuilder.h"
#include "engine/SnapshotExchange.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <lame.h>

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <unordered_set>
#include <vector>

namespace trami
{

namespace
{

std::string sanitizeFilePart(const std::string& raw, const std::string& fallback)
{
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw)
    {
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
            ch == '"' || ch == '<' || ch == '>' || ch == '|')
            out.push_back('_');
        else if (static_cast<unsigned char>(ch) >= 32)
            out.push_back(ch);
    }
    while (!out.empty() && (out.front() == ' ' || out.front() == '.'))
        out.erase(out.begin());
    while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
        out.pop_back();
    return out.empty() ? fallback : out;
}

class Mp3FileWriter final
{
public:
    ~Mp3FileWriter()
    {
        close();
    }

    bool open(const juce::File& jFile, double sampleRate, int bitrateKbps,
              const std::string& title = {}, const std::string& artist = {}, const std::string& album = {})
    {
        jFile.deleteFile();
        stream_ = std::make_unique<juce::FileOutputStream>(jFile);
        if (!stream_->openedOk())
        {
            stream_.reset();
            return false;
        }

        lame_ = lame_init();
        if (lame_ == nullptr)
        {
            stream_.reset();
            return false;
        }

        const int inSr = std::max(8000, static_cast<int>(std::llround(sampleRate)));
        lame_set_in_samplerate(lame_, inSr);
        // MPEG-1 Layer III supports up to 48 kHz; resample 88.2 -> 44.1 and 96 -> 48 automatically
        if (inSr > 48000)
            lame_set_out_samplerate(lame_, (inSr == 88200) ? 44100 : 48000);
        lame_set_num_channels(lame_, 2);
        lame_set_mode(lame_, JOINT_STEREO);
        lame_set_VBR(lame_, vbr_off);
        lame_set_brate(lame_, std::clamp(bitrateKbps, 64, 320));
        lame_set_quality(lame_, 2); // High quality psychoacoustic model

        if (!title.empty() || !artist.empty() || !album.empty())
        {
            id3tag_init(lame_);
            id3tag_v2_only(lame_);
            if (!title.empty())  id3tag_set_title(lame_, title.c_str());
            if (!artist.empty()) id3tag_set_artist(lame_, artist.c_str());
            if (!album.empty())  id3tag_set_album(lame_, album.c_str());
        }

        if (lame_init_params(lame_) < 0)
        {
            close();
            return false;
        }
        mp3Buf_.resize(16384);
        return true;
    }

    bool writeBlock(const float* left, const float* right, int numFrames)
    {
        if (lame_ == nullptr || stream_ == nullptr || numFrames <= 0)
            return false;
        const std::size_t needed = static_cast<std::size_t>(numFrames) * 2 + 7200;
        if (mp3Buf_.size() < needed)
            mp3Buf_.resize(needed);

        const int bytes = lame_encode_buffer_ieee_float(
            lame_, left, right, numFrames, mp3Buf_.data(), static_cast<int>(mp3Buf_.size()));
        if (bytes < 0)
            return false;
        if (bytes > 0)
            return stream_->write(mp3Buf_.data(), static_cast<std::size_t>(bytes));
        return true;
    }

    bool finish()
    {
        if (lame_ == nullptr || stream_ == nullptr)
            return false;
        const int bytes = lame_encode_flush(lame_, mp3Buf_.data(), static_cast<int>(mp3Buf_.size()));
        bool ok = (bytes >= 0);
        if (bytes > 0)
            ok = stream_->write(mp3Buf_.data(), static_cast<std::size_t>(bytes));
        stream_->flush();
        close();
        return ok;
    }

    void close()
    {
        if (lame_ != nullptr)
        {
            lame_close(lame_);
            lame_ = nullptr;
        }
        stream_.reset();
    }

private:
    lame_t lame_ = nullptr;
    std::unique_ptr<juce::FileOutputStream> stream_;
    std::vector<unsigned char> mp3Buf_;
};

std::unique_ptr<juce::AudioFormatWriter> createWriterForFormat(const ExportOptions& options,
                                                               const juce::File& jFile)
{
    jFile.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(jFile);
    if (auto* fos = dynamic_cast<juce::FileOutputStream*>(stream.get()); fos == nullptr || !fos->openedOk())
        return nullptr;

    std::unordered_map<juce::String, juce::String> meta;
    if (!options.title.empty())
    {
        const auto t = juce::String::fromUTF8(options.title.c_str());
        meta["INAM"] = t;
        meta["TITLE"] = t;
    }
    if (!options.artist.empty())
    {
        const auto a = juce::String::fromUTF8(options.artist.c_str());
        meta["IART"] = a;
        meta["ARTIST"] = a;
    }
    if (!options.album.empty())
    {
        const auto al = juce::String::fromUTF8(options.album.c_str());
        meta["IPRD"] = al;
        meta["ALBUM"] = al;
    }

    auto writerOpts = juce::AudioFormatWriterOptions{}
                          .withSampleRate(options.sampleRate)
                          .withNumChannels(2)
                          .withMetadataValues(meta);

    switch (options.format)
    {
        case ExportFormat::Flac:
        {
            juce::FlacAudioFormat flac;
            const int bits = (options.bitsPerSample <= 16) ? 16 : 24;
            return flac.createWriterFor(stream, writerOpts.withBitsPerSample(bits)
                                                    .withQualityOptionIndex(std::clamp(options.qualityOptionIndex, 0, 8)));
        }
        case ExportFormat::Aiff:
        {
            juce::AiffAudioFormat aiff;
            const int bits = (options.bitsPerSample <= 16) ? 16 : 24;
            return aiff.createWriterFor(stream, writerOpts.withBitsPerSample(bits));
        }
        case ExportFormat::OggVorbis:
        {
            juce::OggVorbisAudioFormat ogg;
            return ogg.createWriterFor(stream, writerOpts.withBitsPerSample(16)
                                                   .withQualityOptionIndex(std::clamp(options.qualityOptionIndex, 0, 10)));
        }
        case ExportFormat::Wav:
        default:
        {
            juce::WavAudioFormat wav;
            const int bits = (options.bitsPerSample == 16 || options.bitsPerSample == 24 || options.bitsPerSample == 32)
                                 ? options.bitsPerSample
                                 : 24;
            return wav.createWriterFor(stream, writerOpts.withBitsPerSample(bits));
        }
    }
}

bool renderSongToFile(const Song& songToRender, const SampleBank& bank, StretchCache& stretchCache,
                      const ExportOptions& options, const std::filesystem::path& outputFile,
                      WavExporter::ProgressCallback progress, AudioPluginProcessor* pluginProcessor,
                      std::atomic<bool>* cancelRequested)
{
    std::unique_ptr<PlaybackSnapshot> snapshot;

    bool hasArrangementBlocks = false;
    for (const auto& track : songToRender.arrangement())
    {
        if (!track.blocks.empty())
        {
            hasArrangementBlocks = true;
            break;
        }
    }

    if (hasArrangementBlocks)
        snapshot = SnapshotBuilder::buildArrangement(songToRender, bank, options.sampleRate, 0, 0, nullptr, &stretchCache);
    else if (!songToRender.patterns().empty())
        snapshot = SnapshotBuilder::buildPattern(songToRender, songToRender.patterns().front().id, bank, options.sampleRate,
                                                 0, 0, nullptr, nullptr, &stretchCache);

    if (snapshot == nullptr || snapshot->lengthSamples <= 0)
        return false;

    snapshot->looping = false;

    std::int64_t renderStartSample = 0;
    std::int64_t totalFrames = snapshot->lengthSamples;
    if (options.range == ExportRange::LoopRegion &&
        options.loopEndStep > options.loopStartStep &&
        options.loopStartStep >= 0)
    {
        const Timing timing(songToRender.bpm(), options.sampleRate, songToRender.swing());
        renderStartSample = std::clamp<std::int64_t>(
            timing.stepToSample(options.loopStartStep), 0, snapshot->lengthSamples);
        const std::int64_t renderEndSample = std::clamp<std::int64_t>(
            timing.stepToSample(options.loopEndStep), renderStartSample, snapshot->lengthSamples);
        totalFrames = std::max<std::int64_t>(1, renderEndSample - renderStartSample);
    }

    juce::File jFile(juce::String::fromUTF8(outputFile.string().c_str()));
    std::unique_ptr<juce::AudioFormatWriter> writer;
    std::unique_ptr<Mp3FileWriter> mp3Writer;
    if (options.format == ExportFormat::Mp3)
    {
        mp3Writer = std::make_unique<Mp3FileWriter>();
        if (!mp3Writer->open(jFile, options.sampleRate, options.mp3BitrateKbps,
                             options.title, options.artist, options.album))
            return false;
    }
    else
    {
        writer = createWriterForFormat(options, jFile);
        if (writer == nullptr)
            return false;
    }

    if (pluginProcessor != nullptr)
        pluginProcessor->resetForOfflineRender();

    SnapshotExchange exchange;
    exchange.publish(std::move(snapshot));
    Sequencer sequencer(exchange, options.sampleRate);
    sequencer.setPluginProcessor(pluginProcessor);
    sequencer.setMasterVolume(songToRender.masterVolume());
    sequencer.setPdcEnabled(songToRender.pdcEnabled());
    sequencer.setProjectLatencySamples(songToRender.projectLatencySamples());
    sequencer.setLoopingEnabled(false);
    if (renderStartSample > 0)
        sequencer.requestSeek(renderStartSample);
    sequencer.requestPlaying(true);

    const std::int64_t pdcPrerollFrames = (!songToRender.patterns().empty())
        ? static_cast<std::int64_t>(std::max(0, songToRender.totalProjectLatencySamples(songToRender.patterns().front().id)))
        : 0;

    constexpr int kBlockSize = 512;
    std::vector<float> left(kBlockSize);
    std::vector<float> right(kBlockSize);

    juce::AudioBuffer<float> tempBuffer(2, kBlockSize);
    float* const channelData[2] = {tempBuffer.getWritePointer(0), tempBuffer.getWritePointer(1)};

    std::int64_t skippedPreroll = 0;
    std::int64_t rendered = 0;
    while (rendered < totalFrames)
    {
        if (cancelRequested != nullptr && cancelRequested->load(std::memory_order_acquire))
        {
            writer.reset();
            if (mp3Writer != nullptr)
                mp3Writer->close();
            jFile.deleteFile();
            return false;
        }

        const std::int64_t remainingPreroll = pdcPrerollFrames - skippedPreroll;
        const int numFrames = static_cast<int>(std::min<std::int64_t>(
            kBlockSize, (totalFrames - rendered) + remainingPreroll));

        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);

        sequencer.process(left.data(), right.data(), numFrames);

        const int dropInBlock = static_cast<int>(std::min<std::int64_t>(numFrames, remainingPreroll));
        skippedPreroll += dropInBlock;
        const int writeFrames = numFrames - dropInBlock;

        if (writeFrames > 0)
        {
            const float* srcL = left.data() + dropInBlock;
            const float* srcR = right.data() + dropInBlock;
            // Clamp to [-1.0, +1.0] so peaks slightly above 0 dBFS never wrap or distort in LAME / integer PCM encoders.
            for (int i = 0; i < writeFrames; ++i)
            {
                channelData[0][i] = std::clamp(srcL[i], -1.0f, 1.0f);
                channelData[1][i] = std::clamp(srcR[i], -1.0f, 1.0f);
            }
            if (mp3Writer != nullptr)
            {
                if (!mp3Writer->writeBlock(channelData[0], channelData[1], writeFrames))
                    return false;
            }
            else
            {
                writer->writeFromAudioSampleBuffer(tempBuffer, 0, writeFrames);
            }
            rendered += writeFrames;

            if (progress)
                progress(static_cast<float>(rendered) / static_cast<float>(totalFrames));
        }
    }

    if (pluginProcessor != nullptr)
        pluginProcessor->resetForOfflineRender();

    if (mp3Writer != nullptr)
        return mp3Writer->finish();

    return true;
}

Song makeIsolatedSong(const Song& srcSong, const std::unordered_set<int>& keepTracks)
{
    Song copy = srcSong;
    if (copy.patterns().empty())
        return copy;

    const PatternId patId = copy.patterns().front().id;
    Pattern* pat = copy.findPattern(patId);
    if (pat == nullptr)
        return copy;

    // Identify shared MIDI instrument host tracks needed by any kept track
    std::unordered_set<int> neededMidiHosts;
    for (int idx : keepTracks)
    {
        if (idx >= 0 && idx < static_cast<int>(pat->tracks.size()))
        {
            const int host = pat->tracks[static_cast<std::size_t>(idx)].instrumentTargetTrack;
            if (host >= 0 && host < static_cast<int>(pat->tracks.size()) && keepTracks.count(host) == 0)
                neededMidiHosts.insert(host);
        }
    }

    for (int t = 0; t < static_cast<int>(pat->tracks.size()); ++t)
    {
        auto& trk = pat->tracks[static_cast<std::size_t>(t)];
        trk.solo = false;
        if (keepTracks.count(t) > 0)
        {
            // Keep its original muted state (callers only include non-muted tracks)
            trk.muted = false;
        }
        else if (neededMidiHosts.count(t) > 0)
        {
            // Keep host instrument audio path alive for child MIDI tracks, but clear host's own clips
            trk.muted = false;
            trk.clips.clear();
        }
        else
        {
            trk.muted = true;
        }
    }

    for (auto& bus : pat->buses)
        bus.solo = false;

    return copy;
}

} // namespace

std::string WavExporter::fileExtension(ExportFormat format)
{
    switch (format)
    {
        case ExportFormat::Flac:      return ".flac";
        case ExportFormat::Aiff:      return ".aiff";
        case ExportFormat::OggVorbis: return ".ogg";
        case ExportFormat::Mp3:       return ".mp3";
        case ExportFormat::Wav:
        default:                      return ".wav";
    }
}

bool WavExporter::exportMixdown(const Song& song, StretchCache& stretchCache, const ExportOptions& options,
                                const std::filesystem::path& outputFile, ProgressCallback progress,
                                AudioPluginProcessor* pluginProcessor)
{
    if (song.patterns().empty() && song.lengthBars() == 0)
        return false;

    auto bank = stretchCache.getOrUpdateSync(song, options.sampleRate);
    return renderSongToFile(song, bank, stretchCache, options, outputFile, std::move(progress), pluginProcessor, nullptr);
}

bool WavExporter::exportAudio(const Song& song, StretchCache& stretchCache, const ExportOptions& options,
                              const std::filesystem::path& outputDir, const std::string& baseName,
                              ProgressCallback progress, StatusCallback status,
                              AudioPluginProcessor* pluginProcessor, std::atomic<bool>* cancelRequested,
                              std::vector<std::filesystem::path>* writtenFiles)
{
    if (song.patterns().empty() && song.lengthBars() == 0)
        return false;

    std::error_code ec;
    std::filesystem::create_directories(outputDir, ec);

    const std::string cleanBase = sanitizeFilePart(baseName, "mixdown");
    const std::string ext = fileExtension(options.format);
    auto bank = stretchCache.getOrUpdateSync(song, options.sampleRate);

    if (options.mode == ExportMode::MasterMix || song.patterns().empty())
    {
        const auto dest = outputDir / (cleanBase + ext);
        if (status)
            status("Exporting " + dest.filename().string() + "...");
        const bool ok = renderSongToFile(song, bank, stretchCache, options, dest, progress, pluginProcessor, cancelRequested);
        if (ok && writtenFiles != nullptr)
            writtenFiles->push_back(dest);
        return ok;
    }

    const Pattern& pat = song.patterns().front();

    // Respect active solo state if any track is soloed
    const bool anyTrackSolo = std::any_of(pat.tracks.begin(), pat.tracks.end(),
                                          [](const PatternTrack& t) { return t.solo; });
    auto isTrackAudible = [&](const PatternTrack& t) -> bool
    {
        if (t.muted)
            return false;
        if (anyTrackSolo && !t.solo)
            return false;
        return true;
    };

    struct StemJob
    {
        std::string fileLabel;
        std::unordered_set<int> trackIndices;
    };
    std::vector<StemJob> jobs;

    if (options.mode == ExportMode::IndividualTracks)
    {
        for (int t = 0; t < static_cast<int>(pat.tracks.size()); ++t)
        {
            const auto& trk = pat.tracks[static_cast<std::size_t>(t)];
            if (!isTrackAudible(trk))
                continue;
            std::ostringstream oss;
            oss << std::setw(2) << std::setfill('0') << (t + 1) << " "
                << sanitizeFilePart(trk.name, "Track " + std::to_string(t + 1));
            jobs.push_back({oss.str(), {t}});
        }
    }
    else if (options.mode == ExportMode::FolderGroups)
    {
        // 1. One merged stem per folder that contains at least one audible track
        std::unordered_set<int> handledFolderIds;
        for (const auto& folder : pat.folders)
        {
            std::unordered_set<int> members;
            for (int t = 0; t < static_cast<int>(pat.tracks.size()); ++t)
            {
                const auto& trk = pat.tracks[static_cast<std::size_t>(t)];
                if (trk.folderId == folder.id && isTrackAudible(trk))
                    members.insert(t);
            }
            if (!members.empty())
            {
                handledFolderIds.insert(folder.id);
                const std::string fName = sanitizeFilePart(folder.name, "Folder " + std::to_string(folder.id));
                jobs.push_back({fName, std::move(members)});
            }
        }

        // 2. Ungrouped audible tracks exported individually
        for (int t = 0; t < static_cast<int>(pat.tracks.size()); ++t)
        {
            const auto& trk = pat.tracks[static_cast<std::size_t>(t)];
            if (trk.folderId != 0 && handledFolderIds.count(trk.folderId) > 0)
                continue;
            if (!isTrackAudible(trk))
                continue;
            std::ostringstream oss;
            oss << std::setw(2) << std::setfill('0') << (t + 1) << " "
                << sanitizeFilePart(trk.name, "Track " + std::to_string(t + 1));
            jobs.push_back({oss.str(), {t}});
        }
    }

    if (jobs.empty())
        return false;

    const int totalJobs = static_cast<int>(jobs.size());
    for (int i = 0; i < totalJobs; ++i)
    {
        if (cancelRequested != nullptr && cancelRequested->load(std::memory_order_acquire))
            return false;

        const auto& job = jobs[static_cast<std::size_t>(i)];
        const auto dest = outputDir / (cleanBase + " - " + job.fileLabel + ext);

        if (status)
        {
            status("Exporting (" + std::to_string(i + 1) + "/" + std::to_string(totalJobs) + "): " +
                   dest.filename().string());
        }

        Song isolated = makeIsolatedSong(song, job.trackIndices);
        auto stemProgress = [&](float p)
        {
            if (progress)
                progress((static_cast<float>(i) + p) / static_cast<float>(totalJobs));
        };

        if (!renderSongToFile(isolated, bank, stretchCache, options, dest, stemProgress, pluginProcessor, cancelRequested))
            return false;

        if (writtenFiles != nullptr)
            writtenFiles->push_back(dest);
    }

    if (progress)
        progress(1.0f);
    return true;
}

} // namespace trami
