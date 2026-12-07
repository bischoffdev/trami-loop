#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>
#include <memory>

namespace trami
{

struct UpdateCheckResult
{
    enum class Status
    {
        UpdateAvailable,
        UpToDate,
        Failed
    };

    Status status = Status::Failed;
    juce::String latestTag;     ///< e.g. "v0.9.0"
    juce::String releaseName;   ///< GitHub release title (if any)
    juce::String releaseUrl;    ///< GitHub release HTML URL
    bool manualTrigger = false; ///< True when triggered from Help -> Check for Updates
};

/// Asynchronous GitHub Releases update checker.
/// Performs HTTPS requests on a background thread and invokes the callback on the JUCE message thread.
class UpdateChecker
{
public:
    static constexpr const char* kDefaultLatestReleaseApiUrl =
        "https://api.github.com/repos/bischoffdev/trami-loop/releases/latest";
    static constexpr const char* kDefaultReleasesPageUrl =
        "https://github.com/bischoffdev/trami-loop/releases/latest";

    UpdateChecker();
    ~UpdateChecker();

    UpdateChecker(const UpdateChecker&) = delete;
    UpdateChecker& operator=(const UpdateChecker&) = delete;

    using Callback = std::function<void(const UpdateCheckResult&)>;

    /// Starts an asynchronous check against GitHub Releases.
    /// Safe to call multiple times; if a check is already running, the new request is ignored.
    void checkForUpdatesAsync(const juce::String& currentVersion, bool manualTrigger, Callback onComplete);

    /// Pure parser for GitHub's `/releases/latest` JSON body (useful for unit testing).
    static UpdateCheckResult parseGitHubReleaseJson(const juce::String& jsonText,
                                                    const juce::String& currentVersion,
                                                    bool manualTrigger);

private:
    class WorkerThread;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::unique_ptr<WorkerThread> worker_;
};

} // namespace trami
