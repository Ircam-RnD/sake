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
