#pragma once

#include "SakeResource.h"

namespace Sake
{
    namespace Rag
    {
        //! @brief Computes the embeddings of texts
        //! @details The implementations do not have to be thread-safe: the engine serializes the calls.
        class Embedder
        {
        public:
            virtual ~Embedder() = default;

            //! @brief Computes the normalized embedding of a text
            //! @param text The text
            //! @return The embedding (with a unit length), or an empty vector if the text cannot be embedded (for
            //! instance an empty text)
            //! @throws Error if the backend fails (for instance an unreachable server)
            virtual std::vector<float> computeEmbedding(juce::String const& text) = 0;
        };

        //! @brief Computes the relevance of documents for queries
        //! @details The implementations do not have to be thread-safe: the engine serializes the calls.
        class Reranker
        {
        public:
            virtual ~Reranker() = default;

            //! @brief Computes the relevance of a document for a query
            //! @param query The query
            //! @param document The text of the document
            //! @return The relevance between 0 and 1
            //! @throws Error if the backend fails (for instance an unreachable server)
            virtual float computeScore(juce::String const& query, juce::String const& document) = 0;
        };

        //! @brief The parameters of the retrieval, calibrated for the default models (bge-m3-Q4_K_M.gguf and
        //! bge-reranker-v2-m3-Q4_K_M.gguf)
        //! @details They are not configurable for now: the application and the command line use them, and only the
        //! tests search with other options (for instance permissive thresholds for the test doubles of the models).
        static constexpr size_t defaultMaxChunks = 10_z;     //!< The maximum number of chunks returned by a search
        static constexpr float defaultMinScore = 0.01f;      //!< The minimum reranker score of the returned chunks
        static constexpr float defaultMaxDistance = 0.6f;    //!< The maximum embedding distance of the candidates
        static constexpr size_t defaultNumCandidates = 30_z; //!< The maximum number of candidates retrieved from the index
        static constexpr int defaultMaxChunkLength = 1200;   //!< The maximum number of characters of a chunk of a document

        //! @brief The options of a search (the default parameters of the retrieval by default)
        struct SearchOptions
        {
            size_t maxChunks = defaultMaxChunks;         //!< The maximum number of chunks
            float minScore = defaultMinScore;            //!< The minimum reranker score of the chunks
            float maxDistance = defaultMaxDistance;      //!< The maximum embedding distance (1 - cosine similarity) of the candidates
            size_t numCandidates = defaultNumCandidates; //!< The maximum number of candidates retrieved from the index

            //! @brief Converts search options to JSON (for the reports)
            friend void to_json(nlohmann::json& json, SearchOptions const& options);
        };

        //! @brief The stage of a search at which a chunk is accepted or rejected
        //! @details The stages are sorted from the last one (accepted) to the first one (the vector search), and each
        //! rejection is named after the option of the search that rejects the chunk (see SearchOptions).
        // clang-format off
        enum class Stage
        {
              accepted                //!< The chunk is returned by the search
            , rejectedByMaxChunks     //!< The chunk passes the thresholds but exceeds the maximum number of chunks
            , rejectedByMinScore      //!< The reranker score of the chunk is below the minimum score
            , rejectedByMaxDistance   //!< The chunk is a candidate of the vector search but its distance exceeds the maximum distance
            , rejectedByNumCandidates //!< The chunk is not among the nearest candidates of the vector search (nor adjacent to a kept candidate)
        };
        // clang-format on

        //! @brief Gets a short description of a stage (for the reports)
        juce::String toString(Stage stage);

        //! @brief A chunk returned by a search
        struct Result
        {
            Chunk chunk;        //!< The chunk
            float score = 0.0f; //!< The reranker score of the chunk (its relevance between 0 and 1)
        };

        //! @brief The diagnostic of a chunk for a search
        struct Diagnostic
        {
            Chunk chunk;                                  //!< The chunk
            float score = 0.0f;                           //!< The reranker score of the chunk
            float distance = 0.0f;                        //!< The embedding distance (1 - cosine similarity) between the query and the chunk
            Stage stage = Stage::rejectedByNumCandidates; //!< The stage at which the chunk is accepted or rejected
            size_t rank = 0_z;                            //!< The rank of the chunk (from 1) if it is accepted, 0 otherwise
        };

        //! @brief Sorts the diagnostics of a search for a report
        //! @details The accepted chunks come first, sorted by rank, followed by the rejected chunks, sorted by stage
        //! (from the closest to be accepted), then by decreasing score and increasing distance.
        //! @param diagnostics The diagnostics (see Engine::searchWithDiagnostics)
        //! @return The sorted diagnostics
        std::vector<Diagnostic> sortDiagnostics(std::vector<Diagnostic> diagnostics);

        //! @brief The cache of the embeddings of the chunks, stored in a file
        //! @details The embeddings are keyed by a hash (SHA-256) of the embedded text, so that a chunk whose text does
        //! not change is not embedded again (for instance when a collection is enabled again or updated). A cache must
        //! only be used with a single embedding model. The entries that have not been used for 90 days are removed
        //! when the cache is saved. The methods are thread-safe.
        class EmbeddingCache final
        {
        public:
            //! @brief Creates a cache and loads its file (an invalid or missing file gives an empty cache)
            //! @param file The file of the cache
            explicit EmbeddingCache(juce::File file);
            ~EmbeddingCache() = default;

            //! @brief Gets the embedding of a text (and marks it as used)
            //! @return The embedding, or an empty vector if the text is not in the cache
            std::vector<float> get(juce::String const& text);
            //! @brief Sets the embedding of a text
            void set(juce::String const& text, std::vector<float> const& embedding);
            //! @brief Gets the number of embeddings of the cache
            size_t size() const;
            //! @brief Saves the cache in its file if it has changed
            //! @throws Error if the file cannot be written
            void save();
            //! @brief Gets the file of the cache of an embedding model (in the Cache directory of the data directory)
            //! @param modelKey A text that identifies the embedding model (for instance its file and its size)
            static juce::File getFile(juce::String const& modelKey);

        private:
            //! @brief An embedding with the day of its last use (days since 1970)
            struct Entry
            {
                std::vector<float> embedding;
                uint32_t day = 0u;
            };

            juce::File const mFile;
            mutable std::mutex mMutex;
            std::map<juce::String, Entry> mEntries;
            bool mHasChanged = false;
        };

        //! @brief The engine that indexes the chunks and retrieves the relevant ones
        //! @details The chunks are retrieved with the embedding model and the HNSW indexes of their collections (one
        //! per collection, so that a collection can be added or removed without indexing the others again), whose
        //! candidates are merged by distance, then sorted with the reranker model. The collection of a chunk is the
        //! first segment of its URI (sake://<collection>/...). The models are given to the constructor and never
        //! change (the indexes are computed with the embedding model): another model requires another engine. The
        //! options of the searches are given to each search. The methods are thread-safe: the calls to the models are
        //! serialized, and a collection can be indexed while the others are searched (an index replaces the previous
        //! one once it is built). They throw an Error when an operation fails. The indexes (hnswlib) are hidden in the
        //! implementation, so that the users of the engine do not depend on hnswlib.
        class Engine final
        {
        public:
            //! @brief Creates an engine without index
            //! @param embedder The embedding model (it must outlive the engine)
            //! @param reranker The reranker model (it must outlive the engine)
            //! @param cache The cache of the embeddings of the chunks (can be null), saved after each indexation
            Engine(Embedder& embedder, Reranker& reranker, std::shared_ptr<EmbeddingCache> cache = nullptr);
            //! @brief Releases the indexes
            //! @details The destructor is defined (= default) in the implementation file, where the private
            //! implementation is complete, since std::unique_ptr cannot delete an incomplete type.
            ~Engine();

            //! @brief Computes the embeddings of chunks and builds the indexes of their collections
            //! @details The chunks whose text cannot be embedded are ignored. The indexes are built aside and replace
            //! the previous ones only if the indexation succeeds (otherwise no chunk is indexed).
            //! @param chunks The chunks to index (they replace the previous ones), whose identifiers are unique
            //! @param shouldAbort The function that returns whether the indexation must be aborted (can be null)
            //! @throws Error if a backend fails, if the indexation is aborted, if two chunks have the same identifier,
            //! or if no chunk can be indexed
            void setChunks(std::vector<Chunk> const& chunks, std::function<bool()> const& shouldAbort = nullptr);
            //! @brief Computes the embeddings of the chunks of a collection and builds its index
            //! @details The index replaces the previous index of the collection once it is built (the other
            //! collections can be searched in the meantime). The previous index is kept if the indexation fails.
            //! @param collectionId The identifier of the collection
            //! @param chunks The chunks of the collection (the index of the collection is removed if it is empty)
            //! @param shouldAbort The function that returns whether the indexation must be aborted (can be null)
            //! @throws Error if a backend fails, if the indexation is aborted, if two chunks have the same identifier,
            //! or if no chunk can be indexed
            void setCollection(juce::String const& collectionId, std::vector<Chunk> const& chunks, std::function<bool()> const& shouldAbort = nullptr);
            //! @brief Removes the index of a collection (nothing happens if it is not indexed)
            void removeCollection(juce::String const& collectionId);
            //! @brief Gets the identifiers of the indexed collections
            juce::StringArray getCollections() const;
            //! @brief Gets the identifier of the collection of a chunk (the first segment of its URI, empty if the
            //! URI does not have the scheme sake://)
            static juce::String getCollectionId(Chunk const& chunk);
            //! @brief Whether chunks are indexed
            bool isIndexed() const;

            //! @brief Retrieves the chunks relevant to a query
            //! @param query The query
            //! @param options The options of the search
            //! @return The chunks sorted by relevance with their scores (none if no chunk is indexed)
            //! @throws Error if a backend fails
            std::vector<Result> search(juce::String const& query, SearchOptions const& options);

            //! @brief Retrieves the chunks relevant to a query and explains how the chunks are ranked
            //! @details The search is the same as search. The diagnostics cover the candidates of the vector search (the
            //! nearest chunks and the adjacent chunks that are kept) and the selected chunks: each diagnostic gives the
            //! distance of the chunk, its reranker score (computed even if the chunk is rejected before the reranking),
            //! and the stage at which it is accepted or rejected, so that the evaluation can tell why an expected chunk
            //! is not returned. The number of additional scores is limited by the number of candidates and of selected
            //! chunks.
            //! @param query The query
            //! @param options The options of the search
            //! @param selector The function that selects the other chunks to diagnose (can be null)
            //! @return The diagnostics in the order of the index (the accepted chunks are those with the stage accepted,
            //! ranked by their rank)
            //! @throws Error if a backend fails
            std::vector<Diagnostic> searchWithDiagnostics(juce::String const& query, SearchOptions const& options, std::function<bool(Chunk const&)> const& selector);

        private:
            //! @brief The index of the chunks of a collection (immutable once it is built, and shared with the searches
            //! in progress)
            struct Index;

            //! @brief Builds the index of the chunks of a collection, without changing the indexes of the engine
            //! @return The index, or null if the chunks are empty
            std::shared_ptr<Index const> createIndex(juce::String const& collectionId, std::vector<Chunk> const& chunks, std::function<bool()> const& shouldAbort);
            //! @brief Searches the chunks, and gets the diagnostics of the accepted chunks, and of the rejected
            //! candidates and selected chunks if they are included (see searchWithDiagnostics)
            std::vector<Diagnostic> searchIndexes(juce::String const& query, SearchOptions const& options, std::function<bool(Chunk const&)> const& selector, bool includeRejected);
            //! @brief Computes the embedding of a text (the calls to the models are serialized)
            std::vector<float> computeEmbedding(juce::String const& text);
            //! @brief Computes the score of a document for a query (the calls to the models are serialized)
            float computeScore(juce::String const& query, juce::String const& document);

            Embedder& mEmbedder;
            Reranker& mReranker;
            std::shared_ptr<EmbeddingCache> const mCache;
            std::mutex mModelMutex;
            mutable std::mutex mMutex;
            std::vector<std::shared_ptr<Index const>> mIndexes;
        };
    } // namespace Rag
} // namespace Sake
