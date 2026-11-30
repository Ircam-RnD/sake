#pragma once

#include "SakeAbout.h"
#include "SakeEvaluator.h"
#include "SakePanel.h"
#include "SakeSearchTester.h"

namespace Sake
{
    namespace Application
    {
        //! @brief The icon of the application in the menu bar (macOS) or the notification area (Windows, Linux)
        //! @details A click on the icon shows the panel (see Panel): the status of the service, the collections to
        //! enable or disable, the updates of the documentation, the download of the models, the configuration of the
        //! clients, the MCP sources, the search tester, and the evaluator. The changes of the settings are applied to
        //! the service and to the updater, and saved in the settings file.
        class TrayIcon final
        : public juce::SystemTrayIconComponent
        , private juce::AsyncUpdater
        {
        public:
            //! @brief Creates the icon
            //! @param service The service (it must outlive the icon)
            //! @param updater The updater of the documentation (it must outlive the icon)
            TrayIcon(Service& service, Updater& updater);
            //! @brief Aborts the download of the models
            ~TrayIcon() override;

            //! @brief Shows the window of the search tester (created the first time)
            void showSearchTester();
            //! @brief Shows the window of the evaluator (created the first time)
            void showEvaluator();
            //! @brief Shows the window "About Sake" (created the first time)
            void showAbout();
            //! @brief Shows the panel of the icon
            void showPanel();
            //! @brief Applies settings to the service and to the updater, and saves them (an error is shown to the user)
            void applySettings(Settings const& settings);

            // juce::Component
            void mouseDown(juce::MouseEvent const& event) override;

        private:
            // juce::AsyncUpdater
            void handleAsyncUpdate() override;

            //! @brief Asks for a directory of collections and adds it to the settings
            void addDirectory();
            //! @brief Asks the user to download the default models, and downloads them in the background
            void askToDownloadModels();
            //! @brief Downloads the default models (on the background thread)
            void downloadModels();
            //! @brief Waits for the end of the download
            void stopDownload();
            //! @brief Creates the menu that configures the clients
            juce::PopupMenu createClientsMenu(juce::String const& url);
            //! @brief Updates the configurations of the clients written by Sake and reminds the user to update the
            //! other ones when the URL of the server changes
            void notifyUrlChange(juce::String const& previousUrl, juce::String const& url);

            Service& mService;
            Updater& mUpdater;
            std::unique_ptr<juce::FileChooser> mFileChooser;
            std::thread mDownload;
            std::atomic<bool> mIsDownloading{false};
            std::atomic<bool> mShouldAbortDownload{false};
            std::atomic<int> mDownloadProgress{0};
            // The windows are deleted before their contents
            std::unique_ptr<Panel> mPanel;
            std::unique_ptr<PanelWindow> mPanelWindow;
            std::unique_ptr<SearchTester> mSearchTester;
            std::unique_ptr<Evaluator> mEvaluator;
            std::unique_ptr<About> mAbout;
            std::unique_ptr<Window> mSearchTesterWindow;
            std::unique_ptr<Window> mEvaluatorWindow;
            std::unique_ptr<Window> mAboutWindow;
        };
    } // namespace Application
} // namespace Sake
