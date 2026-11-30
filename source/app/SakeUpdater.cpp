#include "SakeUpdater.h"

namespace
{
    // The interval between two checks of the releases
    auto constexpr checkIntervalMs = juce::int64(24) * 60 * 60 * 1000;
} // namespace

Sake::Application::Updater::Updater(std::function<void()> onInstall)
: mDirectory(Repository::getDirectory())
, mOnInstall(std::move(onInstall))
{
    if(auto const installation = Repository::getInstallation(mDirectory))
    {
        mStatus.version = installation->version.toString();
    }
    // The releases are checked again once a day (the application can run for a long time)
    mTimer = std::make_unique<juce::TimedCallback>([this]()
                                                   {
                                                       auto const shouldCheck = [this]()
                                                       {
                                                           std::lock_guard<std::mutex> lock(mMutex);
                                                           return mHasSettings && mSettings.updateMode != Settings::UpdateMode::never && mStatus.state != State::checking && mStatus.state != State::installing && juce::Time::getCurrentTime().toMilliseconds() - mStatus.lastCheck.toMilliseconds() > checkIntervalMs;
                                                       }();
                                                       if(shouldCheck)
                                                       {
                                                           check();
                                                       }
                                                   });
    mTimer->startTimer(60 * 60 * 1000);
}

Sake::Application::Updater::~Updater()
{
    mTimer.reset();
    mShouldAbort.store(true);
    if(mThread.joinable())
    {
        mThread.join();
    }
    cancelPendingUpdate();
}

juce::File Sake::Application::Updater::getDirectory() const
{
    if(auto const installation = Repository::getInstallation(mDirectory))
    {
        return installation->directory;
    }
    return {};
}

Sake::Application::Updater::Status Sake::Application::Updater::getStatus() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mStatus;
}

void Sake::Application::Updater::setSettings(Settings const& settings)
{
    auto const hasChanged = [&]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        auto const changed = !mHasSettings || mSettings.updateMode != settings.updateMode || mSettings.includePrereleases != settings.includePrereleases;
        mHasSettings = true;
        mSettings = settings;
        return changed;
    }();
    if(!hasChanged)
    {
        return;
    }
    if(settings.updateMode == Settings::UpdateMode::never)
    {
        mShouldAbort.store(true);
        setStatus([](Status& status)
                  {
                      status.state = State::idle;
                      status.availableVersion.clear();
                      status.error.clear();
                  });
        return;
    }
    check();
}

void Sake::Application::Updater::check()
{
    auto const isAutomatic = [this]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mSettings.updateMode == Settings::UpdateMode::automatic;
    }();
    start(isAutomatic);
}

void Sake::Application::Updater::install()
{
    start(true);
}

void Sake::Application::Updater::setListener(std::function<void()> listener)
{
    std::lock_guard<std::mutex> lock(mMutex);
    mListener = std::move(listener);
}

void Sake::Application::Updater::removeOtherVersions() const
{
    if(auto const installation = Repository::getInstallation(mDirectory))
    {
        Repository::removeOtherVersions(mDirectory, installation->version);
    }
}

void Sake::Application::Updater::start(bool shouldInstall)
{
    mShouldAbort.store(true);
    if(mThread.joinable())
    {
        mThread.join();
    }
    mShouldAbort.store(false);
    auto const settings = [this]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mSettings;
    }();
    mThread = std::thread([this, settings, shouldInstall]()
                          {
                              run(settings, shouldInstall);
                          });
}

void Sake::Application::Updater::setStatus(std::function<void(Status&)> const& update)
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        update(mStatus);
    }
    triggerAsyncUpdate();
}

void Sake::Application::Updater::handleAsyncUpdate()
{
    auto const listener = [this]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mListener;
    }();
    if(mHasInstalled.exchange(false) && mOnInstall != nullptr)
    {
        mOnInstall();
    }
    if(listener != nullptr)
    {
        listener();
    }
}

void Sake::Application::Updater::run(Settings settings, bool shouldInstall)
{
    auto const shouldAbort = [this]()
    {
        return mShouldAbort.load();
    };
    setStatus([](Status& status)
              {
                  status.state = State::checking;
                  status.error.clear();
              });
    try
    {
        auto const releases = Repository::getReleases(Repository::getReleasesUrl(Repository::gitHubRepository), 10000);
        auto const installation = Repository::getInstallation(mDirectory);
        auto const current = installation.has_value() ? std::optional<Repository::Version>(installation->version) : std::nullopt;
        auto const update = Repository::findUpdate(releases, current, settings.includePrereleases);
        auto const unsupported = Repository::findUnsupported(releases, current, settings.includePrereleases);
        auto const newerVersion = unsupported.has_value() ? unsupported->version.toString() : juce::String();
        if(!update.has_value())
        {
            setStatus([&](Status& status)
                      {
                          status.state = State::upToDate;
                          status.newerVersion = newerVersion;
                          status.availableVersion.clear();
                          status.lastCheck = juce::Time::getCurrentTime();
                      });
            return;
        }
        if(!shouldInstall)
        {
            setStatus([&](Status& status)
                      {
                          status.state = State::available;
                          status.availableVersion = update->version.toString();
                          status.newerVersion = newerVersion;
                          status.lastCheck = juce::Time::getCurrentTime();
                      });
            return;
        }
        setStatus([&](Status& status)
                  {
                      status.state = State::installing;
                      status.availableVersion = update->version.toString();
                      status.progress = 0;
                  });
        auto const installed = Repository::install(*update, mDirectory, shouldAbort, [this](juce::int64 position, juce::int64 total)
                                                   {
                                                       auto const percent = total > 0 ? static_cast<int>(position * 100 / total) : 0;
                                                       auto const hasChanged = [&]()
                                                       {
                                                           std::lock_guard<std::mutex> lock(mMutex);
                                                           auto const changed = mStatus.progress != percent;
                                                           mStatus.progress = percent;
                                                           return changed;
                                                       }();
                                                       if(hasChanged)
                                                       {
                                                           triggerAsyncUpdate();
                                                       }
                                                   });
        mHasInstalled.store(true);
        setStatus([&](Status& status)
                  {
                      status.state = State::installed;
                      status.version = installed.version.toString();
                      status.availableVersion.clear();
                      status.newerVersion = newerVersion;
                      status.lastCheck = juce::Time::getCurrentTime();
                  });
    }
    catch(std::exception const& exception)
    {
        if(shouldAbort())
        {
            return;
        }
        auto const message = juce::String::fromUTF8(exception.what());
        setStatus([&](Status& status)
                  {
                      status.state = State::failed;
                      status.error = message;
                      status.lastCheck = juce::Time::getCurrentTime();
                  });
    }
}
