#include "engine/AudioEngine.h"

namespace trami
{

AudioEngine::AudioEngine()
    : sampleRate_(44100.0)
    , sequencer_(std::make_unique<Sequencer>(exchange_, sampleRate_))
{
    sequencer_->setPluginProcessor(&pluginHost_);
    sequencer_->setMidiInputQueue(&midiInputQueue_);
}

AudioEngine::~AudioEngine()
{
    midiDeviceWatcher_.reset();
    cancelPendingUpdate();
    stopTimer();
    deviceManager_.removeChangeListener(this);
    saveDeviceSettings();
    deviceManager_.removeMidiInputDeviceCallback({}, this);
    deviceManager_.removeAudioCallback(this);
    deviceManager_.closeAudioDevice();
    if (sequencer_ != nullptr)
    {
        sequencer_->setMidiInputQueue(nullptr);
        sequencer_->setPluginProcessor(nullptr);
    }
    pluginHost_.closeAllEditors();
    pluginHost_.clearAllChains();
    sequencer_.reset();
}

juce::File AudioEngine::deviceSettingsFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("TramiLoop")
        .getChildFile("audio_midi_settings.xml");
}

void AudioEngine::saveDeviceSettings() const
{
    if (auto xml = deviceManager_.createStateXml())
    {
        const auto file = deviceSettingsFile();
        file.getParentDirectory().createDirectory();
        xml->writeTo(file);
    }
}

void AudioEngine::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &deviceManager_)
        saveDeviceSettings();
}

juce::String AudioEngine::start()
{
    std::unique_ptr<juce::XmlElement> savedXml;
    const auto settingsFile = deviceSettingsFile();
    if (settingsFile.existsAsFile())
        savedXml = juce::XmlDocument::parse(settingsFile);
    const bool hasSavedState = (savedXml != nullptr);

    // Restore saved Audio/MIDI device setup if present; fall back gracefully if hardware changed
    auto error = deviceManager_.initialise(32, 2, savedXml.get(), true);
    if (error.isNotEmpty())
        error = deviceManager_.initialise(2, 2, savedXml.get(), true);
    if (error.isNotEmpty())
        error = deviceManager_.initialise(0, 2, savedXml.get(), true);
    if (error.isNotEmpty() && hasSavedState)
        error = deviceManager_.initialiseWithDefaultDevices(2, 2);
    if (error.isNotEmpty())
        return error;

    auto* device = deviceManager_.getCurrentAudioDevice();
    if (device == nullptr)
        return "No audio device available.";

    // On first launch (no saved preferences), avoid ultra-tiny default buffer sizes (< 256 samples)
    // that can cause heavy VST3/AU instruments and effects to underrun out of the box.
    if (!hasSavedState && device->getCurrentBufferSizeSamples() > 0 && device->getCurrentBufferSizeSamples() < 256)
    {
        const auto availSizes = device->getAvailableBufferSizes();
        int preferred = 0;
        for (int sz : availSizes)
        {
            if (sz >= 256 && sz <= 512)
            {
                preferred = sz;
                break;
            }
        }
        if (preferred >= 256)
        {
            auto setup = deviceManager_.getAudioDeviceSetup();
            setup.bufferSize = preferred;
            deviceManager_.setAudioDeviceSetup(setup, true);
            device = deviceManager_.getCurrentAudioDevice();
            if (device == nullptr)
                return "No audio device available.";
        }
    }

    sampleRate_ = device->getCurrentSampleRate();
    currentBlockSize_.store(std::max(1, device->getCurrentBufferSizeSamples()), std::memory_order_relaxed);
    sequencer_ = std::make_unique<Sequencer>(exchange_, sampleRate_);
    sequencer_->setPluginProcessor(&pluginHost_);
    sequencer_->setMidiInputQueue(&midiInputQueue_);
    pluginHost_.prepareToPlay(sampleRate_, std::max(device->getCurrentBufferSizeSamples(), 512));
    deviceManager_.addAudioCallback(this);
    deviceManager_.addMidiInputDeviceCallback({}, this);
    if (!hasSavedState)
        enableAllAvailableMidiInputs();
    syncMidiDevicesFromOs();
    midiDeviceWatcher_ = std::make_unique<MidiDeviceWatcher>([this]() {
        midiDevicesChanged_.store(true, std::memory_order_release);
        triggerAsyncUpdate();
    });
    deviceManager_.addChangeListener(this);
    startTimerHz(10);
    return {};
}

int AudioEngine::inputLatencySamples() const noexcept
{
    if (auto* device = deviceManager_.getCurrentAudioDevice())
        return device->getInputLatencyInSamples();
    return 0;
}

int AudioEngine::outputLatencySamples() const noexcept
{
    if (auto* device = deviceManager_.getCurrentAudioDevice())
        return device->getOutputLatencyInSamples();
    return 0;
}

int AudioEngine::recordingLatencySamples() const noexcept
{
    const int pdcLat = (sequencer_ != nullptr) ? sequencer_->totalLatencySamples() : 0;
    return inputLatencySamples() + pdcLat;
}

int AudioEngine::numInputChannels() const noexcept
{
    if (auto* device = deviceManager_.getCurrentAudioDevice())
    {
        const int activeCount = device->getActiveInputChannels().countNumberOfSetBits();
        if (activeCount > 0)
            return std::min(activeCount, AudioRecorder::kMaxInputChannels);
        const int totalNames = device->getInputChannelNames().size();
        if (totalNames > 0)
            return std::min(totalNames, AudioRecorder::kMaxInputChannels);
        return 0;
    }
    return recorder_.activeInputChannels();
}

juce::String AudioEngine::inputDeviceName() const
{
    const auto setup = deviceManager_.getAudioDeviceSetup();
    if (setup.inputDeviceName.isNotEmpty())
        return setup.inputDeviceName;
    if (auto* device = deviceManager_.getCurrentAudioDevice())
    {
        if (device->getActiveInputChannels().countNumberOfSetBits() > 0 || !device->getInputChannelNames().isEmpty())
            return device->getName();
    }
    return {};
}

juce::StringArray AudioEngine::inputChannelNames() const
{
    juce::StringArray names;
    if (auto* device = deviceManager_.getCurrentAudioDevice())
    {
        const auto allNames = device->getInputChannelNames();
        const auto activeBits = device->getActiveInputChannels();
        if (activeBits.countNumberOfSetBits() > 0)
        {
            for (int i = 0; i < allNames.size() && names.size() < AudioRecorder::kMaxInputChannels; ++i)
            {
                if (activeBits[i])
                    names.add(allNames[i].isNotEmpty() ? allNames[i] : ("Input " + juce::String(i + 1)));
            }
        }
        else
        {
            for (int i = 0; i < allNames.size() && names.size() < AudioRecorder::kMaxInputChannels; ++i)
                names.add(allNames[i].isNotEmpty() ? allNames[i] : ("Input " + juce::String(i + 1)));
        }
    }
    return names;
}

std::pair<float, float> AudioEngine::inputPeakLevels(int inputChannel, bool stereo) const noexcept
{
    return recorder_.inputPeakLevels(inputChannel, stereo);
}

std::pair<float, float> AudioEngine::trackMeterLevels(const PatternTrack& track, int trackIndex) const noexcept
{
    auto [playL, playR] = (sequencer_ != nullptr)
        ? sequencer_->trackPeakLevels(trackIndex)
        : std::make_pair(0.0f, 0.0f);

    if (track.armed && !track.isMidi())
    {
        const auto [inL, inR] = recorder_.inputPeakLevels(track.inputChannel, track.inputStereo);
        const float gain = std::max(0.0f, track.mix.volume);
        playL = std::max(playL, inL * gain);
        playR = std::max(playR, inR * gain);
    }
    return {playL, playR};
}

juce::Array<juce::MidiDeviceInfo> AudioEngine::availableMidiInputs() const
{
    return juce::MidiInput::getAvailableDevices();
}

bool AudioEngine::isMidiInputEnabled(const juce::String& identifier) const
{
    return deviceManager_.isMidiInputDeviceEnabled(identifier);
}

void AudioEngine::setMidiInputEnabled(const juce::String& identifier, bool enabled)
{
    if (identifier.isEmpty())
        return;
    deviceManager_.setMidiInputDeviceEnabled(identifier, enabled);
    saveDeviceSettings();
}

void AudioEngine::enableAllAvailableMidiInputs()
{
    for (const auto& info : juce::MidiInput::getAvailableDevices())
    {
        if (!deviceManager_.isMidiInputDeviceEnabled(info.identifier))
            deviceManager_.setMidiInputDeviceEnabled(info.identifier, true);
    }
}

void AudioEngine::sendAuditionMidi(int trackIndex, std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept
{
    LiveMidiMessage msg;
    msg.status = status;
    msg.data1 = data1;
    msg.data2 = data2;
    msg.targetTrack = trackIndex;
    midiInputQueue_.push(msg);
}

void AudioEngine::sendVirtualMidi(std::uint8_t status, std::uint8_t data1, std::uint8_t data2, int targetTrack) noexcept
{
    LiveMidiMessage msg;
    msg.status = status;
    msg.data1 = data1;
    msg.data2 = data2;
    msg.targetTrack = targetTrack;
    midiInputQueue_.push(msg);
    midiActivityCount_.fetch_add(1, std::memory_order_relaxed);
}

void AudioEngine::setMidiDeviceProfiles(const std::vector<MidiDeviceProfile>& profiles)
{
    {
        const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
        midiDeviceEntries_.clear();
        for (const auto& p : profiles)
        {
            const std::string key = p.storageKey();
            if (key.empty())
                continue;
            DeviceProfileEntry entry;
            entry.deviceId = p.deviceId;
            entry.deviceName = p.deviceName;
            entry.enableInstrument = p.enableInstrument;
            entry.enableController = p.enableController;
            entry.mapper = std::make_shared<MidiRemoteMapper>();
            entry.mapper->setAllBindings(p.bindings);
            midiDeviceEntries_[key] = std::move(entry);
        }
    }
    syncMidiDevicesFromOs();
}

std::vector<MidiDeviceProfile> AudioEngine::midiDeviceProfiles() const
{
    const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
    std::vector<MidiDeviceProfile> out;
    out.reserve(midiDeviceEntries_.size());
    for (const auto& [key, entry] : midiDeviceEntries_)
    {
        MidiDeviceProfile p;
        p.deviceId = entry.deviceId;
        p.deviceName = !entry.deviceName.empty() ? entry.deviceName : key;
        p.enableInstrument = entry.enableInstrument;
        p.enableController = entry.enableController;
        if (entry.mapper != nullptr)
            p.bindings = entry.mapper->allBindings();
        out.push_back(std::move(p));
    }
    return out;
}

MidiDeviceProfile AudioEngine::midiDeviceProfile(const juce::String& deviceId, const juce::String& deviceName) const
{
    MidiDeviceProfile p;
    p.deviceId = deviceId.toStdString();
    p.deviceName = deviceName.toStdString();
    const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);

    auto findEntry = [&]() -> const DeviceProfileEntry* {
        if (!p.deviceId.empty())
        {
            if (auto it = midiDeviceEntries_.find(p.deviceId); it != midiDeviceEntries_.end())
                return &it->second;
        }
        if (!p.deviceName.empty())
        {
            if (auto it = midiDeviceEntries_.find(p.deviceName); it != midiDeviceEntries_.end())
            {
                if (it->second.deviceId.empty() || p.deviceId.empty() || it->second.deviceId == p.deviceId)
                    return &it->second;
            }
        }
        return nullptr;
    };

    if (const auto* entry = findEntry())
    {
        if (!entry->deviceId.empty())
            p.deviceId = entry->deviceId;
        if (p.deviceName.empty() && !entry->deviceName.empty())
            p.deviceName = entry->deviceName;
        p.enableInstrument = entry->enableInstrument;
        p.enableController = entry->enableController;
        if (entry->mapper != nullptr)
            p.bindings = entry->mapper->allBindings();
    }
    return p;
}

void AudioEngine::setMidiDeviceRoles(const juce::String& deviceId, const juce::String& deviceName,
                                     bool enableInstrument, bool enableController)
{
    const std::string id = deviceId.toStdString();
    const std::string name = deviceName.toStdString();
    const std::string key = !id.empty() ? id : name;
    if (key.empty())
        return;

    const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
    // Migrate legacy name-only entry if a stable endpoint ID is now known
    if (!id.empty() && !name.empty() && id != name && midiDeviceEntries_.find(id) == midiDeviceEntries_.end())
    {
        if (auto legacy = midiDeviceEntries_.find(name); legacy != midiDeviceEntries_.end() && legacy->second.deviceId.empty())
        {
            auto migrated = std::move(legacy->second);
            midiDeviceEntries_.erase(legacy);
            migrated.deviceId = id;
            migrated.deviceName = name;
            midiDeviceEntries_[id] = std::move(migrated);
        }
    }

    auto& entry = midiDeviceEntries_[key];
    if (!id.empty())
        entry.deviceId = id;
    if (!name.empty())
        entry.deviceName = name;
    if (entry.mapper == nullptr)
        entry.mapper = std::make_shared<MidiRemoteMapper>();
    entry.enableInstrument = enableInstrument;
    entry.enableController = enableController;
}

void AudioEngine::deleteMidiDeviceProfile(const juce::String& deviceKey)
{
    const std::string key = deviceKey.toStdString();
    if (key.empty())
        return;
    const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
    midiDeviceEntries_.erase(key);
}

MidiRemoteMapper& AudioEngine::midiRemoteForDevice(const juce::String& deviceId, const juce::String& deviceName)
{
    const std::string id = deviceId.toStdString();
    const std::string name = deviceName.toStdString();
    const std::string key = !id.empty() ? id : name;
    if (key.empty())
        return midiRemote_;

    const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
    if (!id.empty() && !name.empty() && id != name && midiDeviceEntries_.find(id) == midiDeviceEntries_.end())
    {
        if (auto legacy = midiDeviceEntries_.find(name); legacy != midiDeviceEntries_.end() && legacy->second.deviceId.empty())
        {
            auto migrated = std::move(legacy->second);
            midiDeviceEntries_.erase(legacy);
            migrated.deviceId = id;
            migrated.deviceName = name;
            midiDeviceEntries_[id] = std::move(migrated);
        }
    }

    auto& entry = midiDeviceEntries_[key];
    if (!id.empty())
        entry.deviceId = id;
    if (!name.empty())
        entry.deviceName = name;
    if (entry.mapper == nullptr)
        entry.mapper = std::make_shared<MidiRemoteMapper>();
    return *entry.mapper;
}

void AudioEngine::syncMidiDevicesFromOs()
{
    const auto liveDevices = juce::MidiInput::getAvailableDevices();
    bool profilesUpdated = false;

    {
        const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
        for (const auto& info : liveDevices)
        {
            const std::string id = info.identifier.toStdString();
            const std::string name = info.name.toStdString();
            if (id.empty())
                continue;

            if (auto it = midiDeviceEntries_.find(id); it != midiDeviceEntries_.end())
            {
                if (!name.empty() && it->second.deviceName != name)
                {
                    it->second.deviceName = name;
                    profilesUpdated = true;
                }
            }
            else if (!name.empty())
            {
                if (auto legacy = midiDeviceEntries_.find(name);
                    legacy != midiDeviceEntries_.end() && legacy->second.deviceId.empty())
                {
                    auto migrated = std::move(legacy->second);
                    midiDeviceEntries_.erase(legacy);
                    migrated.deviceId = id;
                    migrated.deviceName = name;
                    midiDeviceEntries_[id] = std::move(migrated);
                    profilesUpdated = true;
                }
            }
        }
    }

    midiDevicesRevision_.fetch_add(1, std::memory_order_release);
    if (profilesUpdated && onRemoteMappingChanged)
        onRemoteMappingChanged();
    if (onMidiDevicesChanged)
        onMidiDevicesChanged();
}

std::uint64_t AudioEngine::totalRemoteBindingRevision() const noexcept
{
    std::uint64_t total = midiRemote_.bindingRevision();
    const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
    for (const auto& [name, entry] : midiDeviceEntries_)
    {
        if (entry.mapper != nullptr)
            total += entry.mapper->bindingRevision();
    }
    return total;
}

void AudioEngine::handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message)
{
    bool allowInstrument = true;
    bool allowController = true;
    std::shared_ptr<MidiRemoteMapper> devMapper;
    std::shared_ptr<MidiRemoteMapper> learningDevMapper;

    {
        const std::string devId = (source != nullptr) ? source->getIdentifier().toStdString() : std::string();
        const std::string devName = (source != nullptr) ? source->getName().toStdString() : std::string();
        const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
        const DeviceProfileEntry* matchedEntry = nullptr;
        if (!devId.empty())
        {
            if (auto it = midiDeviceEntries_.find(devId); it != midiDeviceEntries_.end())
                matchedEntry = &it->second;
        }
        if (matchedEntry == nullptr && !devName.empty())
        {
            if (auto it = midiDeviceEntries_.find(devName); it != midiDeviceEntries_.end() && it->second.deviceId.empty())
                matchedEntry = &it->second;
        }
        if (matchedEntry != nullptr)
        {
            allowInstrument = matchedEntry->enableInstrument;
            allowController = matchedEntry->enableController;
            devMapper = matchedEntry->mapper;
        }
        // Check if any device profile is currently armed for MIDI Learn
        for (const auto& [key, entry] : midiDeviceEntries_)
        {
            if (entry.mapper != nullptr && entry.mapper->learningAction().has_value())
            {
                const bool matchesSource = (devId.empty() && devName.empty()) ||
                                           (!devId.empty() && (key == devId || entry.deviceId == devId)) ||
                                           (entry.deviceId.empty() && !devName.empty() && key == devName);
                if (matchesSource)
                    learningDevMapper = entry.mapper;
                break;
            }
        }
    }

    if (message.isSysEx())
    {
        if (allowController && midiRemote_.processSysEx(message.getSysExData(), message.getSysExDataSize()))
        {
            midiActivityCount_.fetch_add(1, std::memory_order_relaxed);
            triggerAsyncUpdate();
        }
        return;
    }

    const int size = message.getRawDataSize();
    if (size <= 0 || size > 3)
        return;

    const auto* raw = message.getRawData();
    const std::uint8_t status = raw[0];
    // Ignore System Common / Real-Time messages (MIDI Clock 0xF8, Active Sensing 0xFE, etc.)
    // from other open MIDI apps or virtual ports so they never flood live MIDI or glitch plugins.
    if (status >= 0xF0)
        return;
    const std::uint8_t d1 = (size >= 2) ? raw[1] : 0;
    const std::uint8_t d2 = (size >= 3) ? raw[2] : 0;

    // 1. Intercept active per-device MIDI Learn first (consumes message so synth never sounds while learning)
    if (learningDevMapper != nullptr && learningDevMapper->processChannelMessage(status, d1, d2))
    {
        midiActivityCount_.fetch_add(1, std::memory_order_relaxed);
        triggerAsyncUpdate();
        return;
    }

    // 2. Intercept per-device & global mapped remote control actions before musical track routing
    if (allowController)
    {
        if (devMapper != nullptr && devMapper->processChannelMessage(status, d1, d2))
        {
            midiActivityCount_.fetch_add(1, std::memory_order_relaxed);
            triggerAsyncUpdate();
            return;
        }
        if (midiRemote_.processChannelMessage(status, d1, d2))
        {
            midiActivityCount_.fetch_add(1, std::memory_order_relaxed);
            triggerAsyncUpdate();
            return;
        }
    }

    // 3. If this device is configured as Controller-Only (enableInstrument == false),
    // never forward unmapped buttons/pads/CC to musical instrument tracks!
    if (!allowInstrument)
    {
        midiActivityCount_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    LiveMidiMessage msg;
    msg.status = status;
    msg.data1 = d1;
    msg.data2 = d2;
    msg.targetTrack = -1; // Route to armed MIDI tracks

    // Compute intra-block sample offset relative to the start of the active audio callback
    // so live MIDI notes are placed sample-accurately within the block instead of clumping at sample 0.
    const std::int64_t cbStart = lastCallbackTicks_.load(std::memory_order_relaxed);
    const int blkSize = std::max(1, currentBlockSize_.load(std::memory_order_relaxed));
    if (cbStart > 0)
    {
        const std::int64_t nowTicks = juce::Time::getHighResolutionTicks();
        const double elapsedSec = juce::Time::highResolutionTicksToSeconds(std::max<std::int64_t>(0, nowTicks - cbStart));
        const int estSample = static_cast<int>(elapsedSec * std::max(8000.0, sampleRate_));
        msg.sampleOffset = std::clamp(estSample, 0, blkSize - 1);
    }

    midiInputQueue_.push(msg);
    midiActivityCount_.fetch_add(1, std::memory_order_relaxed);
}

void AudioEngine::handleAsyncUpdate()
{
    if (midiDevicesChanged_.exchange(false, std::memory_order_acq_rel))
    {
        syncMidiDevicesFromOs();
#if defined(_WIN32)
        // WinMM caches port numbers asynchronously after CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL;
        // do one bounded follow-up check ~300 ms later (zero continuous polling).
        pendingWinMidiRefreshTicks_ = 3;
#endif
    }

    if (deviceConfigChanged_.exchange(false, std::memory_order_acq_rel))
    {
        if (onAudioDeviceConfigChanged)
            onAudioDeviceConfigChanged();
    }

    const std::uint64_t curRev = totalRemoteBindingRevision();
    if (curRev != lastNotifiedRemoteRev_)
    {
        lastNotifiedRemoteRev_ = curRev;
        if (onRemoteMappingChanged)
            onRemoteMappingChanged();
    }

    MidiRemoteEvent ev;
    while (midiRemote_.popPendingEvent(ev))
    {
        if (onRemoteAction)
            onRemoteAction(ev);
    }

    std::vector<std::shared_ptr<MidiRemoteMapper>> mappers;
    {
        const juce::SpinLock::ScopedLockType lk(midiProfilesLock_);
        for (const auto& [name, entry] : midiDeviceEntries_)
            if (entry.mapper != nullptr)
                mappers.push_back(entry.mapper);
    }
    for (auto& m : mappers)
    {
        while (m->popPendingEvent(ev))
        {
            if (onRemoteAction)
                onRemoteAction(ev);
        }
    }
}

AudioEngine::PerformanceMetrics AudioEngine::performanceMetrics() const noexcept
{
    PerformanceMetrics m;
    const float devCpu = static_cast<float>(deviceManager_.getCpuUsage());
    const float measCpu = dspLoad_.load(std::memory_order_relaxed);
    m.cpuLoad = std::clamp(std::max(devCpu, measCpu), 0.0f, 1.0f);

    if (sequencer_ != nullptr)
    {
        m.activeVoices = sequencer_->activeVoiceCount();
        m.pdcLatencySamples = sequencer_->totalLatencySamples();
    }

    const float voiceRatio = static_cast<float>(m.activeVoices) / 16.0f;
    const float peakCpu = peakDspLoad_.load(std::memory_order_relaxed);
    m.secondaryLoad = std::clamp(std::max(voiceRatio, peakCpu * 0.85f), 0.0f, 1.0f);
    return m;
}

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    if (device != nullptr)
    {
        const double prevSr = sampleRate_;
        const double sr = device->getCurrentSampleRate();
        bool srChanged = false;
        if (sr > 0.0)
        {
            srChanged = (std::abs(sr - prevSr) > 1.0);
            sampleRate_ = sr;
            if (sequencer_ != nullptr)
                sequencer_->setSampleRate(sampleRate_);
        }
        const int bufSz = device->getCurrentBufferSizeSamples();
        currentBlockSize_.store(std::max(1, bufSz), std::memory_order_relaxed);
        // Always prepare plugins with at least 512 samples maxBlockSize so sharing a small
        // hardware buffer (e.g. 64/128 samples set by another DAW) or variable CoreAudio blocks
        // never forces tiny sub-block chunking or overflows.
        pluginHost_.prepareToPlay(sampleRate_, std::max(bufSz, 512));
        if (srChanged)
        {
            deviceConfigChanged_.store(true, std::memory_order_release);
            triggerAsyncUpdate();
        }
    }
}

void AudioEngine::audioDeviceStopped()
{
    dspLoad_.store(0.0f, std::memory_order_relaxed);
    peakDspLoad_.store(0.0f, std::memory_order_relaxed);
    recorder_.clearInputPeaks();
    pluginHost_.releaseResources();
}

void AudioEngine::beginOfflineExport(double exportSampleRate, int exportBlockSize)
{
    if (sequencer_ != nullptr)
        sequencer_->requestPlaying(false);

    offlineExportActive_.store(true, std::memory_order_release);

    // Wait briefly for any in-flight real-time audio callback to exit before touching PluginHost.
    for (int i = 0; i < 200 && audioCallbackInFlight_.load(std::memory_order_acquire); ++i)
        juce::Thread::sleep(1);

    pluginHost_.prepareForOfflineExport(exportSampleRate > 0.0 ? exportSampleRate : sampleRate_,
                                        std::max(exportBlockSize, 512));
}

void AudioEngine::endOfflineExport()
{
    if (!offlineExportActive_.load(std::memory_order_acquire))
        return;

    const double liveSr = (sampleRate_ > 0.0) ? sampleRate_ : 44100.0;
    const int liveBlock = std::max(currentBlockSize_.load(std::memory_order_relaxed), 512);
    pluginHost_.finishOfflineExport(liveSr, liveBlock);

    offlineExportActive_.store(false, std::memory_order_release);
}

void AudioEngine::audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs,
                                                   int numOutputs, int numSamples,
                                                   const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;

    struct InFlightGuard
    {
        std::atomic<bool>& flag;
        explicit InFlightGuard(std::atomic<bool>& f) noexcept : flag(f) { flag.store(true, std::memory_order_release); }
        ~InFlightGuard() noexcept { flag.store(false, std::memory_order_release); }
    } inFlightGuard(audioCallbackInFlight_);

    if (offlineExportActive_.load(std::memory_order_acquire))
    {
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr)
                juce::FloatVectorOperations::clear(outputs[ch], numSamples);
        return;
    }

    const auto startTicks = juce::Time::getHighResolutionTicks();
    lastCallbackTicks_.store(startTicks, std::memory_order_relaxed);
    currentBlockSize_.store(std::max(1, numSamples), std::memory_order_relaxed);

    // Advance recorder pre-count, trigger audible pre-count clicks, and start playback when pre-count completes
    const auto adv = recorder_.advanceSamples(numSamples);
    if (adv.triggerClick && sequencer_ != nullptr)
        sequencer_->triggerCountInClick(adv.clickAccent, adv.clickOffset);
    if (adv.countInFinished && sequencer_ != nullptr)
        sequencer_->requestPlaying(true);
    if (numInputs > 0 && inputs != nullptr)
        recorder_.processInput(inputs, numInputs, numSamples);

    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear(outputs[ch], numSamples);

    if (numOutputs >= 2 && outputs[0] != nullptr && outputs[1] != nullptr)
        sequencer_->process(outputs[0], outputs[1], numSamples);

    const auto endTicks = juce::Time::getHighResolutionTicks();
    const double elapsedSec = juce::Time::highResolutionTicksToSeconds(endTicks - startTicks);
    const double sr = std::max(8000.0, sampleRate_);
    const double budgetSec = static_cast<double>(std::max(1, numSamples)) / sr;
    const float blockLoad = std::clamp(static_cast<float>(elapsedSec / budgetSec), 0.0f, 1.0f);

    const float prevAvg = dspLoad_.load(std::memory_order_relaxed);
    const float nextAvg = (blockLoad > prevAvg)
        ? (prevAvg + 0.35f * (blockLoad - prevAvg))
        : (prevAvg * 0.92f + blockLoad * 0.08f);
    dspLoad_.store(nextAvg, std::memory_order_relaxed);

    const float prevPeak = peakDspLoad_.load(std::memory_order_relaxed);
    const float nextPeak = std::max(blockLoad, prevPeak * 0.96f);
    peakDspLoad_.store(nextPeak, std::memory_order_relaxed);
}

} // namespace trami
