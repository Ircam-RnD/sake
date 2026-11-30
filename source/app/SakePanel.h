#pragma once

#include "SakeIconButton.h"
#include "SakeMenuItem.h"
#include "SakeMenuRow.h"
#include "SakeTooltipWindow.h"
#include "SakeUpdater.h"
#include "SakeWindow.h"
#include <SakeService.h>

namespace Sake
{
    namespace Application
    {
        //! @brief The panel of the icon of the application: the state of the documentation and of the server, the
        //! collections to enable or disable, the settings of their origins (the local collections, the MCP servers,
        //! and the online collections, the releases of the documentation repository), and the actions of the
        //! application
        //! @details The panel stays open when a collection is enabled or disabled, so that several collections can be
        //! changed at once. The actions are performed by the functions given to the panel.
        class Panel final
        : public juce::Component
        {
        public:
            //! @brief The key that quits the application (handled by the window of the panel)
            static juce::KeyPress getQuitKey();

            //! @brief The actions of the panel
            struct Actions
            {
                std::function<void(Settings const&)> applySettings; //!< Applies settings (and saves them)
                std::function<void()> addDirectory;                 //!< Asks for a directory of collections and adds it
                std::function<void()> downloadModels;               //!< Asks to download the RAG models
                std::function<void()> cancelDownload;               //!< Cancels the download of the RAG models
                std::function<int()> getDownloadProgress;           //!< Gets the progress of the download (-1 if no download is in progress)
                std::function<juce::PopupMenu()> createClientsMenu; //!< Creates the menu that configures the clients
                std::function<void()> showSearchTester;             //!< Shows the search tester
                std::function<void()> showEvaluator;                //!< Shows the evaluator
                std::function<void()> showAbout;                    //!< Shows the window "About Sake"
                std::function<void()> close;                        //!< Closes the panel
            };

            //! @brief Creates the panel
            //! @param service The service (it must outlive the panel)
            //! @param updater The updater (it must outlive the panel)
            //! @param actions The actions
            Panel(Service& service, Updater& updater, Actions actions);
            ~Panel() override;

            //! @brief Updates the states shown (from the message thread)
            void update();
            //! @brief Gets the height that shows all the content (up to a maximum)
            int getIdealHeight() const;

            // juce::Component
            void lookAndFeelChanged() override;
            void paint(juce::Graphics& g) override;
            void paintOverChildren(juce::Graphics& g) override;
            void resized() override;

        private:
            class CollectionRow;

            //! @brief Rebuilds the rows of the collections if the collections or the local directories that give no
            //! collection change
            void updateCollections(Service::Status const& status, Settings const& settings);
            //! @brief Shows a menu over the panel
            //! @param menu The menu
            //! @param options The options of the menu (its target)
            //! @param shouldClosePanel Whether the panel closes when an item is chosen (an action that opens a window
            //! or another application), or stays open (a setting)
            //! @param onClose The function called when the menu closes (can be null)
            void showMenu(juce::PopupMenu menu, juce::PopupMenu::Options const& options, bool shouldClosePanel, std::function<void()> onClose = nullptr);
            //! @brief Shows the menu of the settings of the collections (the gear icon): the submenus of the MCP
            //! servers and of the online collections
            void showCollectionsMenu();
            //! @brief Shows the menu of a collection (a right click on its row): its directory, and the removal of its
            //! MCP server or of its local collection
            //! @param id The identifier of the collection (empty for a local directory that gives no collection)
            //! @param directory The directory of the collection (or the local directory that gives no collection)
            void showCollectionMenu(juce::String const& id, juce::File const& directory);
            //! @brief Creates the menu of the MCP servers: their states, their synchronization, and their
            //! configuration file (whose changes are applied by the service when it is saved)
            juce::PopupMenu createServersMenu();
            //! @brief Creates the menu of the online collections (the releases of the documentation repository): the
            //! check or the installation of the releases, the update mode, and the pre-releases
            juce::PopupMenu createOnlineCollectionsMenu();
            //! @brief Changes the settings, if the new settings are valid (an error is shown otherwise)
            void modifySettings(std::function<void(Settings&)> const& change);
            //! @brief Shows a callout box that edits a setting, pointing to a component of the panel
            void showEditBox(juce::String const& name, std::unique_ptr<juce::Label> field, int fieldWidth, juce::Component& target);
            //! @brief Gets the short state of the updates of the online collections (the item Status of their menu)
            juce::String getUpdateState(Updater::Status const& status) const;
            //! @brief Gets the details of the updates of the online collections (the tooltip of the item Status): the
            //! release in use, the error, and the release that requires a newer version of Sake
            static juce::String getUpdateDetails(Updater::Status const& status);

            Service& mService;
            Updater& mUpdater;
            Actions const mActions;
            TooltipWindow mTooltipWindow{*this};

            juce::Label mTitle;
            IconButton mAboutButton;
            juce::Label mStatus;
            juce::Colour mStatusColour;
            juce::TextButton mDownloadButton;
            juce::ProgressBar mDownloadProgressBar{mDownloadProgress};
            double mDownloadProgress = 0.0;
            juce::Label mServer;
            IconButton mEditButton;
            IconButton mCopyButton;
            IconButton mConnectButton;
            int mNumCopies = 0;
            juce::TextButton mWarningsButton;

            juce::Label mCollectionsHeader;
            IconButton mAddButton;
            IconButton mCollectionsButton;
            juce::Colour mCollectionsBadgeColour; //!< The colour of the badge of the gear icon (an available release or an error of the online collections, transparent otherwise)
            juce::Viewport mViewport;
            juce::Component mRowsContainer;
            std::vector<std::unique_ptr<CollectionRow>> mRows;
            juce::Label mEmptyLabel;

            std::unique_ptr<MenuItem::TooltipWindow> mMenuTooltipWindow;
            MenuRow mSearchTesterRow;
            MenuRow mEvaluatorRow;
            MenuRow mLoginRow;
            juce::ToggleButton mLoginSwitch;
            MenuRow mQuitRow;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Panel)
        };

        //! @brief The window of the panel: a borderless window anchored to the icon, hidden when it loses the focus
        class PanelWindow final
        : public juce::TopLevelWindow
        {
        public:
            //! @brief Creates the window (hidden)
            //! @param panel The panel (it must outlive the window)
            explicit PanelWindow(Panel& panel);
            ~PanelWindow() override;

            //! @brief Shows the window next to a point of the screen (the position of the icon)
            void showAt(juce::Point<int> anchor);
            //! @brief Hides the window
            void hide();
            //! @brief Whether the window has been hidden very recently (a click on the icon that hides it should not
            //! show it again)
            bool wasJustHidden() const;

            // juce::TopLevelWindow
            int getDesktopWindowStyleFlags() const override;
            void activeWindowStatusChanged() override;
            void paint(juce::Graphics& g) override;
            void resized() override;
            void childBoundsChanged(juce::Component* child) override;
            bool keyPressed(juce::KeyPress const& key) override;

        private:
            Panel& mPanel;
            juce::uint32 mHideTime = 0u;
            bool mHasVibrancy = false;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PanelWindow)
        };
    } // namespace Application
} // namespace Sake
