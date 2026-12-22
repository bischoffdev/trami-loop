#include "engine/Sequencer.h"

#include "engine/SnapshotBuilder.h"
#include "engine/Synth.h"
#include "model/Timing.h"

#include <algorithm>
#include <cmath>

namespace trami
{

Sequencer::Sequencer(SnapshotExchange& exchange, double sampleRate)
    : exchange_(exchange)
    , sampleRate_(std::max(8000.0, sampleRate))
    , click_(synth::click(sampleRate, 1000.0))
    , accentClick_(synth::click(sampleRate, 1600.0))
    , scratch_(std::make_unique<ScratchBuffers>())
{
    for (int t = 0; t < kMaxTracks; ++t)
    {
        trackPeakL_[static_cast<std::size_t>(t)].store(0.0f, std::memory_order_relaxed);
        trackPeakR_[static_cast<std::size_t>(t)].store(0.0f, std::memory_order_relaxed);
    }
    for (int b = 0; b < kMaxBuses; ++b)
    {
        busPeakL_[static_cast<std::size_t>(b)].store(0.0f, std::memory_order_relaxed);
        busPeakR_[static_cast<std::size_t>(b)].store(0.0f, std::memory_order_relaxed);
    }
    resetTrackMix();
}

Sequencer::~Sequencer()
{
    delete pendingPreview_.exchange(nullptr);
    delete currentPreview_;
    currentPreview_ = nullptr;
    collectPreviewGarbage();

    delete current_;
    for (auto* s : retiringSnapshots_)
        delete s;
}

void Sequencer::setTrackMix(int track, float volume, float pan, bool muted, bool solo) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;
    trackMix_[static_cast<std::size_t>(track)].volume.store(volume, std::memory_order_relaxed);
    trackMix_[static_cast<std::size_t>(track)].pan.store(pan, std::memory_order_relaxed);
    trackMix_[static_cast<std::size_t>(track)].muted.store(muted, std::memory_order_relaxed);
    trackMix_[static_cast<std::size_t>(track)].solo.store(solo, std::memory_order_relaxed);

    bool any = false;
    for (int t = 0; t < kMaxTracks; ++t)
    {
        if (trackMix_[static_cast<std::size_t>(t)].solo.load(std::memory_order_relaxed))
        {
            any = true;
            break;
        }
    }
    anySolo_.store(any, std::memory_order_relaxed);
    updateAllVoiceGains();
}

void Sequencer::setTrackVolume(int track, float volume) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;
    trackMix_[static_cast<std::size_t>(track)].volume.store(volume, std::memory_order_relaxed);
    updateVoiceGainsForTrack(track);
}

void Sequencer::setTrackPan(int track, float pan) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;
    trackMix_[static_cast<std::size_t>(track)].pan.store(pan, std::memory_order_relaxed);
    updateVoiceGainsForTrack(track);
}

void Sequencer::setTrackMuted(int track, bool muted) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;
    trackMix_[static_cast<std::size_t>(track)].muted.store(muted, std::memory_order_relaxed);
    if (muted && trackMix_[static_cast<std::size_t>(track)].solo.load(std::memory_order_relaxed))
    {
        trackMix_[static_cast<std::size_t>(track)].solo.store(false, std::memory_order_relaxed);
        bool any = false;
        for (int t = 0; t < kMaxTracks; ++t)
        {
            if (trackMix_[static_cast<std::size_t>(t)].solo.load(std::memory_order_relaxed))
            {
                any = true;
                break;
            }
        }
        anySolo_.store(any, std::memory_order_relaxed);
    }
    updateAllVoiceGains();
}

void Sequencer::setTrackSolo(int track, bool solo) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;
    trackMix_[static_cast<std::size_t>(track)].solo.store(solo, std::memory_order_relaxed);
    if (solo)
        trackMix_[static_cast<std::size_t>(track)].muted.store(false, std::memory_order_relaxed);

    bool any = false;
    for (int t = 0; t < kMaxTracks; ++t)
    {
        if (trackMix_[static_cast<std::size_t>(t)].solo.load(std::memory_order_relaxed))
        {
            any = true;
            break;
        }
    }
    anySolo_.store(any, std::memory_order_relaxed);
    updateAllVoiceGains();
}

void Sequencer::setTrackOutputBus(int track, int busIndex) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;
    const int clamped = (busIndex >= 0 && busIndex < kMaxBuses) ? busIndex : -1;
    trackMix_[static_cast<std::size_t>(track)].outputBus.store(clamped, std::memory_order_relaxed);
    updateVoiceGainsForTrack(track);
}

void Sequencer::setBusCount(int count) noexcept
{
    busCount_.store(std::clamp(count, 0, kMaxBuses), std::memory_order_relaxed);
}

void Sequencer::setBusMix(int bus, float volume, float pan, bool muted, bool solo) noexcept
{
    if (bus < 0 || bus >= kMaxBuses)
        return;
    auto& bm = busMix_[static_cast<std::size_t>(bus)];
    bm.volume.store(std::clamp(volume, 0.0f, 2.0f), std::memory_order_relaxed);
    bm.pan.store(std::clamp(pan, -1.0f, 1.0f), std::memory_order_relaxed);
    bm.muted.store(muted, std::memory_order_relaxed);
    bm.solo.store(solo, std::memory_order_relaxed);

    bool anyBus = false;
    const int bc = busCount_.load(std::memory_order_relaxed);
    for (int b = 0; b < bc; ++b)
    {
        if (busMix_[static_cast<std::size_t>(b)].solo.load(std::memory_order_relaxed))
        {
            anyBus = true;
            break;
        }
    }
    anyBusSolo_.store(anyBus, std::memory_order_relaxed);
    updateAllVoiceGains();
}

void Sequencer::setBusVolume(int bus, float volume) noexcept
{
    if (bus < 0 || bus >= kMaxBuses)
        return;
    busMix_[static_cast<std::size_t>(bus)].volume.store(std::clamp(volume, 0.0f, 2.0f), std::memory_order_relaxed);
}

void Sequencer::setBusPan(int bus, float pan) noexcept
{
    if (bus < 0 || bus >= kMaxBuses)
        return;
    busMix_[static_cast<std::size_t>(bus)].pan.store(std::clamp(pan, -1.0f, 1.0f), std::memory_order_relaxed);
}

void Sequencer::setBusMuted(int bus, bool muted) noexcept
{
    if (bus < 0 || bus >= kMaxBuses)
        return;
    auto& bm = busMix_[static_cast<std::size_t>(bus)];
    bm.muted.store(muted, std::memory_order_relaxed);
    if (muted && bm.solo.load(std::memory_order_relaxed))
    {
        bm.solo.store(false, std::memory_order_relaxed);
        bool anyBus = false;
        const int bc = busCount_.load(std::memory_order_relaxed);
        for (int b = 0; b < bc; ++b)
        {
            if (busMix_[static_cast<std::size_t>(b)].solo.load(std::memory_order_relaxed))
            {
                anyBus = true;
                break;
            }
        }
        anyBusSolo_.store(anyBus, std::memory_order_relaxed);
    }
    updateAllVoiceGains();
}

void Sequencer::setBusSolo(int bus, bool solo) noexcept
{
    if (bus < 0 || bus >= kMaxBuses)
        return;
    auto& bm = busMix_[static_cast<std::size_t>(bus)];
    bm.solo.store(solo, std::memory_order_relaxed);
    if (solo)
        bm.muted.store(false, std::memory_order_relaxed);

    bool anyBus = false;
    const int bc = busCount_.load(std::memory_order_relaxed);
    for (int b = 0; b < bc; ++b)
    {
        if (busMix_[static_cast<std::size_t>(b)].solo.load(std::memory_order_relaxed))
        {
            anyBus = true;
            break;
        }
    }
    anyBusSolo_.store(anyBus, std::memory_order_relaxed);
    updateAllVoiceGains();
}

int Sequencer::busLatencySamples(int bus) const noexcept
{
    if (bus < 0 || bus >= kMaxBuses)
        return 0;
    const auto& bm = busMix_[static_cast<std::size_t>(bus)];
    const int manualLat = std::max(0, bm.manualLatencySamples.load(std::memory_order_relaxed));
    const int modelFxLat = std::max(0, bm.fxLatencySamples.load(std::memory_order_relaxed));
    const AudioPluginProcessor* proc = pluginProcessor_.load(std::memory_order_acquire);
    const int liveFxLat = (proc != nullptr) ? std::max(0, proc->busLatencySamples(bus)) : 0;
    return manualLat + std::max(modelFxLat, liveFxLat);
}

std::pair<float, float> Sequencer::busPeakLevels(int bus) const noexcept
{
    if (bus < 0 || bus >= kMaxBuses)
        return {0.0f, 0.0f};
    return {
        busPeakL_[static_cast<std::size_t>(bus)].load(std::memory_order_relaxed),
        busPeakR_[static_cast<std::size_t>(bus)].load(std::memory_order_relaxed)
    };
}

void Sequencer::resetTrackMix() noexcept
{
    for (int t = 0; t < kMaxTracks; ++t)
    {
        trackMix_[static_cast<std::size_t>(t)].volume.store(1.0f, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].pan.store(0.0f, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].muted.store(false, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].solo.store(false, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].manualLatencySamples.store(0, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].fxLatencySamples.store(0, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].maxClipLatencySamples.store(0, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].midiOutputChannel.store(0, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].instrumentTargetTrack.store(-1, std::memory_order_relaxed);
        trackMix_[static_cast<std::size_t>(t)].outputBus.store(-1, std::memory_order_relaxed);
    }
    for (int b = 0; b < kMaxBuses; ++b)
    {
        auto& bm = busMix_[static_cast<std::size_t>(b)];
        bm.volume.store(1.0f, std::memory_order_relaxed);
        bm.pan.store(0.0f, std::memory_order_relaxed);
        bm.muted.store(false, std::memory_order_relaxed);
        bm.solo.store(false, std::memory_order_relaxed);
        bm.manualLatencySamples.store(0, std::memory_order_relaxed);
        bm.fxLatencySamples.store(0, std::memory_order_relaxed);
    }
    busCount_.store(0, std::memory_order_relaxed);
    anySolo_.store(false, std::memory_order_relaxed);
    anyBusSolo_.store(false, std::memory_order_relaxed);
    if (scratch_ != nullptr)
        scratch_->clearAllPdc();
    updateAllVoiceGains();
}

void Sequencer::setTrackLatencySamples(int track, int latencySamples) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;
    trackMix_[static_cast<std::size_t>(track)].manualLatencySamples.store(std::max(0, latencySamples),
                                                                          std::memory_order_relaxed);
}

int Sequencer::trackLatencySamples(int track) const noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return 0;
    const auto& tm = trackMix_[static_cast<std::size_t>(track)];
    const int manualLat = std::max(0, tm.manualLatencySamples.load(std::memory_order_relaxed));
    const int modelFxLat = std::max(0, tm.fxLatencySamples.load(std::memory_order_relaxed));
    const int modelClipLat = std::max(0, tm.maxClipLatencySamples.load(std::memory_order_relaxed));
    const AudioPluginProcessor* proc = pluginProcessor_.load(std::memory_order_acquire);
    const int liveFxLat = (proc != nullptr) ? std::max(0, proc->trackLatencySamples(track)) : 0;
    const int outBus = tm.outputBus.load(std::memory_order_relaxed);
    const int busLat = (outBus >= 0 && outBus < busCount_.load(std::memory_order_relaxed))
                           ? busLatencySamples(outBus)
                           : 0;
    return manualLat + std::max(modelFxLat, liveFxLat) + modelClipLat + busLat;
}

int Sequencer::maxTrackLatencySamples() const noexcept
{
    const bool anySolo = anySolo_.load(std::memory_order_relaxed);
    int maxLat = 0;
    for (int t = 0; t < kMaxTracks; ++t)
    {
        const auto& tm = trackMix_[static_cast<std::size_t>(t)];
        const bool muted = tm.muted.load(std::memory_order_relaxed);
        const bool solo = tm.solo.load(std::memory_order_relaxed);
        if (muted || (anySolo && !solo))
            continue;
        maxLat = std::max(maxLat, trackLatencySamples(t));
    }
    return maxLat;
}

int Sequencer::trackCompensationSamples(int track) const noexcept
{
    if (!pdcEnabled_.load(std::memory_order_relaxed) || track < 0 || track >= kMaxTracks)
        return 0;
    const auto& tm = trackMix_[static_cast<std::size_t>(track)];
    const bool muted = tm.muted.load(std::memory_order_relaxed);
    const bool solo = tm.solo.load(std::memory_order_relaxed);
    const bool anySolo = anySolo_.load(std::memory_order_relaxed);
    if (muted || (anySolo && !solo))
        return 0;
    return std::max(0, maxTrackLatencySamples() - trackLatencySamples(track));
}

int Sequencer::totalLatencySamples() const noexcept
{
    const int projLat = std::max(0, projectLatencySamples_.load(std::memory_order_relaxed));
    if (!pdcEnabled_.load(std::memory_order_relaxed))
        return projLat;
    const AudioPluginProcessor* proc = pluginProcessor_.load(std::memory_order_acquire);
    const int liveMasterLat = (proc != nullptr) ? std::max(0, proc->masterLatencySamples()) : 0;
    const int masterLat = std::max(std::max(0, modelMasterLatencySamples_.load(std::memory_order_relaxed)), liveMasterLat);
    return maxTrackLatencySamples() + masterLat + projLat;
}

void Sequencer::setMasterVolume(float volume) noexcept
{
    masterVolume_.store(std::clamp(volume, 0.0f, 2.0f), std::memory_order_relaxed);
}

Sequencer::OutputLevels Sequencer::outputLevels() const noexcept
{
    return {
        outPeakL_.load(std::memory_order_relaxed),
        outPeakR_.load(std::memory_order_relaxed),
        outRmsL_.load(std::memory_order_relaxed),
        outRmsR_.load(std::memory_order_relaxed),
        outLufs_.load(std::memory_order_relaxed),
        clipOccurred_.load(std::memory_order_relaxed)
    };
}

void Sequencer::syncTrackMixFromSnapshot() noexcept
{
    if (current_ == nullptr)
        return;

    pdcEnabled_.store(current_->pdcEnabled, std::memory_order_relaxed);
    projectLatencySamples_.store(std::max(0, current_->projectLatencySamples), std::memory_order_relaxed);
    modelMasterLatencySamples_.store(std::max(0, current_->masterLatencySamples), std::memory_order_relaxed);

    if (!current_->hasTrackMixes)
        return;

    for (std::size_t t = 0; t < current_->trackMixes.size() && t < static_cast<std::size_t>(kMaxTracks); ++t)
    {
        const auto& m = current_->trackMixes[t];
        trackMix_[t].volume.store(m.volume, std::memory_order_relaxed);
        trackMix_[t].pan.store(m.pan, std::memory_order_relaxed);
        trackMix_[t].muted.store(m.muted, std::memory_order_relaxed);
        trackMix_[t].solo.store(m.solo, std::memory_order_relaxed);
        trackMix_[t].manualLatencySamples.store(m.manualLatencySamples, std::memory_order_relaxed);
        trackMix_[t].fxLatencySamples.store(m.fxLatencySamples, std::memory_order_relaxed);
        trackMix_[t].maxClipLatencySamples.store(m.maxClipLatencySamples, std::memory_order_relaxed);
        trackMix_[t].isMidi.store(m.isMidi, std::memory_order_relaxed);
        trackMix_[t].midiArmed.store(m.midiArmed, std::memory_order_relaxed);
        trackMix_[t].midiMonitor.store(m.midiMonitor, std::memory_order_relaxed);
        trackMix_[t].midiInputChannel.store(m.midiInputChannel, std::memory_order_relaxed);
        trackMix_[t].midiOutputChannel.store(m.midiOutputChannel, std::memory_order_relaxed);
        trackMix_[t].instrumentTargetTrack.store(m.instrumentTargetTrack, std::memory_order_relaxed);
        trackMix_[t].outputBus.store(m.outputBus, std::memory_order_relaxed);
    }

    const int bc = std::clamp(current_->busCount, 0, kMaxBuses);
    busCount_.store(bc, std::memory_order_relaxed);
    bool anyBus = false;
    for (int b = 0; b < bc; ++b)
    {
        const auto& src = current_->busMixes[static_cast<std::size_t>(b)];
        auto& dst = busMix_[static_cast<std::size_t>(b)];
        dst.volume.store(src.volume, std::memory_order_relaxed);
        dst.pan.store(src.pan, std::memory_order_relaxed);
        dst.muted.store(src.muted, std::memory_order_relaxed);
        dst.solo.store(src.solo, std::memory_order_relaxed);
        dst.manualLatencySamples.store(src.manualLatencySamples, std::memory_order_relaxed);
        dst.fxLatencySamples.store(src.fxLatencySamples, std::memory_order_relaxed);
        if (src.solo && !src.muted)
            anyBus = true;
    }
    anyBusSolo_.store(anyBus, std::memory_order_relaxed);

    bool any = false;
    for (int t = 0; t < kMaxTracks; ++t)
    {
        if (trackMix_[static_cast<std::size_t>(t)].solo.load(std::memory_order_relaxed))
        {
            any = true;
            break;
        }
    }
    anySolo_.store(any, std::memory_order_relaxed);
    updateAllVoiceGains();
}

void Sequencer::updateVoiceGainsForTrack(int track) noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return;

    const bool muted = trackMix_[static_cast<std::size_t>(track)].muted.load(std::memory_order_relaxed);
    const bool solo = trackMix_[static_cast<std::size_t>(track)].solo.load(std::memory_order_relaxed);
    const bool anySolo = anySolo_.load(std::memory_order_relaxed);
    const bool anyBusSolo = anyBusSolo_.load(std::memory_order_relaxed);
    const int outBus = trackMix_[static_cast<std::size_t>(track)].outputBus.load(std::memory_order_relaxed);
    const int bc = busCount_.load(std::memory_order_relaxed);
    const bool targetBusSolo = (outBus >= 0 && outBus < bc) &&
                               busMix_[static_cast<std::size_t>(outBus)].solo.load(std::memory_order_relaxed);
    const bool silencedByBusSolo = (!anySolo && anyBusSolo && !targetBusSolo);
    const float vol = trackMix_[static_cast<std::size_t>(track)].volume.load(std::memory_order_relaxed);
    const float pan = trackMix_[static_cast<std::size_t>(track)].pan.load(std::memory_order_relaxed);
    const auto [pL, pR] = SnapshotBuilder::panGains(pan);

    for (auto& v : voices_)
    {
        if (v.active && v.track == track)
        {
            if (muted || (anySolo && !solo) || silencedByBusSolo)
            {
                v.gainLeft = 0.0f;
                v.gainRight = 0.0f;
            }
            else
            {
                v.gainLeft = v.baseGainLeft * vol * pL;
                v.gainRight = v.baseGainRight * vol * pR;
            }
        }
    }
}

void Sequencer::updateAllVoiceGains() noexcept
{
    for (int t = 0; t < kMaxTracks; ++t)
        updateVoiceGainsForTrack(t);
}

void Sequencer::triggerPreview(std::shared_ptr<const AudioData> audio, int startDelaySamples,
                               bool loopPreview, std::int64_t initialReadPosition)
{
    collectPreviewGarbage();
    if (audio == nullptr || audio->numFrames() == 0)
        return;

    const std::int64_t clampedStart = std::clamp<std::int64_t>(initialReadPosition, 0, audio->numFrames() - 1);
    auto* item = new PreviewItem{std::move(audio), std::max(0, startDelaySamples), loopPreview, clampedStart};
    if (PreviewItem* prev = pendingPreview_.exchange(item, std::memory_order_acq_rel))
        delete prev;
}

void Sequencer::collectPreviewGarbage()
{
    while (true)
    {
        const auto read = retiredRead_.load(std::memory_order_relaxed);
        if (read == retiredWrite_.load(std::memory_order_acquire))
            break;

        PreviewItem* item = retiredPreviews_[read];
        retiredRead_.store((read + 1) % kRetiredQueueCapacity, std::memory_order_release);
        delete item;
    }
}

void Sequencer::retirePreview(PreviewItem* item) noexcept
{
    if (item == nullptr)
        return;

    const auto write = retiredWrite_.load(std::memory_order_relaxed);
    const auto nextWrite = (write + 1) % kRetiredQueueCapacity;
    if (nextWrite != retiredRead_.load(std::memory_order_acquire))
    {
        retiredPreviews_[write] = item;
        retiredWrite_.store(nextWrite, std::memory_order_release);
    }
}

void Sequencer::handlePreviewRequests() noexcept
{
    if (stopPreviewRequested_.exchange(false, std::memory_order_acq_rel))
    {
        previewVoice_.active = false;
        previewLooping_ = false;
        if (currentPreview_ != nullptr)
        {
            retirePreview(currentPreview_);
            currentPreview_ = nullptr;
        }
        previewPlaying_.store(false, std::memory_order_release);
        previewProgress_.store(0.0, std::memory_order_relaxed);
    }

    if (pendingPreview_.load(std::memory_order_acquire) != nullptr)
    {
        previewPlaying_.store(true, std::memory_order_release);
        if (PreviewItem* next = pendingPreview_.exchange(nullptr, std::memory_order_acq_rel))
        {
            if (currentPreview_ != nullptr)
                retirePreview(currentPreview_);

            currentPreview_ = next;
            previewLooping_ = currentPreview_->loopPreview;
            const std::int64_t totalFrames = currentPreview_->audio->numFrames();
            const std::int64_t startPos = std::clamp<std::int64_t>(currentPreview_->initialReadPosition, 0,
                                                                   std::max<std::int64_t>(0, totalFrames - 1));
            previewVoice_ = Voice{currentPreview_->audio.get(), nullptr, startPos, 0, totalFrames,
                                  currentPreview_->startDelaySamples, 1.0f, 1.0f, 1.0f, 1.0f, true, -1, 0, 0, 0};
            previewProgress_.store(totalFrames > 0 ? static_cast<double>(startPos) / static_cast<double>(totalFrames) : 0.0,
                                   std::memory_order_relaxed);
        }
    }
}

void Sequencer::renderPreview(float* left, float* right, int numSamples) noexcept
{
    if (!previewVoice_.active || previewVoice_.audio == nullptr)
        return;

    const float* srcL = previewVoice_.audio->left();
    const float* srcR = previewVoice_.audio->right();
    const std::int64_t frames = previewVoice_.audio->numFrames();
    const float pGain = previewGain_.load(std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        if (previewVoice_.startDelay > 0)
        {
            --previewVoice_.startDelay;
            continue;
        }

        if (previewVoice_.readPosition >= frames)
        {
            if (previewLooping_ && frames > 0)
            {
                previewVoice_.readPosition = 0;
            }
            else
            {
                previewVoice_.active = false;
                if (currentPreview_ != nullptr)
                {
                    retirePreview(currentPreview_);
                    currentPreview_ = nullptr;
                }
                previewPlaying_.store(false, std::memory_order_release);
                previewProgress_.store(0.0, std::memory_order_relaxed);
                break;
            }
        }

        left[i] += srcL[previewVoice_.readPosition] * previewVoice_.gainLeft * pGain;
        right[i] += srcR[previewVoice_.readPosition] * previewVoice_.gainRight * pGain;
        ++previewVoice_.readPosition;
    }

    if (previewVoice_.active && frames > 0)
    {
        previewProgress_.store(static_cast<double>(previewVoice_.readPosition) / static_cast<double>(frames),
                               std::memory_order_relaxed);
    }
}

void Sequencer::process(float* left, float* right, int numSamples) noexcept
{
    if (scratch_ != nullptr)
        scratch_->trackMidiEventCount.fill(0);

    adoptPendingSnapshot();
    handleTransportRequests();
    handlePreviewRequests();
    drainLiveMidiInput(numSamples);

    if (AudioPluginProcessor* pluginProc = pluginProcessor_.load(std::memory_order_acquire))
    {
        const bool isPlay = playing_.load(std::memory_order_relaxed);
        const double sr = std::max(8000.0, sampleRate_);
        double bpm = 120.0;
        int tsNum = 4;
        int tsDen = 4;
        double ppq = 0.0;
        if (current_ != nullptr && current_->samplesPerBeat > 0.0)
        {
            bpm = (sr * 60.0) / current_->samplesPerBeat;
            tsNum = std::max(1, current_->beatsPerBar);
            ppq = static_cast<double>(position_) / current_->samplesPerBeat;
        }
        pluginProc->updateTransport(isPlay, bpm, tsNum, tsDen, position_, ppq, sr);
    }

    if (playing_.load() && current_ != nullptr && current_->lengthSamples > 0)
    {
        const bool isLooping = loopingEnabled_.load();
        const std::int64_t loopStart = (current_->loopEndSample > current_->loopStartSample && current_->loopStartSample >= 0)
                                          ? current_->loopStartSample : 0;
        const std::int64_t loopEnd = (current_->loopEndSample > current_->loopStartSample && current_->loopEndSample <= current_->lengthSamples)
                                        ? current_->loopEndSample : current_->lengthSamples;

        int offset = 0;
        while (offset < numSamples)
        {
            const bool canHitLoopEnd = isLooping && loopEnd > loopStart && position_ < loopEnd;
            const std::int64_t segEnd = canHitLoopEnd ? loopEnd : current_->lengthSamples;
            if (position_ >= segEnd)
            {
                if (canHitLoopEnd)
                {
                    stopTrackVoicesAt(offset);
                    position_ = loopStart;
                    chaseActiveEvents(loopStart, offset);
                }
                else
                {
                    stopTrackVoicesAt(offset);
                    position_ = segEnd;
                    playing_.store(false);
                    playRequested_.store(false);
                    break;
                }
            }

            const auto chunk = std::min<std::int64_t>(numSamples - offset, segEnd - position_);
            if (chunk <= 0)
            {
                if (canHitLoopEnd)
                {
                    stopTrackVoicesAt(offset);
                    position_ = loopStart;
                    chaseActiveEvents(loopStart, offset);
                    continue;
                }
                else
                {
                    stopTrackVoicesAt(offset);
                    position_ = segEnd;
                    playing_.store(false);
                    playRequested_.store(false);
                    break;
                }
            }

            scheduleRange(position_, position_ + chunk, offset);
            scheduleMetronome(position_, position_ + chunk, offset);
            offset += static_cast<int>(chunk);
            position_ += chunk;

            if (position_ >= segEnd)
            {
                if (canHitLoopEnd)
                {
                    stopTrackVoicesAt(offset);
                    position_ = loopStart;
                    chaseActiveEvents(loopStart, offset);
                }
                else
                {
                    stopTrackVoicesAt(offset);
                    position_ = segEnd;
                    playing_.store(false);
                    playRequested_.store(false);
                    break;
                }
            }
        }
    }

    renderVoices(left, right, numSamples);
    renderPreview(left, right, numSamples);

    // Apply master volume ramp
    const float targetVol = masterVolume_.load(std::memory_order_relaxed);
    if (std::abs(currentMasterVol_ - targetVol) < 0.0001f)
    {
        currentMasterVol_ = targetVol;
        if (currentMasterVol_ != 1.0f)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                left[i] *= currentMasterVol_;
                right[i] *= currentMasterVol_;
            }
        }
    }
    else
    {
        const float step = (targetVol - currentMasterVol_) / static_cast<float>(numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            currentMasterVol_ += step;
            left[i] *= currentMasterVol_;
            right[i] *= currentMasterVol_;
        }
        currentMasterVol_ = targetVol;
    }

    // Measure overall loudness (peak & RMS)
    float peakL = 0.0f;
    float peakR = 0.0f;
    float sumSqL = 0.0f;
    float sumSqR = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float aL = std::abs(left[i]);
        const float aR = std::abs(right[i]);
        if (aL > peakL) peakL = aL;
        if (aR > peakR) peakR = aR;
        sumSqL += left[i] * left[i];
        sumSqR += right[i] * right[i];
    }

    outPeakL_.store(peakL, std::memory_order_relaxed);
    outPeakR_.store(peakR, std::memory_order_relaxed);
    const float denom = static_cast<float>(std::max(1, numSamples));
    outRmsL_.store(std::sqrt(sumSqL / denom), std::memory_order_relaxed);
    outRmsR_.store(std::sqrt(sumSqR / denom), std::memory_order_relaxed);

    // 400 ms momentary loudness estimate (LUFS, BS.1770 channel-sum energy)
    const double blockMeanSq = static_cast<double>(sumSqL + sumSqR) / static_cast<double>(denom);
    const double blockSec = static_cast<double>(numSamples) / std::max(8000.0, sampleRate_);
    const double alpha = 1.0 - std::exp(-blockSec / 0.4);
    lufsMeanSq_ += alpha * (blockMeanSq - lufsMeanSq_);
    const float lufsVal = (lufsMeanSq_ > 1e-7)
                              ? static_cast<float>(std::clamp(-0.691 + 10.0 * std::log10(lufsMeanSq_), -70.0, 6.0))
                              : -70.0f;
    outLufs_.store(lufsVal, std::memory_order_relaxed);

    if (peakL > 1.0001f || peakR > 1.0001f)
        clipOccurred_.store(true, std::memory_order_relaxed);

    renderMetronome(left, right, numSamples);

    int activeCount = previewVoice_.active ? 1 : 0;
    for (const auto& v : voices_)
        if (v.active)
            ++activeCount;
    for (const auto& mv : metronomeVoices_)
        if (mv.active)
            ++activeCount;
    activeVoiceCount_.store(activeCount, std::memory_order_relaxed);

    publishedPosition_.store(position_);
}

std::pair<float, float> Sequencer::trackPeakLevels(int track) const noexcept
{
    if (track < 0 || track >= kMaxTracks)
        return {0.0f, 0.0f};
    return {
        trackPeakL_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed),
        trackPeakR_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed)
    };
}

void Sequencer::adoptPendingSnapshot() noexcept
{
    if (!playing_.load(std::memory_order_relaxed) || stopVoicesRequested_.load(std::memory_order_relaxed))
    {
        for (auto& voice : voices_)
        {
            voice.active = false;
            voice.owner = nullptr;
        }
    }

    for (auto& s : retiringSnapshots_)
    {
        if (s != nullptr && !hasVoicesFrom(s))
        {
            if (exchange_.tryRetire(s))
                s = nullptr;
        }
    }

    bool hasRoom = false;
    for (auto* s : retiringSnapshots_)
    {
        if (s == nullptr)
        {
            hasRoom = true;
            break;
        }
    }

    if (!hasRoom)
        return;

    if (PlaybackSnapshot* next = exchange_.takePending())
    {
        if (current_ != nullptr)
        {
            for (auto& s : retiringSnapshots_)
            {
                if (s == nullptr)
                {
                    s = current_;
                    break;
                }
            }
        }
        current_ = next;
        if (current_->lengthSamples > 0)
            position_ %= current_->lengthSamples;
        syncTrackMixFromSnapshot();

        // Real-time synchronization of active voices & sequenced MIDI notes with the newly adopted snapshot:
        if (playing_.load(std::memory_order_relaxed))
        {
            releaseOrphanedSequencedMidiNotes(0);
            for (auto& voice : voices_)
            {
                if (!voice.active || voice.clipId == 0)
                    continue;

                // Find the PlaybackEvent for this clipId that actually spans current playback position_
                // (looped clips emit multiple events sharing the same clipId).
                const PlaybackEvent* matchingEv = nullptr;
                for (const auto& ev : current_->events)
                {
                    if (ev.clipId != 0 && ev.clipId == voice.clipId)
                    {
                        const std::int64_t evEnd = ev.startSample +
                            (ev.maxFrames >= 0 ? ev.maxFrames : (ev.audio ? ev.audio->numFrames() : 0));
                        if (position_ >= ev.startSample && position_ < evEnd)
                        {
                            matchingEv = &ev;
                            break;
                        }
                    }
                }

                if (matchingEv == nullptr)
                {
                    // Keep Clip FX tail ringing if the clip still exists with Clip FX enabled
                    bool clipStillHasFx = false;
                    if (voice.hasClipFx && voice.readPosition >= voice.endPosition)
                    {
                        for (const auto& ev : current_->events)
                        {
                            if (ev.clipId == voice.clipId && ev.hasClipFx)
                            {
                                clipStillHasFx = true;
                                break;
                            }
                        }
                    }
                    if (clipStillHasFx)
                    {
                        voice.owner = nullptr; // tail mode no longer reads voice.audio
                    }
                    else
                    {
                        // Clip was removed or moved away from active playback: silence voice immediately
                        voice.active = false;
                        voice.owner = nullptr;
                    }
                }
                else
                {
                    // Clip edited/reversed/transposed/moved while still spanning current playback position: resync voice
                    voice.track = matchingEv->track;
                    voice.owner = current_;
                    voice.audio = matchingEv->audio;
                    voice.reversed = matchingEv->reversed;
                    voice.startPosition = matchingEv->audioOffset;
                    voice.endPosition = (matchingEv->maxFrames >= 0 && matchingEv->audio != nullptr)
                        ? std::min<std::int64_t>(matchingEv->audioOffset + matchingEv->maxFrames, matchingEv->audio->numFrames())
                        : (matchingEv->audio ? static_cast<std::int64_t>(matchingEv->audio->numFrames()) : 0);
                    voice.fadeInSamples = matchingEv->fadeInSamples;
                    voice.fadeOutSamples = matchingEv->fadeOutSamples;
                    voice.baseGainLeft = matchingEv->gainLeft;
                    voice.baseGainRight = matchingEv->gainRight;
                    voice.hasClipFx = matchingEv->hasClipFx;
                    voice.clipLatencySamples = matchingEv->clipLatencySamples;
                    voice.fxSend = matchingEv->fxSend;
                    voice.volEnv = matchingEv->volEnv;
                    voice.volEnvCount = matchingEv->volEnvCount;
                    voice.panEnv = matchingEv->panEnv;
                    voice.panEnvCount = matchingEv->panEnvCount;
                    const std::int64_t expectedOffset = (position_ - matchingEv->startSample) + matchingEv->audioOffset;
                    if (matchingEv->audio != nullptr)
                        voice.readPosition = std::clamp<std::int64_t>(expectedOffset, 0, matchingEv->audio->numFrames());
                }
            }

            // Recompute effective voice gains (track volume/pan/mute/solo * updated baseGain)
            updateAllVoiceGains();

            // If a clip was placed, pasted, or dragged directly onto the current playback position, start it
            for (const auto& ev : current_->events)
            {
                if (ev.clipId == 0 || ev.audio == nullptr)
                    continue;

                const std::int64_t totalFrames = ev.audio->numFrames();
                const std::int64_t evEnd = ev.startSample +
                    (ev.maxFrames >= 0 ? ev.maxFrames : totalFrames);

                if (position_ >= ev.startSample && position_ < evEnd)
                {
                    bool voicePlaying = false;
                    for (const auto& v : voices_)
                    {
                        if (v.active && v.clipId == ev.clipId)
                        {
                            voicePlaying = true;
                            break;
                        }
                    }

                    if (!voicePlaying)
                    {
                        const std::int64_t offsetInClip = (position_ - ev.startSample) + ev.audioOffset;
                        const std::int64_t remainingFrames = evEnd - position_;
                        if (offsetInClip < totalFrames && remainingFrames > 0)
                        {
                            const std::int64_t fullEventFrames = (ev.maxFrames >= 0) ? ev.maxFrames : (totalFrames - ev.audioOffset);
                            startVoice(ev.audio, current_, 0, ev.gainLeft, ev.gainRight,
                                       ev.audioOffset, fullEventFrames, ev.track,
                                       ev.fadeInSamples, ev.fadeOutSamples, ev.clipId, ev.reversed, &ev);
                            // Advance readPosition to the exact seek offset while preserving startPosition for envelope timing
                            for (auto& v : voices_)
                            {
                                if (v.active && v.clipId == ev.clipId && v.audio == ev.audio)
                                {
                                    v.readPosition = std::clamp<std::int64_t>(offsetInClip, 0, totalFrames);
                                    break;
                                }
                            }
                        }
                    }
                }
            }

            updateAllVoiceGains();
        }
    }
}

void Sequencer::requestSeek(std::int64_t samplePosition) noexcept
{
    const auto pos = std::max<std::int64_t>(0, samplePosition);
    seekRequestedPosition_.store(pos);
    seekRequested_.store(true);
    if (!playing_.load())
    {
        publishedPosition_.store(pos);
    }
}

void Sequencer::handleTransportRequests() noexcept
{
    const bool stopRequested = stopVoicesRequested_.exchange(false);

    if (midiPanicRequested_.exchange(false, std::memory_order_acq_rel) && scratch_ != nullptr)
    {
        for (int t = 0; t < kMaxTracks; ++t)
        {
            const auto idx = static_cast<std::size_t>(t);
            if (!trackMix_[idx].isMidi.load(std::memory_order_relaxed))
                continue;
            for (std::uint8_t ch = 0; ch < 16; ++ch)
            {
                scratch_->pushMidiEvent(t, {0, static_cast<std::uint8_t>(0xB0 | ch), 64, 0});  // Sustain Off
                scratch_->pushMidiEvent(t, {0, static_cast<std::uint8_t>(0xB0 | ch), 123, 0}); // All Notes Off
                scratch_->pushMidiEvent(t, {0, static_cast<std::uint8_t>(0xB0 | ch), 120, 0}); // All Sound Off
            }
            scratch_->trackActiveChannelsMask[idx] = 0;
            scratch_->liveSustainMask[idx] = 0;
            for (auto& m : scratch_->seqActiveNotes[idx])
                m.reset();
            for (auto& m : scratch_->liveActiveNotes[idx])
                m.reset();
        }
        recPreRollHeld_.fill({});
    }

    if (rewindRequested_.exchange(false))
    {
        position_ = 0;
        publishedPosition_.store(0);
        stopAllVoices(true);
        if (playing_.load())
            chaseActiveEvents(position_);
    }

    if (seekRequested_.exchange(false))
    {
        const auto target = seekRequestedPosition_.load();
        position_ = std::max<std::int64_t>(0, target);
        if (current_ != nullptr && current_->lengthSamples > 0)
            position_ = std::min(position_, current_->lengthSamples);
        publishedPosition_.store(position_);
        stopAllVoices(true);
        if (playing_.load())
            chaseActiveEvents(position_);
    }

    const bool wanted = playRequested_.load();
    const bool wasPlaying = playing_.load();

    if (stopRequested || !wanted)
    {
        if (stopRequested || wasPlaying)
            stopAllVoices(true);
        playing_.store(false);
    }
    else if (wanted && !wasPlaying)
    {
        if (current_ != nullptr && current_->lengthSamples > 0 && position_ >= current_->lengthSamples)
        {
            position_ = 0;
            publishedPosition_.store(0);
        }
        playing_.store(true);
        chaseActiveEvents(position_);
    }
}

void Sequencer::chaseActiveEvents(std::int64_t pos, int blockOffset) noexcept
{
    if (current_ == nullptr || current_->events.empty())
        return;

    for (const auto& ev : current_->events)
    {
        if (ev.audio == nullptr || ev.audio->numFrames() == 0)
            continue;

        const std::int64_t totalFrames = ev.audio->numFrames();
        const std::int64_t evEnd = ev.startSample +
            (ev.maxFrames >= 0 ? ev.maxFrames : totalFrames);

        if (pos > ev.startSample && pos < evEnd)
        {
            const std::int64_t offsetInClip = (pos - ev.startSample) + ev.audioOffset;
            const std::int64_t remainingFrames = evEnd - pos;
            if (offsetInClip < totalFrames && remainingFrames > 0)
            {
                startVoice(ev.audio, current_, blockOffset, ev.gainLeft, ev.gainRight,
                           offsetInClip, remainingFrames, ev.track,
                           ev.fadeInSamples, ev.fadeOutSamples, ev.clipId, ev.reversed, &ev);
            }
        }
    }
}

void Sequencer::scheduleRange(std::int64_t from, std::int64_t to, int blockOffset) noexcept
{
    const auto& events = current_->events;
    auto it = std::lower_bound(events.begin(), events.end(), from,
                               [](const PlaybackEvent& e, std::int64_t pos) { return e.startSample < pos; });

    for (; it != events.end() && it->startSample < to; ++it)
        startVoice(it->audio, current_, blockOffset + static_cast<int>(it->startSample - from), it->gainLeft,
                   it->gainRight, it->audioOffset, it->maxFrames, it->track, it->fadeInSamples, it->fadeOutSamples,
                   it->clipId, it->reversed, &(*it));

    if (scratch_ != nullptr && !current_->midiEvents.empty())
    {
        const auto& midiEvs = current_->midiEvents;
        auto mit = std::lower_bound(midiEvs.begin(), midiEvs.end(), from,
                                    [](const PlaybackMidiEvent& e, std::int64_t pos) { return e.samplePosition < pos; });
        const bool anySolo = anySolo_.load(std::memory_order_relaxed);
        for (; mit != midiEvs.end() && mit->samplePosition < to; ++mit)
        {
            const int trk = mit->track;
            if (trk < 0 || trk >= kMaxTracks)
                continue;
            const std::uint8_t msgType = mit->status & 0xF0;
            const bool isNoteOff = (msgType == 0x80) || (msgType == 0x90 && mit->data2 == 0);
            const bool isSustainOff = (msgType == 0xB0 && mit->data1 == 64 && mit->data2 < 64);
            // Never drop NoteOff or Sustain Off due to mute/solo, and allow shared-instrument
            // child tracks to feed an audible host even if the host track itself is muted/un-soloed.
            if (!isNoteOff && !isSustainOff && !isMidiHostTrackAudible(trk, anySolo))
                continue;

            const int sampleOffset = std::max(0, blockOffset + static_cast<int>(mit->samplePosition - from));
            scratch_->pushMidiEvent(trk, {sampleOffset, mit->status, mit->data1, mit->data2});
        }
    }
}

void Sequencer::scheduleMetronome(std::int64_t from, std::int64_t to, int blockOffset) noexcept
{
    const double perBeat = current_->samplesPerBeat;
    if (!metronomeEnabled_.load() || perBeat <= 0.0)
        return;

    auto beat = static_cast<std::int64_t>(std::ceil(static_cast<double>(from) / perBeat));
    for (;; ++beat)
    {
        const auto at = std::llround(static_cast<double>(beat) * perBeat);
        if (at < from)
            continue;
        if (at >= to)
            break;
        const int beatsPerBar = std::max(1, current_->beatsPerBar);
        const AudioData* sound = (beat % beatsPerBar == 0) ? &accentClick_ : &click_;
        startMetronomeVoice(sound, blockOffset + static_cast<int>(at - from), 0.5f, 0.5f);
    }
}

void Sequencer::startMetronomeVoice(const AudioData* audio, int delay, float gainL, float gainR) noexcept
{
    if (audio == nullptr || audio->numFrames() == 0)
        return;

    Voice* target = &metronomeVoices_.front();
    for (auto& voice : metronomeVoices_)
    {
        if (!voice.active)
        {
            target = &voice;
            break;
        }
        if (voice.readPosition > target->readPosition)
            target = &voice;
    }

    *target = Voice{audio, nullptr, 0, 0, audio->numFrames(), delay, gainL, gainR, gainL, gainR, true, -1, 0, 0, 0, false};
}

void Sequencer::triggerCountInClick(bool accent, int delay) noexcept
{
    const AudioData* sound = accent ? &accentClick_ : &click_;
    if (sound == nullptr || sound->numFrames() == 0)
        return;

    Voice* target = &metronomeVoices_.front();
    for (auto& voice : metronomeVoices_)
    {
        if (!voice.active)
        {
            target = &voice;
            break;
        }
        if (voice.readPosition > target->readPosition)
            target = &voice;
    }

    *target = Voice{sound, nullptr, 0, 0, sound->numFrames(), std::max(0, delay), 0.55f, 0.55f, 0.55f, 0.55f, true, -2, 0, 0, 0, false};
}

void Sequencer::renderMetronome(float* left, float* right, int numSamples) noexcept
{
    for (auto& voice : metronomeVoices_)
    {
        if (!voice.active || voice.audio == nullptr)
            continue;

        const float* srcL = voice.audio->left();
        const float* srcR = voice.audio->right();
        const std::int64_t frames = voice.audio->numFrames();

        for (int i = voice.startDelay; i < numSamples; ++i)
        {
            if (voice.readPosition >= frames)
            {
                voice.active = false;
                break;
            }

            left[i] += srcL[voice.readPosition] * voice.gainLeft * currentMasterVol_;
            right[i] += srcR[voice.readPosition] * voice.gainRight * currentMasterVol_;
            ++voice.readPosition;
        }
        voice.startDelay = 0;
    }
}

void Sequencer::startVoice(const AudioData* audio, const PlaybackSnapshot* owner, int delay, float gainL,
                           float gainR, std::int64_t audioOffset, std::int64_t maxFrames, int track,
                           std::int64_t fadeInSamples, std::int64_t fadeOutSamples, std::uint32_t clipId,
                           bool reversed, const PlaybackEvent* srcEvent) noexcept
{
    if (audio == nullptr || audio->numFrames() == 0)
        return;

    const std::int64_t totalFrames = audio->numFrames();
    const std::int64_t startFrame = std::clamp<std::int64_t>(audioOffset, 0, totalFrames);
    const std::int64_t endFrame = (maxFrames >= 0)
        ? std::clamp<std::int64_t>(startFrame + maxFrames, startFrame, totalFrames)
        : totalFrames;

    Voice* target = &voices_.front();
    // If this clip has Clip FX and already has a ringing tail voice for the same clipId,
    // reuse that slot so processClip(clipId) is never called twice in the same audio block.
    bool reusedTailSlot = false;
    if (clipId != 0 && srcEvent != nullptr && srcEvent->hasClipFx)
    {
        for (auto& voice : voices_)
        {
            if (voice.active && voice.hasClipFx && voice.clipId == clipId && voice.readPosition >= voice.endPosition)
            {
                target = &voice;
                reusedTailSlot = true;
                break;
            }
        }
    }
    if (!reusedTailSlot)
    {
        for (auto& voice : voices_)
        {
            if (!voice.active)
            {
                target = &voice;
                break;
            }
            if (voice.readPosition > target->readPosition)
                target = &voice;
        }
    }

    float effL = gainL;
    float effR = gainR;

    if (track >= 0 && track < kMaxTracks)
    {
        const bool muted = trackMix_[static_cast<std::size_t>(track)].muted.load(std::memory_order_relaxed);
        const bool solo = trackMix_[static_cast<std::size_t>(track)].solo.load(std::memory_order_relaxed);
        const bool anySolo = anySolo_.load(std::memory_order_relaxed);

        if (muted || (anySolo && !solo))
        {
            effL = 0.0f;
            effR = 0.0f;
        }
        else
        {
            const float vol = trackMix_[static_cast<std::size_t>(track)].volume.load(std::memory_order_relaxed);
            const float pan = trackMix_[static_cast<std::size_t>(track)].pan.load(std::memory_order_relaxed);
            const auto [pL, pR] = SnapshotBuilder::panGains(pan);
            effL = gainL * vol * pL;
            effR = gainR * vol * pR;
        }
    }

    *target = Voice{audio, owner, startFrame, startFrame, endFrame, delay, gainL, gainR, effL, effR, true, track,
                    std::max<std::int64_t>(0, fadeInSamples), std::max<std::int64_t>(0, fadeOutSamples), clipId, reversed};
    if (srcEvent != nullptr)
    {
        target->hasClipFx = srcEvent->hasClipFx;
        target->clipLatencySamples = srcEvent->clipLatencySamples;
        target->fxSend = srcEvent->fxSend;
        target->volEnv = srcEvent->volEnv;
        target->volEnvCount = srcEvent->volEnvCount;
        target->panEnv = srcEvent->panEnv;
        target->panEnvCount = srcEvent->panEnvCount;
    }
}

void Sequencer::renderVoices(float* left, float* right, int numSamples) noexcept
{
    const bool isPlaying = playing_.load(std::memory_order_relaxed);
    AudioPluginProcessor* pluginProc = pluginProcessor_.load(std::memory_order_acquire);

    bool anyMidiTrack = false;
    if (!isPlaying && pluginProc != nullptr)
    {
        for (int t = 0; t < kMaxTracks; ++t)
        {
            if (trackMix_[static_cast<std::size_t>(t)].isMidi.load(std::memory_order_relaxed))
            {
                anyMidiTrack = true;
                break;
            }
        }
    }

    if (!isPlaying && !anyMidiTrack)
    {
        for (int t = 0; t < kMaxTracks; ++t)
        {
            trackPeakL_[static_cast<std::size_t>(t)].store(0.0f, std::memory_order_relaxed);
            trackPeakR_[static_cast<std::size_t>(t)].store(0.0f, std::memory_order_relaxed);
        }
        return;
    }

    const int n = std::min(numSamples, kMaxScratchSamples);
    const bool pdcOn = pdcEnabled_.load(std::memory_order_relaxed);

    std::array<bool, kMaxTracks> trackUsed{};
    std::array<int, kMaxTracks> activeClipLatOnTrack{};

    if (isPlaying)
    for (auto& voice : voices_)
    {
        if (!voice.active)
            continue;

        if (voice.gainLeft == 0.0f && voice.gainRight == 0.0f)
        {
            const int advance = std::min<int>(n - voice.startDelay,
                                              static_cast<int>(voice.endPosition - voice.readPosition));
            if (advance > 0)
                voice.readPosition += advance;
            if (voice.readPosition >= voice.endPosition)
            {
                voice.active = false;
                voice.owner = nullptr;
            }
            voice.startDelay = 0;
            continue;
        }

        const float* srcL = voice.audio->left();
        const float* srcR = voice.audio->right();
        const float invSpan = (voice.endPosition > voice.startPosition)
            ? (1.0f / static_cast<float>(voice.endPosition - voice.startPosition))
            : 0.0f;

        const bool validTrack = (voice.track >= 0 && voice.track < kMaxTracks);
        if (validTrack && !trackUsed[static_cast<std::size_t>(voice.track)])
        {
            std::fill_n(scratch_->trackL(voice.track), n, 0.0f);
            std::fill_n(scratch_->trackR(voice.track), n, 0.0f);
            trackUsed[static_cast<std::size_t>(voice.track)] = true;
        }

        const bool useClipFx = (pluginProc != nullptr && voice.hasClipFx && voice.clipId != 0);
        const int clipLat = pdcOn
            ? std::max(voice.clipLatencySamples,
                       useClipFx ? std::max(0, pluginProc->clipLatencySamples(voice.clipId)) : 0)
            : 0;
        if (validTrack && clipLat > 0)
        {
            auto& slotLat = activeClipLatOnTrack[static_cast<std::size_t>(voice.track)];
            slotLat = std::max(slotLat, clipLat);
            scratch_->lastClipLat[static_cast<std::size_t>(voice.track)] =
                std::max(scratch_->lastClipLat[static_cast<std::size_t>(voice.track)], clipLat);
        }

        if (useClipFx)
        {
            std::fill_n(scratch_->clipBufL.data(), n, 0.0f);
            std::fill_n(scratch_->clipBufR.data(), n, 0.0f);
        }

        float* destL = useClipFx
            ? scratch_->clipBufL.data()
            : (validTrack ? scratch_->trackL(voice.track) : left);
        float* destR = useClipFx
            ? scratch_->clipBufR.data()
            : (validTrack ? scratch_->trackR(voice.track) : right);

        const bool inClipFxTailOnly = (useClipFx && voice.readPosition >= voice.endPosition);
        if (!inClipFxTailOnly)
        {
            for (int i = voice.startDelay; i < n; ++i)
            {
                if (voice.readPosition >= voice.endPosition)
                {
                    if (!useClipFx)
                    {
                        voice.active = false;
                        voice.owner = nullptr;
                    }
                    break;
                }

                float env = 1.0f;
                const std::int64_t offsetFromStart = voice.readPosition - voice.startPosition;
                if (voice.fadeInSamples > 0 && offsetFromStart < voice.fadeInSamples)
                    env *= static_cast<float>(offsetFromStart) / static_cast<float>(voice.fadeInSamples);
                if (voice.fadeOutSamples > 0)
                {
                    const std::int64_t remaining = voice.endPosition - voice.readPosition;
                    if (remaining < voice.fadeOutSamples)
                        env *= static_cast<float>(remaining) / static_cast<float>(voice.fadeOutSamples);
                }

                const float normPos = static_cast<float>(offsetFromStart) * invSpan;
                if (voice.volEnvCount > 0)
                    env *= evaluatePlaybackEnvelope(voice.volEnv, voice.volEnvCount, normPos, 1.0f);

                float panScaleL = 1.0f;
                float panScaleR = 1.0f;
                if (voice.panEnvCount > 0)
                {
                    const float panOffset = evaluatePlaybackEnvelope(voice.panEnv, voice.panEnvCount, normPos, 0.0f);
                    const auto [pL, pR] = SnapshotBuilder::panGains(panOffset);
                    panScaleL = pL;
                    panScaleR = pR;
                }

                const std::int64_t frameIdx = voice.reversed
                    ? (voice.endPosition - 1 - offsetFromStart)
                    : voice.readPosition;

                destL[i] += srcL[frameIdx] * voice.gainLeft * env * panScaleL;
                destR[i] += srcR[frameIdx] * voice.gainRight * env * panScaleR;

                ++voice.readPosition;
            }
        }
        voice.startDelay = 0;

        if (useClipFx)
        {
            pluginProc->processClip(voice.clipId, scratch_->clipBufL.data(), scratch_->clipBufR.data(), n);
            float* trkL = validTrack ? scratch_->trackL(voice.track) : left;
            float* trkR = validTrack ? scratch_->trackR(voice.track) : right;
            float blockPeak = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float l = scratch_->clipBufL[static_cast<std::size_t>(i)];
                const float r = scratch_->clipBufR[static_cast<std::size_t>(i)];
                trkL[i] += l;
                trkR[i] += r;
                blockPeak = std::max(blockPeak, std::max(std::abs(l), std::abs(r)));
            }

            if (voice.readPosition >= voice.endPosition)
            {
                voice.clipFxTailSamples += n;
                if (blockPeak > 1e-5f)
                    voice.clipFxSilentSamples = 0;
                else
                    voice.clipFxSilentSamples += n;

                // Keep delay/reverb/echo tails ringing until 2.5s of continuous silence (capped at 20s)
                const std::int64_t silenceThreshold =
                    std::max<std::int64_t>(clipLat, static_cast<std::int64_t>(sampleRate_ * 2.5));
                const std::int64_t maxTailSamples =
                    std::max<std::int64_t>(clipLat, static_cast<std::int64_t>(sampleRate_ * 20.0));
                if (voice.clipFxTailSamples >= clipLat &&
                    (voice.clipFxSilentSamples >= silenceThreshold || voice.clipFxTailSamples >= maxTailSamples))
                {
                    voice.active = false;
                    voice.owner = nullptr;
                }
            }
        }
    }

    // Compute per-channel latencies and maximum channel latency for Plugin Delay Compensation (PDC)
    const int activeBusCount = std::clamp(busCount_.load(std::memory_order_relaxed), 0, kMaxBuses);
    std::array<int, kMaxBuses> effBusLat{};
    for (int b = 0; b < activeBusCount; ++b)
    {
        const auto bIdx = static_cast<std::size_t>(b);
        const auto& bm = busMix_[bIdx];
        const int bMan = std::max(0, bm.manualLatencySamples.load(std::memory_order_relaxed));
        const int bMod = std::max(0, bm.fxLatencySamples.load(std::memory_order_relaxed));
        const int bLive = (pluginProc != nullptr) ? std::max(0, pluginProc->busLatencySamples(b)) : 0;
        effBusLat[bIdx] = bMan + std::max(bMod, bLive);
    }

    std::array<int, kMaxTracks> effTrackLat{};
    int maxTrackLat = 0;
    const bool anySolo = anySolo_.load(std::memory_order_relaxed);
    const bool anyBusSolo = anyBusSolo_.load(std::memory_order_relaxed);
    if (pdcOn)
    {
        for (int t = 0; t < kMaxTracks; ++t)
        {
            const auto idx = static_cast<std::size_t>(t);
            const auto& tm = trackMix_[idx];
            const bool muted = tm.muted.load(std::memory_order_relaxed);
            const bool solo = tm.solo.load(std::memory_order_relaxed);
            if (muted || (anySolo && !solo))
                continue;

            const int manualLat = std::max(0, tm.manualLatencySamples.load(std::memory_order_relaxed));
            const int modelFxLat = std::max(0, tm.fxLatencySamples.load(std::memory_order_relaxed));
            const int liveFxLat = (pluginProc != nullptr) ? std::max(0, pluginProc->trackLatencySamples(t)) : 0;
            const int clipLat = std::max({0, tm.maxClipLatencySamples.load(std::memory_order_relaxed),
                                          activeClipLatOnTrack[idx], scratch_->lastClipLat[idx]});
            const int outBus = tm.outputBus.load(std::memory_order_relaxed);
            const int bLat = (outBus >= 0 && outBus < activeBusCount) ? effBusLat[static_cast<std::size_t>(outBus)] : 0;
            effTrackLat[idx] = manualLat + std::max(modelFxLat, liveFxLat) + clipLat + bLat;
            maxTrackLat = std::max(maxTrackLat, effTrackLat[idx]);
        }
    }

    // Clear active bus accumulation buffers
    std::array<bool, kMaxBuses> busUsed{};
    for (int b = 0; b < activeBusCount; ++b)
    {
        std::fill_n(scratch_->busL(b), n, 0.0f);
        std::fill_n(scratch_->busR(b), n, 0.0f);
    }

    // Batch-render active MIDI instruments in parallel across CPU cores before track summing.
    // Muted / solo-silenced MIDI tracks receive a one-shot All-Notes-Off on transition and are skipped thereafter.
    std::array<bool, kMaxTracks> midiTrackActiveSilenced{};
    if (pluginProc != nullptr)
    {
        AudioPluginProcessor::MidiTrackJob midiJobs[kMaxTracks];
        int numMidiJobs = 0;

        for (int t = 0; t < kMaxTracks; ++t)
        {
            const auto idx = static_cast<std::size_t>(t);
            if (!trackMix_[idx].isMidi.load(std::memory_order_relaxed))
            {
                midiTrackSilenced_[idx] = false;
                continue;
            }

            const bool muted = trackMix_[idx].muted.load(std::memory_order_relaxed);
            const bool solo = trackMix_[idx].solo.load(std::memory_order_relaxed);
            bool soloedChildTargetsMe = false;
            if (anySolo && !solo)
            {
                for (int ot = 0; ot < kMaxTracks; ++ot)
                {
                    const auto& otm = trackMix_[static_cast<std::size_t>(ot)];
                    if (otm.solo.load(std::memory_order_relaxed) &&
                        !otm.muted.load(std::memory_order_relaxed) &&
                        otm.instrumentTargetTrack.load(std::memory_order_relaxed) == t)
                    {
                        soloedChildTargetsMe = true;
                        break;
                    }
                }
            }

            const bool silenced = muted || (anySolo && !solo && !soloedChildTargetsMe);
            midiTrackActiveSilenced[idx] = silenced;

            float* tL = scratch_->trackL(t);
            float* tR = scratch_->trackR(t);
            std::fill_n(tL, n, 0.0f);
            std::fill_n(tR, n, 0.0f);

            if (silenced)
            {
                if (!midiTrackSilenced_[idx])
                {
                    // Send one-shot Sustain Off + All-Notes-Off across all 16 MIDI channels so
                    // multi-channel shared instruments (e.g. Kontakt Ch 1..16) release cleanly.
                    midiTrackSilenced_[idx] = true;
                    auto* evs = scratch_->midiEvents(t);
                    int cnt = 0;
                    for (std::uint8_t ch = 0; ch < 16 && cnt + 2 <= kMaxMidiEventsPerTrack; ++ch)
                    {
                        evs[cnt++] = MidiBlockEvent{0, static_cast<std::uint8_t>(0xB0 | ch), 64, 0};
                        evs[cnt++] = MidiBlockEvent{0, static_cast<std::uint8_t>(0xB0 | ch), 123, 0};
                    }
                    scratch_->trackMidiEventCount[idx] = cnt;
                    scratch_->trackActiveChannelsMask[idx] = 0;
                    scratch_->liveSustainMask[idx] = 0;
                    for (auto& m : scratch_->seqActiveNotes[idx])
                        m.reset();
                    for (auto& m : scratch_->liveActiveNotes[idx])
                        m.reset();
                    midiJobs[numMidiJobs++] = AudioPluginProcessor::MidiTrackJob{t, evs, cnt, tL, tR, n};
                }
                continue;
            }

            midiTrackSilenced_[idx] = false;
            const int midiCount = scratch_->trackMidiEventCount[idx];
            midiJobs[numMidiJobs++] = AudioPluginProcessor::MidiTrackJob{t, scratch_->midiEvents(t), midiCount, tL, tR, n};
        }

        if (numMidiJobs > 0)
            pluginProc->processMidiTracksBatch(midiJobs, numMidiJobs);
    }

    // Process per-track VST3/AU FX (and mix already-rendered MIDI instruments), apply per-channel PDC delay line, measure live peak meters, and sum into master bus
    for (int t = 0; t < kMaxTracks; ++t)
    {
        const auto idx = static_cast<std::size_t>(t);
        const int compDelay = pdcOn ? std::clamp(maxTrackLat - effTrackLat[idx], 0, kPdcBufferSize - 1) : 0;
        const bool isMidiTrack = trackMix_[idx].isMidi.load(std::memory_order_relaxed);

        if (isMidiTrack)
        {
            if (pluginProc == nullptr)
            {
                trackPeakL_[idx].store(0.0f, std::memory_order_relaxed);
                trackPeakR_[idx].store(0.0f, std::memory_order_relaxed);
                continue;
            }

            float* tL = scratch_->trackL(t);
            float* tR = scratch_->trackR(t);

            if (midiTrackActiveSilenced[idx])
            {
                std::fill_n(tL, n, 0.0f);
                std::fill_n(tR, n, 0.0f);
                trackPeakL_[idx].store(0.0f, std::memory_order_relaxed);
                trackPeakR_[idx].store(0.0f, std::memory_order_relaxed);
                continue;
            }
            else
            {
                const float vol = trackMix_[idx].volume.load(std::memory_order_relaxed);
                const float pan = trackMix_[idx].pan.load(std::memory_order_relaxed);
                const auto [pL, pR] = SnapshotBuilder::panGains(pan);
                const float gL = vol * pL;
                const float gR = vol * pR;
                if (gL != 1.0f || gR != 1.0f)
                {
                    for (int i = 0; i < n; ++i)
                    {
                        tL[i] *= gL;
                        tR[i] *= gR;
                    }
                }
            }
        }
        else if (trackUsed[idx])
        {
            scratch_->trackTailRemaining[idx] = std::max(scratch_->trackTailRemaining[idx],
                                                         effTrackLat[idx] + compDelay);
        }
        else if (scratch_->trackTailRemaining[idx] > 0)
        {
            std::fill_n(scratch_->trackL(t), n, 0.0f);
            std::fill_n(scratch_->trackR(t), n, 0.0f);
            scratch_->trackTailRemaining[idx] = std::max(0, scratch_->trackTailRemaining[idx] - n);
        }
        else
        {
            trackPeakL_[idx].store(0.0f, std::memory_order_relaxed);
            trackPeakR_[idx].store(0.0f, std::memory_order_relaxed);
            continue;
        }

        float* tL = scratch_->trackL(t);
        float* tR = scratch_->trackR(t);
        if (!isMidiTrack && pluginProc != nullptr)
            pluginProc->processTrack(t, tL, tR, n);

        // Apply per-channel PDC compensation delay so all channels align at maxTrackLat
        if (compDelay > 0 || scratch_->pdcActiveDelay[idx] > 0)
        {
            if (scratch_->pdcActiveDelay[idx] == 0 && compDelay > 0)
            {
                std::fill_n(scratch_->ringL(t), kPdcBufferSize, 0.0f);
                std::fill_n(scratch_->ringR(t), kPdcBufferSize, 0.0f);
                scratch_->pdcWritePos[idx] = 0;
            }
            scratch_->pdcActiveDelay[idx] = compDelay;

            float* rL = scratch_->ringL(t);
            float* rR = scratch_->ringR(t);
            int wPos = scratch_->pdcWritePos[idx];
            for (int i = 0; i < n; ++i)
            {
                rL[wPos] = tL[i];
                rR[wPos] = tR[i];
                const int rPos = (wPos - compDelay) & kPdcBufferMask;
                tL[i] = rL[rPos];
                tR[i] = rR[rPos];
                wPos = (wPos + 1) & kPdcBufferMask;
            }
            scratch_->pdcWritePos[idx] = wPos;
        }

        const int outBus = trackMix_[idx].outputBus.load(std::memory_order_relaxed);
        const bool routeToBus = (outBus >= 0 && outBus < activeBusCount);
        float* dstL = routeToBus ? scratch_->busL(outBus) : left;
        float* dstR = routeToBus ? scratch_->busR(outBus) : right;
        if (routeToBus)
            busUsed[static_cast<std::size_t>(outBus)] = true;

        float pL = 0.0f;
        float pR = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float aL = std::abs(tL[i]);
            const float aR = std::abs(tR[i]);
            if (aL > pL) pL = aL;
            if (aR > pR) pR = aR;
            dstL[i] += tL[i];
            dstR[i] += tR[i];
        }
        trackPeakL_[idx].store(pL, std::memory_order_relaxed);
        trackPeakR_[idx].store(pR, std::memory_order_relaxed);
    }

    // Process each active Bus channel (VST3/AU bus FX, bus volume/pan/mute/solo, live bus meters) and sum into Master
    for (int b = 0; b < activeBusCount; ++b)
    {
        const auto bIdx = static_cast<std::size_t>(b);
        float* bL = scratch_->busL(b);
        float* bR = scratch_->busR(b);

        if (pluginProc != nullptr)
            pluginProc->processBus(b, bL, bR, n);

        const auto& bm = busMix_[bIdx];
        const bool muted = bm.muted.load(std::memory_order_relaxed);
        const bool solo = bm.solo.load(std::memory_order_relaxed);
        const bool busSilenced = muted || (anyBusSolo && !anySolo && !solo);

        if (busSilenced)
        {
            busPeakL_[bIdx].store(0.0f, std::memory_order_relaxed);
            busPeakR_[bIdx].store(0.0f, std::memory_order_relaxed);
            continue;
        }

        const float vol = bm.volume.load(std::memory_order_relaxed);
        const float pan = bm.pan.load(std::memory_order_relaxed);
        const auto [panL, panR] = SnapshotBuilder::panGains(pan);
        const float gL = vol * panL;
        const float gR = vol * panR;

        float bpL = 0.0f;
        float bpR = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float sL = bL[i] * gL;
            const float sR = bR[i] * gR;
            const float aL = std::abs(sL);
            const float aR = std::abs(sR);
            if (aL > bpL) bpL = aL;
            if (aR > bpR) bpR = aR;
            left[i] += sL;
            right[i] += sR;
        }
        busPeakL_[bIdx].store(bpL, std::memory_order_relaxed);
        busPeakR_[bIdx].store(bpR, std::memory_order_relaxed);
    }
    for (int b = activeBusCount; b < kMaxBuses; ++b)
    {
        busPeakL_[static_cast<std::size_t>(b)].store(0.0f, std::memory_order_relaxed);
        busPeakR_[static_cast<std::size_t>(b)].store(0.0f, std::memory_order_relaxed);
    }

    // Apply Master Bus Volume Automation across the song timeline (compensated for maxTrackLat when PDC is active)
    if (current_ != nullptr && current_->masterVolEnvCount > 0 && current_->lengthSamples > 0)
    {
        const double invLen = 1.0 / static_cast<double>(current_->lengthSamples);
        const std::int64_t blockStartPos = std::max<std::int64_t>(0, position_ - n - maxTrackLat);
        for (int i = 0; i < n; ++i)
        {
            const float normPos = static_cast<float>(std::clamp(static_cast<double>(blockStartPos + i) * invLen, 0.0, 1.0));
            const float mGain = evaluatePlaybackEnvelope(current_->masterVolEnv, current_->masterVolEnvCount, normPos, 1.0f);
            left[i] *= mGain;
            right[i] *= mGain;
        }
    }

    // Process Master Bus VST3/AU FX chain
    if (pluginProc != nullptr)
        pluginProc->processMaster(left, right, n);
}

void Sequencer::stopAllVoices(bool sendMidiPanic) noexcept
{
    for (auto& voice : voices_)
    {
        voice.active = false;
        voice.owner = nullptr;
    }
    for (auto& voice : metronomeVoices_)
    {
        if (voice.track == -2)
            continue; // Preserve active pre-count clicks while playhead is parked
        voice.active = false;
        voice.owner = nullptr;
    }
    if (scratch_ != nullptr)
    {
        if (sendMidiPanic)
            sendMidiAllNotesOff(0);
    }
}

void Sequencer::stopTrackVoicesAt(int offsetInBlock) noexcept
{
    // On loop wrap, release only sequenced clip notes so live held MIDI notes (and sustain)
    // played on a hardware or virtual keyboard keep ringing uninterrupted across the loop boundary.
    releaseSequencedMidiNotesAt(offsetInBlock);
    for (auto& voice : voices_)
    {
        if (voice.active && voice.owner != nullptr)
        {
            if (voice.startDelay <= offsetInBlock)
            {
                const std::int64_t framesUntilWrap = static_cast<std::int64_t>(offsetInBlock - voice.startDelay);
                voice.endPosition = std::min(voice.endPosition, voice.readPosition + framesUntilWrap);
                if (voice.endPosition <= voice.readPosition)
                {
                    voice.active = false;
                    voice.owner = nullptr;
                }
            }
        }
    }
}

void Sequencer::startMidiRecording(int targetTrack) noexcept
{
    recordedMidiRead_.store(recordedMidiWrite_.load(std::memory_order_acquire), std::memory_order_release);
    midiRecordTargetTrack_.store(targetTrack, std::memory_order_relaxed);
    wasMidiRecActive_ = false;
    midiRecordingActive_.store(true, std::memory_order_release);
}

std::vector<RecordedMidiEvent> Sequencer::peekRecordedMidiEvents() const
{
    std::vector<RecordedMidiEvent> out;
    std::size_t r = recordedMidiRead_.load(std::memory_order_acquire);
    const std::size_t w = recordedMidiWrite_.load(std::memory_order_acquire);
    while (r != w)
    {
        out.push_back(recordedMidiRing_[r]);
        r = (r + 1) & kRecordedMidiMask;
    }
    return out;
}

std::vector<RecordedMidiEvent> Sequencer::drainRecordedMidiEvents()
{
    std::vector<RecordedMidiEvent> out;
    std::size_t r = recordedMidiRead_.load(std::memory_order_relaxed);
    const std::size_t w = recordedMidiWrite_.load(std::memory_order_acquire);
    while (r != w)
    {
        out.push_back(recordedMidiRing_[r]);
        r = (r + 1) & kRecordedMidiMask;
    }
    recordedMidiRead_.store(r, std::memory_order_release);
    return out;
}

std::vector<RecordedMidiEvent> Sequencer::stopMidiRecording()
{
    midiRecordingActive_.store(false, std::memory_order_release);
    std::vector<RecordedMidiEvent> out;
    std::size_t r = recordedMidiRead_.load(std::memory_order_relaxed);
    const std::size_t w = recordedMidiWrite_.load(std::memory_order_acquire);
    while (r != w)
    {
        out.push_back(recordedMidiRing_[r]);
        r = (r + 1) & kRecordedMidiMask;
    }
    recordedMidiRead_.store(r, std::memory_order_release);
    midiRecordTargetTrack_.store(-1, std::memory_order_relaxed);
    return out;
}

void Sequencer::pushRecordedMidiEvent(const RecordedMidiEvent& ev) noexcept
{
    const std::size_t w = recordedMidiWrite_.load(std::memory_order_relaxed);
    const std::size_t next = (w + 1) & kRecordedMidiMask;
    const std::size_t r = recordedMidiRead_.load(std::memory_order_acquire);
    if (next == r)
        return; // Ring full — drop cleanly without blocking
    recordedMidiRing_[w] = ev;
    recordedMidiWrite_.store(next, std::memory_order_release);
}

void Sequencer::drainLiveMidiInput(int numSamples) noexcept
{
    MidiInputQueue* queue = midiInputQueue_.load(std::memory_order_acquire);
    if (queue == nullptr || scratch_ == nullptr)
        return;

    const int maxOffset = std::max(0, numSamples - 1);
    const bool recArmed = midiRecordingActive_.load(std::memory_order_acquire);
    const bool recActive = recArmed && playing_.load(std::memory_order_relaxed);
    const int recTrack = recArmed ? midiRecordTargetTrack_.load(std::memory_order_relaxed) : -1;

    // When recording transitions from pre-count/stopped into active playback, flush any downbeat notes
    // already held from the end of pre-count so early beat-1 hits are never dropped.
    if (recActive && !wasMidiRecActive_ && recTrack >= 0 && recTrack < kMaxTracks)
    {
        for (int n = 0; n < 128; ++n)
        {
            const auto& held = recPreRollHeld_[static_cast<std::size_t>(n)];
            if (held.velocity > 0)
            {
                pushRecordedMidiEvent({position_, recTrack, held.status, static_cast<std::uint8_t>(n), held.velocity});
                recPreRollHeld_[static_cast<std::size_t>(n)] = {};
            }
        }
    }
    if (!recArmed)
        recPreRollHeld_.fill({});
    wasMidiRecActive_ = recActive;

    auto captureForRecording = [&](int trackIdx, std::uint8_t status, std::uint8_t d1, std::uint8_t d2, int sampleOffset) noexcept
    {
        if (recActive)
        {
            pushRecordedMidiEvent({position_ + sampleOffset, trackIdx, status, d1, d2});
        }
        else if (recArmed)
        {
            const std::uint8_t type = status & 0xF0;
            const std::size_t noteIdx = static_cast<std::size_t>(d1 & 0x7F);
            if (type == 0x90 && d2 > 0)
                recPreRollHeld_[noteIdx] = {status, d2};
            else if (type == 0x80 || (type == 0x90 && d2 == 0))
                recPreRollHeld_[noteIdx] = {};
        }
    };

    auto pushRoutedLiveMidi = [&](int sourceTrack, std::uint8_t status, std::uint8_t d1, std::uint8_t d2, int sampleOffset) noexcept
    {
        if (sourceTrack < 0 || sourceTrack >= kMaxTracks)
            return;
        const auto& tm = trackMix_[static_cast<std::size_t>(sourceTrack)];
        const int target = tm.instrumentTargetTrack.load(std::memory_order_relaxed);
        const int destTrack = (target >= 0 && target < kMaxTracks) ? target : sourceTrack;
        const int outCh = tm.midiOutputChannel.load(std::memory_order_relaxed);
        std::uint8_t outStatus = status;
        if (outCh >= 1 && outCh <= 16 && (status & 0x80) != 0 && (status & 0xF0) != 0xF0)
            outStatus = static_cast<std::uint8_t>((status & 0xF0) | ((outCh - 1) & 0x0F));
        scratch_->pushMidiEvent(destTrack, {sampleOffset, outStatus, d1, d2}, true);
    };

    auto releaseLiveNoteEverywhere = [&](std::uint8_t note, int sampleOffset) noexcept -> bool
    {
        bool releasedAny = false;
        const int n = note & 0x7F;
        for (int t = 0; t < kMaxTracks; ++t)
        {
            const auto idx = static_cast<std::size_t>(t);
            for (std::uint8_t ch = 0; ch < 16; ++ch)
            {
                if (scratch_->liveActiveNotes[idx][ch].test(n))
                {
                    scratch_->pushMidiEvent(t, {sampleOffset, static_cast<std::uint8_t>(0x80 | ch), static_cast<std::uint8_t>(n), 0}, true);
                    releasedAny = true;
                }
            }
        }
        return releasedAny;
    };

    auto releaseLiveSustainEverywhere = [&](int sampleOffset) noexcept -> bool
    {
        bool releasedAny = false;
        for (int t = 0; t < kMaxTracks; ++t)
        {
            const auto idx = static_cast<std::size_t>(t);
            const std::uint16_t mask = scratch_->liveSustainMask[idx];
            if (mask == 0)
                continue;
            for (std::uint8_t ch = 0; ch < 16; ++ch)
            {
                if ((mask & static_cast<std::uint16_t>(1u << ch)) != 0)
                {
                    scratch_->pushMidiEvent(t, {sampleOffset, static_cast<std::uint8_t>(0xB0 | ch), 64, 0}, true);
                    releasedAny = true;
                }
            }
            scratch_->liveSustainMask[idx] = 0;
        }
        return releasedAny;
    };

    LiveMidiMessage msg;
    while (queue->pop(msg))
    {
        const int offset = std::clamp(msg.sampleOffset, 0, maxOffset);
        const int msgCh = (msg.status & 0x0F) + 1;
        const std::uint8_t msgType = msg.status & 0xF0;
        const bool isLiveNoteOff = (msgType == 0x80) || (msgType == 0x90 && msg.data2 == 0);
        const bool isLiveSustainOff = (msgType == 0xB0 && msg.data1 == 64 && msg.data2 < 64);

        // If the user switched selected/armed MIDI tracks or channels while holding a note
        // (or sustain pedal), release it on the exact track(s) & channel(s) where it started
        // so shared multi-channel instruments (e.g. Kontakt) never get stuck notes.
        const bool alreadyReleasedNote = isLiveNoteOff && releaseLiveNoteEverywhere(msg.data1, offset);
        const bool alreadyReleasedSustain = isLiveSustainOff && releaseLiveSustainEverywhere(offset);
        const bool skipMonitorSend = alreadyReleasedNote || alreadyReleasedSustain;

        if (msg.targetTrack >= 0 && msg.targetTrack < kMaxTracks)
        {
            if (!skipMonitorSend)
                pushRoutedLiveMidi(msg.targetTrack, msg.status, msg.data1, msg.data2, offset);
            if (recArmed && msg.targetTrack == recTrack)
                captureForRecording(msg.targetTrack, msg.status, msg.data1, msg.data2, offset);
            continue;
        }

        // When not actively recording, selecting any unarmed MIDI track lets you play its instrument
        // immediately without having to arm it (or disarm other previously armed tracks).
        if (!recArmed)
        {
            const int sel = selectedTrack_.load(std::memory_order_relaxed);
            if (sel >= 0 && sel < kMaxTracks)
            {
                const auto& tm = trackMix_[static_cast<std::size_t>(sel)];
                if (tm.isMidi.load(std::memory_order_relaxed) && !tm.midiArmed.load(std::memory_order_relaxed))
                {
                    if (!skipMonitorSend && tm.midiMonitor.load(std::memory_order_relaxed))
                    {
                        const int filterCh = tm.midiInputChannel.load(std::memory_order_relaxed);
                        if (filterCh == 0 || filterCh == msgCh)
                            pushRoutedLiveMidi(sel, msg.status, msg.data1, msg.data2, offset);
                    }
                    continue;
                }
            }
        }

        bool anyArmedMidi = false;
        bool recordedForTarget = false;
        for (int t = 0; t < kMaxTracks; ++t)
        {
            const auto& tm = trackMix_[static_cast<std::size_t>(t)];
            if (!tm.isMidi.load(std::memory_order_relaxed) || !tm.midiArmed.load(std::memory_order_relaxed))
                continue;
            anyArmedMidi = true;
            const int filterCh = tm.midiInputChannel.load(std::memory_order_relaxed);
            if (filterCh == 0 || filterCh == msgCh)
            {
                if (!skipMonitorSend && tm.midiMonitor.load(std::memory_order_relaxed))
                    pushRoutedLiveMidi(t, msg.status, msg.data1, msg.data2, offset);
                if (recArmed && t == recTrack)
                {
                    captureForRecording(t, msg.status, msg.data1, msg.data2, offset);
                    recordedForTarget = true;
                }
            }
        }
        // When no MIDI track is armed, route live MIDI to the currently selected MIDI track so it can be auditioned live
        if (!anyArmedMidi && !skipMonitorSend)
        {
            const int sel = selectedTrack_.load(std::memory_order_relaxed);
            if (sel >= 0 && sel < kMaxTracks)
            {
                const auto& tm = trackMix_[static_cast<std::size_t>(sel)];
                if (tm.isMidi.load(std::memory_order_relaxed) && tm.midiMonitor.load(std::memory_order_relaxed))
                {
                    const int filterCh = tm.midiInputChannel.load(std::memory_order_relaxed);
                    if (filterCh == 0 || filterCh == msgCh)
                        pushRoutedLiveMidi(sel, msg.status, msg.data1, msg.data2, offset);
                }
            }
        }
        // Fallback: if recording is active on recTrack even before snapshot arm sync, capture the event
        if (recArmed && !recordedForTarget && recTrack >= 0 && recTrack < kMaxTracks)
        {
            const int filterCh = trackMix_[static_cast<std::size_t>(recTrack)].midiInputChannel.load(std::memory_order_relaxed);
            if (filterCh == 0 || filterCh == msgCh)
                captureForRecording(recTrack, msg.status, msg.data1, msg.data2, offset);
        }
    }
}

void Sequencer::sendMidiAllNotesOff(int offsetInBlock) noexcept
{
    if (scratch_ == nullptr)
        return;

    const int safeOffset = std::max(0, offsetInBlock);
    for (int t = 0; t < kMaxTracks; ++t)
    {
        const auto idx = static_cast<std::size_t>(t);
        const std::uint16_t mask = scratch_->trackActiveChannelsMask[idx];
        if (mask == 0)
            continue;

        for (std::uint8_t ch = 0; ch < 16; ++ch)
        {
            if ((mask & static_cast<std::uint16_t>(1u << ch)) != 0)
            {
                scratch_->pushMidiEvent(t, {safeOffset, static_cast<std::uint8_t>(0xB0 | ch), 64, 0});   // Sustain Off
                scratch_->pushMidiEvent(t, {safeOffset, static_cast<std::uint8_t>(0xB0 | ch), 123, 0});  // All Notes Off
            }
        }
        scratch_->trackActiveChannelsMask[idx] = 0;
        scratch_->liveSustainMask[idx] = 0;
        for (auto& m : scratch_->seqActiveNotes[idx])
            m.reset();
        for (auto& m : scratch_->liveActiveNotes[idx])
            m.reset();
    }
}

bool Sequencer::isMidiHostTrackAudible(int hostTrack, bool anySolo) const noexcept
{
    if (hostTrack < 0 || hostTrack >= kMaxTracks)
        return false;
    const auto& hm = trackMix_[static_cast<std::size_t>(hostTrack)];
    if (!hm.muted.load(std::memory_order_relaxed) && (!anySolo || hm.solo.load(std::memory_order_relaxed)))
        return true;

    // A shared-instrument host track must still accept MIDI events from any audible child track targeting it.
    for (int t = 0; t < kMaxTracks; ++t)
    {
        const auto& tm = trackMix_[static_cast<std::size_t>(t)];
        if (tm.instrumentTargetTrack.load(std::memory_order_relaxed) != hostTrack)
            continue;
        if (!tm.muted.load(std::memory_order_relaxed) && (!anySolo || tm.solo.load(std::memory_order_relaxed)))
            return true;
    }
    return false;
}

void Sequencer::releaseOrphanedSequencedMidiNotes(int offsetInBlock) noexcept
{
    if (scratch_ == nullptr || current_ == nullptr)
        return;

    const int safeOffset = std::max(0, offsetInBlock);
    const auto& midiEvs = current_->midiEvents;
    const auto startIt = std::lower_bound(midiEvs.begin(), midiEvs.end(), position_,
                                          [](const PlaybackMidiEvent& e, std::int64_t pos) { return e.samplePosition < pos; });

    for (int t = 0; t < kMaxTracks; ++t)
    {
        const auto idx = static_cast<std::size_t>(t);
        for (std::uint8_t ch = 0; ch < 16; ++ch)
        {
            auto& seqMask = scratch_->seqActiveNotes[idx][ch];
            if (!seqMask.any())
                continue;

            const auto& liveMask = scratch_->liveActiveNotes[idx][ch];
            const std::uint8_t noteOnStatus = static_cast<std::uint8_t>(0x90 | ch);
            const std::uint8_t noteOffStatus = static_cast<std::uint8_t>(0x80 | ch);

            for (int note = 0; note < 128; ++note)
            {
                if (!seqMask.test(note))
                    continue;

                // Check whether the newly adopted snapshot still has an upcoming NoteOff for (t, ch, note)
                // before any new NoteOn for the same (t, ch, note).
                bool hasPendingNoteOff = false;
                for (auto it = startIt; it != midiEvs.end(); ++it)
                {
                    if (it->track != t || (it->data1 & 0x7F) != note)
                        continue;
                    if (it->status == noteOffStatus || (it->status == noteOnStatus && it->data2 == 0))
                    {
                        hasPendingNoteOff = true;
                        break;
                    }
                    if (it->status == noteOnStatus && it->data2 > 0)
                    {
                        break;
                    }
                }

                if (!hasPendingNoteOff)
                {
                    if (!liveMask.test(note))
                        scratch_->pushMidiEvent(t, {safeOffset, noteOffStatus, static_cast<std::uint8_t>(note), 0}, false);
                    seqMask.clear(note);
                }
            }
        }
    }
}

void Sequencer::releaseSequencedMidiNotesAt(int offsetInBlock) noexcept
{
    if (scratch_ == nullptr)
        return;

    const int safeOffset = std::max(0, offsetInBlock);
    for (int t = 0; t < kMaxTracks; ++t)
    {
        const auto idx = static_cast<std::size_t>(t);
        for (std::uint8_t ch = 0; ch < 16; ++ch)
        {
            auto& seqMask = scratch_->seqActiveNotes[idx][ch];
            if (!seqMask.any())
                continue;

            const auto& liveMask = scratch_->liveActiveNotes[idx][ch];
            const std::uint8_t noteOffStatus = static_cast<std::uint8_t>(0x80 | ch);
            for (int note = 0; note < 128; ++note)
            {
                if (seqMask.test(note) && !liveMask.test(note))
                {
                    scratch_->pushMidiEvent(t, {safeOffset, noteOffStatus, static_cast<std::uint8_t>(note), 0}, false);
                }
            }
            seqMask.reset();
        }
    }
}

bool Sequencer::hasVoicesFrom(const PlaybackSnapshot* snapshot) const noexcept
{
    return std::any_of(voices_.begin(), voices_.end(),
                       [snapshot](const Voice& v) { return v.active && v.owner == snapshot; });
}

} // namespace trami
