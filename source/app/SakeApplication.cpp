#include "SakeApplication.h"
#include <SakeApplications.h>
#include <SakeBinaryData.h>
#include <SakeClients.h>
#include <SakeLlama.h>
#include <SakeLoginItem.h>

namespace
{
    // Loads the translation of the preferred language of the user (the texts of the sources are in English): the
    // translations are embedded in the application, and the countries of a translation list the codes of its language
    void loadTranslation()
    {
        auto language = juce::SystemStats::getDisplayLanguage().upToFirstOccurrenceOf("-", false, false).toLowerCase();
        if(language.isEmpty())
        {
            language = juce::SystemStats::getUserLanguage().toLowerCase();
        }
        std::vector<std::pair<char const*, int>> const translations{{SakeBinaryData::French_txt, SakeBinaryData::French_txtSize}};
        for(auto const& translation : translations)
        {
            auto strings = std::make_unique<juce::LocalisedStrings>(juce::String::fromUTF8(translation.first, translation.second), false);
            if(strings->getCountryCodes().contains(language))
            {
                juce::LocalisedStrings::setCurrentMappings(strings.release());
                return;
            }
        }
    }
} // namespace

juce::StringArray Sake::Application::Instance::MenuBar::getMenuBarNames()
{
    return {};
}

juce::PopupMenu Sake::Application::Instance::MenuBar::getMenuForIndex([[maybe_unused]] int topLevelMenuIndex, [[maybe_unused]] juce::String const& menuName)
{
    return {};
}

void Sake::Application::Instance::MenuBar::menuItemSelected([[maybe_unused]] int menuItemID, [[maybe_unused]] int topLevelMenuIndex)
{
}

juce::String const Sake::Application::Instance::getApplicationName()
{
    return "Sake";
}

juce::String const Sake::Application::Instance::getApplicationVersion()
{
    return getVersion();
}

bool Sake::Application::Instance::moreThanOneInstanceAllowed()
{
    return false;
}

void Sake::Application::Instance::initialise(juce::String const& commandLine)
{
#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu(&mMenuBar);
#endif
    loadTranslation();
    mLookAndFeel = std::make_unique<LookAndFeel>();
    juce::LookAndFeel::setDefaultLookAndFeel(mLookAndFeel.get());
    juce::StringArray messages;
    // The abort of llama.cpp recorded during the previous session is reported once
    auto const abortFile = Llama::getAbortFile();
    if(abortFile.existsAsFile())
    {
        messages.add(juce::translate("The RAG engine crashed during the previous session: MESSAGE").replace("MESSAGE", abortFile.loadFileAsString().trim()));
        abortFile.deleteFile();
    }
    // Invalid settings are replaced by the default settings
    Settings settings;
    try
    {
        settings = Settings::load(Settings::getFile());
    }
    catch(Error const& error)
    {
        messages.add(juce::String::fromUTF8(error.what()) + " " + juce::translate("The default settings are used."));
    }
    // The documentation of the repository: the newest installed release (the previous versions are removed once the
    // application uses the newest one)
    mUpdater = std::make_unique<Updater>([this]()
                                         {
                                             mService->reload();
                                         });
    mUpdater->removeOtherVersions();

    // At the first launch, the collections of the installed applications are enabled (the collections of the installed
    // release of the repository if no application is found), with the collections shipped with the application (the
    // creation, the test, and the publication of a collection)
    auto const installationDirectories = Applications::getInstallationDirectories();
    auto const isFirstLaunch = !Settings::getFile().existsAsFile();
    if(isFirstLaunch)
    {
        settings.enabledCollections = Applications::findCollections(installationDirectories);
        if(settings.enabledCollections.isEmpty())
        {
            for(auto const& collection : Collection::findCollections(mUpdater->getDirectory(), Rag::defaultMaxChunkLength).value)
            {
                settings.enabledCollections.add(collection.getId());
            }
        }
        for(auto const& collection : Collection::findCollections(Service::getApplicationCollectionsDirectory(), Rag::defaultMaxChunkLength).value)
        {
            settings.enabledCollections.addIfNotAlreadyThere(collection.getId());
        }
        // The settings are saved, so that the first launch is done once
        try
        {
            settings.save(Settings::getFile());
        }
        catch(Error const& error)
        {
            messages.add(juce::String::fromUTF8(error.what()));
        }
    }

    // The MCP sources of the installed applications (Partiels) are configured at the first launch, and updated when the
    // application has moved or when their collection has changed (the collection of Partiels was merged into the
    // collection of the repository in the previous versions, and is now independent: its enabled state is kept). A
    // source that the user has removed is not configured again.
    try
    {
        auto const sourcesFile = Sources::getConfigurationFile();
        auto const configured = Sources::loadConfiguration(sourcesFile).value;
        for(auto const& source : Applications::findSources(installationDirectories))
        {
            auto const it = std::find_if(configured.cbegin(), configured.cend(), [&](auto const& other)
                                         {
                                             return other.name == source.name;
                                         });
            auto const hasMoved = it != configured.cend() && it->command != source.command && juce::File::isAbsolutePath(it->command) && !juce::File(it->command).existsAsFile();
            auto const hasOtherCollection = it != configured.cend() && it->collection != source.collection;
            if((it == configured.cend() && isFirstLaunch) || hasMoved || hasOtherCollection)
            {
                Sources::setSource(sourcesFile, source);
            }
            if(hasOtherCollection && settings.enabledCollections.contains(it->collection) && !settings.enabledCollections.contains(source.collection))
            {
                settings.enabledCollections.add(source.collection);
                settings.save(Settings::getFile());
            }
        }
    }
    catch(Error const& error)
    {
        messages.add(juce::String::fromUTF8(error.what()));
    }

    // The item launched at login is written again, so that it launches this executable if the application has moved
    // (and it is removed if the settings have been changed elsewhere)
    try
    {
        auto const loginItem = LoginItem::getDefault();
        if(settings.launchAtLogin || loginItem.isEnabled())
        {
            loginItem.setEnabled(settings.launchAtLogin);
        }
    }
    catch(Error const& error)
    {
        messages.add(juce::String::fromUTF8(error.what()));
    }

    // The entry of Claude Code written by Sake is written again if its bridge does not exist anymore (the application has
    // moved). The configuration of Claude Code is not the one of Sake: an invalid file is only reported when the user
    // configures Claude Code with the menu of the clients.
    try
    {
        Clients::updateClaudeCodeEntry(Clients::getClaudeCodeConfiguration(), Clients::getBridgeExecutable());
    }
    catch(Error const&)
    {
    }

    mService = std::make_unique<Service>(Service::createDefaultOptions([updater = mUpdater.get()]()
                                                                       {
                                                                           return updater->getDirectory();
                                                                       }));
    mTrayIcon = std::make_unique<TrayIcon>(*mService, *mUpdater);
    mService->setSettings(settings);
    mUpdater->setSettings(settings);
    showWindow(commandLine, false);

    if(!messages.isEmpty())
    {
        juce::Process::makeForegroundProcess();
        juce::NativeMessageBox::showForOptionsAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon).withTitle("Sake").withMessage(messages.joinIntoString("\n\n")).withButton(juce::translate("OK"), 1), std::function<void(int)>{});
    }
}

void Sake::Application::Instance::shutdown()
{
    // The icon stops listening to the service before the service stops
    mTrayIcon.reset();
    mService.reset();
    mUpdater.reset();
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    mLookAndFeel.reset();
    juce::LocalisedStrings::setCurrentMappings(nullptr);
#if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu(nullptr);
#endif
}

void Sake::Application::Instance::systemRequestedQuit()
{
    quit();
}

void Sake::Application::Instance::anotherInstanceStarted(juce::String const& commandLine)
{
    showWindow(commandLine, true);
}

void Sake::Application::Instance::showWindow(juce::String const& commandLine, bool showPanelByDefault)
{
    if(mTrayIcon == nullptr)
    {
        return;
    }
    auto const arguments = juce::StringArray::fromTokens(commandLine, true);
    if(arguments.contains("--search-tester"))
    {
        mTrayIcon->showSearchTester();
    }
    else if(arguments.contains("--evaluation"))
    {
        mTrayIcon->showEvaluator();
    }
    else if(arguments.contains("--about"))
    {
        mTrayIcon->showAbout();
    }
    else if(arguments.contains("--panel") || showPanelByDefault)
    {
        mTrayIcon->showPanel();
    }
}
