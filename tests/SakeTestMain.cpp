#include "SakeTestUtils.h"
#include <SakeMcp.h>
#include <iostream>

namespace
{
    // Logs the messages of the tests to the standard output
    class Runner
    : public juce::UnitTestRunner
    {
    public:
        void logMessage(juce::String const& message) override
        {
            std::cout << message << std::endl;
        }
    };

    // Runs a stdio MCP server whose resources are the documents of the collections of a directory (the fake server of
    // the tests of the MCP sources)
    int runMcpServer(juce::File const& directory)
    {
        Sake::Mcp::Dispatcher dispatcher;
        dispatcher.setCollections(Sake::Collection::findCollections(directory, 1200).value);
        std::string line;
        while(std::getline(std::cin, line))
        {
            auto const message = nlohmann::json::parse(line, nullptr, false);
            auto const response = dispatcher.handleMessage(message);
            if(!response.is_null())
            {
                std::cout << response.dump() << std::endl;
            }
        }
        return 0;
    }

    // Runs a stdio MCP server that exposes the files of a collection directory like Partiels (the fake server of the
    // tests of the collections of the MCP sources): the resources under test://collection/ (the Markdown and JSON files
    // as text, the other files as binary data), in pages of ten resources, with a resource outside the collection
    int runMcpCollectionServer(juce::File const& directory)
    {
        auto const root = juce::String("test://collection/");
        std::vector<std::pair<juce::String, juce::File>> files;
        for(auto const& file : directory.findChildFiles(juce::File::findFiles, true))
        {
            juce::StringArray segments;
            for(auto const& segment : juce::StringArray::fromTokens(file.getRelativePathFrom(directory).replaceCharacter('\\', '/'), "/", ""))
            {
                segments.add(juce::URL::addEscapeChars(segment, false, false));
            }
            files.emplace_back(root + segments.joinIntoString("/"), file);
        }
        auto const isText = [](juce::File const& file)
        {
            return file.hasFileExtension(".md;.json");
        };
        auto const handle = [&](nlohmann::json const& message) -> nlohmann::json
        {
            auto const method = message.value("method", std::string());
            auto const params = message.value("params", nlohmann::json::object());
            if(method == "initialize")
            {
                return {{"protocolVersion", params.value("protocolVersion", std::string())}, {"capabilities", {{"resources", nlohmann::json::object()}}}, {"serverInfo", {{"name", "collection-server"}, {"title", "Collection Server"}, {"version", "1.0.0"}}}};
            }
            if(method == "resources/list")
            {
                auto const start = static_cast<size_t>(std::stoul(params.value("cursor", std::string("0"))));
                auto resources = nlohmann::json::array();
                if(start == 0_z)
                {
                    resources.push_back({{"uri", "test://other"}, {"name", "Other"}, {"mimeType", "text/markdown"}});
                }
                for(auto index = start; index < std::min(start + 10_z, files.size()); ++index)
                {
                    auto const& file = files.at(index).second;
                    auto const mimeType = isText(file) ? juce::String(file.hasFileExtension(".md") ? "text/markdown" : "application/json") : juce::String("image/jpeg");
                    resources.push_back({{"uri", files.at(index).first.toStdString()}, {"name", file.getFileName().toStdString()}, {"mimeType", mimeType.toStdString()}});
                }
                nlohmann::json result{{"resources", resources}};
                if(start + 10_z < files.size())
                {
                    result["nextCursor"] = std::to_string(start + 10_z);
                }
                return result;
            }
            if(method == "resources/read")
            {
                auto const uri = juce::String::fromUTF8(params.value("uri", std::string()).c_str());
                if(uri == "test://other")
                {
                    return {{"contents", {{{"uri", uri.toStdString()}, {"mimeType", "text/markdown"}, {"text", "# Other\n\nOutside the collection.\n"}}}}};
                }
                for(auto const& [fileUri, file] : files)
                {
                    if(fileUri == uri)
                    {
                        juce::MemoryBlock data;
                        file.loadFileAsData(data);
                        nlohmann::json content{{"uri", uri.toStdString()}};
                        content[isText(file) ? "text" : "blob"] = isText(file) ? data.toString().toStdString() : juce::Base64::toBase64(data.getData(), data.getSize()).toStdString();
                        return {{"contents", {content}}};
                    }
                }
                return nullptr;
            }
            return nlohmann::json::object();
        };
        std::string line;
        while(std::getline(std::cin, line))
        {
            auto const message = nlohmann::json::parse(line, nullptr, false);
            if(!message.is_object() || !message.contains("id"))
            {
                continue;
            }
            auto const result = handle(message);
            auto const response = result.is_null() ? nlohmann::json{{"jsonrpc", "2.0"}, {"id", message.at("id")}, {"error", {{"code", -32002}, {"message", "Resource not found"}}}} : nlohmann::json{{"jsonrpc", "2.0"}, {"id", message.at("id")}, {"result", result}};
            std::cout << response.dump() << std::endl;
        }
        return 0;
    }
} // namespace

// Runs the unit tests: all of them, or the tests of a category (--category <name>), and returns a non-zero code if a
// test fails. The available categories are listed with --list.
int main(int argc, char* argv[])
{
    juce::StringArray const arguments(argv + 1, argc - 1);
    if(arguments[0] == "--mcp-server")
    {
        return runMcpServer(juce::File(arguments[1]));
    }
    if(arguments[0] == "--mcp-collection-server")
    {
        return runMcpCollectionServer(juce::File(arguments[1]));
    }
    if(arguments.contains("--list"))
    {
        for(auto const& category : juce::UnitTest::getAllCategories())
        {
            std::cout << category << std::endl;
        }
        return 0;
    }

    Runner runner;
    runner.setAssertOnFailure(false);
    auto const categoryIndex = arguments.indexOf("--category");
    if(categoryIndex >= 0)
    {
        auto const category = arguments[categoryIndex + 1];
        if(!juce::UnitTest::getAllCategories().contains(category))
        {
            std::cerr << "Unknown category: " << category << std::endl;
            return 1;
        }
        runner.runTestsInCategory(category);
    }
    else
    {
        runner.runAllTests();
    }

    auto numFailures = 0;
    for(auto i = 0; i < runner.getNumResults(); ++i)
    {
        if(auto const* result = runner.getResult(i))
        {
            numFailures += result->failures;
        }
    }
    return numFailures > 0 ? 1 : 0;
}
