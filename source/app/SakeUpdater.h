#pragma once

#include <SakeRepository.h>
#include <SakeSettings.h>

namespace Sake
{
    namespace Application
    {
        //! @brief Checks and installs the releases of the documentation repository in the background
        //! @details The releases are checked at the launch, then once a day, and on demand, according to the update mode
        //! of the settings: a new release is installed automatically, or proposed to the user (see install), or never
        //! checked. The application has no documentation of the repository until a release is installed. The listener
        //! is called (on the message thread) when the state changes.
        class Updater final
        : private juce::AsyncUpdater
        {
        public:
            //! @brief The state of the updates
            // clang-format off
            enum class State
            {
                  idle        //!< No check has been done (or the updates are disabled)
                , checking    //!< The releases are being checked
                , installing  //!< A release is being downloaded and installed
                , upToDate    //!< The newest supported release is installed
                , available   //!< A new release can be installed (update mode ask)
                , installed   //!< A new release has been installed during this session
                , failed      //!< The releases cannot be checked or installed
            };
            // clang-format on

            //! @brief The status of the updates
            struct Status
            {
                State state = State::idle;     //!< The state
                juce::String version;          //!< The version of the installed release (empty if no release is installed)
                juce::String availableVersion; //!< The version that can be installed (State::available)
                juce::String newerVersion;     //!< The newest release that requires a newer version of Sake (empty if none)
                juce::String error;            //!< The reason of the failure (State::failed)
                int progress = 0;              //!< The progress of the installation (percent)
                juce::Time lastCheck;          //!< The time of the last check
            };

            //! @brief Creates the updater (the releases are checked once the settings are set)
            //! @param onInstall The function called (on the message thread) once a release is installed
            explicit Updater(std::function<void()> onInstall);
            //! @brief Aborts the operation in progress
            ~Updater() override;

            //! @brief Gets the directory of the documentation of the repository: the newest installed release, or an
            //! invalid file if no release is installed (thread-safe)
            juce::File getDirectory() const;
            //! @brief Gets the status
            Status getStatus() const;
            //! @brief Sets the settings (the update mode and the pre-releases)
            //! @details The releases are checked when the settings change, and at the first call.
            void setSettings(Settings const& settings);
            //! @brief Checks the releases now
            void check();
            //! @brief Installs the available release (State::available)
            void install();
            //! @brief Sets the function called (on the message thread) when the status changes
            void setListener(std::function<void()> listener);
            //! @brief Removes the installed releases other than the one in use
            void removeOtherVersions() const;

        private:
            // juce::AsyncUpdater
            void handleAsyncUpdate() override;

            //! @brief Checks the releases, and installs one if requested (on the thread of the worker)
            void run(Settings settings, bool shouldInstall);
            //! @brief Starts an operation on the thread of the worker (the operation in progress is aborted)
            void start(bool shouldInstall);
            //! @brief Changes the status and notifies the listener
            void setStatus(std::function<void(Status&)> const& update);

            juce::File const mDirectory;
            std::function<void()> const mOnInstall;
            mutable std::mutex mMutex;
            Status mStatus;
            Settings mSettings;
            bool mHasSettings = false;
            std::function<void()> mListener;
            std::atomic<bool> mShouldAbort{false};
            std::atomic<bool> mHasInstalled{false};
            std::thread mThread;
            std::unique_ptr<juce::TimedCallback> mTimer;
        };
    } // namespace Application
} // namespace Sake
