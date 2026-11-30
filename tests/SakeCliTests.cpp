#include "SakeTestUtils.h"
#include <SakeModels.h>
#include <SakeServer.h>

class CliTest
: public juce::UnitTest
{
public:
    CliTest()
    : juce::UnitTest("Cli", "Cli")
    {
    }

    ~CliTest() override = default;

    void runTest() override
    {
        auto const repository = Sake::Tests::getResourcesDirectory().getChildFile("repository").getFullPathName();

        testCommands();
        testSearch(repository);
        testEval(repository);
        testErrors(repository);
    }

private:
    void testCommands()
    {
        beginTest("Commands");

        testCase("Help And Version", [&]()
                 {
                     juce::String output, errors;
                     expectEquals(Sake::Tests::runCommandLine({"--help"}, output, errors), 0);
                     expect(output.contains("search") && output.contains("eval") && output.contains("serve") && output.contains("models") && output.contains("mcp"), output);
                     expectEquals(Sake::Tests::runCommandLine({"--help", "search"}, output, errors), 0);
                     expect(output.contains("--source <directory>") && output.contains("--collections"), output);
                     expect(Sake::Tests::runCommandLine({"--help", "index"}, output, errors) != 0);
                     expectEquals(Sake::Tests::runCommandLine({"--version"}, output, errors), 0);
                     expect(output.contains(Sake::getVersion()), output);
                 });
        testCase("Models", [&]()
                 {
                     // The state of the default models is shown (they are not downloaded without --download)
                     juce::String output, errors;
                     expectEquals(Sake::Tests::runCommandLine({"models"}, output, errors), 0, errors);
                     expect(output.contains("Directory: " + Sake::Models::getDirectory().getFullPathName()), output);
                     expect(output.contains(Sake::Models::getDefaultEmbeddingModelFile().getFileName()) && output.contains(Sake::Models::getDefaultRerankerModelFile().getFileName()), output);
                     expect(Sake::Tests::runCommandLine({"models", "--unknown"}, output, errors) != 0);
                 });
        testCase("Unknown Command", [&]()
                 {
                     juce::String output, errors;
                     expect(Sake::Tests::runCommandLine({"index"}, output, errors) != 0);
                     expect(Sake::Tests::runCommandLine({}, output, errors) != 0);
                 });
    }

    void testSearch(juce::String const& repository)
    {
        beginTest("Search");

        testCase("Text", [&]()
                 {
                     juce::String output, errors;
                     auto searchOptions = Sake::Tests::getSearchOptions();
                     searchOptions.maxChunks = 2_z;
                     auto const result = Sake::Tests::runCommandLine({"search", "window size samples fourier transform resolution", "--source", repository, "--content"}, output, errors, searchOptions);
                     expectEquals(result, 0, errors);
                     expect(output.contains("Query: window size samples fourier transform resolution"), output);
                     expect(output.contains("  1. score 1.000"), output);
                     expect(output.contains("Partiels > Spectrogram > Spectrogram > Window Size [sake://partiels/Spectrogram#window-size-1]"), output);
                     // The content of the chunks is shown, and the third chunk is discarded
                     expect(output.contains("        The window size defines the number of samples"), output);
                     expect(output.contains("(beyond the maximum number of chunks)"), output);
                     // The progress is written to the error output
                     expect(errors.contains("Indexing"), errors);
                 });
        testCase("JSON", [&]()
                 {
                     juce::String output, errors;
                     auto const result = Sake::Tests::runCommandLine({"search", "window size samples fourier transform resolution", "--source=" + repository, "--format", "json", "--collections", "partiels"}, output, errors);
                     expectEquals(result, 0, errors);
                     auto const json = nlohmann::json::parse(output.toStdString(), nullptr, false);
                     expect(!json.is_discarded() && json.at("results").is_array() && !json.at("results").empty(), output);
                     if(!json.is_discarded() && !json.at("results").empty())
                     {
                         expect(json.at("results").at(0).at("id").get<std::string>() == "sake://partiels/Spectrogram#window-size-1");
                         // The options of the searches are reported
                         expectWithinAbsoluteError(json.at("options").at("maxDistance").get<float>(), Sake::Tests::getSearchOptions().maxDistance, 1e-6f);
                         // Only the partiels collection is indexed
                         for(auto const& item : json.at("results"))
                         {
                             expect(item.at("collection").get<std::string>() == "Partiels");
                         }
                     }
                 });
        testCase("Search Options", [&]()
                 {
                     // The searches use the options given to the command line
                     juce::String output, errors;
                     auto searchOptions = Sake::Tests::getSearchOptions();
                     searchOptions.minScore = 1.1f;
                     auto const result = Sake::Tests::runCommandLine({"search", "zebra giraffe", "--source", repository}, output, errors, searchOptions);
                     expectEquals(result, 0, errors);
                     expect(output.contains("No relevant document was found."), output);
                     expect(output.contains("minScore 1.100"), output);
                 });
    }

    void testEval(juce::String const& repository)
    {
        beginTest("Eval");

        testCase("Markdown", [&]()
                 {
                     juce::String output, errors;
                     auto const result = Sake::Tests::runCommandLine({"eval", repository}, output, errors);
                     expect(output.contains("# Retrieval Evaluation"), output);
                     expect(output.contains("| Queries | 8 ("), output);
                     // The exit code is 1 if a query fails (with the test reranker, the negative query returns results)
                     auto const allSucceed = output.contains("| Successful queries | 8 / 8 valid queries |");
                     expectEquals(result, allSucceed ? 0 : 1, errors);
                 });
        testCase("JSON Output File", [&]()
                 {
                     juce::TemporaryFile const outputFile(".json");
                     juce::String output, errors;
                     Sake::Tests::runCommandLine({"eval", repository, "--collections", "spectral-analysis", "--format", "json", "--output", outputFile.getFile().getFullPathName()}, output, errors);
                     expect(output.isEmpty(), output);
                     auto const json = nlohmann::json::parse(outputFile.getFile().loadFileAsString().toStdString(), nullptr, false);
                     expect(!json.is_discarded(), outputFile.getFile().loadFileAsString());
                     if(!json.is_discarded())
                     {
                         // Only the queries of the selected collection are evaluated, and its references to another
                         // collection are invalid since the other collection is not indexed
                         expectEquals(static_cast<int>(json.at("queries").size()), 2);
                         expectEquals(static_cast<int>(json.at("summary").at("numInvalid").get<size_t>()), 1);
                     }
                 });
    }

    void testErrors(juce::String const& repository)
    {
        beginTest("Errors");

        // A server that uses a port, so that the port is not available for the serve command
        Sake::Mcp::Dispatcher dispatcher;
        Sake::Server::HttpServer const busyServer(dispatcher, {.port = 0});
        auto const busyPort = juce::String(busyServer.getPort());

        // clang-format off
        std::vector<std::pair<juce::StringArray, juce::String>> const commands
        {
              {{"search", "query"}, "requires at least one --source"}
            , {{"search", "--source", repository}, "requires a single query"}
            , {{"search", "query", "--source", repository, "--unknown"}, "Unknown option: --unknown"}
            , {{"search", "query", "--source"}, "Missing value for the option --source"}
            , {{"search", "query", "--source", repository, "--format", "xml"}, "The format xml is not supported"}
            , {{"search", "query", "--source", repository, "--collections", "bach"}, "The collection bach is not found"}
            , {{"search", "query", "--source", repository + "/missing"}, "does not exist"}
            , {{"eval"}, "requires a single directory"}
            , {{"serve"}, "requires at least one --source"}
            , {{"serve", "--source", repository, "--port", "0"}, "--port must be an integer between 1 and 65535"}
            , {{"serve", "--source", repository, "--port", "http"}, "--port must be an integer between 1 and 65535"}
            , {{"serve", "--source", repository, "--port", busyPort}, "The port " + busyPort + " is not available"}
            , {{"mcp", "extra"}, "Unexpected argument: extra"}
        };
        // clang-format on
        testCase("Failures", [&]()
                 {
                     for(auto const& [arguments, error] : commands)
                     {
                         juce::String output, errors;
                         auto const result = Sake::Tests::runCommandLine(arguments, output, errors);
                         expectEquals(result, 1, arguments.joinIntoString(" "));
                         expect(errors.contains(error), arguments.joinIntoString(" ") + " -> " + errors);
                     }
                 });
    }
};

static CliTest cliTest;
