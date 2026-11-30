#pragma once

#include "SakeRag.h"

namespace Sake
{
    namespace Llama
    {
        //! @brief Gets the file where the message of an abort of llama.cpp is recorded (abort.txt in the data directory)
        //! @details The aborts of llama.cpp (GGML_ABORT) terminate the process and cannot be caught: their message is
        //! recorded in this file just before the process ends, so that it can be reported at the next launch (the file
        //! is then removed by the caller).
        juce::File getAbortFile();

        //! @brief An embedder that runs a GGUF model in-process with llama.cpp
        //! @details The llama.cpp objects are hidden in the implementation, so that the users of the embedder do not
        //! depend on llama.cpp.
        class Embedder final
        : public Rag::Embedder
        {
        public:
            //! @brief Loads an embedding model
            //! @param file The GGUF file of the model
            //! @param shouldAbort The function that returns whether the loading must be aborted (can be null)
            //! @throws Error if the model cannot be loaded or if the loading is aborted
            explicit Embedder(juce::File const& file, std::function<bool()> shouldAbort = nullptr);
            //! @brief Releases the model
            //! @details The destructor is defined (= default) in the implementation file, where the private
            //! implementation is complete, since std::unique_ptr cannot delete an incomplete type.
            ~Embedder() override;

            // Rag::Embedder
            std::vector<float> computeEmbedding(juce::String const& text) override;

        private:
            struct Impl;
            std::unique_ptr<Impl> mImpl;
        };

        //! @brief A reranker that runs a GGUF model (with a rank pooling) in-process with llama.cpp
        //! @details The llama.cpp objects are hidden in the implementation, so that the users of the reranker do not
        //! depend on llama.cpp.
        class Reranker final
        : public Rag::Reranker
        {
        public:
            //! @brief Loads a reranker model
            //! @param file The GGUF file of the model
            //! @param shouldAbort The function that returns whether the loading must be aborted (can be null)
            //! @throws Error if the model cannot be loaded or if the loading is aborted
            explicit Reranker(juce::File const& file, std::function<bool()> shouldAbort = nullptr);
            //! @brief Releases the model
            //! @details The destructor is defined (= default) in the implementation file, where the private
            //! implementation is complete, since std::unique_ptr cannot delete an incomplete type.
            ~Reranker() override;

            // Rag::Reranker
            float computeScore(juce::String const& query, juce::String const& document) override;

        private:
            struct Impl;
            std::unique_ptr<Impl> mImpl;
        };
    } // namespace Llama
} // namespace Sake
