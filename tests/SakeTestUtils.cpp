#include "SakeTestUtils.h"
#include <SakeCli.h>
#include <SakeLlama.h>
#include <SakeModels.h>
#include <iostream>
#include <sstream>

namespace
{
    juce::StringArray getWords(juce::String const& text)
    {
        juce::String normalized;
        for(auto const character : text.toLowerCase())
        {
            normalized << (juce::CharacterFunctions::isLetterOrDigit(character) ? juce::String::charToString(character) : juce::String(" "));
        }
        return juce::StringArray::fromTokens(normalized, " ", "");
    }
} // namespace

juce::File Sake::Tests::getResourcesDirectory()
{
    return juce::File(SAKE_TESTS_RESOURCES_DIRECTORY);
}

juce::File Sake::Tests::getApplicationCollectionsDirectory()
{
    return juce::File(SAKE_APPLICATION_COLLECTIONS_DIRECTORY);
}

juce::String Sake::Tests::getErrorMessage(std::function<void()> const& function)
{
    try
    {
        function();
    }
    catch(Error const& error)
    {
        return juce::String::fromUTF8(error.what());
    }
    return {};
}

Sake::Ast::Section Sake::Tests::createSection(std::vector<juce::String> hierarchy, juce::String const& content)
{
    Ast::Section section;
    section.hierarchy = std::move(hierarchy);
    section.spans.push_back({content, content, {}});
    return section;
}

Sake::Chunk Sake::Tests::createChunk(juce::String const& id, juce::String const& content, juce::String const& section, juce::String const& document, juce::String const& collection)
{
    Chunk chunk;
    chunk.id = id;
    chunk.content = content;
    chunk.text = content;
    chunk.section = section;
    chunk.document = document;
    chunk.collection = collection;
    return chunk;
}

juce::StringArray Sake::Tests::getIds(std::vector<Chunk> const& chunks)
{
    juce::StringArray ids;
    for(auto const& chunk : chunks)
    {
        ids.add(chunk.id);
    }
    return ids;
}

juce::StringArray Sake::Tests::getIds(std::vector<Rag::Result> const& results)
{
    juce::StringArray ids;
    for(auto const& result : results)
    {
        ids.add(result.chunk.id);
    }
    return ids;
}

juce::String Sake::Tests::getText(nlohmann::json const& response)
{
    if(!response.contains("content") || !response.at("content").is_array() || response.at("content").empty())
    {
        return {};
    }
    return juce::String::fromUTF8(response.at("content").at(0).value("text", std::string{}).c_str());
}

std::vector<std::string> Sake::Tests::getIdsFromSearch(nlohmann::json const& response)
{
    std::vector<std::string> ids;
    for(auto const& line : juce::StringArray::fromLines(getText(response)))
    {
        if(line.startsWith("ID: "))
        {
            ids.push_back(line.fromFirstOccurrenceOf("ID: ", false, false).trim().toStdString());
        }
    }
    return ids;
}

std::optional<std::pair<juce::File, juce::File>> Sake::Tests::getModelFiles()
{
    auto const getFile = [](char const* variable, juce::File const& defaultFile)
    {
        auto const path = juce::SystemStats::getEnvironmentVariable(variable, {});
        return path.isNotEmpty() && juce::File::isAbsolutePath(path) ? juce::File(path) : defaultFile;
    };
    auto const embeddingModelFile = getFile("SAKE_EMBEDDING_MODEL", Models::getDefaultEmbeddingModelFile());
    auto const rerankerModelFile = getFile("SAKE_RERANKER_MODEL", Models::getDefaultRerankerModelFile());
    if(!embeddingModelFile.existsAsFile() || !rerankerModelFile.existsAsFile())
    {
        return {};
    }
    return std::make_pair(embeddingModelFile, rerankerModelFile);
}

Sake::Tests::ModelBackends Sake::Tests::loadModelBackends(std::pair<juce::File, juce::File> const& files)
{
    return {std::make_unique<Llama::Embedder>(files.first), std::make_unique<Llama::Reranker>(files.second)};
}

Sake::Tests::ModelBackends* Sake::Tests::getModelBackends(juce::UnitTest& test)
{
    static juce::String error;
    static auto backends = []() -> std::unique_ptr<ModelBackends>
    {
        auto const files = getModelFiles();
        if(!files.has_value())
        {
            return nullptr;
        }
        std::unique_ptr<ModelBackends> instance;
        error = getErrorMessage([&]()
                                {
                                    instance = std::make_unique<ModelBackends>(loadModelBackends(*files));
                                });
        return instance;
    }();
    if(backends == nullptr)
    {
        if(error.isNotEmpty())
        {
            test.expect(false, error);
        }
        else
        {
            test.logMessage("The RAG models are not available: the tests of the models are skipped (set SAKE_EMBEDDING_MODEL and SAKE_RERANKER_MODEL to the GGUF files).");
        }
    }
    return backends.get();
}

std::vector<float> Sake::Tests::WordEmbedder::computeEmbedding(juce::String const& text)
{
    static auto constexpr numDimensions = 64_z;
    std::vector<float> embedding(numDimensions, 0.0f);
    for(auto const& word : getWords(text))
    {
        embedding.at(static_cast<size_t>(word.hashCode64()) % numDimensions) += 1.0f;
    }
    auto const norm = std::sqrt(std::inner_product(embedding.cbegin(), embedding.cend(), embedding.cbegin(), 0.0f));
    if(norm <= 0.0f)
    {
        return {};
    }
    for(auto& value : embedding)
    {
        value /= norm;
    }
    return embedding;
}

float Sake::Tests::WordReranker::computeScore(juce::String const& query, juce::String const& document)
{
    auto const queryWords = getWords(query);
    auto const documentWords = getWords(document);
    if(queryWords.isEmpty())
    {
        return 0.0f;
    }
    auto const numFound = std::count_if(queryWords.begin(), queryWords.end(), [&](auto const& word)
                                        {
                                            return documentWords.contains(word);
                                        });
    return static_cast<float>(numFound) / static_cast<float>(queryWords.size());
}

Sake::Rag::SearchOptions Sake::Tests::getSearchOptions()
{
    return {.minScore = 0.01f, .maxDistance = 2.0f};
}

int Sake::Tests::runCommandLine(juce::StringArray const& arguments, juce::String& output, juce::String& errors, Rag::SearchOptions const& searchOptions)
{
    std::ostringstream outputStream;
    std::ostringstream errorStream;
    auto* const previousOutput = std::cout.rdbuf(outputStream.rdbuf());
    auto* const previousErrors = std::cerr.rdbuf(errorStream.rdbuf());
    Sake::Cli::RunOptions runOptions;
    runOptions.createBackends = []()
    {
        return std::make_unique<Sake::Models::Backends>(std::make_unique<WordEmbedder>(), std::make_unique<WordReranker>());
    };
    runOptions.searchOptions = searchOptions;
    auto const result = Sake::Cli::run(arguments, runOptions);
    std::cout.rdbuf(previousOutput);
    std::cerr.rdbuf(previousErrors);
    output = juce::String::fromUTF8(outputStream.str().c_str());
    errors = juce::String::fromUTF8(errorStream.str().c_str());
    return result;
}
