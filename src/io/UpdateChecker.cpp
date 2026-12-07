#include "io/UpdateChecker.h"
#include "model/Version.h"

#include <juce_events/juce_events.h>

namespace trami
{

class UpdateChecker::WorkerThread final : public juce::Thread
{
public:
    WorkerThread(std::shared_ptr<std::atomic<bool>> alive,
                 juce::String currentVersion,
                 bool manualTrigger,
                 Callback onComplete)
        : juce::Thread("TramiLoop UpdateChecker"),
          alive_(std::move(alive)),
          currentVersion_(std::move(currentVersion)),
          manualTrigger_(manualTrigger),
          onComplete_(std::move(onComplete))
    {
    }

    void run() override
    {
        UpdateCheckResult result;
        result.manualTrigger = manualTrigger_;
        result.status = UpdateCheckResult::Status::Failed;

        const juce::String userAgent = "TramiLoop/" + currentVersion_;
        const juce::String extraHeaders =
            "Accept: application/vnd.github+json\r\n"
            "User-Agent: " + userAgent + "\r\n";

        int statusCode = 0;
        auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                           .withExtraHeaders(extraHeaders)
                           .withConnectionTimeoutMs(5000)
                           .withNumRedirectsToFollow(5)
                           .withStatusCode(&statusCode);

        const juce::URL apiUrl(kDefaultLatestReleaseApiUrl);
        if (auto stream = apiUrl.createInputStream(options); stream != nullptr && !threadShouldExit())
        {
            const juce::String body = stream->readEntireStreamAsString();
            if (!threadShouldExit() && statusCode >= 200 && statusCode < 300 && body.isNotEmpty())
                result = parseGitHubReleaseJson(body, currentVersion_, manualTrigger_);
        }

        if (threadShouldExit() || !alive_->load(std::memory_order_acquire))
            return;

        juce::MessageManager::callAsync([flag = alive_, callback = std::move(onComplete_), result]()
        {
            if (flag->load(std::memory_order_acquire) && callback)
                callback(result);
        });
    }

private:
    std::shared_ptr<std::atomic<bool>> alive_;
    juce::String currentVersion_;
    bool manualTrigger_ = false;
    Callback onComplete_;
};

UpdateChecker::UpdateChecker()
    : alive_(std::make_shared<std::atomic<bool>>(true))
{
}

UpdateChecker::~UpdateChecker()
{
    alive_->store(false, std::memory_order_release);
    if (worker_ != nullptr)
    {
        worker_->signalThreadShouldExit();
        worker_->stopThread(1500);
        worker_.reset();
    }
}

void UpdateChecker::checkForUpdatesAsync(const juce::String& currentVersion, bool manualTrigger, Callback onComplete)
{
    if (worker_ != nullptr && worker_->isThreadRunning())
        return;

    worker_ = std::make_unique<WorkerThread>(alive_, currentVersion, manualTrigger, std::move(onComplete));
    worker_->startThread(juce::Thread::Priority::low);
}

UpdateCheckResult UpdateChecker::parseGitHubReleaseJson(const juce::String& jsonText,
                                                        const juce::String& currentVersion,
                                                        bool manualTrigger)
{
    UpdateCheckResult res;
    res.manualTrigger = manualTrigger;
    res.status = UpdateCheckResult::Status::Failed;

    const juce::var parsed = juce::JSON::parse(jsonText);
    if (!parsed.isObject())
        return res;

    const bool isDraft = static_cast<bool>(parsed.getProperty("draft", false));
    const bool isPrerelease = static_cast<bool>(parsed.getProperty("prerelease", false));
    if (isDraft || isPrerelease)
    {
        res.status = UpdateCheckResult::Status::UpToDate;
        return res;
    }

    const juce::String tagName = parsed.getProperty("tag_name", "").toString().trim();
    if (tagName.isEmpty())
        return res;

    res.latestTag = juce::String(normalizeVersionTag(tagName.toStdString()));
    res.releaseName = parsed.getProperty("name", "").toString().trim();
    const juce::String htmlUrl = parsed.getProperty("html_url", "").toString().trim();
    res.releaseUrl = htmlUrl.isNotEmpty() ? htmlUrl : juce::String(kDefaultReleasesPageUrl);

    if (isNewerVersion(currentVersion.toStdString(), tagName.toStdString()))
        res.status = UpdateCheckResult::Status::UpdateAvailable;
    else
        res.status = UpdateCheckResult::Status::UpToDate;

    return res;
}

} // namespace trami
