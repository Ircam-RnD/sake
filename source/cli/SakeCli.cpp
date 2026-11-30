#include "SakeCli.h"
#include <SakeDownload.h>
#include <SakeEvaluation.h>
#include <SakeLlama.h>
#include <SakeModels.h>
#include <SakeServer.h>
#include <SakeService.h>
#include <csignal>
#include <iostream>
#include <thread>

#if JUCE_WINDOWS
#include <fcntl.h>
#include <io.h>
#endif

namespace
{
    //! @brief The option of the collections shared by the commands (the parameters of the retrieval are those of Rag)
    static auto const collectionsOptionHelp = juce::String("\t--collections <ids> The identifiers of the collections to index, separated by commas (default: all).");

    //! @brief The options and the positional arguments of a command
    //! @details The options accept the forms --option value and --option=value, and can be repeated.
    class Options
    {
    public:
        Options(juce::ArgumentList const& arguments, juce::StringArray const& valueOptions, juce::StringArray const& flagOptions)
        {
            // The first argument is the command
            for(auto index = 1; index < arguments.size(); ++index)
            {
                auto const text = arguments[index].text;
                if(!text.startsWith("--"))
                {
                    mPositionals.add(text);
                    continue;
                }
                auto const name = text.upToFirstOccurrenceOf("=", false, false);
                if(flagOptions.contains(name) && !text.containsChar('='))
                {
                    mFlags.add(name);
                }
                else if(!valueOptions.contains(name))
                {
                    juce::ConsoleApplication::fail("Unknown option: " + name);
                }
                else if(text.containsChar('='))
                {
                    mValues[name].add(text.fromFirstOccurrenceOf("=", false, false));
                }
                else if(index + 1 < arguments.size())
                {
                    mValues[name].add(arguments[++index].text);
                }
                else
                {
                    juce::ConsoleApplication::fail("Missing value for the option " + name);
                }
            }
        }

        juce::StringArray const& getPositionals() const
        {
            return mPositionals;
        }

        bool hasFlag(juce::String const& name) const
        {
            return mFlags.contains(name);
        }

        juce::StringArray getValues(juce::String const& name) const
        {
            auto const it = mValues.find(name);
            return it != mValues.cend() ? it->second : juce::StringArray{};
        }

        juce::String getValue(juce::String const& name) const
        {
            auto const values = getValues(name);
            return values.isEmpty() ? juce::String() : values[values.size() - 1];
        }

        //! @brief Gets a file of an option, relative to the working directory
        juce::File getFile(juce::String const& name) const
        {
            auto const value = getValue(name);
            return value.isEmpty() ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile(value);
        }

        template <typename T>
        std::optional<T> getNumber(juce::String const& name, bool mustBePositive) const
        {
            auto const value = getValue(name).trim();
            if(value.isEmpty())
            {
                return {};
            }
            auto const isInteger = value.containsOnly("0123456789");
            auto const isNumber = value.containsOnly("0123456789.-") && value.containsAnyOf("0123456789");
            if constexpr(std::is_integral_v<T>)
            {
                if(!isInteger || (mustBePositive && value.getLargeIntValue() < 1))
                {
                    juce::ConsoleApplication::fail("The option " + name + " must be a positive integer.");
                }
                return static_cast<T>(value.getLargeIntValue());
            }
            else
            {
                if(!isNumber)
                {
                    juce::ConsoleApplication::fail("The option " + name + " must be a number.");
                }
                return static_cast<T>(value.getDoubleValue());
            }
        }

    private:
        juce::StringArray mPositionals;
        juce::StringArray mFlags;
        std::map<juce::String, juce::StringArray> mValues;
    };

    //! @brief Loads the collections of directories, keeping only the collections of the --collections option
    std::vector<Sake::Collection> getCollections(juce::StringArray const& directories, Options const& options)
    {
        std::vector<Sake::Collection> collections;
        juce::StringArray errors;
        for(auto const& path : directories)
        {
            auto const directory = juce::File::getCurrentWorkingDirectory().getChildFile(path);
            if(!directory.isDirectory())
            {
                juce::ConsoleApplication::fail("The directory " + directory.getFullPathName() + " does not exist.");
            }
            auto found = Sake::Collection::findCollections(directory, Sake::Rag::defaultMaxChunkLength);
            errors.addArray(found.errors);
            for(auto& collection : found.value)
            {
                auto const isDuplicate = std::any_of(collections.cbegin(), collections.cend(), [&](auto const& other)
                                                     {
                                                         return other.getId() == collection.getId();
                                                     });
                if(isDuplicate)
                {
                    errors.add("The collection " + collection.getId() + " of " + directory.getFullPathName() + " is ignored: its identifier is already used.");
                    continue;
                }
                collections.push_back(std::move(collection));
            }
        }
        // The messages of the command line are not translated
        for(auto const& error : errors)
        {
            std::cerr << "Warning: " << error << std::endl;
        }

        auto selectedIds = juce::StringArray::fromTokens(options.getValue("--collections"), ",", "");
        selectedIds.trim();
        selectedIds.removeEmptyStrings();
        for(auto const& id : selectedIds)
        {
            auto const exists = std::any_of(collections.cbegin(), collections.cend(), [&](auto const& collection)
                                            {
                                                return collection.getId() == id;
                                            });
            if(!exists)
            {
                juce::ConsoleApplication::fail("The collection " + id + " is not found.");
            }
        }
        if(!selectedIds.isEmpty())
        {
            std::erase_if(collections, [&](auto const& collection)
                          {
                              return !selectedIds.contains(collection.getId());
                          });
        }
        if(collections.empty())
        {
            juce::ConsoleApplication::fail("No collection is found (a collection is a directory with a collection.json file).");
        }
        std::sort(collections.begin(), collections.end(), [](auto const& lhs, auto const& rhs)
                  {
                      return lhs.getId() < rhs.getId();
                  });
        return collections;
    }

    //! @brief Whether the command should stop (set by the signals SIGINT and SIGTERM, which only use lock-free atomics)
    std::atomic<bool> gShouldStop{false};

    void interrupt([[maybe_unused]] int signal)
    {
        gShouldStop.store(true);
    }

    //! @brief Stops the command on SIGINT and SIGTERM while it exists (the loading of the models and the indexation
    //! check shouldStop to abort)
    class Interruption
    {
    public:
        Interruption()
        {
            gShouldStop.store(false);
            mPreviousInterruptHandler = std::signal(SIGINT, interrupt);
            mPreviousTerminateHandler = std::signal(SIGTERM, interrupt);
        }

        ~Interruption()
        {
            std::signal(SIGINT, mPreviousInterruptHandler);
            std::signal(SIGTERM, mPreviousTerminateHandler);
        }

        static bool shouldStop()
        {
            return gShouldStop.load();
        }

    private:
        using Handler = void (*)(int);
        Handler mPreviousInterruptHandler = SIG_DFL;
        Handler mPreviousTerminateHandler = SIG_DFL;
    };

    //! @brief Reports the abort of llama.cpp recorded during a previous session (and removes its record)
    void reportPreviousAbort()
    {
        auto const file = Sake::Llama::getAbortFile();
        if(file.existsAsFile())
        {
            std::cerr << "Warning: the RAG engine crashed during a previous session: " << file.loadFileAsString().trim() << std::endl;
            file.deleteFile();
        }
    }

    //! @brief The default models of Sake: their names, URLs, and files
    std::vector<std::tuple<juce::String, juce::URL, juce::File>> getDefaultModels()
    {
        return {{"embedding", Sake::Models::getDefaultEmbeddingModelUrl(), Sake::Models::getDefaultEmbeddingModelFile()}, {"reranker", Sake::Models::getDefaultRerankerModelUrl(), Sake::Models::getDefaultRerankerModelFile()}};
    }

    //! @brief Loads the models (the operation is aborted by the interruption)
    std::unique_ptr<Sake::Models::Backends> loadBackends(Sake::Cli::BackendsFactory const& createBackends)
    {
        if(createBackends != nullptr)
        {
            return createBackends();
        }
        reportPreviousAbort();
        for(auto const& [type, url, file] : getDefaultModels())
        {
            if(!file.existsAsFile())
            {
                throw Sake::Error("The default RAG models are not installed in " + Sake::Models::getDirectory().getFullPathName() + ": download them with sake-cli models --download (about 900 MB).");
            }
        }
        std::cerr << "Loading the default models (" << Sake::Models::getDefaultEmbeddingModelFile().getFileName() << ", " << Sake::Models::getDefaultRerankerModelFile().getFileName() << ")..." << std::endl;
        return std::make_unique<Sake::Models::Backends>(&Interruption::shouldStop);
    }

    //! @brief Indexes the chunks of collections (the operation is aborted by the interruption)
    void indexCollections(Sake::Rag::Engine& engine, std::vector<Sake::Collection> const& collections)
    {
        auto const chunks = Sake::Collection::getChunks(collections);
        std::cerr << "Indexing " << chunks.size() << " chunks of " << collections.size() << " collections..." << std::endl;
        engine.setChunks(chunks, &Interruption::shouldStop);
    }

    //! @brief Runs a command and converts the errors of the core into failures of the command line (in English)
    std::function<void(juce::ArgumentList const&)> catchErrors(std::function<void(juce::ArgumentList const&)> function)
    {
        return [command = std::move(function)](juce::ArgumentList const& arguments)
        {
            try
            {
                command(arguments);
            }
            catch(Sake::Error const& error)
            {
                juce::ConsoleApplication::fail(juce::String::fromUTF8(error.what()));
            }
            catch(std::exception const& exception)
            {
                juce::ConsoleApplication::fail(juce::String::fromUTF8(exception.what()));
            }
        };
    }

    //! @brief Writes a text to the output file of the --output option, or to the standard output
    void writeOutput(juce::String const& text, Options const& options)
    {
        auto const file = options.getFile("--output");
        if(file == juce::File())
        {
            std::cout << text;
            if(!text.endsWithChar('\n'))
            {
                std::cout << std::endl;
            }
            return;
        }
        auto const directoryResult = file.getParentDirectory().createDirectory();
        if(directoryResult.failed() || !file.replaceWithText(text, false, false, "\n"))
        {
            juce::ConsoleApplication::fail("The file " + file.getFullPathName() + " cannot be written.");
        }
        std::cerr << "The report has been written to " << file.getFullPathName() << std::endl;
    }

    juce::String getFormat(Options const& options, juce::StringArray const& formats)
    {
        auto const format = options.getValue("--format");
        if(format.isEmpty())
        {
            return formats[0];
        }
        if(!formats.contains(format))
        {
            juce::ConsoleApplication::fail("The format " + format + " is not supported (" + formats.joinIntoString(", ") + ").");
        }
        return format;
    }

    juce::String getDescription(Sake::Chunk const& chunk)
    {
        juce::StringArray parts{chunk.collection, chunk.document, chunk.section};
        parts.removeEmptyStrings();
        return parts.joinIntoString(" > ");
    }

    void runSearch(juce::ArgumentList const& arguments, Sake::Cli::RunOptions const& runOptions)
    {
        Options const options(arguments, {"--collections", "--source", "--format", "--output"}, {"--content"});
        if(options.getPositionals().size() != 1)
        {
            juce::ConsoleApplication::fail("The search command requires a single query (between quotes).");
        }
        auto const query = options.getPositionals()[0].trim();
        auto const sources = options.getValues("--source");
        if(sources.isEmpty())
        {
            juce::ConsoleApplication::fail("The search command requires at least one --source directory.");
        }
        auto const format = getFormat(options, {"text", "json"});
        auto const& searchOptions = runOptions.searchOptions;
        auto const collections = getCollections(sources, options);

        auto const backends = loadBackends(runOptions.createBackends);
        Sake::Rag::Engine engine(backends->getEmbedder(), backends->getReranker());
        indexCollections(engine, collections);
        // The diagnostics cover the candidates of the vector search, with their scores
        auto const diagnostics = engine.searchWithDiagnostics(query, searchOptions, nullptr);

        std::vector<Sake::Rag::Diagnostic> results;
        std::vector<Sake::Rag::Diagnostic> discarded;
        for(auto const& diagnostic : Sake::Rag::sortDiagnostics(diagnostics))
        {
            if(diagnostic.stage == Sake::Rag::Stage::accepted)
            {
                results.push_back(diagnostic);
            }
            else if(diagnostic.stage != Sake::Rag::Stage::rejectedByNumCandidates)
            {
                discarded.push_back(diagnostic);
            }
        }

        if(format == "json")
        {
            auto const toJson = [](Sake::Rag::Diagnostic const& diagnostic)
            {
                // clang-format off
                return nlohmann::json
                {
                      {"id", diagnostic.chunk.id}
                    , {"collection", diagnostic.chunk.collection}
                    , {"document", diagnostic.chunk.document}
                    , {"section", diagnostic.chunk.section}
                    , {"content", diagnostic.chunk.content}
                    , {"rank", diagnostic.rank}
                    , {"score", diagnostic.score}
                    , {"distance", diagnostic.distance}
                    , {"stage", Sake::Rag::toString(diagnostic.stage)}
                };
                // clang-format on
            };
            nlohmann::json json;
            json["query"] = query.toStdString();
            json["options"] = searchOptions;
            json["results"] = nlohmann::json::array();
            json["discarded"] = nlohmann::json::array();
            for(auto const& diagnostic : results)
            {
                json["results"].push_back(toJson(diagnostic));
            }
            for(auto const& diagnostic : discarded)
            {
                json["discarded"].push_back(toJson(diagnostic));
            }
            writeOutput(juce::String::fromUTF8(json.dump(2).c_str()), options);
            return;
        }

        auto const showContent = options.hasFlag("--content");
        auto const formatDiagnostic = [&](Sake::Rag::Diagnostic const& diagnostic, juce::String const& prefix)
        {
            juce::String line;
            auto const score = juce::String(diagnostic.score, 3);
            line << prefix << "score " << score << "  distance " << juce::String(diagnostic.distance, 3) << "  " << getDescription(diagnostic.chunk) << " [" << diagnostic.chunk.id << "]";
            if(diagnostic.stage != Sake::Rag::Stage::accepted)
            {
                line << " (" << Sake::Rag::toString(diagnostic.stage) << ")";
            }
            line << "\n";
            if(showContent)
            {
                for(auto const& contentLine : juce::StringArray::fromLines(diagnostic.chunk.content))
                {
                    line << "        " << contentLine << "\n";
                }
            }
            return line;
        };
        juce::String text;
        text << "Query: " << query << "\n";
        text << "Options: maxDistance " << juce::String(searchOptions.maxDistance, 3) << ", minScore " << juce::String(searchOptions.minScore, 3) << ", " << juce::String(searchOptions.numCandidates) << " candidates\n\n";
        text << "Results:\n";
        if(results.empty())
        {
            text << "  No relevant document was found.\n";
        }
        for(auto const& diagnostic : results)
        {
            text << formatDiagnostic(diagnostic, juce::String(diagnostic.rank).paddedLeft(' ', 3) + ". ");
        }
        text << "\nDiscarded candidates:\n";
        if(discarded.empty())
        {
            text << "  None.\n";
        }
        for(auto const& diagnostic : discarded)
        {
            text << formatDiagnostic(diagnostic, "   - ");
        }
        writeOutput(text, options);
    }

    void runEval(juce::ArgumentList const& arguments, Sake::Cli::RunOptions const& runOptions)
    {
        Options const options(arguments, {"--collections", "--format", "--output"}, {});
        if(options.getPositionals().size() != 1)
        {
            juce::ConsoleApplication::fail("The eval command requires a single directory (a repository or a collection).");
        }
        auto const format = getFormat(options, {"markdown", "json"});
        auto const collections = getCollections(options.getPositionals(), options);

        auto const loadedQueries = Sake::Evaluation::loadQueries(collections);
        auto const& queries = loadedQueries.value;
        auto const& queryErrors = loadedQueries.errors;
        for(auto const& error : queryErrors)
        {
            std::cerr << "Error: " << error << std::endl;
        }
        if(queries.empty())
        {
            juce::ConsoleApplication::fail("No judged query is found (queries.json).");
        }

        auto const backends = loadBackends(runOptions.createBackends);
        Sake::Rag::Engine engine(backends->getEmbedder(), backends->getReranker());
        indexCollections(engine, collections);
        std::cerr << "Evaluating " << queries.size() << " queries..." << std::endl;
        auto const report = Sake::Evaluation::evaluate(engine, queries, runOptions.searchOptions);
        if(format == "json")
        {
            writeOutput(juce::String::fromUTF8(Sake::Evaluation::toJson(report).dump(2).c_str()), options);
        }
        else
        {
            writeOutput(Sake::Evaluation::toMarkdown(report), options);
        }

        // The exit code tells whether the judged queries succeed (for the continuous integration)
        if(!queryErrors.isEmpty() || report.numSuccess != report.results.size())
        {
            juce::ConsoleApplication::fail(juce::String(report.results.size() - report.numSuccess) + " of " + juce::String(report.results.size()) + " judged queries failed or are invalid" + (queryErrors.isEmpty() ? juce::String() : " and " + juce::String(queryErrors.size()) + " queries.json files are invalid") + ".");
        }
    }

    void runServe(juce::ArgumentList const& arguments, Sake::Cli::RunOptions const& runOptions)
    {
        Options const options(arguments, {"--collections", "--source", "--port"}, {});
        if(!options.getPositionals().isEmpty())
        {
            juce::ConsoleApplication::fail("Unexpected argument: " + options.getPositionals()[0]);
        }
        auto const sources = options.getValues("--source");
        if(sources.isEmpty())
        {
            juce::ConsoleApplication::fail("The serve command requires at least one --source directory.");
        }
        auto const port = options.getValue("--port").trim();
        if(port.isNotEmpty() && (!port.containsOnly("0123456789") || port.getLargeIntValue() < 1 || port.getLargeIntValue() > 65535))
        {
            juce::ConsoleApplication::fail("The option --port must be an integer between 1 and 65535.");
        }
        auto const collections = getCollections(sources, options);

        // The service of the application with the documentation of the directories: the server answers while the
        // models are loaded and the documentation is indexed, and the directories are watched
        Sake::Settings settings;
        for(auto const& source : sources)
        {
            settings.directories.add(juce::File::getCurrentWorkingDirectory().getChildFile(source).getFullPathName());
        }
        for(auto const& collection : collections)
        {
            settings.enabledCollections.add(collection.getId());
        }
        settings.port = port.isEmpty() ? Sake::Server::defaultPort : port.getIntValue();

        Sake::Service::Options serviceOptions;
        serviceOptions.createBackends = [&runOptions](std::function<bool()> const&)
        {
            return loadBackends(runOptions.createBackends);
        };
        serviceOptions.searchOptions = runOptions.searchOptions;
        serviceOptions.createCache = Sake::Service::createDefaultCache;
        serviceOptions.watchIntervalMs = 2000;
        Interruption const interruption;
        Sake::Service service(serviceOptions);
        service.setSettings(settings);
        auto const url = service.getStatus().url;
        if(url.isEmpty())
        {
            juce::ConsoleApplication::fail(service.getStatus().serverError);
        }
        for(auto const& warning : service.getStatus().warnings)
        {
            std::cerr << "Warning: " << warning << std::endl;
        }
        std::cerr << "The MCP server listens on " << url << " (press Ctrl+C to stop)." << std::endl;

        // The changes of the state of the documentation are reported until the interruption
        auto previousState = Sake::Service::State::loading;
        while(!Interruption::shouldStop())
        {
            auto const status = service.getStatus();
            if(status.state != previousState)
            {
                switch(status.state)
                {
                    case Sake::Service::State::ready:
                    {
                        std::cerr << "The documentation is ready (" << status.numChunks << " chunks)." << std::endl;
                        break;
                    }
                    case Sake::Service::State::failed:
                    case Sake::Service::State::modelsNotInstalled:
                    {
                        // Without the models or the index, the server keeps running and the tools explain why the
                        // documentation cannot be searched
                        std::cerr << "Warning: the documentation cannot be searched: " << (status.message.isNotEmpty() ? status.message : status.getDescription()) << std::endl;
                        break;
                    }
                    case Sake::Service::State::loading:
                    {
                        std::cerr << "Loading the documentation..." << std::endl;
                        break;
                    }
                }
                previousState = status.state;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        std::cerr << "The MCP server stops." << std::endl;
    }

    void runModels(juce::ArgumentList const& arguments)
    {
        Options const options(arguments, {}, {"--download"});
        if(!options.getPositionals().isEmpty())
        {
            juce::ConsoleApplication::fail("Unexpected argument: " + options.getPositionals()[0]);
        }
        auto const formatSize = [](juce::int64 size)
        {
            return juce::String(static_cast<double>(size) / 1.0e6, 1) + " MB";
        };
        auto const models = getDefaultModels();
        if(!options.hasFlag("--download"))
        {
            juce::String text;
            text << "Directory: " << Sake::Models::getDirectory().getFullPathName() << "\n";
            for(auto const& [type, url, file] : models)
            {
                text << juce::String(type).paddedRight(' ', 10) << file.getFileName() << ": " << (file.existsAsFile() ? "installed (" + formatSize(file.getSize()) + ")" : juce::String("not installed")) << "\n";
            }
            std::cout << text;
            return;
        }

        Interruption const interruption;
        for(auto const& [type, url, file] : models)
        {
            if(file.existsAsFile())
            {
                std::cerr << "The " << type << " model " << file.getFileName() << " is already installed." << std::endl;
                continue;
            }
            std::cerr << "Downloading the " << type << " model from " << url.toString(false) << "..." << std::endl;
            auto lastPercent = -1;
            // The line of the progress is ended before the message of an error
            juce::ScopeGuard const endLine{[]()
                                           {
                                               std::cerr << std::endl;
                                           }};
            Sake::Download::downloadFile(url, file, []()
                                         {
                                             return Interruption::shouldStop();
                                         },
                                         [&](juce::int64 position, juce::int64 total)
                                         {
                                             auto const percent = total > 0 ? static_cast<int>(position * 100 / total) : -1;
                                             if(percent != lastPercent)
                                             {
                                                 lastPercent = percent;
                                                 std::cerr << "\r  " << (total > 0 ? juce::String(percent) + "% of " + formatSize(total) : formatSize(position)) << "   " << std::flush;
                                             }
                                         });
            std::cerr << "\r  The model is installed in " << file.getFullPathName();
        }
    }

    // Launches the application in the background: on macOS, the bundle that contains the command line (in
    // Contents/Helpers), otherwise the application installed with the identifier fr.ircam.sake; elsewhere, the
    // executable next to the command line
    bool launchApplication()
    {
        auto const executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
#if JUCE_MAC
        auto const bundle = executable.getParentDirectory().getParentDirectory().getParentDirectory();
        juce::StringArray command{"/usr/bin/open", "-g"};
        if(bundle.hasFileExtension("app"))
        {
            command.add(bundle.getFullPathName());
        }
        else
        {
            command.addArray({"-b", "fr.ircam.sake"});
        }
        juce::ChildProcess process;
        return process.start(command, 0) && process.waitForProcessToFinish(10000) && process.getExitCode() == 0;
#else
#if JUCE_WINDOWS
        auto const application = executable.getSiblingFile("Sake.exe");
#else
        auto const application = executable.getSiblingFile("Sake");
#endif
        return application.existsAsFile() && application.startAsProcess();
#endif
    }

    void runMcp(juce::ArgumentList const& arguments)
    {
        Options const options(arguments, {"--url"}, {"--no-launch"});
        if(!options.getPositionals().isEmpty())
        {
            juce::ConsoleApplication::fail("Unexpected argument: " + options.getPositionals()[0]);
        }
        auto const url = options.getValue("--url");
#if JUCE_WINDOWS
        // The messages are UTF-8 lines: the standard streams must not convert the line endings
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        // The URL of the server is read from the discovery file of the running server, unless it is given, and the
        // application is launched if no server is running
        auto const shouldLaunch = url.isEmpty() && !options.hasFlag("--no-launch");
        Sake::Server::Bridge bridge([url]()
                                    {
                                        return url.isNotEmpty() ? url : Sake::Server::findServerUrl(Sake::Server::getDiscoveryFile());
                                    },
                                    shouldLaunch ? std::function<bool()>(launchApplication) : nullptr);
        bridge.run(std::cin, std::cout);
    }
} // namespace

int Sake::Cli::run(juce::StringArray const& arguments, RunOptions const& runOptions)
{
    juce::ConsoleApplication application;
    // The help lists the commands, or describes the options of a command (sake-cli --help search)
    application.addCommand({"--help|-h",
                            "--help|-h [command]",
                            "Prints the list of commands, or the options of a command.",
                            "",
                            [&application](juce::ArgumentList const& args)
                            {
                                if(args.size() > 1)
                                {
                                    for(auto const& command : application.getCommands())
                                    {
                                        if(args[1].text == command.commandOption)
                                        {
                                            application.printCommandDetails(args, command);
                                            return;
                                        }
                                    }
                                    juce::ConsoleApplication::fail("Unknown command: " + args[1].text);
                                }
                                std::cout << "Usage:" << std::endl;
                                application.printCommandList(args);
                            }});
    application.addVersionCommand("--version|-v", "sake-cli v" + Sake::getVersion());
    application.addCommand({"search",
                            "search <query> --source <directory> [options]",
                            "Searches the documentation of local directories and explains the ranking of the candidates.",
                            "Searches the documentation of local directories (repositories or collections) like the search_docs tool, and lists the results and the discarded candidates with their reranker scores, their embedding distances, and the stage at which they are discarded.\n\t"
                            "--source <directory> A repository (a directory of collections, at any depth) or a collection (with a collection.json file); can be repeated (required).\n\t"
                            "--format <text|json> The format of the output (default: text).\n\t"
                            "--output <file> The file to write (default: the standard output).\n\t"
                            "--content Shows the content of the chunks (text format).\n" +
                                collectionsOptionHelp,
                            catchErrors([&runOptions](juce::ArgumentList const& args)
                                        {
                                            runSearch(args, runOptions);
                                        })});
    application.addCommand({"eval",
                            "eval <directory> [options]",
                            "Evaluates the judged queries (queries.json) of a repository or of a collection.",
                            "Evaluates the judged queries (queries.json) of the collections of a repository or of a collection, and reports the rank, the score, and the distance of the expected sections, with Recall@k, MRR, and the false positive rate. The exit code is 1 if a query fails or is invalid.\n\t"
                            "--format <markdown|json> The format of the report (default: markdown).\n\t"
                            "--output <file> The file to write (default: the standard output).\n" +
                                collectionsOptionHelp,
                            catchErrors([&runOptions](juce::ArgumentList const& args)
                                        {
                                            runEval(args, runOptions);
                                        })});
    application.addCommand({"serve",
                            "serve --source <directory> [options]",
                            "Runs the MCP server (Streamable HTTP) with the documentation of local directories.",
                            "Runs the MCP server of Sake without the application, with the documentation of local directories, until it is interrupted (Ctrl+C). The server listens on the loopback interface and writes the discovery file (server.json) in the data directory, so that sake-cli mcp finds it.\n\t"
                            "--source <directory> A repository (a directory of collections, at any depth) or a collection (with a collection.json file); can be repeated (required).\n\t"
                            "--port <n> The port of the server (default: 3940).\n" +
                                collectionsOptionHelp,
                            catchErrors([&runOptions](juce::ArgumentList const& args)
                                        {
                                            runServe(args, runOptions);
                                        })});
    application.addCommand({"models",
                            "models [--download]",
                            "Shows the state of the default RAG models, or downloads them.",
                            "Shows whether the default RAG models of Sake (bge-m3-Q4_K_M.gguf and bge-reranker-v2-m3-Q4_K_M.gguf, about 900 MB) are installed in the Models directory of the data directory.\n\t"
                            "--download Downloads the models that are not installed (the download is resumed after a network interruption).",
                            catchErrors(runModels)});
    application.addCommand({"mcp",
                            "mcp [--url <url>] [--no-launch]",
                            "Relays the MCP messages of a stdio client to the server of Sake (stdio bridge).",
                            "Reads newline-delimited JSON-RPC messages from the standard input, relays them to the MCP server of Sake (the application or sake-cli serve), and writes the responses to the standard output. The URL of the server is read from the discovery file (server.json) of the data directory. If the server is not running, the bridge launches the application and waits for its server; if it cannot, the requests are answered with an error.\n\t"
                            "--url <url> The URL of the MCP endpoint (default: the URL of the discovery file, and the application is not launched).\n\t"
                            "--no-launch Does not launch the application if the server is not running.",
                            catchErrors(runMcp)});
    return application.findAndRunCommand(juce::ArgumentList("sake-cli", arguments), true);
}
