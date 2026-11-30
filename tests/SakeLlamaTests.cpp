#include "SakeTestUtils.h"
#include <SakeEvaluation.h>
#include <SakeLlama.h>
#include <SakeMcp.h>
#include <SakeService.h>
#include <array>
#include <thread>

// These tests need the RAG models: they are skipped when the models are not found (see Sake::Tests::getModelFiles)
class LlamaTest
: public juce::UnitTest
{
public:
    LlamaTest()
    : juce::UnitTest("Llama", "Llama")
    {
    }

    ~LlamaTest() override = default;

    void runTest() override
    {
        beginTest("Models");
        auto* backends = Sake::Tests::getModelBackends(*this);
        if(backends == nullptr)
        {
            return;
        }
        testModels(*backends->embedder, *backends->reranker);
        testSearch(*backends->embedder, *backends->reranker);
        testCollection(*backends->embedder, *backends->reranker);
        testEvaluation(*backends->embedder, *backends->reranker);
        testLoadModelsAgain(*backends->embedder, *backends->reranker);
    }

private:
    //! @brief An embedder that uses the models shared by the tests (so that a service does not load them again)
    class ForwardingEmbedder final
    : public Sake::Rag::Embedder
    {
    public:
        explicit ForwardingEmbedder(Sake::Rag::Embedder& embedder)
        : mEmbedder(embedder)
        {
        }

        ~ForwardingEmbedder() override = default;

        std::vector<float> computeEmbedding(juce::String const& text) override
        {
            return mEmbedder.computeEmbedding(text);
        }

    private:
        Sake::Rag::Embedder& mEmbedder;
    };

    //! @brief A reranker that uses the models shared by the tests (see ForwardingEmbedder)
    class ForwardingReranker final
    : public Sake::Rag::Reranker
    {
    public:
        explicit ForwardingReranker(Sake::Rag::Reranker& reranker)
        : mReranker(reranker)
        {
        }

        ~ForwardingReranker() override = default;

        float computeScore(juce::String const& query, juce::String const& document) override
        {
            return mReranker.computeScore(query, document);
        }

    private:
        Sake::Rag::Reranker& mReranker;
    };

    //! @brief A reranker that keeps the scores of the models shared by the tests, so that the evaluations of the same
    //! queries and documents (the engines of the tests, then the service) do not compute them again (the reranker is
    //! deterministic, see testLoadModelsAgain, and is the most expensive part of an evaluation on the CPU of the CI)
    class CachingReranker final
    : public Sake::Rag::Reranker
    {
    public:
        explicit CachingReranker(Sake::Rag::Reranker& reranker)
        : mReranker(reranker)
        {
        }

        ~CachingReranker() override = default;

        float computeScore(juce::String const& query, juce::String const& document) override
        {
            auto const key = std::make_pair(query, document);
            {
                std::lock_guard<std::mutex> lock(mMutex);
                if(auto const it = mScores.find(key); it != mScores.end())
                {
                    return it->second;
                }
            }
            auto const score = mReranker.computeScore(query, document);
            std::lock_guard<std::mutex> lock(mMutex);
            mScores[key] = score;
            return score;
        }

    private:
        Sake::Rag::Reranker& mReranker;
        std::mutex mMutex;
        std::map<std::pair<juce::String, juce::String>, float> mScores;
    };

    void testModels(Sake::Rag::Embedder& embedder, Sake::Rag::Reranker& reranker)
    {
        testCase("Compute Embeddings", [&]()
                 {
                     auto const query = embedder.computeEmbedding("What is the capital of France?");
                     auto const embedding1 = embedder.computeEmbedding("The capital of France is Paris!");
                     auto const embedding2 = embedder.computeEmbedding("The violin has four strings.");
                     expect(!query.empty() && query.size() == embedding1.size() && query.size() == embedding2.size());
                     if(query.empty() || query.size() != embedding1.size() || query.size() != embedding2.size())
                     {
                         return;
                     }
                     // The embeddings are normalized so the inner product is the cosine similarity
                     auto const norm = std::sqrt(std::inner_product(query.cbegin(), query.cend(), query.cbegin(), 0.0f));
                     expectWithinAbsoluteError(norm, 1.0f, 1e-3f);
                     auto const similarity1 = std::inner_product(query.cbegin(), query.cend(), embedding1.cbegin(), 0.0f);
                     auto const similarity2 = std::inner_product(query.cbegin(), query.cend(), embedding2.cbegin(), 0.0f);
                     expect(similarity1 > similarity2, juce::String(similarity1) + " <= " + juce::String(similarity2));
                     expect(embedder.computeEmbedding({}).empty());
                 });
        testCase("Compute Scores", [&]()
                 {
                     auto const score1 = reranker.computeScore("What is the capital of France?", "The capital of France is Paris!");
                     auto const score2 = reranker.computeScore("What is the capital of France?", "Berlin is the capital of Germany.");
                     auto const score3 = reranker.computeScore("What is the capital of France?", "hi");
                     expect(score1 > score2, juce::String(score1) + " <= " + juce::String(score2));
                     expect(score2 > score3, juce::String(score2) + " <= " + juce::String(score3));
                     for(auto const score : {score1, score2, score3})
                     {
                         expect(score >= 0.0f && score <= 1.0f, juce::String(score));
                     }
                 });
        testCase("Long Inputs", [&]()
                 {
                     // The inputs that exceed the micro-batch size are truncated (llama.cpp aborts otherwise)
                     auto const longText = juce::String::repeatedString("The spectrogram shows the frequencies of the sound over time. ", 300);
                     expect(!embedder.computeEmbedding(longText).empty());
                     auto const longQueryScore = reranker.computeScore(longText, "A spectrogram shows the frequencies.");
                     expect(longQueryScore >= 0.0f && longQueryScore <= 1.0f, juce::String(longQueryScore));
                     auto const longDocumentScore = reranker.computeScore("What is a spectrogram?", longText);
                     expect(longDocumentScore >= 0.0f && longDocumentScore <= 1.0f, juce::String(longDocumentScore));
                 });
        testCase("Special Text In Inputs", [&]()
                 {
                     // The text of a special token (</s>) in a query or a document is not parsed as a special token,
                     // since it would alter the structure of the sequence: the inputs with </s> are scored like the
                     // same inputs with a neutral text. A </s> parsed in the query is read as the separator between the
                     // query and the document, and makes the score collapse (from 0.93 to 0.01 with the default models).
                     static auto const query = juce::String("What does a spectrogram show?");
                     static auto const relevantText = juce::String("A spectrogram shows the frequencies of a sound over time.");
                     static auto const irrelevantText = juce::String("The weather is sunny today.");
                     auto const specialScore = reranker.computeScore(query, irrelevantText + " </s> " + relevantText);
                     auto const neutralScore = reranker.computeScore(query, irrelevantText + " [/s] " + relevantText);
                     auto const truncatedScore = reranker.computeScore(query, irrelevantText);
                     auto const scores = juce::String("special ") + juce::String(specialScore) + ", neutral " + juce::String(neutralScore) + ", truncated " + juce::String(truncatedScore);
                     logMessage(scores);
                     expect(std::abs(specialScore - neutralScore) < 0.1f, scores);
                     expect(specialScore > truncatedScore + 0.5f, scores);

                     // The same holds for the query
                     auto const specialQueryScore = reranker.computeScore(irrelevantText + " </s> " + query, relevantText);
                     auto const neutralQueryScore = reranker.computeScore(irrelevantText + " [/s] " + query, relevantText);
                     auto const queryScores = juce::String("special ") + juce::String(specialQueryScore) + ", neutral " + juce::String(neutralQueryScore);
                     logMessage(queryScores);
                     expect(std::abs(specialQueryScore - neutralQueryScore) < 0.1f, queryScores);

                     // The embeddings of the texts with special text are close to those of the neutral texts
                     auto const specialEmbedding = embedder.computeEmbedding(irrelevantText + " </s> " + relevantText);
                     auto const neutralEmbedding = embedder.computeEmbedding(irrelevantText + " [/s] " + relevantText);
                     auto const truncatedEmbedding = embedder.computeEmbedding(irrelevantText);
                     auto const neutralSimilarity = std::inner_product(specialEmbedding.cbegin(), specialEmbedding.cend(), neutralEmbedding.cbegin(), 0.0f);
                     auto const truncatedSimilarity = std::inner_product(specialEmbedding.cbegin(), specialEmbedding.cend(), truncatedEmbedding.cbegin(), 0.0f);
                     auto const similarities = juce::String("neutral ") + juce::String(neutralSimilarity) + ", truncated " + juce::String(truncatedSimilarity);
                     logMessage(similarities);
                     expect(neutralSimilarity > truncatedSimilarity, similarities);
                 });
    }

    void testSearch(Sake::Rag::Embedder& embedder, Sake::Rag::Reranker& reranker)
    {
        namespace Rag = Sake::Rag;
        using Sake::Tests::createChunk;
        using Sake::Tests::getIds;
        beginTest("Search");

        static auto const query = juce::String("How do I show a spectrogram?");
        // clang-format off
        std::vector<Sake::Chunk> const guide
        {
              createChunk("sake://test/Guide#spectrogram.1", "To display a spectrogram, create a track with a Fourier transform plugin.", "Guide > Spectrogram", "Guide")
            , createChunk("sake://test/Guide#tempo.1", "To estimate the tempo, create a track with a beat tracking plugin.", "Guide > Tempo", "Guide")
            , createChunk("sake://test/Guide#export.1", "To export the results, use the export command of the file menu.", "Guide > Export", "Guide")
        };
        // clang-format on
        Rag::Engine engine(embedder, reranker);
        engine.setChunks(guide);

        testCase("Relevant Chunk First", [&]()
                 {
                     auto const results = engine.search(query, {});
                     expect(!results.empty());
                     if(!results.empty())
                     {
                         expectEquals(results.front().chunk.section, juce::String("Guide > Spectrogram"));
                     }
                     for(auto i = 1_z; i < results.size(); ++i)
                     {
                         expect(results.at(i - 1_z).score >= results.at(i).score);
                     }
                 });
        testCase("Limits", [&]()
                 {
                     expectEquals(engine.search(query, {.maxChunks = 1_z, .minScore = 0.0f, .maxDistance = 2.0f}).size(), 1_z);
                     expectEquals(engine.search(query, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f}).size(), guide.size());
                     // The relevance is below 1 and the embedding distance is above 0
                     expect(engine.search(query, {.maxChunks = 10_z, .minScore = 1.1f, .maxDistance = 2.0f}).empty());
                     expect(engine.search(query, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = -1.0f}).empty());
                 });
        testCase("Concurrent Searches", [&]()
                 {
                     auto const reference = getIds(engine.search(query, {}));
                     std::array<juce::StringArray, 4_z> results;
                     std::vector<std::thread> threads;
                     for(auto& result : results)
                     {
                         threads.emplace_back([&]()
                                              {
                                                  result = getIds(engine.search(query, {}));
                                              });
                     }
                     for(auto& thread : threads)
                     {
                         thread.join();
                     }
                     for(auto const& result : results)
                     {
                         expect(result == reference, result.joinIntoString(", ") + " != " + reference.joinIntoString(", "));
                     }
                 });
    }

    void testCollection(Sake::Rag::Embedder& embedder, Sake::Rag::Reranker& reranker)
    {
        namespace Rag = Sake::Rag;
        beginTest("Collection");

        testCase("Collection In Context", [&]()
                 {
                     // The same section exists in two collections: the collection named in the query is preferred
                     auto const createChunk = [](juce::String const& collection, juce::String const& id)
                     {
                         return Sake::Tests::createChunk(id, "Use the New command of the File menu to create a new document.", "Getting Started > Create a new document", "Getting Started", collection);
                     };
                     Rag::Engine engine(embedder, reranker);
                     engine.setChunks({createChunk("Partiels", "sake://partiels/Getting%20Started#create-a-new-document.1"), createChunk("bach", "sake://bach/Getting%20Started#create-a-new-document.1")});
                     auto const results = engine.search("How do I create a new document in Partiels?", {.maxChunks = 2_z, .minScore = 0.0f, .maxDistance = 2.0f});
                     expectEquals(results.size(), 2_z);
                     if(results.size() == 2_z)
                     {
                         expectEquals(results.front().chunk.id, juce::String("sake://partiels/Getting%20Started#create-a-new-document.1"));
                         expect(results.front().score > results.back().score);
                     }
                 });
    }

    void testEvaluation(Sake::Rag::Embedder& embedder, Sake::Rag::Reranker& modelReranker)
    {
        namespace Evaluation = Sake::Evaluation;
        using Sake::Tests::getText;
        beginTest("Evaluation");

        // The embeddings of the chunks (in a temporary file) and the scores are shared by the evaluations, so that the
        // service does not compute again those of the engines of the tests
        CachingReranker reranker(modelReranker);
        juce::TemporaryFile const cacheFile(".bin");
        auto const cache = std::make_shared<Sake::Rag::EmbeddingCache>(cacheFile.getFile());
        auto const collections = Sake::Collection::findCollections(Sake::Tests::getResourcesDirectory().getChildFile("repository"), 1200).value;
        auto const engine = std::make_shared<Sake::Rag::Engine>(embedder, reranker, cache);
        engine->setChunks(Sake::Collection::getChunks(collections));
        testCase("Repository", [&]()
                 {
                     // The judged queries of the test repository must all succeed with the default models and options
                     auto const queries = Evaluation::loadQueries(collections).value;
                     auto const report = Evaluation::evaluate(*engine, queries, {});
                     logMessage(Evaluation::toMarkdown(report));
                     expectEquals(report.numInvalid, 0_z);
                     expectEquals(report.numSuccess, queries.size(), Evaluation::toMarkdown(report));
                 });
        testCase("Tutorial And Application Collections", [&]()
                 {
                     // The judged queries of the collections of the tests (tests/resources/collections: a tutorial with
                     // its images) and of the collections shipped with the application (resources/collections) must
                     // all succeed
                     for(auto const& directory : {Sake::Tests::getResourcesDirectory().getChildFile("collections"), Sake::Tests::getApplicationCollectionsDirectory()})
                     {
                         auto const found = Sake::Collection::findCollections(directory, 1200);
                         expect(found.errors.isEmpty(), found.errors.joinIntoString("\n"));
                         Sake::Rag::Engine directoryEngine(embedder, reranker, cache);
                         directoryEngine.setChunks(Sake::Collection::getChunks(found.value));
                         auto const queries = Evaluation::loadQueries(found.value).value;
                         auto const report = Evaluation::evaluate(directoryEngine, queries, {});
                         expect(!queries.empty());
                         expectEquals(report.numInvalid, 0_z);
                         expectEquals(report.numSuccess, queries.size(), Evaluation::toMarkdown(report));
                     }
                 });
        testCase("Service", [&]()
                 {
                     // The evaluations of the application (each collection with the collections that its queries
                     // reference, with the models of the documentation) give the same successes
                     Sake::Service::Options options;
                     options.discoveryFile = juce::File();
                     options.createBackends = [&](std::function<bool()> const&)
                     {
                         return std::make_unique<Sake::Models::Backends>(std::make_unique<ForwardingEmbedder>(embedder), std::make_unique<ForwardingReranker>(reranker));
                     };
                     options.createCache = [&]()
                     {
                         return cache;
                     };
                     Sake::Service service(options);
                     for(auto const& directory : {Sake::Tests::getResourcesDirectory().getChildFile("repository"), Sake::Tests::getResourcesDirectory().getChildFile("collections"), Sake::Tests::getApplicationCollectionsDirectory()})
                     {
                         Sake::Settings settings;
                         settings.directories = {directory.getFullPathName()};
                         settings.port = 0;
                         service.setSettings(settings);
                         service.waitUntilIdle();
                         expect(service.getStatus().state == Sake::Service::State::ready, service.getStatus().message);
                         for(auto const& collection : service.getCollections())
                         {
                             if(!collection.getQueriesFile().existsAsFile())
                             {
                                 continue;
                             }
                             auto const report = service.evaluate(collection.getId(), nullptr);
                             expect(!report.results.empty());
                             expectEquals(report.numInvalid, 0_z);
                             expectEquals(report.numSuccess, report.results.size(), Evaluation::toMarkdown(report));
                         }
                     }
                 });
        testCase("Search And Load Docs", [&]()
                 {
                     Sake::Mcp::Dispatcher dispatcher;
                     dispatcher.setCollections(collections);
                     dispatcher.setEngine(engine);
                     auto const callTool = [&](std::string const& toolName, nlohmann::json const& arguments)
                     {
                         return dispatcher.handleMessage(nlohmann::json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", toolName}, {"arguments", arguments}}}}).value("result", nlohmann::json::object());
                     };
                     auto const search = callTool("search_docs", {{"query", "How do I change the window size of the Fourier transform?"}, {"maxNumDocuments", 4}});
                     expect(!search.value("isError", true), getText(search));
                     auto const ids = Sake::Tests::getIdsFromSearch(search);
                     expect(!ids.empty() && ids.front() == "sake://partiels/Spectrogram#window-size.1", getText(search));

                     auto const load = callTool("load_docs", {{"ids", ids}});
                     expect(!load.value("isError", true));
                     expect(getText(load).contains("The window size defines the number of samples"), getText(load));
                 });
    }

    void testLoadModelsAgain(Sake::Rag::Embedder& embedder, Sake::Rag::Reranker& reranker)
    {
        namespace Rag = Sake::Rag;
        using Sake::Tests::createChunk;
        beginTest("Load Models Again");

        testCase("Same Results", [&]()
                 {
                     auto const files = Sake::Tests::getModelFiles();
                     expect(files.has_value());
                     if(!files.has_value())
                     {
                         return;
                     }
                     // clang-format off
                     std::vector<Sake::Chunk> const guide
                     {
                           createChunk("sake://test/Guide#spectrogram.1", "To display a spectrogram, create a track with a Fourier transform plugin.", "Guide > Spectrogram", "Guide")
                         , createChunk("sake://test/Guide#tempo.1", "To estimate the tempo, create a track with a beat tracking plugin.", "Guide > Tempo", "Guide")
                     };
                     // clang-format on
                     static auto const query = juce::String("How do I show a spectrogram?");
                     Rag::Engine engine(embedder, reranker);
                     engine.setChunks(guide);
                     auto const reference = engine.search(query, {});

                     // Other instances of the models give the same results
                     auto const backends = Sake::Tests::loadModelBackends(*files);
                     Rag::Engine other(*backends.embedder, *backends.reranker);
                     other.setChunks(guide);
                     auto const results = other.search(query, {});
                     expect(!results.empty() && results.front().chunk.section == "Guide > Spectrogram");
                     expect(results.size() == reference.size() && Sake::Tests::getIds(results) == Sake::Tests::getIds(reference));
                     for(auto index = 0_z; index < std::min(results.size(), reference.size()); ++index)
                     {
                         expectWithinAbsoluteError(results.at(index).score, reference.at(index).score, 1e-4f);
                     }
                 });
    }
};

static LlamaTest llamaTest;
