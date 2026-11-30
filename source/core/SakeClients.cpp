#include "SakeClients.h"

#if !JUCE_WINDOWS
#include <sys/stat.h>
#endif

namespace
{
    // Reads a configuration file (an empty object if the file does not exist), whose comments are accepted (VS Code),
    // keeping the order of its fields (the configuration of Claude Code is a large file that it also writes)
    nlohmann::ordered_json loadConfiguration(Sake::Clients::ConfigurationFile const& configuration)
    {
        auto const& file = configuration.file;
        if(!file.existsAsFile())
        {
            return nlohmann::ordered_json::object();
        }
        nlohmann::ordered_json json;
        try
        {
            json = nlohmann::ordered_json::parse(file.loadFileAsString().toStdString(), nullptr, true, true);
        }
        catch(nlohmann::json::exception const& exception)
        {
            throw Sake::Error(juce::translate("The configuration FLNAME is not valid: MESSAGE").replace("FLNAME", file.getFullPathName()).replace("MESSAGE", juce::String::fromUTF8(exception.what())));
        }
        if(!json.is_object() || (json.contains(configuration.section) && !json.at(configuration.section).is_object()))
        {
            throw Sake::Error(juce::translate("The configuration FLNAME is not valid: the MCP servers must be an object.").replace("FLNAME", file.getFullPathName()));
        }
        return json;
    }
} // namespace

Sake::Clients::ConfigurationFile Sake::Clients::getVsCodeConfiguration()
{
    auto const root = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    auto const directory = root.getChildFile("Application Support").getChildFile("Code").getChildFile("User");
#else
    auto const directory = root.getChildFile("Code").getChildFile("User");
#endif
    return {directory.getChildFile("mcp.json"), "servers"};
}

Sake::Clients::ConfigurationFile Sake::Clients::getClaudeCodeConfiguration()
{
    return {juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".claude.json"), "mcpServers"};
}

Sake::Clients::ConfigurationFile Sake::Clients::getLlamaServerConfiguration()
{
    return {getDataDirectory().getChildFile("llama-server-mcp.json"), "mcpServers"};
}

juce::File Sake::Clients::getBridgeExecutable()
{
    auto const executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
#if JUCE_MAC
    return executable.getParentDirectory().getSiblingFile("Helpers").getChildFile("sake-cli");
#elif JUCE_WINDOWS
    return executable.getSiblingFile("sake-cli.exe");
#else
    return executable.getSiblingFile("sake-cli");
#endif
}

juce::File Sake::Clients::getClaudeDesktopExtension()
{
    auto const executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
#if JUCE_MAC
    return executable.getParentDirectory().getSiblingFile("Resources").getChildFile("Sake.mcpb");
#else
    return executable.getSiblingFile("Sake.mcpb");
#endif
}

nlohmann::json Sake::Clients::createHttpEntry(juce::String const& url)
{
    return {{"type", "http"}, {"url", url.toStdString()}};
}

nlohmann::json Sake::Clients::createStdioEntry(juce::File const& bridge)
{
    // llama-server stops a call after 30 seconds by default, which the launch of the application by the bridge (up to
    // 30 seconds), the loading of the models, and the search can exceed
    return {{"command", bridge.getFullPathName().toStdString()}, {"args", {"mcp"}}, {"timeout_ms", stdioTimeoutMs}};
}

nlohmann::json Sake::Clients::createClaudeCodeEntry(juce::File const& bridge)
{
    return {{"type", "stdio"}, {"command", bridge.getFullPathName().toStdString()}, {"args", {"mcp"}}, {"env", nlohmann::json::object()}};
}

nlohmann::json Sake::Clients::getEntry(ConfigurationFile const& configuration)
{
    auto const json = loadConfiguration(configuration);
    if(!json.contains(configuration.section) || !json.at(configuration.section).contains(serverName))
    {
        return nullptr;
    }
    return nlohmann::json::parse(json.at(configuration.section).at(serverName).dump());
}

void Sake::Clients::setEntry(ConfigurationFile const& configuration, nlohmann::json const& entry)
{
    auto json = loadConfiguration(configuration);
    if(entry.is_null())
    {
        if(!json.contains(configuration.section) || !json.at(configuration.section).contains(serverName))
        {
            return;
        }
        json.at(configuration.section).erase(serverName);
    }
    else
    {
        json[configuration.section][serverName] = nlohmann::ordered_json::parse(entry.dump());
    }
    auto const& file = configuration.file;
#if !JUCE_WINDOWS
    // The file is replaced by a new file (a temporary file that is moved), which keeps the permissions of the file
    struct stat status = {};
    auto const hasStatus = ::stat(file.getFullPathName().toRawUTF8(), &status) == 0;
#endif
    if(file.getParentDirectory().createDirectory().failed() || !file.replaceWithText(juce::String::fromUTF8(json.dump(2).c_str()) + "\n", false, false, "\n"))
    {
        throw Error(juce::translate("The configuration FLNAME cannot be written.").replace("FLNAME", file.getFullPathName()));
    }
#if !JUCE_WINDOWS
    if(hasStatus)
    {
        ::chmod(file.getFullPathName().toRawUTF8(), status.st_mode & static_cast<mode_t>(07777));
    }
#endif
}

bool Sake::Clients::updateHttpEntry(ConfigurationFile const& configuration, juce::String const& previousUrl, juce::String const& url)
{
    if(previousUrl == url || getEntry(configuration) != createHttpEntry(previousUrl))
    {
        return false;
    }
    setEntry(configuration, createHttpEntry(url));
    return true;
}

bool Sake::Clients::updateClaudeCodeEntry(ConfigurationFile const& configuration, juce::File const& bridge)
{
    auto const entry = getEntry(configuration);
    auto const isString = [&](char const* key)
    {
        return entry.contains(key) && entry.at(key).is_string();
    };
    if(!entry.is_object() || !isString("type") || entry.at("type") != "stdio" || !isString("command") || !entry.contains("args") || entry.at("args") != nlohmann::json::array({"mcp"}))
    {
        return false;
    }
    auto const command = juce::String::fromUTF8(entry.at("command").get<std::string>().c_str());
    if(!juce::File::isAbsolutePath(command))
    {
        return false;
    }
    auto const previousBridge = juce::File(command);
    if(previousBridge == bridge || previousBridge.getFileName() != bridge.getFileName() || previousBridge.existsAsFile())
    {
        return false;
    }
    setEntry(configuration, createClaudeCodeEntry(bridge));
    return true;
}

juce::String Sake::Clients::getLlamaServerArgument(juce::File const& file)
{
    return "--mcp-servers-config \"" + file.getFullPathName().replace("\"", "\\\"") + "\"";
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class ClientsTest
: public juce::UnitTest
{
public:
    ClientsTest()
    : juce::UnitTest("Clients", "Clients")
    {
    }

    ~ClientsTest() override = default;

    void runTest() override
    {
        namespace Clients = Sake::Clients;
        beginTest("Clients");

        juce::TemporaryFile const temporaryDirectory;
        Clients::ConfigurationFile const configuration{temporaryDirectory.getFile().getChildFile("User").getChildFile("mcp.json"), "servers"};
        static auto const url = juce::String("http://127.0.0.1:3940/mcp");

        testCase("Missing File", [&]()
                 {
                     expect(Clients::getEntry(configuration).is_null());
                     // Removing an entry does not create the file
                     Clients::setEntry(configuration, nullptr);
                     expect(!configuration.file.exists());
                 });
        testCase("Add Entry", [&]()
                 {
                     Clients::setEntry(configuration, Clients::createHttpEntry(url));
                     expect(Clients::getEntry(configuration) == Clients::createHttpEntry(url));
                     auto const json = nlohmann::json::parse(configuration.file.loadFileAsString().toStdString());
                     expect(json == nlohmann::json::parse(R"({"servers": {"sake": {"type": "http", "url": "http://127.0.0.1:3940/mcp"}}})"), json.dump());
                 });
        testCase("Other Entries", [&]()
                 {
                     // The other servers and fields are kept, and the comments are accepted
                     expect(configuration.file.replaceWithText(R"({
    // The servers of the user
    "servers": {"github": {"type": "http", "url": "https://api.githubcopilot.com/mcp/"}},
    "inputs": []
})"));
                     expect(Clients::getEntry(configuration).is_null());
                     Clients::setEntry(configuration, Clients::createHttpEntry(url));
                     auto const json = nlohmann::json::parse(configuration.file.loadFileAsString().toStdString());
                     expect(json.at("servers").contains("github") && json.at("servers").contains("sake") && json.contains("inputs"), json.dump());
                     Clients::setEntry(configuration, nullptr);
                     auto const removed = nlohmann::json::parse(configuration.file.loadFileAsString().toStdString());
                     expect(removed.at("servers").contains("github") && !removed.at("servers").contains("sake"), removed.dump());
                 });
        testCase("Update Entry", [&]()
                 {
                     // Only the entry written for the previous URL is replaced
                     static auto const newUrl = juce::String("http://127.0.0.1:3941/mcp");
                     Clients::setEntry(configuration, Clients::createHttpEntry(url));
                     expect(!Clients::updateHttpEntry(configuration, url, url));
                     expect(Clients::updateHttpEntry(configuration, url, newUrl));
                     expect(Clients::getEntry(configuration) == Clients::createHttpEntry(newUrl));
                     Clients::setEntry(configuration, {{"type", "http"}, {"url", "http://127.0.0.1:4000/mcp"}, {"headers", nlohmann::json::object()}});
                     expect(!Clients::updateHttpEntry(configuration, newUrl, url));
                     expectEquals(Clients::getEntry(configuration).at("url").get<std::string>(), std::string("http://127.0.0.1:4000/mcp"));
                 });
        testCase("Invalid File", [&]()
                 {
                     // An invalid file is never replaced
                     for(auto const& content : {juce::String("{\"servers\": {},}"), juce::String("[]"), juce::String(R"({"servers": []})")})
                     {
                         expect(configuration.file.replaceWithText(content));
                         auto const message = Sake::Tests::getErrorMessage([&]()
                                                                           {
                                                                               Clients::setEntry(configuration, Clients::createHttpEntry(url));
                                                                           });
                         expect(message.contains("is not valid"), message);
                         expectEquals(configuration.file.loadFileAsString(), content);
                     }
                 });
        testCase("Stdio Entry", [&]()
                 {
                     // The Cursor-compatible format of llama-server
                     Clients::ConfigurationFile const llamaServer{temporaryDirectory.getFile().getChildFile("llama-server-mcp.json"), "mcpServers"};
                     auto const bridge = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("My Apps").getChildFile("sake-cli");
                     Clients::setEntry(llamaServer, Clients::createStdioEntry(bridge));
                     auto const json = nlohmann::json::parse(llamaServer.file.loadFileAsString().toStdString());
                     expectEquals(json.at("mcpServers").at("sake").at("command").get<std::string>(), bridge.getFullPathName().toStdString());
                     expect(json.at("mcpServers").at("sake").at("args") == nlohmann::json::array({"mcp"}));
                     expectEquals(json.at("mcpServers").at("sake").at("timeout_ms").get<int>(), Clients::stdioTimeoutMs);
                     expectEquals(Clients::getLlamaServerArgument(llamaServer.file), "--mcp-servers-config \"" + llamaServer.file.getFullPathName() + "\"");
                 });
        testCase("Claude Code", [&]()
                 {
                     // The other fields keep their order, and the file keeps its permissions
                     Clients::ConfigurationFile const claudeCode{temporaryDirectory.getFile().getChildFile(".claude.json"), "mcpServers"};
                     expect(claudeCode.file.replaceWithText(R"({"numStartups": 3, "mcpServers": {"github": {"type": "http", "url": "https://api.githubcopilot.com/mcp/"}}, "autoUpdates": false, "projects": {}})"));
#if !JUCE_WINDOWS
                     expect(::chmod(claudeCode.file.getFullPathName().toRawUTF8(), 0600) == 0);
#endif
                     auto const bridge = temporaryDirectory.getFile().getChildFile("Sake.app").getChildFile("sake-cli");
                     Clients::setEntry(claudeCode, Clients::createClaudeCodeEntry(bridge));
                     auto const json = nlohmann::ordered_json::parse(claudeCode.file.loadFileAsString().toStdString());
                     juce::StringArray keys;
                     for(auto const& item : json.items())
                     {
                         keys.add(item.key());
                     }
                     expectEquals(keys.joinIntoString(" "), juce::String("numStartups mcpServers autoUpdates projects"));
                     expect(json.at("mcpServers").contains("github"), json.dump());
                     // The entry of claude mcp add --scope user sake -- <bridge> mcp
                     auto const expectedEntry = nlohmann::json{{"type", "stdio"}, {"command", bridge.getFullPathName().toStdString()}, {"args", nlohmann::json::array({"mcp"})}, {"env", nlohmann::json::object()}};
                     expect(Clients::getEntry(claudeCode) == expectedEntry, Clients::getEntry(claudeCode).dump());
#if !JUCE_WINDOWS
                     struct stat status = {};
                     expect(::stat(claudeCode.file.getFullPathName().toRawUTF8(), &status) == 0 && (status.st_mode & 0777) == 0600);
#endif

                     // The entry is replaced only if it runs a missing bridge of the same name
                     auto const movedBridge = temporaryDirectory.getFile().getChildFile("Applications").getChildFile("Sake.app").getChildFile("sake-cli");
                     expect(!Clients::updateClaudeCodeEntry(claudeCode, bridge));
                     expect(Clients::updateClaudeCodeEntry(claudeCode, movedBridge));
                     expect(Clients::getEntry(claudeCode) == Clients::createClaudeCodeEntry(movedBridge));
                     expect(bridge.create().wasOk());
                     Clients::setEntry(claudeCode, Clients::createClaudeCodeEntry(bridge));
                     expect(!Clients::updateClaudeCodeEntry(claudeCode, movedBridge));
                     expect(!Clients::updateClaudeCodeEntry(claudeCode, temporaryDirectory.getFile().getChildFile("other-cli")));
                     Clients::setEntry(claudeCode, Clients::createHttpEntry(url));
                     expect(!Clients::updateClaudeCodeEntry(claudeCode, movedBridge));
                     Clients::setEntry(claudeCode, {{"type", "stdio"}, {"command", "sake-cli"}, {"args", {"mcp"}}});
                     expect(!Clients::updateClaudeCodeEntry(claudeCode, movedBridge));
                     Clients::setEntry(claudeCode, {{"type", "stdio"}, {"command", 1}, {"args", {"mcp"}}});
                     expect(!Clients::updateClaudeCodeEntry(claudeCode, movedBridge));
                 });
        testCase("Locations", [&]()
                 {
                     expect(Clients::getVsCodeConfiguration().file.getFileName() == "mcp.json");
                     expect(Clients::getClaudeCodeConfiguration().file == juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".claude.json"));
                     expect(Clients::getLlamaServerConfiguration().file.getParentDirectory() == Sake::getDataDirectory());
                 });

        temporaryDirectory.getFile().deleteRecursively();
    }
};

static ClientsTest clientsTest;

#endif
