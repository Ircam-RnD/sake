#pragma once

#include <SakeAst.h>
#include <SakeRag.h>

namespace Sake
{
    namespace Tests
    {
        //! @brief Gets the directory of the resources of the tests (tests/resources)
        juce::File getResourcesDirectory();

        //! @brief Gets the directory of the collections shipped with the application (resources/collections)
        juce::File getApplicationCollectionsDirectory();

        //! @brief Calls a function and gets the message of the error that it throws
        //! @param function The function
        //! @return The message in English of the Sake::Error thrown by the function, or an empty string if the
        //! function does not throw
        juce::String getErrorMessage(std::function<void()> const& function);

        //! @brief Creates a section of a Markdown document with a text (without link)
        Ast::Section createSection(std::vector<juce::String> hierarchy, juce::String const& content);

        //! @brief Creates a chunk whose text is its content (without link)
        Chunk createChunk(juce::String const& id, juce::String const& content, juce::String const& section, juce::String const& document, juce::String const& collection = {});

        //! @brief Gets the identifiers of chunks
        juce::StringArray getIds(std::vector<Chunk> const& chunks);

        //! @brief Gets the identifiers of the chunks of search results
        juce::StringArray getIds(std::vector<Rag::Result> const& results);

        //! @brief Gets the text of an MCP tool response
        juce::String getText(nlohmann::json const& response);

        //! @brief Gets the identifiers listed in a search_docs response
        std::vector<std::string> getIdsFromSearch(nlohmann::json const& response);

        //! @brief Gets the files of the RAG models used by the tests
        //! @details The files are defined by the environment variables SAKE_EMBEDDING_MODEL and SAKE_RERANKER_MODEL,
        //! or are the default models of Sake.
        //! @return The embedding model file and the reranker model file, or nothing if one of them does not exist
        std::optional<std::pair<juce::File, juce::File>> getModelFiles();

        //! @brief The RAG models used by the tests
        struct ModelBackends
        {
            std::unique_ptr<Rag::Embedder> embedder; //!< The embedding model
            std::unique_ptr<Rag::Reranker> reranker; //!< The reranker model
        };

        //! @brief Loads the RAG models used by the tests (the default models loaded from their files)
        //! @details The files can be elsewhere than in the directory of the models of Sake, so the models are loaded
        //! directly from the files.
        //! @param files The embedding model file and the reranker model file
        //! @return The models
        //! @throws Error if a model cannot be loaded
        ModelBackends loadModelBackends(std::pair<juce::File, juce::File> const& files);

        //! @brief Gets the RAG models loaded once and shared by the tests
        //! @details If the models are not available, a message is logged by the test (the tests of the models are
        //! skipped). If the models cannot be loaded, the test fails.
        //! @param test The test that requires the models
        //! @return The models, or null if the models are not available
        ModelBackends* getModelBackends(juce::UnitTest& test);

        //! @brief A deterministic embedder for the tests that do not need the models
        //! @details A text is represented by the normalized counts of its lowercase words hashed into 64 dimensions,
        //! so that texts sharing words are close.
        class WordEmbedder
        : public Rag::Embedder
        {
        public:
            std::vector<float> computeEmbedding(juce::String const& text) override;
        };

        //! @brief A deterministic reranker for the tests that do not need the models
        //! @details The score is the proportion of the words of the query found in the document.
        class WordReranker
        : public Rag::Reranker
        {
        public:
            float computeScore(juce::String const& query, juce::String const& document) override;
        };

        //! @brief Gets the options of the searches for the test doubles (permissive thresholds, since the distances
        //! and the scores of WordEmbedder and WordReranker are not those of the models)
        Rag::SearchOptions getSearchOptions();

        //! @brief Runs the command line with the test doubles (WordEmbedder and WordReranker) and captures its
        //! standard and error outputs
        //! @param arguments The arguments (without the name of the executable)
        //! @param output The standard output
        //! @param errors The error output
        //! @param searchOptions The options of the searches (see getSearchOptions)
        //! @return The exit code
        int runCommandLine(juce::StringArray const& arguments, juce::String& output, juce::String& errors, Rag::SearchOptions const& searchOptions = getSearchOptions());
    } // namespace Tests
} // namespace Sake
