#include "SakeModels.h"
#include "SakeLlama.h"

juce::File Sake::Models::getDirectory()
{
    return getDataDirectory().getChildFile("Models");
}

juce::URL Sake::Models::getDefaultEmbeddingModelUrl()
{
    return juce::URL("https://huggingface.co/gpustack/bge-m3-GGUF/resolve/main/bge-m3-Q4_K_M.gguf");
}

juce::URL Sake::Models::getDefaultRerankerModelUrl()
{
    return juce::URL("https://huggingface.co/gpustack/bge-reranker-v2-m3-GGUF/resolve/main/bge-reranker-v2-m3-Q4_K_M.gguf");
}

juce::File Sake::Models::getDefaultEmbeddingModelFile()
{
    return getDirectory().getChildFile(getDefaultEmbeddingModelUrl().getFileName());
}

juce::File Sake::Models::getDefaultRerankerModelFile()
{
    return getDirectory().getChildFile(getDefaultRerankerModelUrl().getFileName());
}

Sake::Models::Backends::Backends(std::function<bool()> const& shouldAbort)
: mEmbedder(std::make_unique<Llama::Embedder>(getDefaultEmbeddingModelFile(), shouldAbort))
, mReranker(std::make_unique<Llama::Reranker>(getDefaultRerankerModelFile(), shouldAbort))
{
}

Sake::Models::Backends::Backends(std::unique_ptr<Rag::Embedder> embedder, std::unique_ptr<Rag::Reranker> reranker)
: mEmbedder(std::move(embedder))
, mReranker(std::move(reranker))
{
    if(mEmbedder == nullptr || mReranker == nullptr)
    {
        throw Error(juce::translate("The RAG engine requires an embedding model and a reranker model."));
    }
}

Sake::Rag::Embedder& Sake::Models::Backends::getEmbedder()
{
    return *mEmbedder;
}

Sake::Rag::Reranker& Sake::Models::Backends::getReranker()
{
    return *mReranker;
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class ModelsTest
: public juce::UnitTest
{
public:
    ModelsTest()
    : juce::UnitTest("Models", "Models")
    {
    }

    ~ModelsTest() override = default;

    void runTest() override
    {
        testBackends();
    }

private:
    void testBackends()
    {
        namespace Models = Sake::Models;
        beginTest("Backends");

        testCase("Given Models", [&]()
                 {
                     Models::Backends backends(std::make_unique<Sake::Tests::WordEmbedder>(), std::make_unique<Sake::Tests::WordReranker>());
                     expectWithinAbsoluteError(backends.getReranker().computeScore("spectrogram", "spectrogram"), 1.0f, 1e-6f);
                     auto const error = Sake::Tests::getErrorMessage([&]()
                                                                     {
                                                                         Models::Backends const missing(std::make_unique<Sake::Tests::WordEmbedder>(), nullptr);
                                                                     });
                     expect(error.contains("reranker model"), error);
                 });
        testCase("Missing Files", [&]()
                 {
                     // The files of the models must exist
                     auto const missingFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("missing", ".gguf");
                     auto const embedderError = Sake::Tests::getErrorMessage([&]()
                                                                             {
                                                                                 Sake::Llama::Embedder const embedder(missingFile);
                                                                             });
                     expect(embedderError.contains(missingFile.getFullPathName()), embedderError);
                     auto const rerankerError = Sake::Tests::getErrorMessage([&]()
                                                                             {
                                                                                 Sake::Llama::Reranker const reranker(missingFile);
                                                                             });
                     expect(rerankerError.contains(missingFile.getFullPathName()), rerankerError);
                 });
    }
};

static ModelsTest modelsTest;

#endif
