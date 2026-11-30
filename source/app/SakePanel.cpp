#include "SakePanel.h"
#include "SakeLookAndFeel.h"
#include "SakeNativeWindow.h"
#include "SakeNumberField.h"
#include <SakeBinaryData.h>
#include <SakeRepository.h>

namespace
{
    auto constexpr panelWidth = 360;
    auto constexpr margin = 14;
    auto constexpr spacing = 6;
    auto constexpr rowHeight = 32;
    auto constexpr maxRowsHeight = rowHeight * 6;
    auto constexpr cornerSize = 10.0f;
    auto constexpr backgroundAlpha = 0.85f;
    auto constexpr iconSize = 24;
    auto constexpr menuRowHeight = Sake::Application::LookAndFeel::menuItemHeight;
    auto constexpr menuRowIndent = 8;
    auto constexpr iconSpacing = 2;

    juce::String formatTime(juce::Time const& time)
    {
        auto const now = juce::Time::getCurrentTime();
        if(time.getYear() == now.getYear() && time.getDayOfYear() == now.getDayOfYear())
        {
            return time.toString(false, true, false, true);
        }
        return time.toString(true, false);
    }

    // The state of an MCP source: being synchronized, synchronized, or failed (with its cache, if any)
    juce::String getSourceText(Sake::Sources::Status const& source)
    {
        auto const hasCache = source.lastSynchronization.toMilliseconds() > 0;
        if(source.isSynchronizing)
        {
            return juce::translate("NAME: synchronizing").replace("NAME", source.name);
        }
        if(source.error.isNotEmpty())
        {
            return hasCache ? juce::translate("NAME: cached (DATE)").replace("NAME", source.name).replace("DATE", formatTime(source.lastSynchronization)) : juce::translate("NAME: not available").replace("NAME", source.name);
        }
        if(hasCache)
        {
            return juce::translate("NAME: synchronized (DATE)").replace("NAME", source.name).replace("DATE", formatTime(source.lastSynchronization));
        }
        return juce::translate("NAME: not synchronized").replace("NAME", source.name);
    }

    // The property of the labels that use the colour of the secondary texts
    auto constexpr secondaryProperty = "sakeSecondary";

    // Sets the colour of a label according to the mode of the look and feel
    void updateLabelColour(juce::Label& label)
    {
        auto const isSecondary = static_cast<bool>(label.getProperties().getWithDefault(secondaryProperty, false));
        auto const& lookAndFeel = label.getLookAndFeel();
        label.setColour(juce::Label::textColourId, isSecondary ? lookAndFeel.findColour(Sake::Application::LookAndFeel::secondaryTextColourId) : lookAndFeel.findColour(juce::Label::textColourId));
    }

    // Sets the colours of the labels of a component (when the look and feel changes)
    void updateLabelColours(juce::Component& component)
    {
        for(auto* child : component.getChildren())
        {
            if(auto* label = dynamic_cast<juce::Label*>(child))
            {
                updateLabelColour(*label);
            }
        }
    }

    void initLabel(juce::Label& label, float height, bool isBold, bool isSecondary)
    {
        label.setFont(juce::FontOptions(height, isBold ? juce::Font::bold : juce::Font::plain));
        label.getProperties().set(secondaryProperty, isSecondary);
        updateLabelColour(label);
        label.setBorderSize({0, 0, 0, 0});
        label.setMinimumHorizontalScale(1.0f);
        label.setInterceptsMouseClicks(false, false);
    }

    // A setting edited in a callout box of the panel: its name and its field, whose edition starts when the box is
    // shown (the field applies its value when the edition ends)
    class EditBox final
    : public juce::Component
    {
    public:
        EditBox(juce::String const& name, std::unique_ptr<juce::Label> field, int fieldWidth)
        : mField(std::move(field))
        , mFieldWidth(fieldWidth)
        {
            // The texts have the size of the texts of the panel
            mName.setText(name, juce::dontSendNotification);
            mName.setFont(juce::FontOptions(textSize));
            mName.setBorderSize({0, 0, 0, 0});
            mField->setFont(juce::FontOptions(textSize));
            addAndMakeVisible(mName);
            addAndMakeVisible(*mField);
            auto const nameWidth = juce::GlyphArrangement::getStringWidthInt(mName.getFont(), name);
            setSize(nameWidth + spacing + mFieldWidth, fieldHeight);
        }

        ~EditBox() override = default;

        //! @brief Closes the callout box of the field
        static void dismiss(juce::Component& field)
        {
            if(auto* box = field.findParentComponentOfClass<juce::CallOutBox>())
            {
                box->dismiss();
            }
        }

        // juce::Component
        void resized() override
        {
            auto bounds = getLocalBounds();
            mField->setBounds(bounds.removeFromRight(mFieldWidth));
            bounds.removeFromRight(spacing);
            mName.setBounds(bounds);
        }

        void parentHierarchyChanged() override
        {
            // The edition starts once the box is shown
            if(getParentComponent() != nullptr && !mIsStarted)
            {
                mIsStarted = true;
                juce::MessageManager::callAsync([safeField = juce::Component::SafePointer<juce::Label>(mField.get())]()
                                                {
                                                    if(safeField != nullptr && safeField->isShowing())
                                                    {
                                                        safeField->showEditor();
                                                    }
                                                });
            }
        }

    private:
        static auto constexpr textSize = 13.0f;
        static auto constexpr fieldHeight = 24;

        juce::Label mName;
        std::unique_ptr<juce::Label> mField;
        int const mFieldWidth;
        bool mIsStarted = false;
    };
} // namespace

// A row of the collections: a collection with the label of its origin (a local folder or an MCP source), the switch
// that enables it, and its description, its authors, and its state in its tooltip; or a local directory of the
// settings that gives no collection (moved, deleted, or whose collections cannot be loaded), with the button that
// dereferences it
class Sake::Application::Panel::CollectionRow final
: public juce::Component
, public juce::SettableTooltipClient
{
public:
    CollectionRow(Collection const& collection, std::function<void(bool)> onToggle)
    : mId(collection.getId())
    , mNumChunks(collection.getChunks().size())
    , mDescription(collection.getDescription())
    , mAuthors(collection.getAuthors())
    {
        mTitle.setText(collection.getTitle(), juce::dontSendNotification);
        initLabel(mTitle, 14.0f, true, false);
        addAndMakeVisible(mTitle);
        initLabel(mOrigin, 11.0f, false, true);
        addAndMakeVisible(mOrigin);
        mSwitch.setTitle(collection.getTitle());
        mSwitch.setTooltip(juce::translate("Enables or disables the documentation of the collection"));
        mSwitch.onClick = [this, callback = std::move(onToggle)]()
        {
            callback(mSwitch.getToggleState());
        };
        addAndMakeVisible(mSwitch);
    }

    CollectionRow(juce::String const& path, std::function<void()> onDereference)
    : mId(path)
    , mNumChunks(0_z)
    , mIsDirectoryWithoutCollection(true)
    {
        juce::File const directory(path);
        mTitle.setText(directory.getFileName(), juce::dontSendNotification);
        initLabel(mTitle, 14.0f, true, true);
        addAndMakeVisible(mTitle);
        initLabel(mOrigin, 11.0f, false, true);
        addAndMakeVisible(mOrigin);
        mDereferenceButton.setTooltip(juce::translate("Removes the local directory DIRNAME from Sake (its files are kept)").replace("DIRNAME", path));
        mDereferenceButton.onClick = std::move(onDereference);
        addAndMakeVisible(mDereferenceButton);
    }

    ~CollectionRow() override = default;

    //! @brief Called when the menu of the row is requested (a right click or a click with the control key)
    std::function<void()> onShowMenu = nullptr;

    //! @brief Gets the identifier of the collection, or the path of the directory without collection
    juce::String const& getId() const noexcept
    {
        return mId;
    }

    //! @brief Whether the row is a local directory that gives no collection
    bool isDirectoryWithoutCollection() const noexcept
    {
        return mIsDirectoryWithoutCollection;
    }

    void update(Service::Status const& status, bool isEnabled)
    {
        if(mIsDirectoryWithoutCollection)
        {
            // The directory can be moved or deleted, or its collections cannot be loaded (see the warnings)
            juce::File const directory(mId);
            auto const exists = directory.isDirectory();
            setTooltip(exists ? juce::translate("The directory DIRNAME gives no collection: its collections cannot be loaded (see the warnings).").replace("DIRNAME", mId) : juce::translate("The directory DIRNAME cannot be found: it was moved or deleted.").replace("DIRNAME", mId));
            setOrigin(exists ? juce::translate("No collection") : juce::translate("Not found"));
            return;
        }
        mSwitch.setToggleState(isEnabled, juce::dontSendNotification);
        auto const collectionStatus = status.getCollectionStatus(mId);
        juce::String text;
        switch(collectionStatus.state)
        {
            case CollectionState::disabled:
            {
                text = juce::translate("Disabled");
                break;
            }
            case CollectionState::waiting:
            {
                text = status.state == Service::State::modelsNotInstalled ? juce::translate("Waiting for the RAG models") : juce::translate("Waiting...");
                break;
            }
            case CollectionState::indexing:
            {
                text = juce::translate("Indexing...");
                break;
            }
            case CollectionState::ready:
            {
                text = juce::translate("Ready: NUM chunks").replace("NUM", juce::String(mNumChunks));
                break;
            }
            case CollectionState::failed:
            {
                text = juce::translate("Error: MESSAGE").replace("MESSAGE", collectionStatus.message);
                break;
            }
        }
        // The states of the MCP sources of the collection
        for(auto const& source : status.sources)
        {
            if(source.collection != mId)
            {
                continue;
            }
            text << " - " << getSourceText(source);
        }
        // The description and the authors of the collection precede its state
        juce::StringArray lines;
        if(mDescription.isNotEmpty())
        {
            lines.add(mDescription);
        }
        if(!mAuthors.isEmpty())
        {
            lines.add((mAuthors.size() == 1 ? juce::translate("Author: NAMES") : juce::translate("Authors: NAMES")).replace("NAMES", mAuthors.joinIntoString(", ")));
        }
        lines.add(text);
        setTooltip(lines.joinIntoString("\n"));
        // The collections of the repository and of the application have no label
        auto const origin = [&]()
        {
            switch(collectionStatus.origin)
            {
                case Service::CollectionOrigin::directory:
                {
                    return juce::translate("Folder");
                }
                case Service::CollectionOrigin::source:
                {
                    return juce::String("MCP");
                }
                case Service::CollectionOrigin::repository:
                case Service::CollectionOrigin::application:
                    break;
            }
            return juce::String();
        }();
        setOrigin(origin);
    }

    // juce::Component
    void lookAndFeelChanged() override
    {
        updateLabelColours(*this);
    }

    void mouseDown(juce::MouseEvent const& event) override
    {
        if(event.mods.isPopupMenu() && onShowMenu != nullptr)
        {
            onShowMenu();
        }
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        auto const controlBounds = bounds.removeFromRight(40);
        mSwitch.setBounds(controlBounds.withSizeKeepingCentre(40, 22));
        mDereferenceButton.setBounds(controlBounds.withSizeKeepingCentre(iconSize, iconSize));
        bounds.removeFromRight(spacing);
        // The label of the origin follows the title
        auto const originWidth = mOrigin.getText().isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt(mOrigin.getFont(), mOrigin.getText()) + 2;
        auto const titleWidth = std::min(juce::GlyphArrangement::getStringWidthInt(mTitle.getFont(), mTitle.getText()) + 2, bounds.getWidth() - (originWidth > 0 ? originWidth + spacing : 0));
        mTitle.setBounds(bounds.removeFromLeft(titleWidth));
        if(originWidth > 0)
        {
            bounds.removeFromLeft(spacing);
            mOrigin.setBounds(bounds.removeFromLeft(originWidth));
        }
    }

private:
    using CollectionState = Service::CollectionState;

    // Sets the label that follows the title
    void setOrigin(juce::String const& origin)
    {
        if(origin != mOrigin.getText())
        {
            mOrigin.setText(origin, juce::dontSendNotification);
            resized();
        }
    }

    juce::String const mId;
    size_t const mNumChunks;
    juce::String const mDescription;
    juce::StringArray const mAuthors;
    bool const mIsDirectoryWithoutCollection = false;
    juce::Label mTitle;
    juce::Label mOrigin;
    juce::ToggleButton mSwitch;
    IconButton mDereferenceButton{juce::translate("Dereference the directory"), SakeBinaryData::Cancel_svg, SakeBinaryData::Cancel_svgSize};
};

Sake::Application::Panel::Panel(Service& service, Updater& updater, Actions actions)
: mService(service)
, mUpdater(updater)
, mActions(std::move(actions))
, mAboutButton(juce::translate("About Sake"), SakeBinaryData::Info_svg, SakeBinaryData::Info_svgSize)
, mEditButton(juce::translate("Change the port"), SakeBinaryData::Edit_svg, SakeBinaryData::Edit_svgSize)
, mCopyButton(juce::translate("Copy the URL"), SakeBinaryData::Clipboard_svg, SakeBinaryData::Clipboard_svgSize)
, mConnectButton(juce::translate("Connect a client"), SakeBinaryData::Link_svg, SakeBinaryData::Link_svgSize)
, mAddButton(juce::translate("Add a directory"), SakeBinaryData::Plus_svg, SakeBinaryData::Plus_svgSize)
, mCollectionsButton(juce::translate("Settings of the collections"), SakeBinaryData::Settings_svg, SakeBinaryData::Settings_svgSize)
{
    initLabel(mTitle, 16.0f, true, false);
    mTitle.setText("Sake " + getVersion(), juce::dontSendNotification);
    addAndMakeVisible(mTitle);
    mAboutButton.setTooltip(juce::translate("About Sake"));
    mAboutButton.onClick = [this]()
    {
        mActions.close();
        mActions.showAbout();
    };
    addAndMakeVisible(mAboutButton);
    initLabel(mStatus, 13.0f, false, false);
    mStatus.setInterceptsMouseClicks(true, false);
    addAndMakeVisible(mStatus);

    mDownloadButton.setButtonText(juce::translate("Download the RAG models (900 MB)..."));
    LookAndFeel::setPrimary(mDownloadButton);
    mDownloadButton.onClick = [this]()
    {
        mActions.close();
        mActions.downloadModels();
    };
    addChildComponent(mDownloadButton);
    mDownloadProgressBar.setPercentageDisplay(false);
    addChildComponent(mDownloadProgressBar);

    initLabel(mServer, 13.0f, false, true);
    mServer.setInterceptsMouseClicks(true, false);
    addAndMakeVisible(mServer);
    mCopyButton.setTooltip(juce::translate("Copies the URL of the MCP server"));
    mCopyButton.onClick = [this]()
    {
        // A tooltip confirms the copy for a moment (until the next click or until the mouse leaves the panel)
        juce::SystemClipboard::copyTextToClipboard(mService.getStatus().url);
        mTooltipWindow.displayTip(mCopyButton.getScreenBounds().getCentre(), juce::translate("Copied"));
        juce::Timer::callAfterDelay(1500, [safeThis = juce::Component::SafePointer<Panel>(this), index = ++mNumCopies]()
                                    {
                                        // Only the tooltip of the last copy is hidden
                                        if(safeThis != nullptr && safeThis->mNumCopies == index)
                                        {
                                            safeThis->mTooltipWindow.hideTip();
                                        }
                                    });
    };
    addAndMakeVisible(mCopyButton);
    mEditButton.setTooltip(juce::translate("Changes the port of the MCP server"));
    mEditButton.onClick = [this]()
    {
        auto field = std::make_unique<NumberField>();
        field->setRange({1.0, 65535.0}, 1.0);
        field->setValue(static_cast<double>(mService.getSettings().port), juce::dontSendNotification);
        auto* rawField = field.get();
        field->onValueChanged = [this](double value)
        {
            modifySettings([&](Settings& settings)
                           {
                               settings.port = static_cast<int>(value);
                           });
        };
        field->onReturnKey = [rawField]()
        {
            EditBox::dismiss(*rawField);
        };
        showEditBox(juce::translate("Port"), std::move(field), 64, mEditButton);
    };
    addAndMakeVisible(mEditButton);
    mConnectButton.setTooltip(juce::translate("Connects a client to the MCP server (VS Code, Claude Code, Claude Desktop, llama-server)"));
    mConnectButton.onClick = [this]()
    {
        showMenu(mActions.createClientsMenu(), juce::PopupMenu::Options().withTargetComponent(mConnectButton), true);
    };
    addAndMakeVisible(mConnectButton);
    mWarningsButton.onClick = [this]()
    {
        auto const warnings = mService.getStatus().warnings;
        mActions.close();
        showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("Warnings of the documentation"), warnings.joinIntoString("\n\n"));
    };
    addChildComponent(mWarningsButton);

    initLabel(mCollectionsHeader, 12.0f, true, true);
    mCollectionsHeader.setText(juce::translate("COLLECTIONS"), juce::dontSendNotification);
    addAndMakeVisible(mCollectionsHeader);
    mAddButton.setTooltip(juce::translate("Adds a local collection (a directory with a collection.json file)"));
    mAddButton.onClick = [this]()
    {
        mActions.close();
        mActions.addDirectory();
    };
    addAndMakeVisible(mAddButton);
    mCollectionsButton.setTooltip(juce::translate("The settings of the MCP servers and of the online collections"));
    mCollectionsButton.onClick = [this]()
    {
        showCollectionsMenu();
    };
    addAndMakeVisible(mCollectionsButton);
    mViewport.setViewedComponent(&mRowsContainer, false);
    mViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(mViewport);
    initLabel(mEmptyLabel, 13.0f, false, true);
    addChildComponent(mEmptyLabel);

    // The items of the menu of the panel: the tools open their windows and close the panel
    mSearchTesterRow.setButtonText(juce::translate("Test Queries..."));
    mSearchTesterRow.setTooltip(juce::translate("Searches a query and explains the ranking of the chunks (scores, distances, and discarded candidates)"));
    mSearchTesterRow.onClick = [this]()
    {
        mActions.close();
        mActions.showSearchTester();
    };
    addAndMakeVisible(mSearchTesterRow);
    mEvaluatorRow.setButtonText(juce::translate("Evaluate Collections..."));
    mEvaluatorRow.setTooltip(juce::translate("Evaluates the judged queries of a collection (queries.json)"));
    mEvaluatorRow.onClick = [this]()
    {
        mActions.close();
        mActions.showEvaluator();
    };
    addAndMakeVisible(mEvaluatorRow);
    mLoginRow.setButtonText(juce::translate("Launch at Login"));
    mLoginRow.setTooltip(juce::translate("Launches Sake when you log in, so that the documentation is available to the clients"));
    // The item and its switch enable or disable the launch at login
    mLoginRow.onClick = [this]()
    {
        modifySettings([](Settings& settings)
                       {
                           settings.launchAtLogin = !settings.launchAtLogin;
                       });
    };
    addAndMakeVisible(mLoginRow);
    mLoginSwitch.setTitle(juce::translate("Launch at Login"));
    mLoginSwitch.setTooltip(mLoginRow.getTooltip());
    mLoginSwitch.onClick = [this]()
    {
        modifySettings([this](Settings& settings)
                       {
                           settings.launchAtLogin = mLoginSwitch.getToggleState();
                       });
    };
    addAndMakeVisible(mLoginSwitch);
    mQuitRow.setButtonText(juce::translate("Quit Sake"));
    mQuitRow.setShortcut(getQuitKey());
    mQuitRow.onClick = []()
    {
        juce::JUCEApplicationBase::quit();
    };
    addAndMakeVisible(mQuitRow);

    setSize(panelWidth, 400);
    update();
}

Sake::Application::Panel::~Panel() = default;

void Sake::Application::Panel::showMenu(juce::PopupMenu menu, juce::PopupMenu::Options const& options, bool shouldClosePanel, std::function<void()> onClose)
{
    for(juce::PopupMenu::MenuItemIterator iterator(menu, true); shouldClosePanel && iterator.next();)
    {
        auto& item = iterator.getItem();
        if(item.action != nullptr)
        {
            item.action = [this, action = std::move(item.action)]()
            {
                mActions.close();
                action();
            };
        }
    }
    // The tooltips of the items are shown by their own window while the menu is shown
    mMenuTooltipWindow = std::make_unique<MenuItem::TooltipWindow>();
    menu.showMenuAsync(options, [safeThis = juce::Component::SafePointer<Panel>(this), callback = std::move(onClose)](int)
                       {
                           if(safeThis != nullptr)
                           {
                               safeThis->mMenuTooltipWindow.reset();
                           }
                           if(callback != nullptr)
                           {
                               callback();
                           }
                       });
}

juce::KeyPress Sake::Application::Panel::getQuitKey()
{
    return juce::KeyPress('q', juce::ModifierKeys::commandModifier, 0);
}

void Sake::Application::Panel::update()
{
    auto const status = mService.getStatus();
    auto const settings = mService.getSettings();
    auto const progress = mActions.getDownloadProgress();
    auto const isDownloading = progress >= 0;

    // The state of the documentation and of the server
    auto const& currentLookAndFeel = getLookAndFeel();
    switch(status.state)
    {
        case Service::State::ready:
        {
            mStatusColour = currentLookAndFeel.findColour(LookAndFeel::successColourId);
            break;
        }
        case Service::State::loading:
        {
            mStatusColour = currentLookAndFeel.findColour(LookAndFeel::warningColourId);
            break;
        }
        case Service::State::modelsNotInstalled:
        case Service::State::failed:
        {
            mStatusColour = currentLookAndFeel.findColour(LookAndFeel::errorColourId);
            break;
        }
    }
    mStatus.setText(isDownloading ? juce::translate("Downloading the RAG models: PERCENT%").replace("PERCENT", juce::String(progress)) : status.getDescription(), juce::dontSendNotification);
    mStatus.setTooltip(status.state == Service::State::failed ? status.message : juce::String());
    mDownloadButton.setVisible(!isDownloading && status.state == Service::State::modelsNotInstalled);
    mDownloadProgressBar.setVisible(isDownloading);
    mDownloadProgress = isDownloading ? static_cast<double>(progress) / 100.0 : 0.0;
    mServer.setText(status.url.isNotEmpty() ? status.url : juce::translate("Server: MESSAGE").replace("MESSAGE", status.serverError), juce::dontSendNotification);
    mServer.setTooltip(status.url.isNotEmpty() ? juce::translate("The URL of the MCP server") : status.serverError);
    mCopyButton.setEnabled(status.url.isNotEmpty());
    mConnectButton.setEnabled(status.url.isNotEmpty());
    mWarningsButton.setButtonText(juce::translate("Warnings (NUM)").replace("NUM", juce::String(status.warnings.size())));
    mWarningsButton.setVisible(!status.warnings.isEmpty());

    updateCollections(status, settings);

    // The badge of the gear icon signals an available release of the online collections or an error
    auto const updaterState = mUpdater.getStatus().state;
    mCollectionsBadgeColour = juce::Colours::transparentBlack;
    if(updaterState == Updater::State::available)
    {
        mCollectionsBadgeColour = currentLookAndFeel.findColour(LookAndFeel::accentColourId);
    }
    else if(updaterState == Updater::State::failed)
    {
        mCollectionsBadgeColour = currentLookAndFeel.findColour(LookAndFeel::errorColourId);
    }
    mLoginSwitch.setToggleState(settings.launchAtLogin, juce::dontSendNotification);

    auto const height = getIdealHeight();
    if(getHeight() != height)
    {
        setSize(panelWidth, height);
    }
    else
    {
        resized();
    }
    repaint();
}

void Sake::Application::Panel::updateCollections(Service::Status const& status, Settings const& settings)
{
    auto const collections = mService.getCollections();
    // The rows of the collections, followed by the rows of the local directories that give no collection
    juce::StringArray rowIds;
    for(auto const& collection : collections)
    {
        rowIds.add(collection.getId());
    }
    rowIds.addArray(status.directoriesWithoutCollection);
    auto const hasChanged = static_cast<size_t>(rowIds.size()) != mRows.size() || !std::equal(rowIds.begin(), rowIds.end(), mRows.cbegin(), [](juce::String const& id, auto const& row)
                                                                                              {
                                                                                                  return id == row->getId();
                                                                                              });
    if(hasChanged)
    {
        mRows.clear();
        for(auto const& collection : collections)
        {
            auto row = std::make_unique<CollectionRow>(collection, [this, id = collection.getId()](bool isEnabled)
                                                       {
                                                           auto newSettings = mService.getSettings();
                                                           if(isEnabled)
                                                           {
                                                               newSettings.enabledCollections.addIfNotAlreadyThere(id);
                                                           }
                                                           else
                                                           {
                                                               newSettings.enabledCollections.removeString(id);
                                                           }
                                                           mActions.applySettings(newSettings);
                                                       });
            // The menu of the row shows the directory of the collection, and removes the local directory that
            // contains it
            row->onShowMenu = [this, id = collection.getId(), directory = collection.getDirectory()]()
            {
                showCollectionMenu(id, directory);
            };
            mRowsContainer.addAndMakeVisible(row.get());
            mRows.push_back(std::move(row));
        }
        for(auto const& path : status.directoriesWithoutCollection)
        {
            auto row = std::make_unique<CollectionRow>(path, [this, path]()
                                                       {
                                                           auto newSettings = mService.getSettings();
                                                           newSettings.directories.removeString(path);
                                                           mActions.applySettings(newSettings);
                                                       });
            row->onShowMenu = [this, path]()
            {
                showCollectionMenu({}, juce::File(path));
            };
            mRowsContainer.addAndMakeVisible(row.get());
            mRows.push_back(std::move(row));
        }
    }
    for(auto& row : mRows)
    {
        row->update(status, settings.enabledCollections.contains(row->getId()));
    }
    mEmptyLabel.setText(settings.directories.isEmpty() && collections.empty() ? juce::translate("No collection: add a local collection") : juce::translate("No collection in the directories"), juce::dontSendNotification);
    mEmptyLabel.setVisible(mRows.empty());
}

void Sake::Application::Panel::showCollectionMenu(juce::String const& id, juce::File const& directory)
{
    auto const status = mService.getStatus();
    juce::PopupMenu menu;
    MenuItem::add(menu, juce::translate("Show the Directory"), directory.getFullPathName(), directory.isDirectory(), false, [this, directory]()
                  {
                      mActions.close();
                      directory.revealToUser();
                  });
    // A local directory that gives no collection has no identifier
    switch(id.isEmpty() ? Service::CollectionOrigin::directory : status.getCollectionStatus(id).origin)
    {
        case Service::CollectionOrigin::directory:
        {
            // The local directory that contains the collection is removed from the settings (its files are kept)
            auto const localDirectories = mService.getSettings().directories;
            auto const it = std::find_if(localDirectories.begin(), localDirectories.end(), [&](auto const& localDirectory)
                                         {
                                             return directory == juce::File(localDirectory) || directory.isAChildOf(juce::File(localDirectory));
                                         });
            if(it != localDirectories.end())
            {
                MenuItem::add(menu, juce::translate("Dereference the Local Collection"), juce::translate("Removes the local collection DIRNAME from Sake (its files are kept)").replace("DIRNAME", *it), true, false, [this, path = *it]()
                              {
                                  auto newSettings = mService.getSettings();
                                  newSettings.directories.removeString(path);
                                  mActions.applySettings(newSettings);
                              });
            }
            break;
        }
        case Service::CollectionOrigin::source:
        {
            // The MCP servers of the collection are removed from the configuration of the sources (the service then
            // deletes their caches)
            juce::StringArray names;
            for(auto const& source : status.sources)
            {
                if(source.collection == id)
                {
                    names.add(source.name);
                }
            }
            MenuItem::add(menu, juce::translate("Remove the MCP Server"), juce::translate("Removes the MCP server NAME from the configuration of the MCP servers, and deletes the cache of its documents").replace("NAME", names.joinIntoString(", ")), !names.isEmpty(), false, [names]()
                          {
                              try
                              {
                                  for(auto const& name : names)
                                  {
                                      Sources::removeSource(Sources::getConfigurationFile(), name);
                                  }
                              }
                              catch(Error const& error)
                              {
                                  showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("The MCP server cannot be removed"), juce::String::fromUTF8(error.what()));
                              }
                          });
            break;
        }
        case Service::CollectionOrigin::repository:
        case Service::CollectionOrigin::application:
            break;
    }
    // The panel is the target of the menu, so that the menu is over the panel (always on top), at the position of the
    // mouse, and the panel stays open, so that the removal is visible
    auto const mousePosition = juce::Desktop::getInstance().getMousePosition();
    showMenu(std::move(menu), juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea({mousePosition.x, mousePosition.y, 1, 1}), false);
}

juce::PopupMenu Sake::Application::Panel::createServersMenu()
{
    juce::PopupMenu menu;
    // The state of each source, with its details in its tooltip
    auto const sources = mService.getStatus().sources;
    for(auto const& source : sources)
    {
        auto const date = source.lastSynchronization.toMilliseconds() > 0 ? formatTime(source.lastSynchronization) : juce::translate("never");
        auto const text = getSourceText(source);
        juce::StringArray details;
        details.add(juce::translate("NUM documents in the collection IDSTR (synchronized DATE)").replace("NUM", juce::String(source.numDocuments)).replace("IDSTR", source.collection).replace("DATE", date));
        if(source.error.isNotEmpty())
        {
            details.add(source.error);
        }
        MenuItem::add(menu, text, details.joinIntoString("\n"), false, false, nullptr);
    }
    if(sources.empty())
    {
        MenuItem::add(menu, juce::translate("No MCP Server"), juce::translate("Add the MCP servers whose resources feed collections to the configuration file"), false, false, nullptr);
    }
    menu.addSeparator();
    MenuItem::add(menu, juce::translate("Synchronize Now"), juce::translate("Reads the resources of the MCP servers now"), !sources.empty(), false, [this]()
                  {
                      mService.synchronizeSources();
                  });
    MenuItem::add(menu, juce::translate("Open the Configuration..."), juce::translate("Opens the configuration file of the MCP sources (mcp-sources.json, the format of Cursor with a collection field): its changes are applied when it is saved"), true, false, [this]()
                  {
                      mActions.close();
                      auto const file = Sources::getConfigurationFile();
                      if(!file.existsAsFile())
                      {
                          file.getParentDirectory().createDirectory();
                          file.replaceWithText("{\n  \"mcpServers\": {}\n}\n");
                      }
                      if(!file.startAsProcess())
                      {
                          file.revealToUser();
                      }
                  });
    return menu;
}

void Sake::Application::Panel::modifySettings(std::function<void(Settings&)> const& change)
{
    auto settings = mService.getSettings();
    change(settings);
    try
    {
        settings.validate();
    }
    catch(Error const& error)
    {
        showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("The settings cannot be changed"), juce::String::fromUTF8(error.what()));
        return;
    }
    mActions.applySettings(settings);
}

void Sake::Application::Panel::showEditBox(juce::String const& name, std::unique_ptr<juce::Label> field, int fieldWidth, juce::Component& target)
{
    // The box is in the panel (not in its own window), so that the panel keeps the focus
    auto const area = getLocalArea(&target, target.getLocalBounds());
    auto& box = juce::CallOutBox::launchAsynchronously(std::make_unique<EditBox>(name, std::move(field), fieldWidth), area, this);
    box.setArrowSize(10.0f);
}

juce::PopupMenu Sake::Application::Panel::createOnlineCollectionsMenu()
{
    auto const settings = mService.getSettings();
    auto const updaterStatus = mUpdater.getStatus();
    auto const isBusy = updaterStatus.state == Updater::State::checking || updaterStatus.state == Updater::State::installing;
    juce::PopupMenu menu;
    // The state of the updates, with its details in its tooltip
    MenuItem::add(menu, juce::translate("Status: STATE").replace("STATE", getUpdateState(updaterStatus)), getUpdateDetails(updaterStatus), false, false, nullptr);
    menu.addSeparator();
    if(updaterStatus.state == Updater::State::available)
    {
        MenuItem::add(menu, juce::translate("Install Release VERSION").replace("VERSION", updaterStatus.availableVersion), juce::translate("Installs the new release of the online collections"), true, false, [this]()
                      {
                          mUpdater.install();
                      });
    }
    MenuItem::add(menu, juce::translate("Check for Updates"), juce::translate("Checks the releases of the online collections now"), !isBusy && settings.updateMode != Settings::UpdateMode::never, false, [this]()
                  {
                      mUpdater.check();
                  });
    menu.addSeparator();
    juce::PopupMenu modeMenu;
    auto const addMode = [&](juce::String const& text, juce::String const& tooltip, Settings::UpdateMode mode)
    {
        MenuItem::add(modeMenu, text, tooltip, true, settings.updateMode == mode, [this, mode]()
                      {
                          modifySettings([&](Settings& newSettings)
                                         {
                                             newSettings.updateMode = mode;
                                         });
                      });
    };
    addMode(juce::translate("Install Updates Automatically"), juce::translate("Installs the new releases of the online collections when they are published"), Settings::UpdateMode::automatic);
    addMode(juce::translate("Ask Before Installing"), juce::translate("Asks before installing the new releases of the online collections"), Settings::UpdateMode::ask);
    addMode(juce::translate("Never Check for Updates"), juce::translate("Never checks the releases of the online collections"), Settings::UpdateMode::never);
    menu.addSubMenu(juce::translate("Updates"), modeMenu);
    MenuItem::add(menu, juce::translate("Include Pre-releases"), juce::translate("Installs the pre-releases of the online collections (for instance to test the documents before their release)"), true, settings.includePrereleases, [this]()
                  {
                      modifySettings([](Settings& newSettings)
                                     {
                                         newSettings.includePrereleases = !newSettings.includePrereleases;
                                     });
                  });
    return menu;
}

void Sake::Application::Panel::showCollectionsMenu()
{
    // The item of the online collections gives their error or their available release (in the colour of the accent)
    auto const updaterStatus = mUpdater.getStatus();
    juce::PopupMenu::Item onlineItem(juce::translate("Online Collections"));
    if(updaterStatus.state == Updater::State::failed)
    {
        onlineItem.text = juce::translate("Online Collections (error)");
    }
    else if(updaterStatus.state == Updater::State::available)
    {
        onlineItem.text = juce::translate("Online Collections (VERSION available)").replace("VERSION", updaterStatus.availableVersion);
        onlineItem.colour = getLookAndFeel().findColour(LookAndFeel::accentColourId);
    }
    onlineItem.subMenu = std::make_unique<juce::PopupMenu>(createOnlineCollectionsMenu());
    juce::PopupMenu menu;
    menu.addSubMenu(juce::translate("MCP Servers"), createServersMenu());
    menu.addItem(std::move(onlineItem));
    // The panel stays open, so that the changes are visible
    showMenu(std::move(menu), juce::PopupMenu::Options().withTargetComponent(mCollectionsButton), false);
}

juce::String Sake::Application::Panel::getUpdateState(Updater::Status const& status) const
{
    switch(status.state)
    {
        case Updater::State::idle:
        {
            return mService.getSettings().updateMode == Settings::UpdateMode::never ? juce::translate("updates disabled") : juce::translate("not checked yet");
        }
        case Updater::State::checking:
        {
            return juce::translate("checking...");
        }
        case Updater::State::installing:
        {
            return juce::translate("installing VERSION (PERCENT%)").replace("VERSION", status.availableVersion).replace("PERCENT", juce::String(status.progress));
        }
        case Updater::State::upToDate:
        {
            return juce::translate("up to date");
        }
        case Updater::State::available:
        {
            return juce::translate("VERSION available").replace("VERSION", status.availableVersion);
        }
        case Updater::State::installed:
        {
            return juce::translate("updated to VERSION").replace("VERSION", status.version);
        }
        case Updater::State::failed:
        {
            return juce::translate("error");
        }
    }
    return {};
}

juce::String Sake::Application::Panel::getUpdateDetails(Updater::Status const& status)
{
    juce::StringArray lines;
    auto release = status.version.isNotEmpty() ? juce::translate("Release VERSION").replace("VERSION", status.version) : juce::translate("No release is installed");
    if(status.lastCheck.toMilliseconds() > 0)
    {
        release << " (" << juce::translate("checked at TIME").replace("TIME", formatTime(status.lastCheck)) << ")";
    }
    lines.add(release);
    lines.add(juce::translate("GitHub repository: REPOSITORY").replace("REPOSITORY", Repository::gitHubRepository));
    if(status.error.isNotEmpty())
    {
        lines.add(status.error);
    }
    if(status.newerVersion.isNotEmpty())
    {
        lines.add(juce::translate("VERSION requires a newer version of Sake").replace("VERSION", status.newerVersion));
    }
    return lines.joinIntoString("\n");
}

int Sake::Application::Panel::getIdealHeight() const
{
    auto height = margin;
    height += 22 + 20 + spacing;                                                                                       // title and status
    height += mDownloadButton.isVisible() || mDownloadProgressBar.isVisible() ? 28 + spacing : 0;                      // models
    height += 24 + spacing;                                                                                            // server
    height += mWarningsButton.isVisible() ? 24 + spacing : 0;                                                          // warnings
    height += spacing + 24 + std::max(rowHeight, std::min(maxRowsHeight, static_cast<int>(mRows.size()) * rowHeight)); // collections
    height += spacing * 2 + 1 + menuRowHeight * 2 + spacing * 2 + 1 + menuRowHeight + spacing * 2 + 1 + menuRowHeight; // menu
    return height + margin;
}

void Sake::Application::Panel::lookAndFeelChanged()
{
    updateLabelColours(*this);
    update();
}

void Sake::Application::Panel::paint(juce::Graphics& g)
{
    // The status dot and the separators of the sections
    g.setColour(mStatusColour);
    auto const statusBounds = mStatus.getBounds().toFloat();
    g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre({statusBounds.getX() - 10.0f, statusBounds.getCentreY()}));
    g.setColour(getLookAndFeel().findColour(LookAndFeel::borderColourId));
    for(auto const top : {mCollectionsHeader.getY(), mSearchTesterRow.getY() + LookAndFeel::focusMargin, mLoginRow.getY() + LookAndFeel::focusMargin, mQuitRow.getY() + LookAndFeel::focusMargin})
    {
        g.fillRect(margin, top - spacing - 1, getWidth() - 2 * margin, 1);
    }
}

void Sake::Application::Panel::paintOverChildren(juce::Graphics& g)
{
    // The badge of the gear icon, at its top right corner
    if(!mCollectionsBadgeColour.isTransparent())
    {
        auto const iconBounds = mCollectionsButton.getBounds().reduced(LookAndFeel::focusMargin).toFloat();
        g.setColour(mCollectionsBadgeColour);
        g.fillEllipse(juce::Rectangle<float>(7.0f, 7.0f).withCentre(iconBounds.getTopRight().translated(-4.0f, 4.0f)));
    }
}

void Sake::Application::Panel::resized()
{
    auto bounds = getLocalBounds().reduced(margin);
    auto header = bounds.removeFromTop(22);
    mAboutButton.setBounds(header.removeFromRight(iconSize).withSizeKeepingCentre(iconSize, iconSize));
    header.removeFromRight(spacing);
    mTitle.setBounds(header);
    mStatus.setBounds(bounds.removeFromTop(20).withTrimmedLeft(16));
    bounds.removeFromTop(spacing);
    if(mDownloadButton.isVisible() || mDownloadProgressBar.isVisible())
    {
        auto const row = bounds.removeFromTop(28);
        mDownloadButton.setBounds(row);
        mDownloadProgressBar.setBounds(row.reduced(0, 8));
        bounds.removeFromTop(spacing);
    }
    auto row = bounds.removeFromTop(24);
    // The icons of the port, of the copy, and of the clients are aligned with the icons of the header
    mConnectButton.setBounds(row.removeFromRight(iconSize).withSizeKeepingCentre(iconSize, iconSize));
    row.removeFromRight(iconSpacing);
    mCopyButton.setBounds(row.removeFromRight(iconSize).withSizeKeepingCentre(iconSize, iconSize));
    row.removeFromRight(iconSpacing);
    mEditButton.setBounds(row.removeFromRight(iconSize).withSizeKeepingCentre(iconSize, iconSize));
    row.removeFromRight(spacing);
    mServer.setBounds(row);
    bounds.removeFromTop(spacing);
    if(mWarningsButton.isVisible())
    {
        mWarningsButton.setBounds(bounds.removeFromTop(24).removeFromLeft(140));
        bounds.removeFromTop(spacing);
    }

    bounds.removeFromTop(spacing);
    row = bounds.removeFromTop(24);
    // The icons of the collections are aligned with the icons of the server
    mCollectionsButton.setBounds(row.removeFromRight(iconSize).withSizeKeepingCentre(iconSize, iconSize));
    row.removeFromRight(iconSpacing);
    mAddButton.setBounds(row.removeFromRight(iconSize).withSizeKeepingCentre(iconSize, iconSize));
    row.removeFromRight(spacing);
    mCollectionsHeader.setBounds(row);
    auto const rowsHeight = std::max(rowHeight, std::min(maxRowsHeight, static_cast<int>(mRows.size()) * rowHeight));
    auto const rowsArea = bounds.removeFromTop(rowsHeight);
    mViewport.setBounds(rowsArea);
    mEmptyLabel.setBounds(rowsArea);
    auto const scrollBarWidth = static_cast<int>(mRows.size()) * rowHeight > rowsHeight ? mViewport.getScrollBarThickness() + 4 : 0;
    mRowsContainer.setSize(rowsArea.getWidth() - scrollBarWidth, static_cast<int>(mRows.size()) * rowHeight);
    for(auto i = 0_z; i < mRows.size(); ++i)
    {
        mRows.at(i)->setBounds(0, static_cast<int>(i) * rowHeight, mRowsContainer.getWidth(), rowHeight);
    }

    // The items of the menu in three groups separated by lines (the tools, the launch at login, and Quit Sake): their highlight
    // extends into the margin, so that their texts are aligned with the other components
    bounds.removeFromTop(spacing * 2 + 1);
    mSearchTesterRow.setBounds(bounds.removeFromTop(menuRowHeight).expanded(menuRowIndent, 0));
    mEvaluatorRow.setBounds(bounds.removeFromTop(menuRowHeight).expanded(menuRowIndent, 0));
    bounds.removeFromTop(spacing * 2 + 1);
    auto const loginBounds = bounds.removeFromTop(menuRowHeight);
    mLoginRow.setBounds(loginBounds.expanded(menuRowIndent, 0));
    mLoginSwitch.setBounds(loginBounds.withLeft(loginBounds.getRight() - 40).withSizeKeepingCentre(40, menuRowHeight));
    bounds.removeFromTop(spacing * 2 + 1);
    mQuitRow.setBounds(bounds.removeFromTop(menuRowHeight).expanded(menuRowIndent, 0));

    // The buttons are drawn inside the margin of their focus ring, so their bounds are expanded by this margin to keep
    // their visible size and their alignment with the other components
    for(auto* button : std::initializer_list<juce::Button*>{&mAboutButton, &mDownloadButton, &mEditButton, &mCopyButton, &mConnectButton, &mWarningsButton, &mAddButton, &mCollectionsButton, &mSearchTesterRow, &mEvaluatorRow, &mLoginRow, &mQuitRow})
    {
        if(button->isVisible())
        {
            button->setBounds(button->getBounds().expanded(LookAndFeel::focusMargin));
        }
    }
}

Sake::Application::PanelWindow::PanelWindow(Panel& panel)
: juce::TopLevelWindow("Sake", false)
, mPanel(panel)
{
    // The window is transparent outside its rounded corners
    setOpaque(false);
    setAlwaysOnTop(true);
    addAndMakeVisible(mPanel);
    setSize(mPanel.getWidth(), mPanel.getHeight());
    setWantsKeyboardFocus(true);
}

Sake::Application::PanelWindow::~PanelWindow()
{
    removeChildComponent(&mPanel);
}

int Sake::Application::PanelWindow::getDesktopWindowStyleFlags() const
{
    return juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowHasDropShadow;
}

void Sake::Application::PanelWindow::showAt(juce::Point<int> anchor)
{
    mPanel.update();
    setSize(mPanel.getWidth(), mPanel.getHeight());
    if(!isOnDesktop())
    {
        addToDesktop(getDesktopWindowStyleFlags());
    }
    mHasVibrancy = NativeWindow::applyVibrancy(*this, cornerSize);
    // The menus stay above the panel, even when they become modal again (see NativeWindow::setBelowMenus)
    NativeWindow::setBelowMenus(*this);
    // The panel is below the menu bar (macOS, or a panel at the top of the screen), or above the task bar
    auto const& displays = juce::Desktop::getInstance().getDisplays();
    auto const* display = displays.getDisplayForPoint(anchor.toFloat());
    display = display != nullptr ? display : displays.getPrimaryDisplay();
    auto const area = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int>(0, 0, 1280, 800);
    auto const x = std::clamp(anchor.x - getWidth() / 2, area.getX() + 8, std::max(area.getX() + 8, area.getRight() - getWidth() - 8));
#if JUCE_MAC
    auto const isAtTop = true;
#else
    auto const isAtTop = anchor.y < area.getCentreY();
#endif
    // The panel is close to the menu bar (or to the task bar), like the menus of the other icons
    auto const y = isAtTop ? area.getY() + 2 : area.getBottom() - getHeight() - 2;
    setTopLeftPosition(x, y);
    juce::Process::makeForegroundProcess();
    setVisible(true);
    toFront(true);
    grabKeyboardFocus();
}

void Sake::Application::PanelWindow::hide()
{
    if(isVisible())
    {
        mHideTime = juce::Time::getMillisecondCounter();
        setVisible(false);
    }
}

bool Sake::Application::PanelWindow::wasJustHidden() const
{
    return juce::Time::getMillisecondCounter() - mHideTime < 400u;
}

void Sake::Application::PanelWindow::activeWindowStatusChanged()
{
    // The panel closes when the user clicks elsewhere
    if(!isActiveWindow())
    {
        hide();
    }
}

void Sake::Application::PanelWindow::paint(juce::Graphics& g)
{
    // The background is a translucent tint over the native blur of the desktop (macOS), or is semi-transparent (the
    // window is not opaque), and the border remains opaque
    auto const bounds = getLocalBounds().toFloat();
    g.setColour(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId).withMultipliedAlpha(mHasVibrancy ? LookAndFeel::vibrancyTintAlpha : backgroundAlpha));
    g.fillRoundedRectangle(bounds, cornerSize);
    g.setColour(getLookAndFeel().findColour(LookAndFeel::borderColourId));
    g.drawRoundedRectangle(bounds.reduced(0.5f), cornerSize, 1.0f);
}

void Sake::Application::PanelWindow::resized()
{
    mPanel.setBounds(getLocalBounds());
}

void Sake::Application::PanelWindow::childBoundsChanged(juce::Component* child)
{
    // The window follows the height of the panel
    if(child == &mPanel && mPanel.getHeight() != getHeight())
    {
        setSize(mPanel.getWidth(), mPanel.getHeight());
    }
}

bool Sake::Application::PanelWindow::keyPressed(juce::KeyPress const& key)
{
    if(key == juce::KeyPress::escapeKey)
    {
        hide();
        return true;
    }
    if(key == Panel::getQuitKey())
    {
        juce::JUCEApplicationBase::quit();
        return true;
    }
    return false;
}
