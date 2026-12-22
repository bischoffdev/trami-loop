#include "io/ProjectSerializer.h"

#include <juce_core/juce_core.h>

#include <set>

namespace trami
{
namespace
{
double inferAudioSampleRate(const AudioData& raw, double durationSeconds) noexcept
{
    double rawRate = (durationSeconds > 0.0 && raw.numFrames() > 0)
        ? std::round(static_cast<double>(raw.numFrames()) / durationSeconds)
        : 44100.0;
    for (double stdRate : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 32000.0, 22050.0})
    {
        if (std::abs(rawRate - stdRate) < stdRate * 0.006)
        {
            rawRate = stdRate;
            break;
        }
    }
    if (rawRate < 8000.0 || rawRate > 384000.0)
        rawRate = 44100.0;
    return rawRate;
}

bool writeWavFile(const std::filesystem::path& dest, const AudioData& raw, double sampleRate)
{
    if (raw.numChannels() <= 0 || raw.numFrames() <= 0)
        return false;
    juce::File jDest(juce::String::fromUTF8(dest.string().c_str()));
    jDest.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(jDest);
    auto writer = wav.createWriterFor(
        stream, juce::AudioFormatWriterOptions{}
                    .withSampleRate(sampleRate)
                    .withNumChannels(raw.numChannels())
                    .withBitsPerSample(24));
    if (writer == nullptr)
        return false;

    juce::AudioBuffer<float> temp(raw.numChannels(), static_cast<int>(raw.numFrames()));
    for (int ch = 0; ch < raw.numChannels(); ++ch)
        temp.copyFrom(ch, 0, raw.channels[static_cast<std::size_t>(ch)].data(),
                      static_cast<int>(raw.numFrames()));
    return writer->writeFromAudioSampleBuffer(temp, 0, static_cast<int>(raw.numFrames()));
}

const char* kindToString(SampleKind kind) noexcept
{
    if (kind == SampleKind::Loop)
        return "loop";
    if (kind == SampleKind::DiskStream)
        return "disk";
    return "oneshot";
}

SampleKind kindFromString(const juce::String& str) noexcept
{
    if (str == "loop")
        return SampleKind::Loop;
    if (str == "disk")
        return SampleKind::DiskStream;
    return SampleKind::OneShot;
}

juce::Array<juce::var> serializeEnvelope(const std::vector<EnvelopePoint>& pts)
{
    juce::Array<juce::var> arr;
    for (const auto& pt : pts)
    {
        juce::DynamicObject::Ptr obj = new juce::DynamicObject();
        obj->setProperty("pos", pt.position);
        obj->setProperty("val", pt.value);
        if (pt.curve != EnvelopeCurve::Linear)
            obj->setProperty("curve", static_cast<int>(pt.curve));
        arr.add(obj.get());
    }
    return arr;
}

std::vector<EnvelopePoint> deserializeEnvelope(const juce::var& v)
{
    std::vector<EnvelopePoint> pts;
    if (const auto* arr = v.getArray())
    {
        for (const auto& item : *arr)
        {
            EnvelopePoint pt;
            pt.position = static_cast<double>(item.getProperty("pos", 0.0));
            pt.value = static_cast<float>(item.getProperty("val", 1.0f));
            const int c = static_cast<int>(item.getProperty("curve", 0));
            if (c == 1)
                pt.curve = EnvelopeCurve::Fast;
            else if (c == 2)
                pt.curve = EnvelopeCurve::Slow;
            else
                pt.curve = EnvelopeCurve::Linear;
            pts.push_back(pt);
        }
    }
    return pts;
}

juce::var serializePluginSlot(const PluginSlot& s)
{
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("name", juce::String(s.name));
    obj->setProperty("format", juce::String(s.format));
    obj->setProperty("fileOrIdentifier", juce::String(s.fileOrIdentifier));
    obj->setProperty("identifierString", juce::String(s.identifierString));
    if (s.bypassed)
        obj->setProperty("bypassed", true);
    if (s.latencySamples > 0)
        obj->setProperty("latencySamples", s.latencySamples);
    if (!s.stateBase64.empty())
        obj->setProperty("stateBase64", juce::String(s.stateBase64));
    return obj.get();
}

std::optional<PluginSlot> deserializePluginSlot(const juce::var& item)
{
    if (!item.isObject())
        return std::nullopt;
    PluginSlot s;
    s.name = item.getProperty("name", "").toString().toStdString();
    s.format = item.getProperty("format", "").toString().toStdString();
    s.fileOrIdentifier = item.getProperty("fileOrIdentifier", "").toString().toStdString();
    s.identifierString = item.getProperty("identifierString", "").toString().toStdString();
    s.bypassed = static_cast<bool>(item.getProperty("bypassed", false));
    s.latencySamples = std::max(0, static_cast<int>(item.getProperty("latencySamples", 0)));
    s.stateBase64 = item.getProperty("stateBase64", "").toString().toStdString();
    if (!s.identifierString.empty() || !s.fileOrIdentifier.empty())
        return s;
    return std::nullopt;
}

juce::Array<juce::var> serializeFxChain(const std::vector<PluginSlot>& chain)
{
    juce::Array<juce::var> arr;
    for (const auto& s : chain)
        arr.add(serializePluginSlot(s));
    return arr;
}

std::vector<PluginSlot> deserializeFxChain(const juce::var& v)
{
    std::vector<PluginSlot> chain;
    if (const auto* arr = v.getArray())
    {
        for (const auto& item : *arr)
        {
            if (auto s = deserializePluginSlot(item))
                chain.push_back(std::move(*s));
        }
    }
    return chain;
}

juce::Array<juce::var> serializeMidiNotes(const std::vector<MidiNote>& notes)
{
    juce::Array<juce::var> arr;
    for (const auto& n : notes)
    {
        juce::DynamicObject::Ptr obj = new juce::DynamicObject();
        obj->setProperty("n", static_cast<int>(n.note));
        obj->setProperty("v", static_cast<int>(n.velocity));
        if (n.channel != 1)
            obj->setProperty("ch", static_cast<int>(n.channel));
        obj->setProperty("s", n.startStep);
        obj->setProperty("l", n.lengthSteps);
        arr.add(obj.get());
    }
    return arr;
}

std::vector<MidiNote> deserializeMidiNotes(const juce::var& v)
{
    std::vector<MidiNote> notes;
    if (const auto* arr = v.getArray())
    {
        for (const auto& item : *arr)
        {
            MidiNote n;
            n.note = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("n", 60)), 0, 127));
            n.velocity = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("v", 100)), 1, 127));
            n.channel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("ch", 1)), 1, 16));
            n.startStep = std::max(0.0, static_cast<double>(item.getProperty("s", 0.0)));
            n.lengthSteps = std::max(0.0625, static_cast<double>(item.getProperty("l", 1.0)));
            notes.push_back(n);
        }
    }
    return notes;
}

juce::Array<juce::var> serializeMidiCC(const std::vector<MidiCCEvent>& cc)
{
    juce::Array<juce::var> arr;
    for (const auto& e : cc)
    {
        juce::DynamicObject::Ptr obj = new juce::DynamicObject();
        obj->setProperty("cc", static_cast<int>(e.controller));
        obj->setProperty("v", static_cast<int>(e.value));
        if (e.channel != 1)
            obj->setProperty("ch", static_cast<int>(e.channel));
        obj->setProperty("s", e.step);
        arr.add(obj.get());
    }
    return arr;
}

std::vector<MidiCCEvent> deserializeMidiCC(const juce::var& v)
{
    std::vector<MidiCCEvent> cc;
    if (const auto* arr = v.getArray())
    {
        for (const auto& item : *arr)
        {
            MidiCCEvent e;
            e.controller = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("cc", 1)), 0, 127));
            e.value = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("v", 0)), 0, 127));
            e.channel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(item.getProperty("ch", 1)), 1, 16));
            e.step = std::max(0.0, static_cast<double>(item.getProperty("s", 0.0)));
            cc.push_back(e);
        }
    }
    return cc;
}
} // namespace

int ProjectSerializer::relinkMissingSamples(Song& song, StretchCache& stretchCache, SampleImporter& importer,
                                            double sampleRate, const std::filesystem::path& searchRoot)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(searchRoot, ec))
        return 0;

    std::vector<SampleId> missingIds;
    for (const auto& s : song.samples())
        if (s.missing)
            missingIds.push_back(s.id);
    if (missingIds.empty())
        return 0;

    auto lower = [](const std::string& str) {
        return juce::String::fromUTF8(str.c_str()).toLowerCase().toStdString();
    };
    auto nameOf = [](const std::filesystem::path& p) {
        const auto u8 = p.filename().u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    };

    // Index every supported audio file below searchRoot by lower-case file name.
    std::unordered_map<std::string, std::filesystem::path> index;
    for (std::filesystem::recursive_directory_iterator it(
             searchRoot, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         it != end; it.increment(ec))
    {
        if (ec)
            break;
        std::error_code fe;
        if (it->is_regular_file(fe) && importer.isSupportedFormat(it->path()))
            index.emplace(lower(nameOf(it->path())), it->path());
    }

    int relinked = 0;
    for (const auto id : missingIds)
    {
        Sample* s = song.findSample(id);
        if (s == nullptr)
            continue;

        std::vector<std::string> candidates;
        if (!s->fileName.empty())
            candidates.push_back(lower(s->fileName));
        if (!s->sourcePath.empty())
            candidates.push_back(lower(nameOf(std::filesystem::path(s->sourcePath))));
        if (!s->name.empty())
            candidates.push_back(lower(s->name + ".wav"));

        std::filesystem::path found;
        for (const auto& c : candidates)
        {
            const auto it = index.find(c);
            if (it != index.end())
            {
                found = it->second;
                break;
            }
        }
        if (found.empty())
            continue;

        auto audio = importer.loadAudioData(found, sampleRate);
        if (!audio.has_value() || audio->numFrames() <= 0)
            continue;

        s->durationSeconds = static_cast<double>(audio->numFrames()) / sampleRate;
        s->missing = false;
        const auto abs = std::filesystem::absolute(found, ec);
        const auto u8 = (ec ? found : abs).u8string();
        s->sourcePath = std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
        stretchCache.setRawAudio(id, std::make_shared<const AudioData>(std::move(*audio)));
        stretchCache.invalidateSample(id);
        ++relinked;
    }
    return relinked;
}

bool ProjectSerializer::saveProject(const Song& song, const StretchCache& stretchCache,
                                    const std::filesystem::path& projectDir)
{
    std::error_code ec;
    std::filesystem::create_directories(projectDir / "samples", ec);

    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty("version", 2);
    root->setProperty("bpm", song.bpm());
    root->setProperty("swing", song.swing());
    root->setProperty("groovePreset", static_cast<int>(song.groovePreset()));
    root->setProperty("autoCrossfade", song.autoCrossfadeEnabled());
    root->setProperty("envelopeLock", song.envelopeLockEnabled());
    root->setProperty("rippleEdit", song.rippleEditEnabled());
    root->setProperty("pdcEnabled", song.pdcEnabled());
    if (song.projectLatencySamples() > 0)
        root->setProperty("projectLatencySamples", song.projectLatencySamples());
    root->setProperty("masterVolume", song.masterVolume());
    if (song.projectRootNote() >= 0)
        root->setProperty("projectRootNote", song.projectRootNote());
    root->setProperty("timeSigNumerator", song.timeSigNumerator());
    root->setProperty("timeSigDenominator", song.timeSigDenominator());
    root->setProperty("patternZoomX", song.patternZoomX());
    root->setProperty("patternZoomY", song.patternZoomY());
    root->setProperty("arrangerZoomX", song.arrangerZoomX());
    root->setProperty("arrangerZoomY", song.arrangerZoomY());
    root->setProperty("loopEnabled", song.loopEnabled());
    if (song.loopEndStep() > song.loopStartStep())
    {
        root->setProperty("loopStartStep", song.loopStartStep());
        root->setProperty("loopEndStep", song.loopEndStep());
    }

    // 1. Samples
    juce::Array<juce::var> sampleList;
    for (const auto& s : song.samples())
    {
        juce::DynamicObject::Ptr obj = new juce::DynamicObject();
        obj->setProperty("id", static_cast<juce::int64>(s.id.value));
        obj->setProperty("name", juce::String(s.name));
        obj->setProperty("fileName", juce::String(s.fileName));
        obj->setProperty("durationSeconds", s.durationSeconds);
        obj->setProperty("kind", kindToString(s.kind));
        obj->setProperty("loopBars", s.loopBars);
        if (s.loopBeats > 0.0)
            obj->setProperty("loopBeats", s.loopBeats);
        if (s.rootNote >= 0)
            obj->setProperty("rootNote", s.rootNote);
        if (s.acidBpm > 0.0)
            obj->setProperty("acidBpm", s.acidBpm);
        if (s.missing)
            obj->setProperty("missing", true);
        if (!s.sourcePath.empty())
            obj->setProperty("sourcePath", juce::String::fromUTF8(s.sourcePath.c_str()));
        if (!s.stretchMarkers.empty())
        {
            juce::Array<juce::var> markersArr;
            for (double m : s.stretchMarkers)
                markersArr.add(m);
            obj->setProperty("stretchMarkers", markersArr);
        }
        if (!s.author.empty())
            obj->setProperty("author", juce::String(s.author));
        if (!s.copyright.empty())
            obj->setProperty("copyright", juce::String(s.copyright));
        if (!s.comments.empty())
            obj->setProperty("comments", juce::String(s.comments));

        auto raw = stretchCache.getRawAudio(s.id);
        const double rawRate = (raw != nullptr) ? inferAudioSampleRate(*raw, s.durationSeconds) : 44100.0;
        obj->setProperty("sampleRate", rawRate);
        sampleList.add(obj.get());

        // Save raw audio to samples/ folder at its actual in-memory sample rate (and overwrite if an existing file has a mismatched header/duration)
        const auto dest = projectDir / "samples" / s.fileName;
        // External library files are referenced in place (no duplication) while they still exist.
        bool externalAvailable = false;
        if (!s.sourcePath.empty())
        {
            std::error_code extEc;
            externalAvailable = std::filesystem::is_regular_file(std::filesystem::path(s.sourcePath), extEc);
        }
        if (!externalAvailable && raw != nullptr && raw->numFrames() > 0)
        {
            bool needsWrite = !std::filesystem::exists(dest);
            if (!needsWrite)
            {
                juce::File jExisting(juce::String::fromUTF8(dest.string().c_str()));
                juce::WavAudioFormat wavFmt;
                std::unique_ptr<juce::AudioFormatReader> reader(wavFmt.createReaderFor(jExisting.createInputStream().release(), true));
                if (reader == nullptr ||
                    std::abs(reader->sampleRate - rawRate) > 1.0 ||
                    std::abs(static_cast<std::int64_t>(reader->lengthInSamples) - static_cast<std::int64_t>(raw->numFrames())) > 8)
                {
                    needsWrite = true;
                }
            }
            if (needsWrite)
                writeWavFile(dest, *raw, rawRate);
        }
    }
    root->setProperty("samples", sampleList);

    // 2. Patterns
    juce::Array<juce::var> patternList;
    for (const auto& p : song.patterns())
    {
        juce::DynamicObject::Ptr patObj = new juce::DynamicObject();
        patObj->setProperty("id", static_cast<juce::int64>(p.id.value));
        patObj->setProperty("name", juce::String(p.name));
        patObj->setProperty("lengthBars", p.lengthBars);

        juce::Array<juce::var> trackList;
        for (const auto& t : p.tracks)
        {
            juce::DynamicObject::Ptr trackObj = new juce::DynamicObject();
            if (!t.name.empty())
                trackObj->setProperty("name", juce::String(t.name));
            if (t.isMidi())
                trackObj->setProperty("trackType", "midi");
            trackObj->setProperty("volume", t.mix.volume);
            trackObj->setProperty("pan", t.mix.pan);
            trackObj->setProperty("muted", t.muted);
            trackObj->setProperty("solo", t.solo);
            if (t.armed)
                trackObj->setProperty("armed", true);
            if (t.inputChannel != 0)
                trackObj->setProperty("inputChannel", t.inputChannel);
            if (!t.inputStereo)
                trackObj->setProperty("inputStereo", false);
            if (!t.midiInputDeviceId.empty())
                trackObj->setProperty("midiInputDeviceId", juce::String(t.midiInputDeviceId));
            if (t.midiInputChannel != 0)
                trackObj->setProperty("midiInputChannel", t.midiInputChannel);
            if (t.midiOutputChannel != 0)
                trackObj->setProperty("midiOutputChannel", t.midiOutputChannel);
            if (t.instrumentTargetTrack >= 0)
                trackObj->setProperty("instrumentTargetTrack", t.instrumentTargetTrack);
            if (!t.midiMonitor)
                trackObj->setProperty("midiMonitor", false);
            if (t.drumMode)
                trackObj->setProperty("drumMode", true);
            if (t.instrument.has_value())
                trackObj->setProperty("instrument", serializePluginSlot(*t.instrument));
            if (t.fxSend > 0.0f)
                trackObj->setProperty("fxSend", t.fxSend);
            if (t.visibleEnvelope != TrackEnvelopeType::None)
                trackObj->setProperty("visibleEnvelope", static_cast<int>(t.visibleEnvelope));
            if (t.sampleId.isValid())
                trackObj->setProperty("sampleId", static_cast<juce::int64>(t.sampleId.value));
            if (t.kindOverride.has_value())
                trackObj->setProperty("kindOverride", kindToString(*t.kindOverride));
            if (t.colorArgb != 0)
                trackObj->setProperty("colorArgb", static_cast<juce::int64>(t.colorArgb));
            if (t.latencySamples > 0)
                trackObj->setProperty("latencySamples", t.latencySamples);
            if (t.outputBus >= 0)
                trackObj->setProperty("outputBus", t.outputBus);
            if (t.folderId > 0)
                trackObj->setProperty("folderId", t.folderId);
            if (!t.volumeAutomation.empty())
                trackObj->setProperty("volumeAutomation", serializeEnvelope(t.volumeAutomation));
            if (!t.panAutomation.empty())
                trackObj->setProperty("panAutomation", serializeEnvelope(t.panAutomation));
            if (!t.fxAutomation.empty())
                trackObj->setProperty("fxAutomation", serializeEnvelope(t.fxAutomation));
            if (!t.fxChain.empty())
                trackObj->setProperty("fxChain", serializeFxChain(t.fxChain));

            juce::Array<juce::var> clipList;
            for (const auto& c : t.clips)
            {
                juce::DynamicObject::Ptr clipObj = new juce::DynamicObject();
                clipObj->setProperty("id", static_cast<juce::int64>(c.id.value));
                clipObj->setProperty("sampleId", static_cast<juce::int64>(c.sampleId.value));
                clipObj->setProperty("startStep", c.startStep);
                if (c.lengthSteps > 0.0)
                    clipObj->setProperty("lengthSteps", c.lengthSteps);
                if (c.offsetSteps > 0.0)
                    clipObj->setProperty("offsetSteps", c.offsetSteps);
                if (c.gain != 1.0f)
                    clipObj->setProperty("gain", c.gain);
                if (c.fadeInSteps > 0.0f)
                    clipObj->setProperty("fadeInSteps", c.fadeInSteps);
                if (c.fadeOutSteps > 0.0f)
                    clipObj->setProperty("fadeOutSteps", c.fadeOutSteps);
                if (c.reversed)
                    clipObj->setProperty("reversed", true);
                if (c.transposeSemitones != 0)
                    clipObj->setProperty("transposeSemitones", c.transposeSemitones);
                if (!c.volumeEnvelope.empty())
                    clipObj->setProperty("volumeEnvelope", serializeEnvelope(c.volumeEnvelope));
                if (!c.panEnvelope.empty())
                    clipObj->setProperty("panEnvelope", serializeEnvelope(c.panEnvelope));
                if (!c.fxChain.empty())
                    clipObj->setProperty("fxChain", serializeFxChain(c.fxChain));
                if (!c.midiNotes.empty())
                    clipObj->setProperty("midiNotes", serializeMidiNotes(c.midiNotes));
                if (!c.midiCC.empty())
                    clipObj->setProperty("midiCC", serializeMidiCC(c.midiCC));
                clipList.add(clipObj.get());
            }
            trackObj->setProperty("clips", clipList);
            trackList.add(trackObj.get());
        }
        patObj->setProperty("tracks", trackList);
        if (!p.folders.empty())
        {
            juce::Array<juce::var> folderList;
            for (const auto& f : p.folders)
            {
                juce::DynamicObject::Ptr fObj = new juce::DynamicObject();
                fObj->setProperty("id", f.id);
                fObj->setProperty("name", juce::String(f.name));
                fObj->setProperty("collapsed", f.collapsed);
                if (f.colorArgb != 0)
                    fObj->setProperty("colorArgb", static_cast<juce::int64>(f.colorArgb));
                folderList.add(fObj.get());
            }
            patObj->setProperty("folders", folderList);
        }
        if (!p.buses.empty())
        {
            juce::Array<juce::var> busList;
            for (const auto& b : p.buses)
            {
                juce::DynamicObject::Ptr bObj = new juce::DynamicObject();
                bObj->setProperty("name", juce::String(b.name));
                bObj->setProperty("volume", b.mix.volume);
                bObj->setProperty("pan", b.mix.pan);
                bObj->setProperty("muted", b.muted);
                bObj->setProperty("solo", b.solo);
                if (b.colorArgb != 0)
                    bObj->setProperty("colorArgb", static_cast<juce::int64>(b.colorArgb));
                if (b.latencySamples > 0)
                    bObj->setProperty("latencySamples", b.latencySamples);
                if (!b.fxChain.empty())
                    bObj->setProperty("fxChain", serializeFxChain(b.fxChain));
                busList.add(bObj.get());
            }
            patObj->setProperty("buses", busList);
        }
        if (!p.masterVolumeAutomation.empty())
            patObj->setProperty("masterVolumeAutomation", serializeEnvelope(p.masterVolumeAutomation));
        if (!p.masterFxChain.empty())
            patObj->setProperty("masterFxChain", serializeFxChain(p.masterFxChain));
        if (!p.markers.empty())
        {
            juce::Array<juce::var> markerList;
            for (const auto& m : p.markers)
            {
                juce::DynamicObject::Ptr mObj = new juce::DynamicObject();
                mObj->setProperty("id", m.id);
                mObj->setProperty("step", m.step);
                mObj->setProperty("name", juce::String(m.name));
                markerList.add(mObj.get());
            }
            patObj->setProperty("markers", markerList);
        }
        patternList.add(patObj.get());
    }
    root->setProperty("patterns", patternList);

    // 3. Arrangement
    juce::Array<juce::var> arrangerList;
    for (int t = 0; t < kArrangerTracks; ++t)
    {
        const auto& at = song.arrangement()[static_cast<std::size_t>(t)];
        juce::DynamicObject::Ptr arrTrackObj = new juce::DynamicObject();
        arrTrackObj->setProperty("name", juce::String(at.name));
        if (at.patternId.isValid())
            arrTrackObj->setProperty("patternId", static_cast<juce::int64>(at.patternId.value));
        arrTrackObj->setProperty("volume", at.mix.volume);
        arrTrackObj->setProperty("pan", at.mix.pan);
        arrTrackObj->setProperty("muted", at.muted);
        arrTrackObj->setProperty("solo", at.solo);

        juce::Array<juce::var> blockList;
        for (const auto& b : at.blocks)
        {
            juce::DynamicObject::Ptr blockObj = new juce::DynamicObject();
            blockObj->setProperty("id", static_cast<juce::int64>(b.id.value));
            blockObj->setProperty("patternId", static_cast<juce::int64>(b.patternId.value));
            blockObj->setProperty("startBar", b.startBar);
            blockList.add(blockObj.get());
        }
        arrTrackObj->setProperty("blocks", blockList);
        arrangerList.add(arrTrackObj.get());
    }
    root->setProperty("arrangement", arrangerList);

    const auto jsonString = juce::JSON::toString(juce::var(root.get()));
    const auto projectFile = projectFilePath(projectDir);
    juce::File jFile(juce::String::fromUTF8(projectFile.string().c_str()));
    if (!jFile.replaceWithText(jsonString))
        return false;

    // Clean up legacy project.trami if we migrated to <FolderName>.trami
    const auto legacyFile = projectDir / "project.trami";
    if (legacyFile != projectFile)
    {
        std::error_code rmEc;
        if (std::filesystem::exists(legacyFile, rmEc))
            std::filesystem::remove(legacyFile, rmEc);
    }
    return true;
}

std::filesystem::path ProjectSerializer::projectFilePath(const std::filesystem::path& projectDir)
{
    std::string stem = projectDir.filename().string();
    if (stem.empty())
        stem = "project";
    return projectDir / (stem + ".trami");
}

std::filesystem::path ProjectSerializer::resolveProjectFile(const std::filesystem::path& path)
{
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec))
        return path;
    if (!std::filesystem::is_directory(path, ec))
        return {};

    // 1. Canonical <FolderName>/<FolderName>.trami
    const auto named = projectFilePath(path);
    if (std::filesystem::is_regular_file(named, ec))
        return named;

    // 2. Legacy <FolderName>/project.trami
    const auto legacy = path / "project.trami";
    if (std::filesystem::is_regular_file(legacy, ec))
        return legacy;

    // 3. Fallback: first .trami file inside the directory
    for (const auto& entry : std::filesystem::directory_iterator(path, ec))
    {
        if (ec)
            break;
        if (entry.is_regular_file(ec) && entry.path().extension() == ".trami")
            return entry.path();
    }
    return {};
}

std::optional<std::filesystem::path> ProjectSerializer::renameProject(const std::filesystem::path& currentDir,
                                                                      const std::string& newName)
{
    const auto cleanName = juce::File::createLegalFileName(juce::String::fromUTF8(newName.c_str()).trim()).toStdString();
    if (cleanName.empty() || cleanName == "." || cleanName == "..")
        return std::nullopt;

    std::error_code ec;
    if (!std::filesystem::is_directory(currentDir, ec))
        return std::nullopt;

    const auto oldFile = resolveProjectFile(currentDir);
    const auto newDir = currentDir.parent_path() / cleanName;

    if (newDir != currentDir)
    {
        if (std::filesystem::exists(newDir, ec))
            return std::nullopt;
        std::filesystem::rename(currentDir, newDir, ec);
        if (ec)
            return std::nullopt;
    }

    const auto targetFile = projectFilePath(newDir);
    if (!oldFile.empty())
    {
        const auto movedOldFile = newDir / oldFile.filename();
        if (movedOldFile != targetFile && std::filesystem::is_regular_file(movedOldFile, ec))
        {
            std::filesystem::rename(movedOldFile, targetFile, ec);
            if (ec)
                return std::nullopt;
        }
    }

    return newDir;
}

std::optional<Song> ProjectSerializer::loadProject(const std::filesystem::path& projectDir,
                                                   StretchCache& stretchCache, SampleImporter& importer,
                                                   double sampleRate)
{
    const auto projectFile = resolveProjectFile(projectDir);
    if (projectFile.empty())
        return std::nullopt;
    const auto baseDir = projectFile.parent_path();

    const juce::File jFile(juce::String::fromUTF8(projectFile.string().c_str()));
    if (!jFile.existsAsFile())
        return std::nullopt;

    const auto json = juce::JSON::parse(jFile);
    if (!json.isObject())
        return std::nullopt;

    Song song;
    song.setBpm(json.getProperty("bpm", 120.0));
    if (json.hasProperty("groovePreset"))
    {
        const int gp = static_cast<int>(json.getProperty("groovePreset", 0));
        if (gp >= 0 && gp < static_cast<int>(GroovePreset::Count))
            song.setGroovePreset(static_cast<GroovePreset>(gp));
    }
    song.setSwing(json.getProperty("swing", song.swing()));
    if (json.hasProperty("autoCrossfade"))
        song.setAutoCrossfadeEnabled(static_cast<bool>(json.getProperty("autoCrossfade", true)));
    if (json.hasProperty("envelopeLock"))
        song.setEnvelopeLockEnabled(static_cast<bool>(json.getProperty("envelopeLock", true)));
    if (json.hasProperty("rippleEdit"))
        song.setRippleEditEnabled(static_cast<bool>(json.getProperty("rippleEdit", false)));
    if (json.hasProperty("pdcEnabled"))
        song.setPdcEnabled(static_cast<bool>(json.getProperty("pdcEnabled", true)));
    if (json.hasProperty("projectLatencySamples"))
        song.setProjectLatencySamples(static_cast<int>(json.getProperty("projectLatencySamples", 0)));
    song.setMasterVolume(static_cast<float>(json.getProperty("masterVolume", 1.0f)));
    if (json.hasProperty("projectRootNote"))
        song.setProjectRootNote(static_cast<int>(json.getProperty("projectRootNote", -1)));
    song.setTimeSignature(static_cast<int>(json.getProperty("timeSigNumerator", 4)),
                          static_cast<int>(json.getProperty("timeSigDenominator", 4)));
    stretchCache.clear();

    const float pzx = static_cast<float>(json.getProperty("patternZoomX", 1.0));
    const float pzy = static_cast<float>(json.getProperty("patternZoomY", 1.0));
    song.setPatternZoom(pzx > 0.05f ? pzx : 1.0f, pzy > 0.05f ? pzy : 1.0f);

    const float azx = static_cast<float>(json.getProperty("arrangerZoomX", 1.0));
    const float azy = static_cast<float>(json.getProperty("arrangerZoomY", 1.0));
    song.setArrangerZoom(azx > 0.05f ? azx : 1.0f, azy > 0.05f ? azy : 1.0f);

    if (json.hasProperty("loopEnabled"))
        song.setLoopEnabled(static_cast<bool>(json.getProperty("loopEnabled", true)));
    if (json.hasProperty("loopStartStep") && json.hasProperty("loopEndStep"))
    {
        song.setLoopRange(static_cast<int>(json.getProperty("loopStartStep", 0)),
                          static_cast<int>(json.getProperty("loopEndStep", -1)));
    }

    std::unordered_map<std::uint32_t, SampleId> sampleIdMap;
    std::unordered_map<std::uint32_t, PatternId> patternIdMap;

    // 1. Load Samples
    if (const auto* samplesVar = json["samples"].getArray())
    {
        for (const auto& sVar : *samplesVar)
        {
            const auto oldId = static_cast<std::uint32_t>(static_cast<juce::int64>(sVar["id"]));
            Sample s;
            s.name = sVar["name"].toString().toStdString();
            s.fileName = sVar["fileName"].toString().toStdString();
            s.durationSeconds = sVar["durationSeconds"];
            s.kind = kindFromString(sVar["kind"].toString());
            s.loopBars = std::max(1, static_cast<int>(sVar["loopBars"]));
            if (sVar.hasProperty("loopBeats"))
                s.loopBeats = static_cast<double>(sVar["loopBeats"]);
            if (sVar.hasProperty("rootNote"))
                s.rootNote = static_cast<int>(sVar["rootNote"]);
            if (sVar.hasProperty("acidBpm"))
                s.acidBpm = static_cast<double>(sVar["acidBpm"]);
            if (sVar.hasProperty("missing"))
                s.missing = static_cast<bool>(sVar["missing"]);
            if (const auto* smArr = sVar["stretchMarkers"].getArray())
            {
                for (const auto& mv : *smArr)
                    s.stretchMarkers.push_back(static_cast<double>(mv));
            }
            if (sVar.hasProperty("author"))
                s.author = sVar["author"].toString().toStdString();
            if (sVar.hasProperty("copyright"))
                s.copyright = sVar["copyright"].toString().toStdString();
            if (sVar.hasProperty("comments"))
                s.comments = sVar["comments"].toString().toStdString();

            // Load decoded audio into stretchCache (check samples/ subfolder first, then project directory)
            if (sVar.hasProperty("sourcePath"))
                s.sourcePath = sVar["sourcePath"].toString().toStdString();

            std::filesystem::path sampleFilePath = baseDir / "samples" / s.fileName;
            std::error_code ec;
            bool usingExternal = false;
            if (!std::filesystem::exists(sampleFilePath, ec))
            {
                const auto altPath = baseDir / s.fileName;
                if (std::filesystem::exists(altPath, ec))
                {
                    sampleFilePath = altPath;
                }
                else if (!s.sourcePath.empty())
                {
                    const std::filesystem::path extPath(s.sourcePath);
                    if (std::filesystem::is_regular_file(extPath, ec))
                    {
                        sampleFilePath = extPath;
                        usingExternal = true;
                    }
                }
            }

            std::optional<AudioData> audioOpt;

            // Detect and auto-repair legacy .trami projects where 48kHz (or device-rate) samples were saved with a 44.1kHz WAV header
            if (!usingExternal && s.durationSeconds > 0.05 && std::filesystem::exists(sampleFilePath, ec))
            {
                juce::File jSampleFile(juce::String::fromUTF8(sampleFilePath.string().c_str()));
                juce::WavAudioFormat wavFmt;
                std::unique_ptr<juce::AudioFormatReader> reader(
                    wavFmt.createReaderFor(jSampleFile.createInputStream().release(), true));
                if (reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 0.0)
                {
                    const double headerDur = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
                    const double impliedRate = static_cast<double>(reader->lengthInSamples) / s.durationSeconds;
                    double snappedImpliedRate = impliedRate;
                    for (double stdRate : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0})
                    {
                        if (std::abs(impliedRate - stdRate) < stdRate * 0.01)
                        {
                            snappedImpliedRate = stdRate;
                            break;
                        }
                    }

                    if (std::abs(headerDur - s.durationSeconds) > s.durationSeconds * 0.03 &&
                        std::abs(snappedImpliedRate - reader->sampleRate) > 1000.0 &&
                        std::abs(static_cast<double>(reader->lengthInSamples) / snappedImpliedRate - s.durationSeconds) <
                            s.durationSeconds * 0.015)
                    {
                        // Check if an untouched original WAV exists in baseDir / s.fileName
                        const auto origInParent = baseDir / s.fileName;
                        if (origInParent != sampleFilePath && std::filesystem::exists(origInParent, ec))
                        {
                            audioOpt = importer.loadAudioData(origInParent, sampleRate);
                        }

                        if (!audioOpt.has_value())
                        {
                            // Read the raw frames at their true implied sample rate (snappedImpliedRate) without double-resampling
                            const int numCh = std::min(2, static_cast<int>(reader->numChannels));
                            const int srcLen = static_cast<int>(reader->lengthInSamples);
                            juce::AudioBuffer<float> tempBuf(numCh, srcLen);
                            reader->read(&tempBuf, 0, srcLen, 0, true, numCh > 1);
                            reader.reset();

                            AudioData recovered;
                            recovered.channels.resize(static_cast<std::size_t>(numCh));
                            if (std::abs(snappedImpliedRate - sampleRate) < 1.0)
                            {
                                for (int ch = 0; ch < numCh; ++ch)
                                {
                                    const float* src = tempBuf.getReadPointer(ch);
                                    recovered.channels[static_cast<std::size_t>(ch)].assign(src, src + srcLen);
                                }
                            }
                            else
                            {
                                const double ratio = snappedImpliedRate / sampleRate;
                                const int destLen = static_cast<int>(std::round(static_cast<double>(srcLen) / ratio));
                                for (int ch = 0; ch < numCh; ++ch)
                                {
                                    auto& dest = recovered.channels[static_cast<std::size_t>(ch)];
                                    dest.resize(static_cast<std::size_t>(destLen));
                                    juce::LagrangeInterpolator interp;
                                    interp.process(ratio, tempBuf.getReadPointer(ch), dest.data(), destLen);
                                }
                            }
                            audioOpt = std::move(recovered);
                        }
                        else
                        {
                            reader.reset();
                        }

                        // Permanently repair the WAV header on disk in samples/
                        if (audioOpt.has_value())
                            writeWavFile(sampleFilePath, *audioOpt, sampleRate);
                    }
                }
            }

            if (!audioOpt.has_value())
                audioOpt = importer.loadAudioData(sampleFilePath, sampleRate);
            s.missing = !audioOpt.has_value();

            const auto newId = song.addSample(s);
            sampleIdMap[oldId] = newId;

            if (audioOpt.has_value())
                stretchCache.setRawAudio(newId, std::make_shared<const AudioData>(std::move(*audioOpt)));
        }
    }

    // 2. Load Patterns
    if (const auto* patternsVar = json["patterns"].getArray())
    {
        for (const auto& pVar : *patternsVar)
        {
            const auto oldPatId = static_cast<std::uint32_t>(static_cast<juce::int64>(pVar["id"]));
            const auto name = pVar["name"].toString().toStdString();
            const int lengthBars = std::max(1, static_cast<int>(pVar["lengthBars"]));

            const auto newPatId = song.addPattern(name, lengthBars);
            patternIdMap[oldPatId] = newPatId;

            if (const auto* tracksVar = pVar["tracks"].getArray())
            {
                int trackIdx = 0;
                for (const auto& tVar : *tracksVar)
                {
                    if (trackIdx >= kTracksPerPattern)
                        break;

                    if (Pattern* pat = song.findPattern(newPatId))
                    {
                        if (trackIdx >= static_cast<int>(pat->tracks.size()))
                            pat->tracks.resize(static_cast<std::size_t>(trackIdx + 1));
                        auto& trk = pat->tracks[static_cast<std::size_t>(trackIdx)];
                        if (tVar.hasProperty("name"))
                            trk.name = tVar["name"].toString().toStdString();
                        if (tVar.getProperty("trackType", "audio").toString() == "midi")
                            trk.type = TrackType::Midi;
                        trk.mix.volume = static_cast<float>(tVar.getProperty("volume", 1.0f));
                        trk.mix.pan = static_cast<float>(tVar.getProperty("pan", 0.0f));
                        trk.muted = tVar.getProperty("muted", false);
                        trk.solo = tVar.getProperty("solo", false);
                        trk.armed = tVar.getProperty("armed", false);
                        if (tVar.hasProperty("inputChannel"))
                            trk.inputChannel = std::clamp(static_cast<int>(tVar.getProperty("inputChannel", 0)), 0, 31);
                        if (tVar.hasProperty("inputStereo"))
                            trk.inputStereo = static_cast<bool>(tVar.getProperty("inputStereo", true));
                        if (tVar.hasProperty("midiInputDeviceId"))
                            trk.midiInputDeviceId = tVar["midiInputDeviceId"].toString().toStdString();
                        if (tVar.hasProperty("midiInputChannel"))
                            trk.midiInputChannel = std::clamp(static_cast<int>(tVar.getProperty("midiInputChannel", 0)), 0, 16);
                        if (tVar.hasProperty("midiOutputChannel"))
                            trk.midiOutputChannel = std::clamp(static_cast<int>(tVar.getProperty("midiOutputChannel", 0)), 0, 16);
                        if (tVar.hasProperty("instrumentTargetTrack"))
                            trk.instrumentTargetTrack = static_cast<int>(tVar.getProperty("instrumentTargetTrack", -1));
                        if (tVar.hasProperty("midiMonitor"))
                            trk.midiMonitor = static_cast<bool>(tVar.getProperty("midiMonitor", true));
                        if (tVar.hasProperty("drumMode"))
                            trk.drumMode = static_cast<bool>(tVar.getProperty("drumMode", false));
                        if (tVar.hasProperty("instrument"))
                            trk.instrument = deserializePluginSlot(tVar["instrument"]);
                        trk.fxSend = static_cast<float>(tVar.getProperty("fxSend", 0.0f));
                        if (tVar.hasProperty("visibleEnvelope"))
                        {
                            const int ve = static_cast<int>(tVar.getProperty("visibleEnvelope", 0));
                            if (ve == 1) trk.visibleEnvelope = TrackEnvelopeType::Volume;
                            else if (ve == 2) trk.visibleEnvelope = TrackEnvelopeType::Pan;
                            else if (ve == 3) trk.visibleEnvelope = TrackEnvelopeType::FxSend;
                        }
                        if (tVar.hasProperty("sampleId"))
                        {
                            const auto oldSid = static_cast<std::uint32_t>(static_cast<juce::int64>(tVar["sampleId"]));
                            if (sampleIdMap.contains(oldSid))
                                trk.sampleId = sampleIdMap[oldSid];
                        }
                        if (tVar.hasProperty("kindOverride"))
                            trk.kindOverride = kindFromString(tVar["kindOverride"].toString());
                        if (tVar.hasProperty("colorArgb"))
                            trk.colorArgb = static_cast<std::uint32_t>(static_cast<juce::int64>(tVar["colorArgb"]));
                        if (tVar.hasProperty("latencySamples"))
                            trk.latencySamples = std::max(0, static_cast<int>(tVar["latencySamples"]));
                        if (tVar.hasProperty("outputBus"))
                            trk.outputBus = static_cast<int>(tVar["outputBus"]);
                        if (tVar.hasProperty("folderId"))
                            trk.folderId = std::max(0, static_cast<int>(tVar["folderId"]));
                        if (tVar.hasProperty("volumeAutomation"))
                            trk.volumeAutomation = deserializeEnvelope(tVar["volumeAutomation"]);
                        if (tVar.hasProperty("panAutomation"))
                            trk.panAutomation = deserializeEnvelope(tVar["panAutomation"]);
                        if (tVar.hasProperty("fxAutomation"))
                            trk.fxAutomation = deserializeEnvelope(tVar["fxAutomation"]);
                        if (tVar.hasProperty("fxChain"))
                            trk.fxChain = deserializeFxChain(tVar["fxChain"]);
                    }

                    if (const auto* clipsVar = tVar["clips"].getArray())
                    {
                        for (const auto& cVar : *clipsVar)
                        {
                            const auto oldSampleId =
                                static_cast<std::uint32_t>(static_cast<juce::int64>(cVar["sampleId"]));
                            const double startStep = static_cast<double>(cVar.getProperty("startStep", 0.0));
                            const double lengthSteps = static_cast<double>(cVar.getProperty("lengthSteps", 0.0));
                            const double offsetSteps = static_cast<double>(cVar.getProperty("offsetSteps", 0.0));

                            const bool isMidiTrack = (song.findPattern(newPatId) != nullptr &&
                                                      trackIdx < static_cast<int>(song.findPattern(newPatId)->tracks.size()) &&
                                                      song.findPattern(newPatId)->tracks[static_cast<std::size_t>(trackIdx)].isMidi());

                            if (isMidiTrack)
                            {
                                if (auto placedClipId = song.placeMidiClip(newPatId, trackIdx, startStep, lengthSteps))
                                {
                                    if (offsetSteps > 0.0)
                                        song.resizeClip(newPatId, *placedClipId, startStep,
                                                        lengthSteps > 0.0 ? lengthSteps : static_cast<double>(song.stepsPerBar()),
                                                        offsetSteps);
                                    if (cVar.hasProperty("midiNotes"))
                                        song.setClipMidiNotes(newPatId, *placedClipId, deserializeMidiNotes(cVar["midiNotes"]));
                                    if (cVar.hasProperty("midiCC"))
                                        song.setClipMidiCC(newPatId, *placedClipId, deserializeMidiCC(cVar["midiCC"]));
                                    const float gain = static_cast<float>(cVar.getProperty("gain", 1.0f));
                                    const float fadeIn = static_cast<float>(cVar.getProperty("fadeInSteps", 0.0f));
                                    const float fadeOut = static_cast<float>(cVar.getProperty("fadeOutSteps", 0.0f));
                                    if (gain != 1.0f || fadeIn > 0.0f || fadeOut > 0.0f)
                                        song.setClipEnvelope(newPatId, *placedClipId, gain, fadeIn, fadeOut);
                                    const int transpose = static_cast<int>(cVar.getProperty("transposeSemitones", 0));
                                    if (transpose != 0)
                                        song.setClipTranspose(newPatId, *placedClipId, transpose);
                                    if (cVar.hasProperty("volumeEnvelope"))
                                        song.setClipVolumeEnvelope(newPatId, *placedClipId, deserializeEnvelope(cVar["volumeEnvelope"]));
                                    if (cVar.hasProperty("panEnvelope"))
                                        song.setClipPanEnvelope(newPatId, *placedClipId, deserializeEnvelope(cVar["panEnvelope"]));
                                    if (cVar.hasProperty("fxChain"))
                                        song.setClipFxChain(newPatId, *placedClipId, deserializeFxChain(cVar["fxChain"]));
                                }
                            }
                            else if (sampleIdMap.contains(oldSampleId))
                            {
                                if (auto placedClipId = song.placeClip(newPatId, trackIdx, sampleIdMap[oldSampleId], startStep, lengthSteps, offsetSteps))
                                {
                                    // Set reversed flag BEFORE envelopes/fades so loading does not re-flip serialized curves
                                    if (static_cast<bool>(cVar.getProperty("reversed", false)))
                                        song.setClipReversed(newPatId, *placedClipId, true);
                                    const float gain = static_cast<float>(cVar.getProperty("gain", 1.0f));
                                    const float fadeIn = static_cast<float>(cVar.getProperty("fadeInSteps", 0.0f));
                                    const float fadeOut = static_cast<float>(cVar.getProperty("fadeOutSteps", 0.0f));
                                    if (gain != 1.0f || fadeIn > 0.0f || fadeOut > 0.0f)
                                        song.setClipEnvelope(newPatId, *placedClipId, gain, fadeIn, fadeOut);
                                    const int transpose = static_cast<int>(cVar.getProperty("transposeSemitones", 0));
                                    if (transpose != 0)
                                        song.setClipTranspose(newPatId, *placedClipId, transpose);
                                    if (cVar.hasProperty("volumeEnvelope"))
                                        song.setClipVolumeEnvelope(newPatId, *placedClipId, deserializeEnvelope(cVar["volumeEnvelope"]));
                                    if (cVar.hasProperty("panEnvelope"))
                                        song.setClipPanEnvelope(newPatId, *placedClipId, deserializeEnvelope(cVar["panEnvelope"]));
                                    if (cVar.hasProperty("fxChain"))
                                        song.setClipFxChain(newPatId, *placedClipId, deserializeFxChain(cVar["fxChain"]));
                                }
                            }
                        }
                    }
                    ++trackIdx;
                }
            }

            if (Pattern* pat = song.findPattern(newPatId))
            {
                if (const auto* foldersVar = pVar["folders"].getArray())
                {
                    pat->folders.clear();
                    for (const auto& fVar : *foldersVar)
                    {
                        TrackFolder f;
                        f.id = static_cast<int>(fVar.getProperty("id", 0));
                        f.name = fVar.getProperty("name", "Folder").toString().toStdString();
                        f.collapsed = static_cast<bool>(fVar.getProperty("collapsed", false));
                        if (fVar.hasProperty("colorArgb"))
                            f.colorArgb = static_cast<std::uint32_t>(static_cast<juce::int64>(fVar["colorArgb"]));
                        if (f.id > 0)
                            pat->folders.push_back(std::move(f));
                    }
                    // Clear any dangling track folderId references
                    for (auto& trk : pat->tracks)
                    {
                        if (trk.folderId > 0 && pat->findFolder(trk.folderId) == nullptr)
                            trk.folderId = 0;
                    }
                }
                if (const auto* busesVar = pVar["buses"].getArray())
                {
                    pat->buses.clear();
                    for (const auto& bVar : *busesVar)
                    {
                        if (static_cast<int>(pat->buses.size()) >= kMaxBuses)
                            break;
                        BusChannel b;
                        b.name = bVar.getProperty("name", "Bus").toString().toStdString();
                        b.mix.volume = std::clamp(static_cast<float>(bVar.getProperty("volume", 1.0f)), 0.0f, 2.0f);
                        b.mix.pan = std::clamp(static_cast<float>(bVar.getProperty("pan", 0.0f)), -1.0f, 1.0f);
                        b.muted = static_cast<bool>(bVar.getProperty("muted", false));
                        b.solo = static_cast<bool>(bVar.getProperty("solo", false));
                        if (bVar.hasProperty("colorArgb"))
                            b.colorArgb = static_cast<std::uint32_t>(static_cast<juce::int64>(bVar["colorArgb"]));
                        if (bVar.hasProperty("latencySamples"))
                            b.latencySamples = std::max(0, static_cast<int>(bVar["latencySamples"]));
                        if (bVar.hasProperty("fxChain"))
                            b.fxChain = deserializeFxChain(bVar["fxChain"]);
                        pat->buses.push_back(std::move(b));
                    }
                    // Clamp any out-of-range track outputBus references
                    for (auto& trk : pat->tracks)
                    {
                        if (trk.outputBus >= static_cast<int>(pat->buses.size()))
                            trk.outputBus = -1;
                    }
                }
                if (pVar.hasProperty("masterVolumeAutomation"))
                    pat->masterVolumeAutomation = deserializeEnvelope(pVar["masterVolumeAutomation"]);
                if (pVar.hasProperty("masterFxChain"))
                    pat->masterFxChain = deserializeFxChain(pVar["masterFxChain"]);
            }

            if (const auto* markersVar = pVar["markers"].getArray())
            {
                for (const auto& mVar : *markersVar)
                {
                    const double step = static_cast<double>(mVar.getProperty("step", 0.0));
                    const std::string mName = mVar.getProperty("name", "Marker").toString().toStdString();
                    song.addMarker(newPatId, step, mName);
                }
            }
        }
    }

    // 3. Load Arrangement
    if (const auto* arrangerVar = json["arrangement"].getArray())
    {
        int arrTrackIdx = 0;
        for (const auto& atVar : *arrangerVar)
        {
            if (arrTrackIdx >= kArrangerTracks)
                break;

            if (auto* track = song.arrangerTrack(arrTrackIdx))
            {
                track->name = atVar.getProperty("name", "").toString().toStdString();
                if (atVar.hasProperty("patternId"))
                    track->patternId = PatternId{static_cast<std::uint32_t>(static_cast<juce::int64>(atVar.getProperty("patternId", 0)))};
                track->mix.volume = static_cast<float>(atVar.getProperty("volume", 1.0f));
                track->mix.pan = static_cast<float>(atVar.getProperty("pan", 0.0f));
                track->muted = atVar.getProperty("muted", false);
                track->solo = atVar.getProperty("solo", false);
            }

            if (const auto* blocksVar = atVar["blocks"].getArray())
            {
                for (const auto& bVar : *blocksVar)
                {
                    const auto oldPatId = static_cast<std::uint32_t>(static_cast<juce::int64>(bVar["patternId"]));
                    const int startBar = bVar["startBar"];

                    if (patternIdMap.contains(oldPatId))
                    {
                        song.placeBlock(arrTrackIdx, patternIdMap[oldPatId], startBar);
                    }
                }
            }
            ++arrTrackIdx;
        }
    }

    return song;
}

bool ProjectSerializer::exportPortableArchive(const Song& song, const StretchCache& stretchCache,
                                              const std::filesystem::path& zipPath)
{
    std::error_code ec;
    const auto stem = zipPath.stem().string().empty() ? std::string("TramiLoopProject") : zipPath.stem().string();
    const auto stagingRoot =
        std::filesystem::temp_directory_path(ec) / ("trami_portable_" + std::to_string(juce::Time::getHighResolutionTicks()));
    const auto stagingDir = stagingRoot / stem;

    if (ec || !std::filesystem::create_directories(stagingDir, ec))
        return false;

    // Make a copy of the song where every loaded sample is owned by the bundle (sourcePath cleared)
    // so saveProject writes all audio into stagingDir/samples/ with zero external path dependencies.
    Song portableSong = song;
    std::set<std::string> usedNames;
    auto toLower = [](const std::string& s) {
        return juce::String::fromUTF8(s.c_str()).toLowerCase().toStdString();
    };
    for (const auto& s : portableSong.samples())
    {
        if (s.sourcePath.empty() && !s.fileName.empty())
            usedNames.insert(toLower(s.fileName));
    }

    for (const auto& sConst : song.samples())
    {
        if (Sample* s = portableSong.findSample(sConst.id))
        {
            if (!s->sourcePath.empty() && stretchCache.getRawAudio(s->id) != nullptr)
            {
                std::string fname = s->fileName.empty() ? (s->name + ".wav") : s->fileName;
                if (fname.size() < 4 || toLower(fname.substr(fname.size() - 4)) != ".wav")
                    fname += ".wav";
                std::string candidate = fname;
                int suffix = 2;
                while (usedNames.count(toLower(candidate)) > 0)
                {
                    const auto p = std::filesystem::path(fname);
                    candidate = p.stem().string() + "_" + std::to_string(suffix++) + p.extension().string();
                }
                usedNames.insert(toLower(candidate));
                s->fileName = candidate;
                s->sourcePath.clear();
            }
        }
    }

    const bool saved = saveProject(portableSong, stretchCache, stagingDir);
    if (!saved)
    {
        std::filesystem::remove_all(stagingRoot, ec);
        return false;
    }

    juce::ZipFile::Builder builder;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(stagingDir, ec))
    {
        if (ec || !entry.is_regular_file())
            continue;
        const auto rel = std::filesystem::relative(entry.path(), stagingDir, ec);
        if (ec)
            continue;
        const juce::File srcFile(juce::String::fromUTF8(entry.path().string().c_str()));
        const juce::String relPath = juce::String::fromUTF8(rel.generic_string().c_str());
        builder.addFile(srcFile, 6, relPath);
    }

    const juce::File outZip(juce::String::fromUTF8(zipPath.string().c_str()));
    outZip.getParentDirectory().createDirectory();
    outZip.deleteFile();
    bool ok = false;
    {
        juce::FileOutputStream outStream(outZip);
        if (outStream.openedOk())
            ok = builder.writeToStream(outStream, nullptr);
    }

    std::filesystem::remove_all(stagingRoot, ec);
    return ok;
}

std::optional<ProjectSerializer::PortableImportResult> ProjectSerializer::importPortableArchive(
    const std::filesystem::path& zipPath, const std::filesystem::path& extractDir, StretchCache& stretchCache,
    SampleImporter& importer, double sampleRate)
{
    const juce::File jZip(juce::String::fromUTF8(zipPath.string().c_str()));
    if (!jZip.existsAsFile())
        return std::nullopt;

    juce::ZipFile zip(jZip);
    if (zip.getNumEntries() == 0)
        return std::nullopt;

    std::error_code ec;
    std::filesystem::create_directories(extractDir, ec);
    if (ec)
        return std::nullopt;

    const juce::File jExtractDir(juce::String::fromUTF8(extractDir.string().c_str()));
    const auto res = zip.uncompressTo(jExtractDir, true);
    if (res.failed())
        return std::nullopt;

    // Locate the project directory (either extractDir itself or a single nested directory containing *.trami)
    std::filesystem::path resolvedDir = extractDir;
    if (resolveProjectFile(resolvedDir).empty())
    {
        for (const auto& entry : std::filesystem::directory_iterator(extractDir, ec))
        {
            if (entry.is_directory() && !resolveProjectFile(entry.path()).empty())
            {
                resolvedDir = entry.path();
                break;
            }
        }
    }

    if (resolveProjectFile(resolvedDir).empty())
        return std::nullopt;

    auto loaded = loadProject(resolvedDir, stretchCache, importer, sampleRate);
    if (!loaded.has_value())
        return std::nullopt;

    return PortableImportResult{std::move(*loaded), resolvedDir};
}

} // namespace trami
