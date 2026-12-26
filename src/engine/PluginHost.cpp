#include "engine/PluginHost.h"
#include "engine/BuiltInFx.h"
#include "ui/VirtualMidiKeyboardWindow.h"

#include <algorithm>
#include <cstring>
#include <exception>

#if JUCE_MAC
#include <pthread/qos.h>
#endif

#if !JUCE_WINDOWS
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#endif

#if JUCE_WINDOWS
#include <cstdlib>
#include <windows.h>
#endif

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <immintrin.h>
#endif

namespace trami
{

#if JUCE_MAC
juce::Image captureNativeComponentSnapshotMac(juce::Component& comp);
#endif

namespace
{
inline void cpuRelax() noexcept
{
#if defined(__aarch64__) || defined(_M_ARM64)
    __asm__ __volatile__("yield" ::: "memory");
#elif defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    _mm_pause();
#endif
}

inline void elevateCurrentThreadToRealtimeAudio() noexcept
{
#if JUCE_MAC
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#elif JUCE_WINDOWS
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#endif
}

bool isImageNonBlank(const juce::Image& img)
{
    if (!img.isValid() || img.getWidth() < 8 || img.getHeight() < 8)
        return false;
    const juce::Colour first = img.getPixelAt(img.getWidth() / 4, img.getHeight() / 4);
    const int stepX = std::max(1, img.getWidth() / 12);
    const int stepY = std::max(1, img.getHeight() / 12);
    for (int y = stepY; y < img.getHeight() - stepY; y += stepY)
    {
        for (int x = stepX; x < img.getWidth() - stepX; x += stepX)
        {
            const juce::Colour c = img.getPixelAt(x, y);
            if (std::abs(c.getRed() - first.getRed()) +
                    std::abs(c.getGreen() - first.getGreen()) +
                    std::abs(c.getBlue() - first.getBlue()) > 14)
                return true;
        }
    }
    return false;
}

juce::Image captureEditorSnapshot(juce::Component& windowOrEditor)
{
    juce::Image img;
#if JUCE_MAC
    img = captureNativeComponentSnapshotMac(windowOrEditor);
#elif JUCE_WINDOWS
    if (auto* peer = windowOrEditor.getPeer())
    {
        if (HWND hwnd = static_cast<HWND>(peer->getNativeHandle()))
        {
            RECT rc{};
            if (GetClientRect(hwnd, &rc))
            {
                const int w = rc.right - rc.left;
                const int h = rc.bottom - rc.top;
                if (w > 4 && h > 4)
                {
                    HDC hdcWindow = GetDC(hwnd);
                    HDC hdcMem = CreateCompatibleDC(hdcWindow);
                    BITMAPINFO bmi{};
                    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    bmi.bmiHeader.biWidth = w;
                    bmi.bmiHeader.biHeight = -h;
                    bmi.bmiHeader.biPlanes = 1;
                    bmi.bmiHeader.biBitCount = 32;
                    bmi.bmiHeader.biCompression = BI_RGB;
                    void* bits = nullptr;
                    if (HBITMAP hbm = CreateDIBSection(hdcWindow, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0))
                    {
                        HGDIOBJ old = SelectObject(hdcMem, hbm);
                        if (PrintWindow(hwnd, hdcMem, PW_CLIENTONLY | 0x00000002) && bits != nullptr)
                        {
                            img = juce::Image(juce::Image::ARGB, w, h, true);
                            juce::Image::BitmapData dst(img, juce::Image::BitmapData::writeOnly);
                            const auto* src = static_cast<const std::uint8_t*>(bits);
                            for (int y = 0; y < h; ++y)
                            {
                                const std::uint8_t* row = src + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4;
                                for (int x = 0; x < w; ++x)
                                    dst.setPixelColour(x, y, juce::Colour::fromRGBA(row[x * 4 + 2], row[x * 4 + 1], row[x * 4 + 0], 255));
                            }
                        }
                        SelectObject(hdcMem, old);
                        DeleteObject(hbm);
                    }
                    DeleteDC(hdcMem);
                    ReleaseDC(hwnd, hdcWindow);
                }
            }
        }
    }
#endif
    if (!isImageNonBlank(img))
        img = windowOrEditor.createComponentSnapshot(windowOrEditor.getLocalBounds(), true, 1.0f);
    return img;
}
#if JUCE_WINDOWS
// Plain function with no C++ objects requiring stack unwinding so MSVC allows __try/__except (no C2712).
bool scanNextFileProtectedSEH(juce::PluginDirectoryScanner* scanner, juce::String* outName, bool* outHasMore)
{
    const UINT prevMode = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    bool ok = true;
    __try
    {
        *outHasMore = scanner->scanNextFile(true, *outName);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        ok = false;
    }
    SetErrorMode(prevMode);
    return ok;
}
#endif
} // namespace

class PluginHost::EditorWindow final : public juce::DocumentWindow, private juce::Timer
{
public:
    EditorWindow(const juce::String& title,
                 juce::AudioProcessorEditor* editor,
                 juce::AudioPluginInstance* ownerInstance,
                 std::string pluginKey,
                 std::function<void(const std::string&, const juce::Image&)> onSnapshot,
                 std::function<void(EditorWindow*)> onClose)
        : juce::DocumentWindow(title, juce::Colour(0xff1e1e24), juce::DocumentWindow::closeButton),
          ownerInstance_(ownerInstance),
          pluginKey_(std::move(pluginKey)),
          onSnapshot_(std::move(onSnapshot)),
          onClose_(std::move(onClose))
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editor, true);
        setResizable(editor->isResizable(), false);
        setAlwaysOnTop(true);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
        toFront(true);

        if (!pluginKey_.empty())
            startTimer(450);
    }

    ~EditorWindow() override { stopTimer(); }

    juce::AudioPluginInstance* ownerInstance() const noexcept { return ownerInstance_; }

    void captureNow()
    {
        if (pluginKey_.empty() || !onSnapshot_ || !isVisible())
            return;
        auto* target = getContentComponent() != nullptr ? getContentComponent() : static_cast<juce::Component*>(this);
        const juce::Image snap = captureEditorSnapshot(*target);
        if (isImageNonBlank(snap))
            onSnapshot_(pluginKey_, snap);
    }

    void closeButtonPressed() override
    {
        stopTimer();
        captureNow();
        if (onClose_)
            onClose_(this);
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto mods = key.getModifiers();
        if (!mods.isCommandDown() && !mods.isCtrlDown() && !mods.isAltDown())
        {
            auto* focused = juce::Component::getCurrentlyFocusedComponent();
            if (dynamic_cast<juce::TextEditor*>(focused) == nullptr)
            {
                if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr && vkb->isVisible())
                {
                    if (vkb->handleForwardedKeyPressed(key))
                        return true;
                }
            }
        }
        return juce::DocumentWindow::keyPressed(key);
    }

    bool keyStateChanged(bool isKeyDown) override
    {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (dynamic_cast<juce::TextEditor*>(focused) == nullptr)
        {
            if (auto* vkb = VirtualMidiKeyboardWindow::activeInstance(); vkb != nullptr && vkb->isVisible())
            {
                if (vkb->handleForwardedKeyStateChanged(isKeyDown))
                    return true;
            }
        }
        return juce::DocumentWindow::keyStateChanged(isKeyDown);
    }

private:
    void timerCallback() override
    {
        stopTimer();
        captureNow();
    }

    juce::AudioPluginInstance* ownerInstance_ = nullptr;
    std::string pluginKey_;
    std::function<void(const std::string&, const juce::Image&)> onSnapshot_;
    std::function<void(EditorWindow*)> onClose_;
};

PluginHost::PluginHost()
{
    formatManager_.addDefaultFormats();
    scratchBuffer_.setSize(16, 4096, false, true, false);
    for (auto& ts : tracks_)
    {
        ts.scratchBuffer.setSize(4, 4096, false, true, false);
        ts.liveMidi.ensureSize(2048);
    }
    loadPluginCache();
    startMidiWorkers();
}

PluginHost::~PluginHost()
{
    stopScanWorker();
    stopMidiWorkers();
    closeAllEditors();
    clearAllChains();
}

void PluginHost::startMidiWorkers()
{
    const unsigned hw = std::thread::hardware_concurrency();
    const int numWorkers = std::clamp(static_cast<int>(hw > 1 ? hw - 1 : 0), 0, 6);
    if (numWorkers <= 0)
        return;

    workersStop_.store(false, std::memory_order_relaxed);
    midiWorkers_.reserve(static_cast<std::size_t>(numWorkers));
    for (int i = 0; i < numWorkers; ++i)
        midiWorkers_.emplace_back([this]() { midiWorkerLoop(); });
}

void PluginHost::stopMidiWorkers()
{
    if (midiWorkers_.empty())
        return;
    workersStop_.store(true, std::memory_order_release);
    workerGeneration_.fetch_add(1, std::memory_order_acq_rel);
    workerGeneration_.notify_all();
    for (auto& th : midiWorkers_)
    {
        if (th.joinable())
            th.join();
    }
    midiWorkers_.clear();
}

void PluginHost::midiWorkerLoop()
{
    elevateCurrentThreadToRealtimeAudio();
    juce::ScopedNoDenormals noDenormals;
    std::uint64_t seenGen = workerGeneration_.load(std::memory_order_acquire);
    for (;;)
    {
        workerGeneration_.wait(seenGen, std::memory_order_acquire);
        if (workersStop_.load(std::memory_order_acquire))
            break;
        seenGen = workerGeneration_.load(std::memory_order_acquire);

        const int count = activeBatchCount_.load(std::memory_order_acquire);
        const MidiTrackJob* jobs = activeBatchJobs_.load(std::memory_order_acquire);
        if (jobs == nullptr || count <= 0)
            continue;

        for (;;)
        {
            const int idx = nextBatchJob_.fetch_add(1, std::memory_order_acq_rel);
            if (idx >= count)
                break;
            runMidiJob(jobs[idx]);
            completedBatchJobs_.fetch_add(1, std::memory_order_release);
        }
    }
}

void PluginHost::updateTrackCachedState(TrackDspSlot& ts) noexcept
{
    const bool activeInst = (ts.instrument.instance != nullptr && !ts.instrument.bypassed);
    ts.hasActiveInstrument.store(activeInst, std::memory_order_relaxed);
    int totalLat = 0;
    if (activeInst)
        totalLat += std::max(0, ts.instrument.latencySamples);
    totalLat += computeChainLatency(ts.fxChain);
    ts.cachedLatencySamples.store(totalLat, std::memory_order_relaxed);
}

void PluginHost::prepareToPlay(double sampleRate, int maxBlockSize)
{
    const juce::SpinLock::ScopedLockType lock(audioLock_);
    sampleRate_ = std::max(8000.0, sampleRate);
    maxBlockSize_ = std::clamp(maxBlockSize, 64, 4096);
    if (scratchBuffer_.getNumChannels() < 16 || scratchBuffer_.getNumSamples() < maxBlockSize_)
        scratchBuffer_.setSize(std::max(16, scratchBuffer_.getNumChannels()), std::max(4096, maxBlockSize_), false, true, false);

    auto prepSlot = [&](HostedSlot& s) {
        if (s.instance != nullptr)
        {
            s.instance->setRateAndBufferSizeDetails(sampleRate_, maxBlockSize_);
            s.instance->prepareToPlay(sampleRate_, maxBlockSize_);
            s.latencySamples = std::max(0, s.instance->getLatencySamples());
        }
    };
    auto prepChain = [&](std::vector<HostedSlot>& chain) {
        for (auto& s : chain)
            prepSlot(s);
    };

    for (auto& [id, ch] : clipChains_)
        prepChain(ch);
    for (int b = 0; b < Sequencer::kMaxBuses; ++b)
        cachedBusLatencySamples_[static_cast<std::size_t>(b)].store(0, std::memory_order_relaxed);
    for (auto& [b, ch] : busChains_)
    {
        prepChain(ch);
        if (b >= 0 && b < Sequencer::kMaxBuses)
            cachedBusLatencySamples_[static_cast<std::size_t>(b)].store(computeChainLatency(ch), std::memory_order_relaxed);
    }
    prepChain(masterChain_);
    cachedMasterLatencySamples_.store(computeChainLatency(masterChain_), std::memory_order_relaxed);

    for (auto& ts : tracks_)
    {
        const juce::SpinLock::ScopedLockType tLock(ts.lock);
        if (ts.scratchBuffer.getNumSamples() < maxBlockSize_)
            ts.scratchBuffer.setSize(std::max(4, ts.scratchBuffer.getNumChannels()), std::max(4096, maxBlockSize_), false, true, false);
        ts.liveMidi.ensureSize(2048);
        prepSlot(ts.instrument);
        prepChain(ts.fxChain);
        updateTrackCachedState(ts);
    }
}

void PluginHost::releaseResources()
{
    const juce::SpinLock::ScopedLockType lock(audioLock_);
    auto relChain = [](std::vector<HostedSlot>& chain) {
        for (auto& s : chain)
            if (s.instance != nullptr)
                s.instance->releaseResources();
    };
    for (auto& [id, ch] : clipChains_)
        relChain(ch);
    for (auto& [b, ch] : busChains_)
        relChain(ch);
    relChain(masterChain_);

    for (auto& ts : tracks_)
    {
        const juce::SpinLock::ScopedLockType tLock(ts.lock);
        if (ts.instrument.instance != nullptr)
            ts.instrument.instance->releaseResources();
        relChain(ts.fxChain);
    }
}

void PluginHost::resetForOfflineRender()
{
    const juce::SpinLock::ScopedLockType lock(audioLock_);
    auto resetChain = [](std::vector<HostedSlot>& chain) {
        for (auto& s : chain)
            if (s.instance != nullptr)
                s.instance->reset();
    };
    for (auto& [id, ch] : clipChains_)
        resetChain(ch);
    for (auto& [b, ch] : busChains_)
        resetChain(ch);
    resetChain(masterChain_);

    for (auto& ts : tracks_)
    {
        const juce::SpinLock::ScopedLockType tLock(ts.lock);
        if (ts.instrument.instance != nullptr)
            ts.instrument.instance->reset();
        resetChain(ts.fxChain);
        ts.missedSustainOffMask.store(0, std::memory_order_relaxed);
        ts.missedAllNotesOffMask.store(0, std::memory_order_relaxed);
        for (std::size_t ch = 0; ch < 16; ++ch)
        {
            ts.missedNoteOffLo[ch].store(0, std::memory_order_relaxed);
            ts.missedNoteOffHi[ch].store(0, std::memory_order_relaxed);
        }
    }
}

void PluginHost::prepareForOfflineExport(double sampleRate, int blockSize)
{
    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        auto setNonRtChain = [](std::vector<HostedSlot>& chain, bool nonRt) {
            for (auto& s : chain)
                if (s.instance != nullptr)
                    s.instance->setNonRealtime(nonRt);
        };
        for (auto& [id, ch] : clipChains_)
            setNonRtChain(ch, true);
        for (auto& [b, ch] : busChains_)
            setNonRtChain(ch, true);
        setNonRtChain(masterChain_, true);
        for (auto& ts : tracks_)
        {
            const juce::SpinLock::ScopedLockType tLock(ts.lock);
            if (ts.instrument.instance != nullptr)
                ts.instrument.instance->setNonRealtime(true);
            setNonRtChain(ts.fxChain, true);
        }
    }
    prepareToPlay(sampleRate, std::max(blockSize, 512));
    resetForOfflineRender();
}

void PluginHost::finishOfflineExport(double liveSampleRate, int liveBlockSize)
{
    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        auto setNonRtChain = [](std::vector<HostedSlot>& chain, bool nonRt) {
            for (auto& s : chain)
                if (s.instance != nullptr)
                    s.instance->setNonRealtime(nonRt);
        };
        for (auto& [id, ch] : clipChains_)
            setNonRtChain(ch, false);
        for (auto& [b, ch] : busChains_)
            setNonRtChain(ch, false);
        setNonRtChain(masterChain_, false);
        for (auto& ts : tracks_)
        {
            const juce::SpinLock::ScopedLockType tLock(ts.lock);
            if (ts.instrument.instance != nullptr)
                ts.instrument.instance->setNonRealtime(false);
            setNonRtChain(ts.fxChain, false);
        }
    }
    prepareToPlay(liveSampleRate, std::max(liveBlockSize, 512));
    resetForOfflineRender();
}

bool PluginHost::isAudioEffectPlugin(const juce::PluginDescription& desc) noexcept
{
    if (desc.isInstrument)
        return false;

    // Audio effects must accept audio input and produce audio output.
    // This filters out synths/instruments/generators with 0 inputs and MIDI-only plugins.
    if (desc.numInputChannels <= 0 || desc.numOutputChannels <= 0)
        return false;

    const auto cat = desc.category.trim().toLowerCase();
    if (cat.contains("midi") || cat.contains("music device") || cat.contains("generator"))
        return false;

    if (cat.contains("instrument") || cat.contains("synth") || cat.contains("sampler"))
    {
        if (!cat.contains("fx") && !cat.contains("effect"))
            return false;
    }

    return true;
}

bool PluginHost::isInstrumentPlugin(const juce::PluginDescription& desc) noexcept
{
    if (desc.numOutputChannels <= 0)
        return false;
    if (desc.isInstrument)
        return true;
    const auto cat = desc.category.trim().toLowerCase();
    return cat.contains("instrument") || cat.contains("synth") || cat.contains("music device");
}

juce::Array<juce::PluginDescription> PluginHost::availableEffectPlugins() const
{
    juce::Array<juce::PluginDescription> result = BuiltInFx::allDescriptions();
    for (const auto& desc : knownPlugins_.getTypes())
    {
        if (isAudioEffectPlugin(desc))
            result.add(desc);
    }
    return result;
}

juce::Array<juce::PluginDescription> PluginHost::availableInstrumentPlugins() const
{
    juce::Array<juce::PluginDescription> result = BuiltInFx::allInstrumentDescriptions();
    for (const auto& desc : knownPlugins_.getTypes())
    {
        if (isInstrumentPlugin(desc))
            result.add(desc);
    }
    return result;
}

juce::File PluginHost::pluginCacheFile() const
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("trami-loop")
        .getChildFile("known_plugins.xml");
}

bool PluginHost::hasCachedPluginScan() const
{
    return knownPlugins_.getNumTypes() > 0 || pluginCacheFile().existsAsFile();
}

void PluginHost::loadPluginCache()
{
    const auto f = pluginCacheFile();
    if (f.existsAsFile())
    {
        if (auto xml = juce::parseXML(f))
            knownPlugins_.recreateFromXml(*xml);
    }
}

void PluginHost::savePluginCache() const
{
    const auto f = pluginCacheFile();
    f.getParentDirectory().createDirectory();
    if (auto xml = knownPlugins_.createXml())
        xml->writeTo(f);
}

void PluginHost::beginDefaultPluginScan()
{
    stopScanWorker();
    activeScanner_.reset();
    scanFormatIndex_ = 0;
    scanSkippedCount_ = 0;
    scanScannedCount_ = 0;
    scanActive_ = true;

    const auto cacheDir = pluginCacheFile().getParentDirectory();
    cacheDir.createDirectory();

    // If a previous scan hard-crashed on a rogue plugin, blacklist it from the dead-man's-pedal file
    const auto deadMansPedal = cacheDir.getChildFile("plugin_scan_crash.txt");
    if (deadMansPedal.existsAsFile())
    {
        juce::StringArray crashedFiles;
        deadMansPedal.readLines(crashedFiles);
        for (const auto& line : crashedFiles)
        {
            const auto trimmed = line.trim();
            if (trimmed.isNotEmpty())
                knownPlugins_.addToBlacklist(trimmed);
        }
        deadMansPedal.deleteFile();
        savePluginCache();
    }
}

namespace
{

#if !JUCE_WINDOWS
void scanWorkerFatalSignalHandler(int) noexcept
{
    // Async-signal-safe immediate termination: exits with non-zero code so the parent
    // blacklists the crashing plugin, while preventing macOS ReportCrash notifications.
    _exit(99);
}
#else
LONG WINAPI scanWorkerWinUnhandledExceptionFilter(EXCEPTION_POINTERS*) noexcept
{
    _exit(99);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

void installScanWorkerCrashHandlers() noexcept
{
    std::set_terminate([]() noexcept { _exit(98); });
#if JUCE_WINDOWS
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    SetUnhandledExceptionFilter(&scanWorkerWinUnhandledExceptionFilter);
#else
    struct rlimit rl{0, 0};
    setrlimit(RLIMIT_CORE, &rl);

    struct sigaction sa{};
    sa.sa_handler = &scanWorkerFatalSignalHandler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NODEFER;

    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
    sigaction(SIGILL, &sa, nullptr);
    sigaction(SIGABRT, &sa, nullptr);
    sigaction(SIGFPE, &sa, nullptr);
    sigaction(SIGTRAP, &sa, nullptr);
#endif
}

int scanSingleFileWithFormatManager(juce::AudioPluginFormatManager& fm,
                                    const juce::String& formatName,
                                    const juce::String& fileOrIdentifier,
                                    const juce::String& outputXmlPath)
{
    juce::AudioPluginFormat* targetFormat = nullptr;
    for (int i = 0; i < fm.getNumFormats(); ++i)
    {
        if (auto* f = fm.getFormat(i); f != nullptr && f->getName() == formatName)
        {
            targetFormat = f;
            break;
        }
    }
    if (targetFormat == nullptr)
        return 2;

    juce::OwnedArray<juce::PluginDescription> found;
    try
    {
        targetFormat->findAllTypesForFile(found, fileOrIdentifier);
    }
    catch (...)
    {
        return 3;
    }

    auto root = std::make_unique<juce::XmlElement>("PLUGINS");
    for (const auto* desc : found)
    {
        if (desc != nullptr)
        {
            if (auto xml = desc->createXml())
                root->addChildElement(xml.release());
        }
    }

    const juce::File outFile(outputXmlPath);
    outFile.getParentDirectory().createDirectory();
    return root->writeTo(outFile) ? 0 : 4;
}

} // namespace

int PluginHost::runOutOfProcessScanWorker(const juce::String& formatName,
                                          const juce::String& fileOrIdentifier,
                                          const juce::String& outputXmlPath)
{
    installScanWorkerCrashHandlers();

    juce::AudioPluginFormatManager fm;
    fm.addDefaultFormats();

    return scanSingleFileWithFormatManager(fm, formatName, fileOrIdentifier, outputXmlPath);
}

int PluginHost::runPersistentScanWorker(const juce::String& workDirPath,
                                        const juce::String& /*sessionId*/)
{
    installScanWorkerCrashHandlers();

    const juce::File workDir(workDirPath);
    if (!workDir.isDirectory())
        return 1;

    juce::AudioPluginFormatManager fm;
    fm.addDefaultFormats();

    const juce::File quitFile = workDir.getChildFile("quit.flag");
    int nextJobId = 1;
    double lastActivityMs = juce::Time::getMillisecondCounterHiRes();
    constexpr double kIdleTimeoutMs = 60000.0;

    while (!quitFile.existsAsFile())
    {
#if JUCE_MAC || JUCE_LINUX
        // Exit immediately if parent TramiLoop process died or was force-quit
        if (::getppid() <= 1)
            break;
#endif
        const juce::File reqFile = workDir.getChildFile("job_" + juce::String(nextJobId) + ".req");
        if (!reqFile.existsAsFile())
        {
            if (juce::Time::getMillisecondCounterHiRes() - lastActivityMs > kIdleTimeoutMs)
                break;
            juce::Thread::sleep(5);
            continue;
        }

        juce::String formatName;
        juce::String fileOrId;
        juce::String outXmlPath;
        bool parsed = false;
        if (auto xml = juce::parseXML(reqFile))
        {
            formatName = xml->getStringAttribute("format");
            fileOrId = xml->getStringAttribute("file");
            outXmlPath = xml->getStringAttribute("out");
            parsed = formatName.isNotEmpty() && fileOrId.isNotEmpty() && outXmlPath.isNotEmpty();
        }
        reqFile.deleteFile();

        const int rc = parsed ? scanSingleFileWithFormatManager(fm, formatName, fileOrId, outXmlPath) : 5;

        const juce::File doneTmp = workDir.getChildFile("job_" + juce::String(nextJobId) + ".done.tmp");
        const juce::File doneFile = workDir.getChildFile("job_" + juce::String(nextJobId) + ".done");
        doneTmp.replaceWithText(rc == 0 ? "OK" : "ERR");
        doneTmp.moveFileTo(doneFile);

        ++nextJobId;
        lastActivityMs = juce::Time::getMillisecondCounterHiRes();
    }

    return 0;
}

bool PluginHost::ensureScanWorkerRunning()
{
    if (scanWorker_ != nullptr && scanWorker_->isRunning())
        return true;

    stopScanWorker();

    const auto exeFile = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    if (!exeFile.existsAsFile())
        return false;

    const auto sessionId = juce::Uuid().toString();
    scanWorkerDir_ = pluginCacheFile().getParentDirectory().getChildFile("scan_worker_" + sessionId);
    if (!scanWorkerDir_.createDirectory())
        return false;

    scanWorkerJobId_ = 0;

    juce::StringArray cmd;
    cmd.add(exeFile.getFullPathName());
    cmd.add("--scan-worker");
    cmd.add(scanWorkerDir_.getFullPathName());
    cmd.add(sessionId);

    auto proc = std::make_unique<juce::ChildProcess>();
    if (!proc->start(cmd, 0))
    {
        scanWorkerDir_.deleteRecursively();
        scanWorkerDir_ = juce::File();
        return false;
    }

    scanWorker_ = std::move(proc);
    return true;
}

bool PluginHost::scanPluginWithPersistentWorker(const juce::String& formatName,
                                                const juce::String& fileOrIdentifier,
                                                const juce::File& resultFile,
                                                bool& outTimedOut)
{
    outTimedOut = false;
    if (!ensureScanWorkerRunning())
        return false;

    const int jobId = ++scanWorkerJobId_;
    const juce::File reqTmp = scanWorkerDir_.getChildFile("job_" + juce::String(jobId) + ".req.tmp");
    const juce::File reqFile = scanWorkerDir_.getChildFile("job_" + juce::String(jobId) + ".req");
    const juce::File doneFile = scanWorkerDir_.getChildFile("job_" + juce::String(jobId) + ".done");

    auto jobXml = std::make_unique<juce::XmlElement>("JOB");
    jobXml->setAttribute("format", formatName);
    jobXml->setAttribute("file", fileOrIdentifier);
    jobXml->setAttribute("out", resultFile.getFullPathName());

    if (!jobXml->writeTo(reqTmp) || !reqTmp.moveFileTo(reqFile))
    {
        reqTmp.deleteFile();
        return false;
    }

    constexpr double kScanTimeoutMs = 15000.0;
    const double startMs = juce::Time::getMillisecondCounterHiRes();

    while (juce::Time::getMillisecondCounterHiRes() - startMs < kScanTimeoutMs)
    {
        if (doneFile.existsAsFile())
        {
            const auto status = doneFile.loadFileAsString().trim();
            doneFile.deleteFile();
            return status == "OK";
        }

        if (scanWorker_ == nullptr || !scanWorker_->isRunning())
        {
            // Worker terminated (plugin crashed); recycle worker for the next plugin.
            stopScanWorker();
            return false;
        }

        juce::Thread::sleep(8);
    }

    // Plugin hung beyond timeout; kill worker so the next plugin gets a clean process.
    outTimedOut = true;
    stopScanWorker();
    return false;
}

void PluginHost::stopScanWorker()
{
    if (scanWorker_ != nullptr)
    {
        if (scanWorker_->isRunning() && scanWorkerDir_.isDirectory())
        {
            scanWorkerDir_.getChildFile("quit.flag").replaceWithText("1");
            scanWorker_->waitForProcessToFinish(500);
        }
        if (scanWorker_->isRunning())
            scanWorker_->kill();
        scanWorker_.reset();
    }
    if (scanWorkerDir_.exists())
        scanWorkerDir_.deleteRecursively();
    scanWorkerDir_ = juce::File();
    scanWorkerJobId_ = 0;
}

bool PluginHost::scanNextPlugin(juce::String& outStatus, int& outSkippedCount)
{
    if (!scanActive_)
        return false;

    const auto cacheDir = pluginCacheFile().getParentDirectory();
    const auto deadMansPedal = cacheDir.getChildFile("plugin_scan_crash.txt");

    // Advance to next format scanner if needed
    while (activeScanner_ == nullptr)
    {
        if (scanFormatIndex_ >= formatManager_.getNumFormats())
        {
            outSkippedCount = scanSkippedCount_;
            return false;
        }

        auto* format = formatManager_.getFormat(scanFormatIndex_++);
        if (format == nullptr)
            continue;

        const auto paths = format->getDefaultLocationsToSearch();
        activeScanner_ = std::make_unique<juce::PluginDirectoryScanner>(
            knownPlugins_, *format, paths, true, deadMansPedal, false);
    }

    const juce::String nextFile = activeScanner_->getNextPluginFileThatWillBeScanned();
    if (nextFile.isEmpty())
    {
        activeScanner_.reset();
        outSkippedCount = scanSkippedCount_;
        return scanFormatIndex_ < formatManager_.getNumFormats();
    }

    auto* currentFormat = (scanFormatIndex_ > 0 && scanFormatIndex_ <= formatManager_.getNumFormats())
                              ? formatManager_.getFormat(scanFormatIndex_ - 1)
                              : nullptr;

    juce::String pluginBeingScanned;
    bool hasMore = false;
    bool ok = true;
    bool timedOut = false;

    // Scan each plugin inside a single persistent headless worker process so crashes or hangs
    // can never crash TramiLoop, without spawning a separate process or Dock icon per plugin.
    bool ranOutOfProcess = false;
    if (currentFormat != nullptr && ensureScanWorkerRunning())
    {
        const auto resultFile = cacheDir.getChildFile(
            "scan_result_" + juce::Uuid().toString() + ".xml");
        resultFile.deleteFile();

        ranOutOfProcess = true;
        const bool workerOk = scanPluginWithPersistentWorker(
            currentFormat->getName(), nextFile, resultFile, timedOut);

        if (!workerOk || !resultFile.existsAsFile())
        {
            ok = false;
        }
        else if (auto xml = juce::parseXML(resultFile))
        {
            for (auto* childEl : xml->getChildIterator())
            {
                juce::PluginDescription desc;
                if (desc.loadFromXml(*childEl))
                {
                    knownPlugins_.addType(desc);
                    if (pluginBeingScanned.isEmpty())
                        pluginBeingScanned = desc.name;
                }
            }
        }
        else
        {
            ok = false;
        }

        resultFile.deleteFile();
        if (ok)
            hasMore = activeScanner_->skipNextFile();
    }

    if (!ranOutOfProcess)
    {
#if JUCE_WINDOWS
        ok = scanNextFileProtectedSEH(activeScanner_.get(), &pluginBeingScanned, &hasMore);
#else
        try
        {
            hasMore = activeScanner_->scanNextFile(true, pluginBeingScanned);
        }
        catch (...)
        {
            ok = false;
        }
#endif
    }

    if (!ok)
    {
        ++scanSkippedCount_;
        if (nextFile.isNotEmpty())
            knownPlugins_.addToBlacklist(nextFile);
        if (!activeScanner_->skipNextFile())
            activeScanner_.reset();
        outStatus = (timedOut ? "Skipped unresponsive plugin: " : "Skipped crashing plugin: ") +
                    juce::File(nextFile).getFileName();
        savePluginCache();
        outSkippedCount = scanSkippedCount_;
        return (activeScanner_ != nullptr) || (scanFormatIndex_ < formatManager_.getNumFormats());
    }

    ++scanScannedCount_;
    if (pluginBeingScanned.isNotEmpty())
        outStatus = "Scanning: " + pluginBeingScanned;
    else
        outStatus = "Scanning: " + juce::File(nextFile).getFileName();

    if ((scanScannedCount_ % 5) == 0)
        savePluginCache();

    if (!hasMore)
        activeScanner_.reset();

    outSkippedCount = scanSkippedCount_;
    return (activeScanner_ != nullptr) || (scanFormatIndex_ < formatManager_.getNumFormats());
}

bool PluginHost::scanNextNewPlugin(juce::String& outStatus, int& outSkippedCount)
{
    if (!scanActive_)
        return false;

    const auto deadMansPedal = pluginCacheFile().getParentDirectory().getChildFile("plugin_scan_crash.txt");

    while (true)
    {
        // Advance to next format scanner if needed
        while (activeScanner_ == nullptr)
        {
            if (scanFormatIndex_ >= formatManager_.getNumFormats())
            {
                outSkippedCount = scanSkippedCount_;
                return false;
            }

            auto* format = formatManager_.getFormat(scanFormatIndex_++);
            if (format == nullptr)
                continue;

            const auto paths = format->getDefaultLocationsToSearch();
            activeScanner_ = std::make_unique<juce::PluginDirectoryScanner>(
                knownPlugins_, *format, paths, true, deadMansPedal, false);
        }

        const juce::String nextFile = activeScanner_->getNextPluginFileThatWillBeScanned();
        if (nextFile.isEmpty())
        {
            activeScanner_.reset();
            continue;
        }

        auto* currentFormat = (scanFormatIndex_ > 0 && scanFormatIndex_ <= formatManager_.getNumFormats())
                                  ? formatManager_.getFormat(scanFormatIndex_ - 1)
                                  : nullptr;

        // Fast-skip plugins already up to date in cache or blacklisted
        if (currentFormat != nullptr &&
            (knownPlugins_.isListingUpToDate(nextFile, *currentFormat) ||
             knownPlugins_.getBlacklistedFiles().contains(nextFile)))
        {
            if (!activeScanner_->skipNextFile())
                activeScanner_.reset();
            continue;
        }

        // Found a new or modified plugin — scan it now and yield back to UI
        return scanNextPlugin(outStatus, outSkippedCount);
    }
}

float PluginHost::scanProgress() const noexcept
{
    const int numFormats = formatManager_.getNumFormats();
    if (!scanActive_ || numFormats <= 0)
        return 1.0f;

    const int completedFormats = std::max(0, scanFormatIndex_ - (activeScanner_ != nullptr ? 1 : 0));
    const float currentFormatProg = (activeScanner_ != nullptr) ? std::clamp(activeScanner_->getProgress(), 0.0f, 1.0f) : 0.0f;
    return std::clamp((static_cast<float>(completedFormats) + currentFormatProg) / static_cast<float>(numFormats), 0.0f, 1.0f);
}

int PluginHost::finishPluginScan()
{
    stopScanWorker();
    activeScanner_.reset();
    scanActive_ = false;
    const auto deadMansPedal = pluginCacheFile().getParentDirectory().getChildFile("plugin_scan_crash.txt");
    if (deadMansPedal.existsAsFile())
        deadMansPedal.deleteFile();
    savePluginCache();
    return availableEffectPlugins().size();
}

int PluginHost::scanDefaultPluginPaths(std::function<void(const juce::String&)> onStatus)
{
    beginDefaultPluginScan();
    juce::String status;
    int skipped = 0;
    while (scanNextPlugin(status, skipped))
    {
        if (onStatus && status.isNotEmpty())
            onStatus(status);
    }
    return finishPluginScan();
}

std::unique_ptr<juce::AudioPluginInstance> PluginHost::instantiateSlot(const PluginSlot& slot)
{
    std::unique_ptr<juce::AudioPluginInstance> instance;
    if (BuiltInFx::isBuiltIn(slot.fileOrIdentifier))
    {
        instance = BuiltInFx::createInstance(juce::String::fromUTF8(slot.fileOrIdentifier.c_str()));
        if (instance != nullptr)
        {
            instance->setNonRealtime(false);
            instance->setPlayHead(&playHead_);
            instance->prepareToPlay(sampleRate_, maxBlockSize_);
            if (!slot.stateBase64.empty())
            {
                juce::MemoryOutputStream decoded;
                if (juce::Base64::convertFromBase64(decoded, juce::String::fromUTF8(slot.stateBase64.c_str())))
                    instance->setStateInformation(decoded.getData(), static_cast<int>(decoded.getDataSize()));
            }
        }
        return instance;
    }

    juce::PluginDescription desc;
    bool matched = false;

    for (const auto& known : knownPlugins_.getTypes())
    {
        if (!slot.identifierString.empty() && known.createIdentifierString().toStdString() == slot.identifierString)
        {
            desc = known;
            matched = true;
            break;
        }
        if (!slot.fileOrIdentifier.empty() && known.fileOrIdentifier.toStdString() == slot.fileOrIdentifier &&
            known.name.toStdString() == slot.name)
        {
            desc = known;
            matched = true;
            break;
        }
    }

    if (!matched)
    {
        desc.name = juce::String::fromUTF8(slot.name.c_str());
        desc.pluginFormatName = juce::String::fromUTF8(slot.format.c_str());
        desc.fileOrIdentifier = juce::String::fromUTF8(slot.fileOrIdentifier.c_str());
    }

    juce::String errorMessage;
    try
    {
        instance = formatManager_.createPluginInstance(desc, sampleRate_, maxBlockSize_, errorMessage);
    }
    catch (...)
    {
        return nullptr;
    }

    if (instance != nullptr)
    {
        try
        {
            // Configure stereo main input/output layout and disable unused aux/sidechain buses if supported
            auto layout = instance->getBusesLayout();
            if (!layout.inputBuses.isEmpty())
            {
                layout.inputBuses.getReference(0) = juce::AudioChannelSet::stereo();
                for (int b = 1; b < layout.inputBuses.size(); ++b)
                    layout.inputBuses.getReference(b) = juce::AudioChannelSet::disabled();
            }
            if (!layout.outputBuses.isEmpty())
            {
                layout.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
                for (int b = 1; b < layout.outputBuses.size(); ++b)
                    layout.outputBuses.getReference(b) = juce::AudioChannelSet::disabled();
            }
            if (instance->checkBusesLayoutSupported(layout))
                instance->setBusesLayout(layout);

            instance->setNonRealtime(false);
            instance->setPlayHead(&playHead_);

            if (!slot.stateBase64.empty())
            {
                juce::MemoryBlock stateBlock;
                if (stateBlock.fromBase64Encoding(juce::String::fromUTF8(slot.stateBase64.c_str())))
                    instance->setStateInformation(stateBlock.getData(), static_cast<int>(stateBlock.getSize()));
            }

            instance->setRateAndBufferSizeDetails(sampleRate_, maxBlockSize_);
            instance->prepareToPlay(sampleRate_, maxBlockSize_);

            const int reqCh = std::max({2, instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()});
            if (reqCh > scratchBuffer_.getNumChannels())
            {
                const juce::SpinLock::ScopedLockType lock(audioLock_);
                if (reqCh > scratchBuffer_.getNumChannels())
                    scratchBuffer_.setSize(reqCh, std::max(4096, maxBlockSize_), false, true, false);
            }
        }
        catch (...)
        {
            return nullptr;
        }
    }
    return instance;
}

void PluginHost::closeEditorsForChain(const std::vector<HostedSlot>& retiredChain)
{
    for (const auto& oldSlot : retiredChain)
    {
        if (oldSlot.instance != nullptr)
        {
            openEditors_.erase(
                std::remove_if(openEditors_.begin(), openEditors_.end(),
                               [&](const std::unique_ptr<EditorWindow>& w) {
                                   return w != nullptr && w->ownerInstance() == oldSlot.instance.get();
                               }),
                openEditors_.end());
        }
    }
}

std::vector<PluginHost::HostedSlot> PluginHost::buildNextChain(
    const std::vector<HostedSlot>& currentChain, const std::vector<PluginSlot>& modelChain,
    std::vector<std::unique_ptr<juce::AudioPluginInstance>>& newlyCreated)
{
    // Count which keys already exist in currentChain so we only instantiate brand-new slots outside audioLock_
    std::vector<std::string> availableKeys;
    availableKeys.reserve(currentChain.size());
    for (const auto& s : currentChain)
        if (s.instance != nullptr)
            availableKeys.push_back(s.identifierString);

    std::vector<HostedSlot> nextChain;
    nextChain.reserve(modelChain.size());
    newlyCreated.clear();

    for (const auto& mSlot : modelChain)
    {
        const std::string key = !mSlot.identifierString.empty()
                                    ? mSlot.identifierString
                                    : (mSlot.format + ":" + mSlot.fileOrIdentifier + ":" + mSlot.name);

        HostedSlot hosted;
        hosted.identifierString = key;
        hosted.bypassed = mSlot.bypassed;
        hosted.latencySamples = std::max(0, mSlot.latencySamples);

        auto it = std::find(availableKeys.begin(), availableKeys.end(), key);
        if (it != availableKeys.end())
        {
            availableKeys.erase(it);
            // Leave hosted.instance nullptr as a marker to steal the matching live instance under audioLock_
        }
        else
        {
            hosted.instance = instantiateSlot(mSlot);
            if (hosted.instance != nullptr)
                hosted.latencySamples = std::max(0, hosted.instance->getLatencySamples());
        }

        nextChain.push_back(std::move(hosted));
    }
    return nextChain;
}

std::string PluginHost::slotIdentifierKey(const PluginSlot& mSlot)
{
    return !mSlot.identifierString.empty()
               ? mSlot.identifierString
               : (mSlot.format + ":" + mSlot.fileOrIdentifier + ":" + mSlot.name);
}

bool PluginHost::chainsMatchKeys(const std::vector<HostedSlot>& liveChain, const std::vector<PluginSlot>& modelChain) noexcept
{
    if (liveChain.size() != modelChain.size())
        return false;
    for (std::size_t i = 0; i < liveChain.size(); ++i)
    {
        if (liveChain[i].instance == nullptr || liveChain[i].identifierString != slotIdentifierKey(modelChain[i]))
            return false;
    }
    return true;
}

bool PluginHost::chainsMatchExact(const std::vector<HostedSlot>& liveChain, const std::vector<PluginSlot>& modelChain) noexcept
{
    if (!chainsMatchKeys(liveChain, modelChain))
        return false;
    for (std::size_t i = 0; i < liveChain.size(); ++i)
    {
        if (liveChain[i].bypassed != modelChain[i].bypassed)
            return false;
    }
    return true;
}

void PluginHost::syncMasterChain(const std::vector<PluginSlot>& modelChain)
{
    if (chainsMatchExact(masterChain_, modelChain))
        return;

    if (chainsMatchKeys(masterChain_, modelChain))
    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        if (chainsMatchKeys(masterChain_, modelChain))
        {
            for (std::size_t i = 0; i < masterChain_.size(); ++i)
                masterChain_[i].bypassed = modelChain[i].bypassed;
            cachedMasterLatencySamples_.store(computeChainLatency(masterChain_), std::memory_order_relaxed);
            return;
        }
    }

    std::vector<std::unique_ptr<juce::AudioPluginInstance>> dummy;
    auto nextChain = buildNextChain(masterChain_, modelChain, dummy);
    std::vector<HostedSlot> retired;

    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        for (auto& slot : nextChain)
        {
            if (slot.instance == nullptr)
            {
                for (auto& existing : masterChain_)
                {
                    if (existing.instance != nullptr && existing.identifierString == slot.identifierString)
                    {
                        slot.instance = std::move(existing.instance);
                        break;
                    }
                }
            }
        }
        retired = std::move(masterChain_);
        masterChain_ = std::move(nextChain);
        cachedMasterLatencySamples_.store(computeChainLatency(masterChain_), std::memory_order_relaxed);
    }

    // Close editors & destroy retired instances completely outside audioLock_
    closeEditorsForChain(retired);
}

void PluginHost::syncBusChain(int busIndex, const std::vector<PluginSlot>& modelChain)
{
    std::vector<HostedSlot> emptyChain;
    const auto existingIt = busChains_.find(busIndex);
    const auto& currentRef = (existingIt != busChains_.end()) ? existingIt->second : emptyChain;

    if (chainsMatchExact(currentRef, modelChain))
        return;

    if (!modelChain.empty() && existingIt != busChains_.end() && chainsMatchKeys(existingIt->second, modelChain))
    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        auto it = busChains_.find(busIndex);
        if (it != busChains_.end() && chainsMatchKeys(it->second, modelChain))
        {
            for (std::size_t i = 0; i < it->second.size(); ++i)
                it->second[i].bypassed = modelChain[i].bypassed;
            if (busIndex >= 0 && busIndex < Sequencer::kMaxBuses)
                cachedBusLatencySamples_[static_cast<std::size_t>(busIndex)].store(computeChainLatency(it->second), std::memory_order_relaxed);
            return;
        }
    }

    std::vector<std::unique_ptr<juce::AudioPluginInstance>> dummy;
    auto nextChain = buildNextChain(currentRef, modelChain, dummy);
    std::vector<HostedSlot> retired;

    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        int newLat = 0;
        auto it = busChains_.find(busIndex);
        if (it != busChains_.end())
        {
            for (auto& slot : nextChain)
            {
                if (slot.instance == nullptr)
                {
                    for (auto& existing : it->second)
                    {
                        if (existing.instance != nullptr && existing.identifierString == slot.identifierString)
                        {
                            slot.instance = std::move(existing.instance);
                            break;
                        }
                    }
                }
            }
            retired = std::move(it->second);
            if (nextChain.empty())
                busChains_.erase(it);
            else
            {
                it->second = std::move(nextChain);
                newLat = computeChainLatency(it->second);
            }
        }
        else if (!nextChain.empty())
        {
            newLat = computeChainLatency(nextChain);
            busChains_.emplace(busIndex, std::move(nextChain));
        }
        if (busIndex >= 0 && busIndex < Sequencer::kMaxBuses)
            cachedBusLatencySamples_[static_cast<std::size_t>(busIndex)].store(newLat, std::memory_order_relaxed);
    }

    closeEditorsForChain(retired);
}

void PluginHost::syncTrackChain(int trackIndex, std::uint64_t trackRuntimeId, const std::vector<PluginSlot>& modelChain)
{
    if (trackIndex < 0 || trackIndex >= kTracksPerPattern)
        return;

    auto& ts = tracks_[static_cast<std::size_t>(trackIndex)];
    if (chainsMatchExact(ts.fxChain, modelChain))
    {
        ts.runtimeId = trackRuntimeId;
        return;
    }

    if (chainsMatchKeys(ts.fxChain, modelChain))
    {
        const juce::SpinLock::ScopedLockType lock(ts.lock);
        if (chainsMatchKeys(ts.fxChain, modelChain))
        {
            for (std::size_t i = 0; i < ts.fxChain.size(); ++i)
            {
                ts.fxChain[i].bypassed = modelChain[i].bypassed;
                ts.fxChain[i].trackRuntimeId = trackRuntimeId;
            }
            ts.runtimeId = trackRuntimeId;
            updateTrackCachedState(ts);
            return;
        }
    }

    std::vector<std::unique_ptr<juce::AudioPluginInstance>> dummy;
    auto nextChain = buildNextChain(ts.fxChain, modelChain, dummy);
    int reqCh = 2;
    for (auto& slot : nextChain)
    {
        slot.trackRuntimeId = trackRuntimeId;
        if (slot.instance != nullptr)
            reqCh = std::max({reqCh, slot.instance->getTotalNumInputChannels(), slot.instance->getTotalNumOutputChannels()});
    }
    std::vector<HostedSlot> retired;

    {
        const juce::SpinLock::ScopedLockType lock(ts.lock);
        if (reqCh > ts.scratchBuffer.getNumChannels())
            ts.scratchBuffer.setSize(reqCh, std::max(4096, maxBlockSize_), false, true, false);
        for (auto& slot : nextChain)
        {
            if (slot.instance == nullptr)
            {
                for (auto& existing : ts.fxChain)
                {
                    if (existing.instance != nullptr && existing.identifierString == slot.identifierString)
                    {
                        slot.instance = std::move(existing.instance);
                        slot.latencySamples = existing.latencySamples;
                        break;
                    }
                }
            }
        }
        retired = std::move(ts.fxChain);
        ts.fxChain = std::move(nextChain);
        ts.runtimeId = trackRuntimeId;
        updateTrackCachedState(ts);
    }

    closeEditorsForChain(retired);
}

void PluginHost::syncClipChain(std::uint32_t clipId, const std::vector<PluginSlot>& modelChain)
{
    std::vector<HostedSlot> emptyChain;
    const auto existingIt = clipChains_.find(clipId);
    const auto& currentRef = (existingIt != clipChains_.end()) ? existingIt->second : emptyChain;

    if (chainsMatchExact(currentRef, modelChain))
        return;

    if (!modelChain.empty() && existingIt != clipChains_.end() && chainsMatchKeys(existingIt->second, modelChain))
    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        auto it = clipChains_.find(clipId);
        if (it != clipChains_.end() && chainsMatchKeys(it->second, modelChain))
        {
            for (std::size_t i = 0; i < it->second.size(); ++i)
                it->second[i].bypassed = modelChain[i].bypassed;
            return;
        }
    }

    std::vector<std::unique_ptr<juce::AudioPluginInstance>> dummy;
    auto nextChain = buildNextChain(currentRef, modelChain, dummy);
    std::vector<HostedSlot> retired;

    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        auto it = clipChains_.find(clipId);
        if (it != clipChains_.end())
        {
            for (auto& slot : nextChain)
            {
                if (slot.instance == nullptr)
                {
                    for (auto& existing : it->second)
                    {
                        if (existing.instance != nullptr && existing.identifierString == slot.identifierString)
                        {
                            slot.instance = std::move(existing.instance);
                            break;
                        }
                    }
                }
            }
            retired = std::move(it->second);
            if (nextChain.empty())
                clipChains_.erase(it);
            else
                it->second = std::move(nextChain);
        }
        else if (!nextChain.empty())
        {
            clipChains_.emplace(clipId, std::move(nextChain));
        }
    }

    closeEditorsForChain(retired);
}

void PluginHost::syncTrackInstrument(int trackIndex, std::uint64_t trackRuntimeId, const std::optional<PluginSlot>& modelInst)
{
    if (trackIndex < 0 || trackIndex >= kTracksPerPattern)
        return;

    auto& ts = tracks_[static_cast<std::size_t>(trackIndex)];
    if (!modelInst.has_value())
    {
        if (ts.instrument.instance == nullptr)
        {
            ts.runtimeId = trackRuntimeId;
            return;
        }
        std::vector<HostedSlot> retired;
        {
            const juce::SpinLock::ScopedLockType lock(ts.lock);
            retired.push_back(std::move(ts.instrument));
            ts.instrument = {};
            ts.runtimeId = trackRuntimeId;
            updateTrackCachedState(ts);
        }
        closeEditorsForChain(retired);
        return;
    }

    const auto& mSlot = *modelInst;
    const std::string key = !mSlot.identifierString.empty()
                                ? mSlot.identifierString
                                : (mSlot.format + ":" + mSlot.fileOrIdentifier + ":" + mSlot.name);

    // Fast path: unchanged instrument on this track — no need to touch or spin-lock if bypass also matches
    if (ts.instrument.instance != nullptr && ts.instrument.identifierString == key)
    {
        if (ts.instrument.bypassed != mSlot.bypassed || ts.instrument.trackRuntimeId != trackRuntimeId)
        {
            const juce::SpinLock::ScopedLockType lock(ts.lock);
            ts.instrument.trackRuntimeId = trackRuntimeId;
            ts.instrument.bypassed = mSlot.bypassed;
            ts.runtimeId = trackRuntimeId;
            updateTrackCachedState(ts);
        }
        return;
    }

    HostedSlot nextSlot;
    nextSlot.identifierString = key;
    nextSlot.trackRuntimeId = trackRuntimeId;
    nextSlot.bypassed = mSlot.bypassed;
    nextSlot.latencySamples = std::max(0, mSlot.latencySamples);
    nextSlot.instance = instantiateSlot(mSlot);
    int reqCh = 2;
    if (nextSlot.instance != nullptr)
    {
        nextSlot.latencySamples = std::max(0, nextSlot.instance->getLatencySamples());
        reqCh = std::max({2, nextSlot.instance->getTotalNumInputChannels(), nextSlot.instance->getTotalNumOutputChannels()});
    }

    std::vector<HostedSlot> retired;
    {
        const juce::SpinLock::ScopedLockType lock(ts.lock);
        if (reqCh > ts.scratchBuffer.getNumChannels())
            ts.scratchBuffer.setSize(reqCh, std::max(4096, maxBlockSize_), false, true, false);
        if (ts.instrument.instance != nullptr)
            retired.push_back(std::move(ts.instrument));
        ts.instrument = std::move(nextSlot);
        ts.runtimeId = trackRuntimeId;
        updateTrackCachedState(ts);
    }
    closeEditorsForChain(retired);
}

void PluginHost::syncFromPattern(const Pattern& pattern)
{
    // 1. Master chain
    syncMasterChain(pattern.masterFxChain);

    // 1b. Bus chains
    const int numBuses = static_cast<int>(pattern.buses.size());
    std::vector<int> staleBuses;
    for (const auto& [b, ch] : busChains_)
        if (b < 0 || b >= numBuses)
            staleBuses.push_back(b);
    for (int b : staleBuses)
        syncBusChain(b, {});
    for (int b = 0; b < numBuses; ++b)
        syncBusChain(b, pattern.buses[static_cast<std::size_t>(b)].fxChain);

    // 2. Track chains & instruments: check if any track runtimeId shifted/deleted before locking.
    //    When simply adding/editing a single track's plugin, no remap is needed and other tracks'
    //    locks are never touched at all (zero audio interruption).
    const int numTracks = std::min(static_cast<int>(pattern.tracks.size()), kTracksPerPattern);
    bool needsRemap = false;
    for (int t = 0; t < kTracksPerPattern; ++t)
    {
        const auto& ts = tracks_[static_cast<std::size_t>(t)];
        const bool hasHosted = (ts.instrument.instance != nullptr || !ts.fxChain.empty());
        if (t < numTracks)
        {
            const std::uint64_t expectedUid = pattern.tracks[static_cast<std::size_t>(t)].runtimeId;
            if (hasHosted && ts.runtimeId != expectedUid)
            {
                needsRemap = true;
                break;
            }
        }
        else if (hasHosted)
        {
            needsRemap = true;
            break;
        }
    }

    if (needsRemap)
    {
        std::vector<HostedSlot> retired;
        {
            // Lock all tracks in ascending order for atomic remap
            for (int t = 0; t < kTracksPerPattern; ++t)
                tracks_[static_cast<std::size_t>(t)].lock.enter();

            std::unordered_map<std::uint64_t, std::vector<HostedSlot>> chainsByUid;
            std::unordered_map<std::uint64_t, HostedSlot> instsByUid;

            for (int t = 0; t < kTracksPerPattern; ++t)
            {
                auto& ts = tracks_[static_cast<std::size_t>(t)];
                if (!ts.fxChain.empty())
                {
                    if (ts.runtimeId != 0)
                        chainsByUid.emplace(ts.runtimeId, std::move(ts.fxChain));
                    else
                        for (auto& s : ts.fxChain)
                            retired.push_back(std::move(s));
                    ts.fxChain.clear();
                }
                if (ts.instrument.instance != nullptr)
                {
                    if (ts.runtimeId != 0)
                        instsByUid.emplace(ts.runtimeId, std::move(ts.instrument));
                    else
                        retired.push_back(std::move(ts.instrument));
                    ts.instrument = {};
                }
                ts.runtimeId = 0;
            }

            for (int t = 0; t < numTracks; ++t)
            {
                auto& ts = tracks_[static_cast<std::size_t>(t)];
                const std::uint64_t uid = pattern.tracks[static_cast<std::size_t>(t)].runtimeId;
                ts.runtimeId = uid;
                if (uid != 0)
                {
                    if (auto it = chainsByUid.find(uid); it != chainsByUid.end())
                    {
                        ts.fxChain = std::move(it->second);
                        chainsByUid.erase(it);
                    }
                    if (auto it = instsByUid.find(uid); it != instsByUid.end())
                    {
                        ts.instrument = std::move(it->second);
                        instsByUid.erase(it);
                    }
                }
                updateTrackCachedState(ts);
            }
            for (int t = numTracks; t < kTracksPerPattern; ++t)
                updateTrackCachedState(tracks_[static_cast<std::size_t>(t)]);

            for (auto& [uid, ch] : chainsByUid)
                for (auto& s : ch)
                    retired.push_back(std::move(s));
            for (auto& [uid, inst] : instsByUid)
                retired.push_back(std::move(inst));

            for (int t = kTracksPerPattern - 1; t >= 0; --t)
                tracks_[static_cast<std::size_t>(t)].lock.exit();
        }
        closeEditorsForChain(retired);
    }

    for (int t = 0; t < numTracks; ++t)
    {
        const auto& trk = pattern.tracks[static_cast<std::size_t>(t)];
        syncTrackChain(t, trk.runtimeId, trk.fxChain);
        syncTrackInstrument(t, trk.runtimeId, trk.instrument);
    }

    // 3. Clip chains
    std::unordered_map<std::uint32_t, const std::vector<PluginSlot>*> activeClips;
    for (const auto& trk : pattern.tracks)
    {
        for (const auto& c : trk.clips)
        {
            if (!c.fxChain.empty())
                activeClips[c.id.value] = &c.fxChain;
        }
    }

    std::vector<std::uint32_t> staleClipIds;
    for (const auto& [cid, ch] : clipChains_)
    {
        if (activeClips.find(cid) == activeClips.end())
            staleClipIds.push_back(cid);
    }
    for (auto cid : staleClipIds)
        syncClipChain(cid, {});

    for (const auto& [cid, mChain] : activeClips)
        syncClipChain(cid, *mChain);
}

void PluginHost::captureChainStates(const std::vector<HostedSlot>& liveChain, std::vector<PluginSlot>& modelChain)
{
    const std::size_t n = std::min(liveChain.size(), modelChain.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        if (liveChain[i].instance != nullptr)
        {
            juce::MemoryBlock stateBlock;
            liveChain[i].instance->getStateInformation(stateBlock);
            modelChain[i].stateBase64 = stateBlock.toBase64Encoding().toStdString();
            modelChain[i].latencySamples = std::max(0, liveChain[i].instance->getLatencySamples());
        }
    }
}

void PluginHost::syncChainLatencies(const std::vector<HostedSlot>& liveChain, std::vector<PluginSlot>& modelChain)
{
    const std::size_t n = std::min(liveChain.size(), modelChain.size());
    for (std::size_t i = 0; i < n; ++i)
    {
        if (liveChain[i].instance != nullptr)
            modelChain[i].latencySamples = std::max(0, liveChain[i].instance->getLatencySamples());
    }
}

void PluginHost::syncLatenciesIntoPattern(Pattern& pattern) const
{
    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        syncChainLatencies(masterChain_, pattern.masterFxChain);
        for (std::size_t b = 0; b < pattern.buses.size(); ++b)
        {
            if (auto it = busChains_.find(static_cast<int>(b)); it != busChains_.end())
                syncChainLatencies(it->second, pattern.buses[b].fxChain);
        }
        for (std::size_t t = 0; t < pattern.tracks.size(); ++t)
        {
            for (auto& c : pattern.tracks[t].clips)
            {
                if (auto it = clipChains_.find(c.id.value); it != clipChains_.end())
                    syncChainLatencies(it->second, c.fxChain);
            }
        }
    }
    const std::size_t numT = std::min(pattern.tracks.size(), static_cast<std::size_t>(kTracksPerPattern));
    for (std::size_t t = 0; t < numT; ++t)
    {
        const auto& ts = tracks_[t];
        if (ts.instrument.instance == nullptr && ts.fxChain.empty())
            continue;
        const juce::SpinLock::ScopedLockType tLock(ts.lock);
        if (ts.instrument.instance != nullptr && pattern.tracks[t].instrument.has_value())
            pattern.tracks[t].instrument->latencySamples = std::max(0, ts.instrument.instance->getLatencySamples());
        if (!ts.fxChain.empty())
            syncChainLatencies(ts.fxChain, pattern.tracks[t].fxChain);
    }
}

void PluginHost::captureStatesIntoPattern(Pattern& pattern)
{
    captureChainStates(masterChain_, pattern.masterFxChain);
    for (std::size_t b = 0; b < pattern.buses.size(); ++b)
    {
        if (auto it = busChains_.find(static_cast<int>(b)); it != busChains_.end())
            captureChainStates(it->second, pattern.buses[b].fxChain);
    }
    const std::size_t numT = std::min(pattern.tracks.size(), static_cast<std::size_t>(kTracksPerPattern));
    for (std::size_t t = 0; t < numT; ++t)
    {
        auto& ts = tracks_[t];
        if (ts.instrument.instance != nullptr && pattern.tracks[t].instrument.has_value())
        {
            juce::MemoryBlock stateBlock;
            ts.instrument.instance->getStateInformation(stateBlock);
            pattern.tracks[t].instrument->stateBase64 = stateBlock.toBase64Encoding().toStdString();
            pattern.tracks[t].instrument->latencySamples = std::max(0, ts.instrument.instance->getLatencySamples());
        }
        if (!ts.fxChain.empty())
            captureChainStates(ts.fxChain, pattern.tracks[t].fxChain);
        for (auto& c : pattern.tracks[t].clips)
        {
            if (auto it = clipChains_.find(c.id.value); it != clipChains_.end())
                captureChainStates(it->second, c.fxChain);
        }
    }
}

bool PluginHost::openInstanceEditor(juce::AudioPluginInstance* instance, const std::string& pluginKey, bool toggleIfOpen)
{
    if (instance == nullptr)
        return false;

    for (auto it = openEditors_.begin(); it != openEditors_.end(); ++it)
    {
        if (*it != nullptr && (*it)->ownerInstance() == instance)
        {
            if (toggleIfOpen)
            {
                (*it)->captureNow();
                openEditors_.erase(it);
            }
            else
                (*it)->toFront(true);
            return true;
        }
    }

    closeAllEditors();

    juce::AudioProcessorEditor* editor = instance->createEditorIfNeeded();
    if (editor == nullptr)
        editor = new juce::GenericAudioProcessorEditor(*instance);

    const bool hasCachedThumb = !pluginKey.empty() &&
                                (thumbnailCache_.find(pluginKey) != thumbnailCache_.end() ||
                                 thumbnailFileForKey(pluginKey).existsAsFile());
    auto win = std::make_unique<EditorWindow>(
        instance->getName(),
        editor,
        instance,
        hasCachedThumb ? std::string{} : pluginKey,
        [this](const std::string& key, const juce::Image& snap) {
            savePluginThumbnail(key, snap);
        },
        [this](EditorWindow* toClose) {
            openEditors_.erase(
                std::remove_if(openEditors_.begin(), openEditors_.end(),
                               [toClose](const std::unique_ptr<EditorWindow>& w) { return w.get() == toClose; }),
                openEditors_.end());
        });
    openEditors_.push_back(std::move(win));
    return true;
}

juce::File PluginHost::thumbnailFileForKey(const std::string& identifierString)
{
    const auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                         .getChildFile("TramiLoop")
                         .getChildFile("plugin_thumbnails");
    const std::size_t h = std::hash<std::string>{}(identifierString);
    return dir.getChildFile(juce::String::toHexString(static_cast<juce::uint64>(h)) + ".png");
}

juce::Image PluginHost::pluginThumbnail(const std::string& identifierString) const
{
    if (identifierString.empty())
        return {};
    if (auto it = thumbnailCache_.find(identifierString); it != thumbnailCache_.end())
        return it->second;

    const auto file = thumbnailFileForKey(identifierString);
    juce::Image loaded;
    if (file.existsAsFile())
        loaded = juce::ImageFileFormat::loadFrom(file);
    thumbnailCache_[identifierString] = loaded;
    return loaded;
}

void PluginHost::savePluginThumbnail(const std::string& identifierString, const juce::Image& snapshot)
{
    if (identifierString.empty() || !snapshot.isValid() || snapshot.getWidth() <= 0 || snapshot.getHeight() <= 0)
        return;

    constexpr int kMaxW = 320;
    constexpr int kMaxH = 180;
    const double scale = std::min({1.0,
                                   static_cast<double>(kMaxW) / static_cast<double>(snapshot.getWidth()),
                                   static_cast<double>(kMaxH) / static_cast<double>(snapshot.getHeight())});
    const int tw = std::max(1, static_cast<int>(std::round(snapshot.getWidth() * scale)));
    const int th = std::max(1, static_cast<int>(std::round(snapshot.getHeight() * scale)));
    const juce::Image scaled = snapshot.rescaled(tw, th, juce::Graphics::highResamplingQuality);

    thumbnailCache_[identifierString] = scaled;

    const auto file = thumbnailFileForKey(identifierString);
    file.getParentDirectory().createDirectory();
    juce::FileOutputStream out(file);
    if (out.openedOk())
    {
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat png;
        png.writeImageToStream(scaled, out);
    }

    if (onThumbnailUpdated)
        onThumbnailUpdated();
}

bool PluginHost::openInstrumentEditor(int trackIndex, bool toggleIfOpen)
{
    if (trackIndex < 0 || trackIndex >= kTracksPerPattern)
        return false;
    auto& ts = tracks_[static_cast<std::size_t>(trackIndex)];
    if (ts.instrument.instance == nullptr)
        return false;
    return openInstanceEditor(ts.instrument.instance.get(), ts.instrument.identifierString, toggleIfOpen);
}

bool PluginHost::openPluginEditor(TargetKind kind, std::uint32_t targetId, int slotIndex, bool toggleIfOpen)
{
    std::vector<HostedSlot>* chain = nullptr;
    if (kind == TargetKind::Master)
        chain = &masterChain_;
    else if (kind == TargetKind::Track)
    {
        const int tid = static_cast<int>(targetId);
        if (tid >= 0 && tid < kTracksPerPattern)
            chain = &tracks_[static_cast<std::size_t>(tid)].fxChain;
    }
    else if (kind == TargetKind::Bus)
    {
        auto it = busChains_.find(static_cast<int>(targetId));
        if (it != busChains_.end())
            chain = &it->second;
    }
    else if (kind == TargetKind::Clip)
    {
        auto it = clipChains_.find(targetId);
        if (it != clipChains_.end())
            chain = &it->second;
    }

    if (chain == nullptr || slotIndex < 0 || slotIndex >= static_cast<int>(chain->size()))
        return false;

    auto& slot = (*chain)[static_cast<std::size_t>(slotIndex)];
    return openInstanceEditor(slot.instance.get(), slot.identifierString, toggleIfOpen);
}

void PluginHost::closeAllEditors()
{
    openEditors_.clear();
}

void PluginHost::clearAllChains()
{
    closeAllEditors();
    {
        const juce::SpinLock::ScopedLockType lock(audioLock_);
        clipChains_.clear();
        busChains_.clear();
        masterChain_.clear();
        cachedMasterLatencySamples_.store(0, std::memory_order_relaxed);
        for (int b = 0; b < Sequencer::kMaxBuses; ++b)
            cachedBusLatencySamples_[static_cast<std::size_t>(b)].store(0, std::memory_order_relaxed);
    }
    for (auto& ts : tracks_)
    {
        const juce::SpinLock::ScopedLockType tLock(ts.lock);
        ts.fxChain.clear();
        ts.instrument = {};
        ts.runtimeId = 0;
        updateTrackCachedState(ts);
    }
}

void PluginHost::processChain(std::vector<HostedSlot>& chain, float* left, float* right, int numSamples) noexcept
{
    processChainWithScratch(chain, scratchBuffer_, emptyMidi_, left, right, numSamples);
}

void PluginHost::processChainWithScratch(std::vector<HostedSlot>& chain, juce::AudioBuffer<float>& scratch,
                                         juce::MidiBuffer& emptyMidi, float* left, float* right, int numSamples) noexcept
{
    if (chain.empty() || numSamples <= 0)
        return;

    if (scratch.getNumChannels() < 2)
        return;

    const int maxChunk = std::max(64, std::min(maxBlockSize_, scratch.getNumSamples()));
    const std::uint64_t blockStamp = audioBlockCounter_.load(std::memory_order_relaxed);
    auto measureStereoPeak = [](const float* a, const float* b, int count) noexcept -> float
    {
        float pk = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            const float vL = std::isfinite(a[i]) ? std::abs(a[i]) : 0.0f;
            const float vR = std::isfinite(b[i]) ? std::abs(b[i]) : 0.0f;
            const float m = (vL > vR) ? vL : vR;
            if (m > pk)
                pk = m;
        }
        return pk;
    };

    // Reset per-block peaks before accumulating sub-chunks
    for (auto& slot : chain)
    {
        slot.meter.peakIn.store(0.0f, std::memory_order_relaxed);
        slot.meter.peakOut.store(0.0f, std::memory_order_relaxed);
        slot.meter.lastBlock.store(blockStamp, std::memory_order_relaxed);
    }

    int processed = 0;
    while (processed < numSamples)
    {
        const int n = std::min(numSamples - processed, maxChunk);
        std::memcpy(scratch.getWritePointer(0), left + processed, static_cast<std::size_t>(n) * sizeof(float));
        std::memcpy(scratch.getWritePointer(1), right + processed, static_cast<std::size_t>(n) * sizeof(float));

        emptyMidi.clear();

        float curStagePeak = measureStereoPeak(scratch.getReadPointer(0), scratch.getReadPointer(1), n);
        bool anyProcessed = false;
        for (auto& slot : chain)
        {
            const float prevIn = slot.meter.peakIn.load(std::memory_order_relaxed);
            if (curStagePeak > prevIn)
                slot.meter.peakIn.store(curStagePeak, std::memory_order_relaxed);

            if (!slot.bypassed && slot.instance != nullptr)
            {
                const int inCh = slot.instance->getTotalNumInputChannels();
                const int outCh = slot.instance->getTotalNumOutputChannels();
                const int reqCh = std::max({2, inCh, outCh});
                if (reqCh <= scratch.getNumChannels())
                {
                    for (int ch = 2; ch < reqCh; ++ch)
                        std::memset(scratch.getWritePointer(ch), 0, static_cast<std::size_t>(n) * sizeof(float));

                    juce::AudioBuffer<float> view(scratch.getArrayOfWritePointers(), reqCh, n);
                    slot.instance->processBlock(view, emptyMidi);
                    slot.latencySamples = std::max(0, slot.instance->getLatencySamples());

                    if (outCh == 1)
                        std::memcpy(scratch.getWritePointer(1), scratch.getReadPointer(0),
                                    static_cast<std::size_t>(n) * sizeof(float));

                    anyProcessed = true;
                    curStagePeak = measureStereoPeak(scratch.getReadPointer(0), scratch.getReadPointer(1), n);
                }
            }

            const float prevOut = slot.meter.peakOut.load(std::memory_order_relaxed);
            if (curStagePeak > prevOut)
                slot.meter.peakOut.store(curStagePeak, std::memory_order_relaxed);
        }

        if (anyProcessed)
        {
            const float* outL = scratch.getReadPointer(0);
            const float* outR = scratch.getReadPointer(1);
            for (int i = 0; i < n; ++i)
            {
                const float sL = outL[i];
                const float sR = outR[i];
                left[processed + i] = std::isfinite(sL) ? sL : 0.0f;
                right[processed + i] = std::isfinite(sR) ? sR : 0.0f;
            }
        }

        processed += n;
    }
}

void PluginHost::processClip(std::uint32_t clipId, float* left, float* right, int numSamples) noexcept
{
    const juce::SpinLock::ScopedTryLockType tryLock(audioLock_);
    if (!tryLock.isLocked())
        return;
    auto it = clipChains_.find(clipId);
    if (it != clipChains_.end())
        processChain(it->second, left, right, numSamples);
}

void PluginHost::processTrack(int trackIndex, float* left, float* right, int numSamples) noexcept
{
    if (trackIndex < 0 || trackIndex >= kTracksPerPattern)
        return;
    auto& ts = tracks_[static_cast<std::size_t>(trackIndex)];
    const juce::SpinLock::ScopedTryLockType tryLock(ts.lock);
    if (!tryLock.isLocked() || ts.fxChain.empty())
        return;
    processChainWithScratch(ts.fxChain, ts.scratchBuffer, ts.emptyMidi, left, right, numSamples);
    updateTrackCachedState(ts);
}

void PluginHost::runMidiJob(const MidiTrackJob& job) noexcept
{
    processMidiTrack(job.trackIndex, job.events, job.numEvents, job.left, job.right, job.numSamples);
}

void PluginHost::processMidiTracksBatch(const MidiTrackJob* jobs, int numJobs) noexcept
{
    if (jobs == nullptr || numJobs <= 0)
        return;

    // Filter to tracks that actually host an active instrument (lock-free atomic check)
    MidiTrackJob activeJobs[kTracksPerPattern];
    int activeCount = 0;
    for (int i = 0; i < numJobs && activeCount < kTracksPerPattern; ++i)
    {
        const int t = jobs[i].trackIndex;
        if (t >= 0 && t < kTracksPerPattern &&
            tracks_[static_cast<std::size_t>(t)].hasActiveInstrument.load(std::memory_order_relaxed))
        {
            activeJobs[activeCount++] = jobs[i];
        }
    }

    if (activeCount <= 0)
        return;

    if (activeCount == 1 || midiWorkers_.empty() || !multiCoreEnabled_.load(std::memory_order_relaxed))
    {
        for (int i = 0; i < activeCount; ++i)
            runMidiJob(activeJobs[i]);
        return;
    }

    // Lock-free batch handoff to real-time MIDI worker threads (zero std::mutex on audio thread)
    nextBatchJob_.store(0, std::memory_order_relaxed);
    completedBatchJobs_.store(0, std::memory_order_relaxed);
    activeBatchJobs_.store(activeJobs, std::memory_order_relaxed);
    activeBatchCount_.store(activeCount, std::memory_order_release);
    workerGeneration_.fetch_add(1, std::memory_order_acq_rel);
    workerGeneration_.notify_all();

    // Audio thread participates in executing jobs alongside worker threads
    for (;;)
    {
        const int idx = nextBatchJob_.fetch_add(1, std::memory_order_acq_rel);
        if (idx >= activeCount)
            break;
        runMidiJob(activeJobs[idx]);
        completedBatchJobs_.fetch_add(1, std::memory_order_release);
    }

    // Spin with CPU pause (never sched_yield!) until worker threads finish remaining tracks in this block
    while (completedBatchJobs_.load(std::memory_order_acquire) < activeCount)
        cpuRelax();

    activeBatchCount_.store(0, std::memory_order_release);
    activeBatchJobs_.store(nullptr, std::memory_order_release);
}

void PluginHost::processMidiTrack(int trackIndex, const MidiBlockEvent* events, int numEvents,
                                  float* left, float* right, int numSamples) noexcept
{
    if (numSamples <= 0 || trackIndex < 0 || trackIndex >= kTracksPerPattern)
        return;

    auto& ts = tracks_[static_cast<std::size_t>(trackIndex)];
    if (!ts.hasActiveInstrument.load(std::memory_order_relaxed))
        return;

    const juce::SpinLock::ScopedTryLockType tryLock(ts.lock);
    if (!tryLock.isLocked())
    {
        // Never silently drop NoteOff / Sustain Off / AllNotesOff if the UI thread briefly holds ts.lock:
        // record them lock-free so the very next audio block delivers them immediately.
        if (events != nullptr && numEvents > 0)
        {
            for (int i = 0; i < numEvents; ++i)
            {
                const auto& e = events[i];
                const std::uint8_t type = e.status & 0xF0;
                const std::uint8_t ch = e.status & 0x0F;
                if (type == 0x80 || (type == 0x90 && e.data2 == 0))
                {
                    const int note = e.data1 & 0x7F;
                    if (note < 64)
                        ts.missedNoteOffLo[ch].fetch_or(std::uint64_t{1} << note, std::memory_order_relaxed);
                    else
                        ts.missedNoteOffHi[ch].fetch_or(std::uint64_t{1} << (note - 64), std::memory_order_relaxed);
                }
                else if (type == 0xB0 && e.data1 == 64 && e.data2 < 64)
                {
                    ts.missedSustainOffMask.fetch_or(static_cast<std::uint16_t>(1u << ch), std::memory_order_relaxed);
                }
                else if (type == 0xB0 && (e.data1 == 123 || e.data1 == 120))
                {
                    ts.missedAllNotesOffMask.fetch_or(static_cast<std::uint16_t>(1u << ch), std::memory_order_relaxed);
                }
            }
        }
        return;
    }

    if (ts.instrument.bypassed || ts.instrument.instance == nullptr)
        return;

    auto& instSlot = ts.instrument;
    if (ts.scratchBuffer.getNumChannels() < 2)
        return;

    const int inCh = instSlot.instance->getTotalNumInputChannels();
    const int outCh = instSlot.instance->getTotalNumOutputChannels();
    const int reqCh = std::max({2, inCh, outCh});
    if (reqCh > ts.scratchBuffer.getNumChannels())
        return;

    // Process in sub-blocks of at most maxBlockSize_ so VST3/AU instruments never receive blocks larger than prepareToPlay
    const int maxChunk = std::max(64, std::min(maxBlockSize_, ts.scratchBuffer.getNumSamples()));
    int processed = 0;
    while (processed < numSamples)
    {
        const int n = std::min(numSamples - processed, maxChunk);
        const int chunkEnd = processed + n;

        for (int ch = 0; ch < reqCh; ++ch)
            std::memset(ts.scratchBuffer.getWritePointer(ch), 0, static_cast<std::size_t>(n) * sizeof(float));

        ts.liveMidi.clear();
        if (processed == 0)
        {
            const std::uint16_t missedSus = ts.missedSustainOffMask.exchange(0, std::memory_order_relaxed);
            const std::uint16_t missedAno = ts.missedAllNotesOffMask.exchange(0, std::memory_order_relaxed);
            for (std::uint8_t ch = 0; ch < 16; ++ch)
            {
                const std::uint64_t lo = ts.missedNoteOffLo[ch].exchange(0, std::memory_order_relaxed);
                const std::uint64_t hi = ts.missedNoteOffHi[ch].exchange(0, std::memory_order_relaxed);
                if (lo != 0)
                {
                    for (int bit = 0; bit < 64; ++bit)
                        if ((lo & (std::uint64_t{1} << bit)) != 0)
                            ts.liveMidi.addEvent(juce::MidiMessage::noteOff(static_cast<int>(ch) + 1, bit), 0);
                }
                if (hi != 0)
                {
                    for (int bit = 0; bit < 64; ++bit)
                        if ((hi & (std::uint64_t{1} << bit)) != 0)
                            ts.liveMidi.addEvent(juce::MidiMessage::noteOff(static_cast<int>(ch) + 1, bit + 64), 0);
                }
                if ((missedSus & static_cast<std::uint16_t>(1u << ch)) != 0)
                    ts.liveMidi.addEvent(juce::MidiMessage::controllerEvent(static_cast<int>(ch) + 1, 64, 0), 0);
                if ((missedAno & static_cast<std::uint16_t>(1u << ch)) != 0)
                    ts.liveMidi.addEvent(juce::MidiMessage::allNotesOff(static_cast<int>(ch) + 1), 0);
            }
        }
        if (events != nullptr && numEvents > 0)
        {
            for (int i = 0; i < numEvents; ++i)
            {
                const auto& e = events[i];
                const int clampedPos = std::clamp(e.sampleOffset, 0, numSamples - 1);
                if (clampedPos < processed || clampedPos >= chunkEnd)
                    continue;
                const int localOffset = clampedPos - processed;
                const std::uint8_t msgType = e.status & 0xF0;
                const int numBytes = (msgType == 0xC0 || msgType == 0xD0) ? 2 : 3;
                const std::uint8_t raw[3] = {e.status, e.data1, e.data2};
                ts.liveMidi.addEvent(raw, numBytes, localOffset);
            }
        }

        juce::AudioBuffer<float> view(ts.scratchBuffer.getArrayOfWritePointers(), reqCh, n);
        instSlot.instance->processBlock(view, ts.liveMidi);
        instSlot.latencySamples = std::max(0, instSlot.instance->getLatencySamples());

        if (outCh == 1)
            std::memcpy(ts.scratchBuffer.getWritePointer(1), ts.scratchBuffer.getReadPointer(0),
                        static_cast<std::size_t>(n) * sizeof(float));

        const float* outL = ts.scratchBuffer.getReadPointer(0);
        const float* outR = ts.scratchBuffer.getReadPointer(1);
        float chunkPeak = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const float sL = std::isfinite(outL[i]) ? outL[i] : 0.0f;
            const float sR = std::isfinite(outR[i]) ? outR[i] : 0.0f;
            left[processed + i] = sL;
            right[processed + i] = sR;
            const float m = std::max(std::abs(sL), std::abs(sR));
            if (m > chunkPeak)
                chunkPeak = m;
        }
        if (processed == 0)
            instSlot.meter.peakOut.store(chunkPeak, std::memory_order_relaxed);
        else if (chunkPeak > instSlot.meter.peakOut.load(std::memory_order_relaxed))
            instSlot.meter.peakOut.store(chunkPeak, std::memory_order_relaxed);
        instSlot.meter.lastBlock.store(audioBlockCounter_.load(std::memory_order_relaxed), std::memory_order_relaxed);

        processed += n;
    }

    if (!ts.fxChain.empty())
        processChainWithScratch(ts.fxChain, ts.scratchBuffer, ts.emptyMidi, left, right, numSamples);
    updateTrackCachedState(ts);
}

void PluginHost::updateTransport(bool isPlaying, double bpm, int timeSigNum, int timeSigDen,
                                 std::int64_t samplePosition, double ppqPosition, double sampleRate) noexcept
{
    audioBlockCounter_.fetch_add(1, std::memory_order_relaxed);
    playHead_.update(isPlaying, bpm, timeSigNum, timeSigDen, samplePosition, ppqPosition, sampleRate);
}

PluginHost::ChainMeterSnapshot PluginHost::readChainMeters(TargetKind kind, std::uint32_t targetId) const noexcept
{
    ChainMeterSnapshot snap;
    const std::uint64_t curBlock = audioBlockCounter_.load(std::memory_order_relaxed);
    auto isFresh = [curBlock](std::uint64_t stamp) noexcept -> bool
    {
        return stamp != 0 && (curBlock >= stamp ? (curBlock - stamp <= 8) : true);
    };

    auto fillFromChain = [&](const std::vector<HostedSlot>& chain) noexcept
    {
        const int n = std::min(static_cast<int>(chain.size()), kMaxMeterSlots);
        snap.numSlots = n;
        for (int i = 0; i < n; ++i)
        {
            const auto& s = chain[static_cast<std::size_t>(i)];
            const bool fresh = isFresh(s.meter.lastBlock.load(std::memory_order_relaxed));
            snap.slotInPeak[static_cast<std::size_t>(i)] = fresh ? s.meter.peakIn.load(std::memory_order_relaxed) : 0.0f;
            snap.slotOutPeak[static_cast<std::size_t>(i)] = fresh ? s.meter.peakOut.load(std::memory_order_relaxed) : 0.0f;
            snap.slotBypassed[static_cast<std::size_t>(i)] = s.bypassed;
        }
        if (n > 0)
        {
            snap.inPeak = snap.slotInPeak[0];
            snap.outPeak = snap.slotOutPeak[static_cast<std::size_t>(n - 1)];
        }
    };

    if (kind == TargetKind::Track)
    {
        const int tid = static_cast<int>(targetId);
        if (tid < 0 || tid >= kTracksPerPattern)
            return snap;
        const auto& ts = tracks_[static_cast<std::size_t>(tid)];
        const juce::SpinLock::ScopedTryLockType tryLock(ts.lock);
        if (!tryLock.isLocked())
            return snap;
        if (ts.instrument.instance != nullptr && !ts.instrument.bypassed &&
            isFresh(ts.instrument.meter.lastBlock.load(std::memory_order_relaxed)))
        {
            snap.instrumentPeak = ts.instrument.meter.peakOut.load(std::memory_order_relaxed);
        }
        fillFromChain(ts.fxChain);
        return snap;
    }

    const juce::SpinLock::ScopedTryLockType tryLock(audioLock_);
    if (!tryLock.isLocked())
        return snap;

    if (kind == TargetKind::Master)
    {
        fillFromChain(masterChain_);
    }
    else if (kind == TargetKind::Bus)
    {
        auto it = busChains_.find(static_cast<int>(targetId));
        if (it != busChains_.end())
            fillFromChain(it->second);
    }
    else if (kind == TargetKind::Clip)
    {
        auto it = clipChains_.find(targetId);
        if (it != clipChains_.end())
            fillFromChain(it->second);
    }
    return snap;
}

void PluginHost::processBus(int busIndex, float* left, float* right, int numSamples) noexcept
{
    const juce::SpinLock::ScopedTryLockType tryLock(audioLock_);
    if (!tryLock.isLocked())
        return;
    auto it = busChains_.find(busIndex);
    if (it != busChains_.end())
    {
        processChain(it->second, left, right, numSamples);
        if (busIndex >= 0 && busIndex < Sequencer::kMaxBuses)
            cachedBusLatencySamples_[static_cast<std::size_t>(busIndex)].store(computeChainLatency(it->second), std::memory_order_relaxed);
    }
}

void PluginHost::processMaster(float* left, float* right, int numSamples) noexcept
{
    const juce::SpinLock::ScopedTryLockType tryLock(audioLock_);
    if (!tryLock.isLocked())
        return;
    if (!masterChain_.empty())
    {
        processChain(masterChain_, left, right, numSamples);
        cachedMasterLatencySamples_.store(computeChainLatency(masterChain_), std::memory_order_relaxed);
    }
}

int PluginHost::computeChainLatency(const std::vector<HostedSlot>& chain) noexcept
{
    int total = 0;
    for (const auto& s : chain)
    {
        if (!s.bypassed)
        {
            const int lat = (s.instance != nullptr)
                ? std::max(0, s.instance->getLatencySamples())
                : std::max(0, s.latencySamples);
            total += lat;
        }
    }
    return total;
}

int PluginHost::clipLatencySamples(std::uint32_t clipId) const noexcept
{
    const juce::SpinLock::ScopedTryLockType tryLock(audioLock_);
    if (!tryLock.isLocked())
        return 0;
    auto it = clipChains_.find(clipId);
    return (it != clipChains_.end()) ? computeChainLatency(it->second) : 0;
}

int PluginHost::trackLatencySamples(int trackIndex) const noexcept
{
    if (trackIndex < 0 || trackIndex >= kTracksPerPattern)
        return 0;
    return tracks_[static_cast<std::size_t>(trackIndex)].cachedLatencySamples.load(std::memory_order_relaxed);
}

int PluginHost::busLatencySamples(int busIndex) const noexcept
{
    if (busIndex < 0 || busIndex >= Sequencer::kMaxBuses)
        return 0;
    return cachedBusLatencySamples_[static_cast<std::size_t>(busIndex)].load(std::memory_order_relaxed);
}

int PluginHost::masterLatencySamples() const noexcept
{
    return cachedMasterLatencySamples_.load(std::memory_order_relaxed);
}

} // namespace trami
