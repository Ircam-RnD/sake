#pragma once

#include "SakeLookAndFeel.h"
#include "SakeTrayIcon.h"

namespace Sake
{
    namespace Application
    {
        //! @brief The application: the documentation service with its icon in the menu bar or the notification area
        //! @details The application has no main window: it loads the settings, starts the service, and shows the
        //! icon. A single instance runs at a time: launching the application again shows the panel of the icon (or the
        //! search tester with the argument --search-tester, the evaluator with --evaluation, the window "About Sake"
        //! with --about). The argument --search-tester, --evaluation, --about, or --panel also shows the window at
        //! launch.
        class Instance final
        : public juce::JUCEApplication
        {
        public:
            Instance() = default;
            ~Instance() override = default;

            // juce::JUCEApplication
            juce::String const getApplicationName() override;
            juce::String const getApplicationVersion() override;
            bool moreThanOneInstanceAllowed() override;
            void initialise(juce::String const& commandLine) override;
            void shutdown() override;
            void systemRequestedQuit() override;
            void anotherInstanceStarted(juce::String const& commandLine) override;

        private:
            //! @brief Shows the window of the arguments (--search-tester, --evaluation, --about, or --panel)
            //! @param commandLine The arguments
            //! @param showPanelByDefault Whether the panel is shown without argument
            void showWindow(juce::String const& commandLine, bool showPanelByDefault);

            //! @brief An empty menu bar, which the menus of the icon need on macOS to call their actions
            class MenuBar final
            : public juce::MenuBarModel
            {
            public:
                juce::StringArray getMenuBarNames() override;
                juce::PopupMenu getMenuForIndex(int topLevelMenuIndex, juce::String const& menuName) override;
                void menuItemSelected(int menuItemID, int topLevelMenuIndex) override;
            };

            MenuBar mMenuBar;
            std::unique_ptr<LookAndFeel> mLookAndFeel;
            std::unique_ptr<Updater> mUpdater;
            std::unique_ptr<Service> mService;
            std::unique_ptr<TrayIcon> mTrayIcon;
        };
    } // namespace Application
} // namespace Sake
