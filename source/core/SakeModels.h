#pragma once

#include "SakeRag.h"

namespace Sake
{
    namespace Models
    {
        //! @brief Gets the directory where the RAG models are stored
        juce::File getDirectory();
        //! @brief Gets the URL used to download the default embedding model
        juce::URL getDefaultEmbeddingModelUrl();
        //! @brief Gets the URL used to download the default reranker model
        juce::URL getDefaultRerankerModelUrl();
        //! @brief Gets the local file of the default embedding model
        juce::File getDefaultEmbeddingModelFile();
        //! @brief Gets the local file of the default reranker model
        juce::File getDefaultRerankerModelFile();

        //! @brief The embedding model and the reranker model
        //! @details The default models are run in-process with llama.cpp. The backends are given to the engines (see
        //! Rag::Engine), which they must outlive.
        class Backends final
        {
        public:
            //! @brief Loads the default models
            //! @param shouldAbort The function that returns whether the loading must be aborted (can be null)
            //! @throws Error if a model cannot be loaded or if the loading is aborted
            explicit Backends(std::function<bool()> const& shouldAbort = nullptr);

            //! @brief Uses models created elsewhere (for instance the test doubles of the tests)
            //! @param embedder The embedding model
            //! @param reranker The reranker model
            //! @throws Error if a model is null
            Backends(std::unique_ptr<Rag::Embedder> embedder, std::unique_ptr<Rag::Reranker> reranker);
            ~Backends() = default;

            //! @brief Gets the embedding model
            Rag::Embedder& getEmbedder();
            //! @brief Gets the reranker model
            Rag::Reranker& getReranker();

        private:
            std::unique_ptr<Rag::Embedder> mEmbedder;
            std::unique_ptr<Rag::Reranker> mReranker;
        };
    } // namespace Models
} // namespace Sake
