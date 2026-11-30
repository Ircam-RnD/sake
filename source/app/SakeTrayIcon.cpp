#include "SakeTrayIcon.h"
#include "SakeMenuItem.h"
#include <SakeBinaryData.h>
#include <SakeClients.h>
#include <SakeDownload.h>
#include <SakeLoginItem.h>

namespace
{
    // Draws the icon (resources/icon-tray.svg): a template image on macOS (only its alpha is used), a dark icon elsewhere.
    // The view box of the file is fitted to the image (and not the bounds of its shapes, like drawWithin) to keep its margins.
    juce::Image createIconImage()
    {
        static auto constexpr size = 64;
        juce::Image image(juce::Image::ARGB, size, size, true);
        auto const drawable = juce::Drawable::createFromImageData(SakeBinaryData::icontray_svg, static_cast<size_t>(SakeBinaryData::icontray_svgSize));
        jassert(drawable != nullptr);
        if(drawable != nullptr)
        {
            juce::Graphics g(image);
            drawable->draw(g, 1.0f, juce::RectanglePlacement(juce::RectanglePlacement::centred).getTransformToFit(drawable->getContentBounds(), image.getBounds().toFloat()));
        }
        return image;
    }
} // namespace

Sake::Application::TrayIcon::TrayIcon(Service& service, Updater& updater)
: mService(service)
, mUpdater(updater)
{
    auto const image = createIconImage();
    setIconImage(image, image);
    setIconTooltip("Sake");

    Panel::Actions actions;
    actions.applySettings = [this](Settings const& settings)
    {
        applySettings(settings);
    };
    actions.addDirectory = [this]()
    {
        addDirectory();
    };
    actions.downloadModels = [this]()
    {
        askToDownloadModels();
    };
    actions.cancelDownload = [this]()
    {
        mShouldAbortDownload.store(true);
    };
    actions.getDownloadProgress = [this]()
    {
        return mIsDownloading.load() ? mDownloadProgress.load() : -1;
    };
    actions.createClientsMenu = [this]()
    {
        return createClientsMenu(mService.getStatus().url);
    };
    actions.showSearchTester = [this]()
    {
        showSearchTester();
    };
    actions.showEvaluator = [this]()
    {
        showEvaluator();
    };
    actions.showAbout = [this]()
    {
        showAbout();
    };
    actions.close = [this]()
    {
        mPanelWindow->hide();
    };
    mPanel = std::make_unique<Panel>(mService, mUpdater, std::move(actions));
    mPanelWindow = std::make_unique<PanelWindow>(*mPanel);

    mService.setListener([this]()
                         {
                             triggerAsyncUpdate();
                         });
    mUpdater.setListener([this]()
                         {
                             triggerAsyncUpdate();
                         });
}

Sake::Application::TrayIcon::~TrayIcon()
{
    mService.setListener(nullptr);
    mUpdater.setListener(nullptr);
    stopDownload();
    cancelPendingUpdate();
}

void Sake::Application::TrayIcon::handleAsyncUpdate()
{
    auto const status = mService.getStatus();
    auto tooltip = "Sake - " + status.getDescription();
    if(mIsDownloading.load())
    {
        tooltip = "Sake - " + juce::translate("Downloading the RAG models: PERCENT%").replace("PERCENT", juce::String(mDownloadProgress.load()));
    }
    setIconTooltip(tooltip);
    if(mPanelWindow->isVisible())
    {
        mPanel->update();
    }
    if(mSearchTester != nullptr)
    {
        mSearchTester->update();
    }
    if(mEvaluator != nullptr)
    {
        mEvaluator->update();
    }
}

void Sake::Application::TrayIcon::mouseDown([[maybe_unused]] juce::MouseEvent const& event)
{
    // A click on the icon shows the panel, or hides it (the click has already hidden it if it was active)
    if(mPanelWindow->isVisible())
    {
        mPanelWindow->hide();
        return;
    }
    if(!mPanelWindow->wasJustHidden())
    {
        showPanel();
    }
}

void Sake::Application::TrayIcon::showPanel()
{
    mPanelWindow->showAt(juce::Desktop::getInstance().getMousePosition());
}

void Sake::Application::TrayIcon::applySettings(Settings const& settings)
{
    auto const previous = mService.getSettings();
    auto const previousUrl = mService.getStatus().url;
    mService.setSettings(settings);
    mUpdater.setSettings(settings);
    auto const url = mService.getStatus().url;
    if(previousUrl.isNotEmpty() && url.isNotEmpty() && url != previousUrl)
    {
        notifyUrlChange(previousUrl, url);
    }
    if(settings.launchAtLogin != previous.launchAtLogin)
    {
        try
        {
            LoginItem::getDefault().setEnabled(settings.launchAtLogin);
        }
        catch(Error const& error)
        {
            showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("The launch at login cannot be changed"), juce::String::fromUTF8(error.what()));
        }
    }
    try
    {
        settings.save(Settings::getFile());
    }
    catch(Error const& error)
    {
        showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("The settings cannot be saved"), juce::String::fromUTF8(error.what()));
    }
}

void Sake::Application::TrayIcon::addDirectory()
{
    juce::Process::makeForegroundProcess();
    mFileChooser = std::make_unique<juce::FileChooser>(juce::translate("Select a collection (a directory with a collection.json file)"), juce::File::getSpecialLocation(juce::File::userHomeDirectory));
    mFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](juce::FileChooser const& chooser)
                              {
                                  auto const directory = chooser.getResult();
                                  if(directory == juce::File())
                                  {
                                      return;
                                  }
                                  // Only the selected directory is a collection: its subdirectories are not searched
                                  if(!directory.getChildFile(Collection::manifestFileName).existsAsFile())
                                  {
                                      showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("The directory cannot be added"), juce::translate("The directory DIRNAME is not a collection: it has no collection.json file.").replace("DIRNAME", directory.getFullPathName()));
                                      return;
                                  }
                                  auto settings = mService.getSettings();
                                  settings.addDirectory(directory);
                                  applySettings(settings);
                              });
}

void Sake::Application::TrayIcon::askToDownloadModels()
{
    juce::Process::makeForegroundProcess();
    auto const options = juce::MessageBoxOptions()
                             .withIconType(juce::MessageBoxIconType::QuestionIcon)
                             .withTitle(juce::translate("Download the RAG models"))
                             .withMessage(juce::translate("Sake needs an embedding model and a reranker model (about 900 MB) to search the documentation. Do you want to download them into DIRNAME?").replace("DIRNAME", Models::getDirectory().getFullPathName()))
                             .withButton(juce::translate("Download"), 1)
                             .withButton(juce::translate("Cancel"), 0);
    juce::NativeMessageBox::showForOptionsAsync(options, [safeThis = juce::Component::SafePointer<TrayIcon>(this)](int result)
                                                {
                                                    if(safeThis == nullptr || result != 1 || safeThis->mIsDownloading.load())
                                                    {
                                                        return;
                                                    }
                                                    safeThis->stopDownload();
                                                    safeThis->mShouldAbortDownload.store(false);
                                                    safeThis->mDownloadProgress.store(0);
                                                    safeThis->mIsDownloading.store(true);
                                                    safeThis->mDownload = std::thread([icon = safeThis.getComponent()]()
                                                                                      {
                                                                                          icon->downloadModels();
                                                                                      });
                                                });
}

void Sake::Application::TrayIcon::downloadModels()
{
    juce::String error;
    try
    {
        // The progress covers the two models
        std::vector<std::pair<juce::URL, juce::File>> const models{{Models::getDefaultEmbeddingModelUrl(), Models::getDefaultEmbeddingModelFile()}, {Models::getDefaultRerankerModelUrl(), Models::getDefaultRerankerModelFile()}};
        for(auto index = 0_z; index < models.size(); ++index)
        {
            Download::downloadFile(models.at(index).first, models.at(index).second, [this]()
                                   {
                                       return mShouldAbortDownload.load();
                                   },
                                   [this, index, numModels = models.size()](juce::int64 position, juce::int64 total)
                                   {
                                       auto const fraction = total > 0 ? static_cast<double>(position) / static_cast<double>(total) : 0.0;
                                       auto const percent = static_cast<int>((static_cast<double>(index) + fraction) * 100.0 / static_cast<double>(numModels));
                                       if(mDownloadProgress.exchange(percent) != percent)
                                       {
                                           triggerAsyncUpdate();
                                       }
                                   });
        }
    }
    catch(std::exception const& exception)
    {
        error = mShouldAbortDownload.load() ? juce::String() : juce::String::fromUTF8(exception.what());
    }
    mIsDownloading.store(false);
    triggerAsyncUpdate();
    // The models are loaded once they are downloaded (the thread is joined before the icon is deleted, but the call can
    // happen after)
    juce::MessageManager::callAsync([safeThis = juce::Component::SafePointer<TrayIcon>(this), error, isAborted = mShouldAbortDownload.load()]()
                                    {
                                        if(safeThis == nullptr)
                                        {
                                            return;
                                        }
                                        if(error.isNotEmpty())
                                        {
                                            showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("The RAG models cannot be downloaded"), error);
                                        }
                                        else if(!isAborted)
                                        {
                                            safeThis->mService.reload();
                                        }
                                    });
}

void Sake::Application::TrayIcon::stopDownload()
{
    mShouldAbortDownload.store(true);
    if(mDownload.joinable())
    {
        mDownload.join();
    }
}

void Sake::Application::TrayIcon::showSearchTester()
{
    if(mSearchTesterWindow == nullptr)
    {
        mSearchTester = std::make_unique<SearchTester>(mService);
        mSearchTesterWindow = std::make_unique<Window>(juce::translate("Sake - Search Tester"), *mSearchTester, 820, 640);
    }
    mSearchTesterWindow->show();
}

void Sake::Application::TrayIcon::showEvaluator()
{
    if(mEvaluatorWindow == nullptr)
    {
        mEvaluator = std::make_unique<Evaluator>(mService);
        mEvaluatorWindow = std::make_unique<Window>(juce::translate("Sake - Evaluation"), *mEvaluator, 820, 640);
    }
    mEvaluatorWindow->show();
}

void Sake::Application::TrayIcon::showAbout()
{
    if(mAboutWindow == nullptr)
    {
        mAbout = std::make_unique<About>();
        mAboutWindow = std::make_unique<Window>(juce::translate("About Sake"), *mAbout, mAbout->getWidth(), mAbout->getHeight());
        mAboutWindow->setResizable(false, false);
    }
    mAboutWindow->show();
}

juce::PopupMenu Sake::Application::TrayIcon::createClientsMenu(juce::String const& url)
{
    // The clients that only need the URL (the llama.cpp Web UI, Ollama with ollmcp or Open WebUI) use the copy button
    // of the panel
    juce::PopupMenu menu;
    // llama-server runs the bridge of the stdio transport, which finds the server even if its port changes
    auto const bridge = Clients::getBridgeExecutable();
    auto const llamaServerTooltip = bridge.existsAsFile() ? juce::translate("Copies the argument of llama-server and reveals its configuration file") : juce::translate("sake-cli is not found next to the application");
    MenuItem::add(menu, "LLaMa Server", llamaServerTooltip, bridge.existsAsFile(), false, [bridge]()
                  {
                      auto const configuration = Clients::getLlamaServerConfiguration();
                      try
                      {
                          Clients::setEntry(configuration, Clients::createStdioEntry(bridge));
                          juce::SystemClipboard::copyTextToClipboard(Clients::getLlamaServerArgument(configuration.file));
                          configuration.file.revealToUser();
                      }
                      catch(Error const& error)
                      {
                          showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("llama-server cannot be configured"), juce::String::fromUTF8(error.what()));
                      }
                  });

    // Claude Desktop installs the extension when it opens it, and the extension finds the server with the discovery file
    auto const extension = Clients::getClaudeDesktopExtension();
    auto const claudeDesktopTooltip = extension.existsAsFile() ? juce::translate("Installs the extension of Sake in Claude Desktop") : juce::translate("Sake.mcpb is not found in the application");
    MenuItem::add(menu, "Claude Desktop", claudeDesktopTooltip, extension.existsAsFile(), false, [extension]()
                  {
                      if(!extension.startAsProcess())
                      {
                          showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("Claude Desktop cannot be configured"), juce::translate("The extension FLNAME cannot be opened: install Claude Desktop, then open the extension with it.").replace("FLNAME", extension.getFullPathName()));
                      }
                  });

    // Claude Code is configured only if it is installed (its configuration file exists), with the bridge of the stdio
    // transport, which finds the server even if its port changes and launches the application if it is not running, and
    // the entry is removed if it is already configured
    auto const claudeCode = Clients::getClaudeCodeConfiguration();
    auto const hasClaudeCode = claudeCode.file.existsAsFile();
    auto const isClaudeCodeConfigured = [&]()
    {
        try
        {
            return hasClaudeCode && Clients::getEntry(claudeCode) == Clients::createClaudeCodeEntry(bridge);
        }
        catch(Error const&)
        {
            return false;
        }
    }();
    auto const claudeCodeTooltip = !hasClaudeCode ? juce::translate("Claude Code is not found") : (!bridge.existsAsFile() ? juce::translate("sake-cli is not found next to the application") : (isClaudeCodeConfigured ? juce::translate("Removes Sake from the MCP servers of the user of Claude Code") : juce::translate("Adds Sake to the MCP servers of the user of Claude Code")));
    MenuItem::add(menu, "Claude Code", claudeCodeTooltip, hasClaudeCode && bridge.existsAsFile(), isClaudeCodeConfigured, [claudeCode, bridge, isClaudeCodeConfigured]()
                  {
                      try
                      {
                          Clients::setEntry(claudeCode, isClaudeCodeConfigured ? nlohmann::json() : Clients::createClaudeCodeEntry(bridge));
                          if(!isClaudeCodeConfigured)
                          {
                              showMessage(juce::MessageBoxIconType::InfoIcon, juce::translate("Claude Code"), juce::translate("Sake has been added to the MCP servers of Claude Code (FLNAME). The new sessions of Claude Code start it, and launch Sake if it is not running.").replace("FLNAME", claudeCode.file.getFullPathName()));
                          }
                      }
                      catch(Error const& error)
                      {
                          showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("Claude Code cannot be configured"), juce::String::fromUTF8(error.what()));
                      }
                  });

    // VS Code is configured only if it is installed, and the entry is removed if it is already configured
    auto const vsCode = Clients::getVsCodeConfiguration();
    auto const hasVsCode = vsCode.file.getParentDirectory().isDirectory();
    auto const isVsCodeConfigured = [&]()
    {
        try
        {
            return hasVsCode && Clients::getEntry(vsCode) == Clients::createHttpEntry(url);
        }
        catch(Error const&)
        {
            return false;
        }
    }();
    auto const vsCodeTooltip = !hasVsCode ? juce::translate("VS Code is not found") : (isVsCodeConfigured ? juce::translate("Removes Sake from the MCP servers of the user of VS Code") : juce::translate("Adds Sake to the MCP servers of the user of VS Code"));
    MenuItem::add(menu, "VS Code", vsCodeTooltip, hasVsCode, isVsCodeConfigured, [vsCode, url, isVsCodeConfigured]()
                  {
                      try
                      {
                          Clients::setEntry(vsCode, isVsCodeConfigured ? nlohmann::json() : Clients::createHttpEntry(url));
                          if(!isVsCodeConfigured)
                          {
                              showMessage(juce::MessageBoxIconType::InfoIcon, juce::translate("VS Code"), juce::translate("Sake has been added to the MCP servers of VS Code (FLNAME). VS Code starts it when a chat uses its tools.").replace("FLNAME", vsCode.file.getFullPathName()));
                          }
                      }
                      catch(Error const& error)
                      {
                          showMessage(juce::MessageBoxIconType::WarningIcon, juce::translate("VS Code cannot be configured"), juce::String::fromUTF8(error.what()));
                      }
                  });
    return menu;
}

void Sake::Application::TrayIcon::notifyUrlChange(juce::String const& previousUrl, juce::String const& url)
{
    // The configuration of VS Code written by Sake is updated, like the HTTP entry of Claude Code added with the
    // command of the previous versions of Sake, and the stdio clients use the discovery file
    auto message = juce::translate("The URL of the MCP server is now URL.").replace("URL", url);
    // clang-format off
    std::vector<std::pair<Clients::ConfigurationFile, juce::String>> const configurations
    {
          {Clients::getVsCodeConfiguration(), juce::translate("The configuration of VS Code has been updated.")}
        , {Clients::getClaudeCodeConfiguration(), juce::translate("The configuration of Claude Code has been updated.")}
    };
    // clang-format on
    for(auto const& configuration : configurations)
    {
        try
        {
            if(Clients::updateHttpEntry(configuration.first, previousUrl, url))
            {
                message << "\n\n"
                        << configuration.second;
            }
        }
        catch(Error const& error)
        {
            message << "\n\n"
                    << juce::String::fromUTF8(error.what());
        }
    }
    message << "\n\n"
            << juce::translate("Update the URL in the clients configured by hand: the llama.cpp Web UI and the clients of Ollama.");
    showMessage(juce::MessageBoxIconType::InfoIcon, juce::translate("The URL of the MCP server has changed"), message);
}
