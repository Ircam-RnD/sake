#pragma once

#include "SakeCollection.h"
#include "SakeImages.h"
#include "SakeRag.h"

namespace Sake
{
    namespace Mcp
    {
        //! @brief The error codes of the JSON-RPC protocol and of MCP
        namespace ErrorCode
        {
            static auto constexpr parseError = -32700;
            static auto constexpr invalidRequest = -32600;
            static auto constexpr methodNotFound = -32601;
            static auto constexpr invalidParams = -32602;
            static auto constexpr internalError = -32603;
            static auto constexpr resourceNotFound = -32002;
        } // namespace ErrorCode

        //! @brief Creates a JSON-RPC error response
        //! @param id The identifier of the request (null if it is unknown)
        //! @param code The error code
        //! @param message The message
        //! @return The response
        nlohmann::json createErrorResponse(nlohmann::json const& id, int code, std::string const& message);

        //! @brief Handles the JSON-RPC messages of the MCP protocol, independently of the transport
        //! @details The dispatcher answers initialize, ping, tools/list, tools/call (search_docs with the engine, and
        //! load_docs with the chunks of the collections, with their images on demand), resources/list (the documents
        //! of the collections), resources/read (the resources of the collections: documents, images, and sounds), and
        //! resources/templates/list, and ignores the notifications and the responses of the client. The methods are
        //! thread-safe, and no exception escapes handleMessage: the failures are answered with the JSON-RPC error
        //! -32603 (Internal error) and logged.
        class Dispatcher final
        {
        public:
            Dispatcher() = default;
            ~Dispatcher() = default;

            //! @brief Sets the enabled collections
            //! @details Their documents are listed as resources (and their media files can be read as resources),
            //! their chunks are loaded by load_docs, and their titles are given in the instructions.
            //! @param collections The collections
            void setCollections(std::vector<Collection> const& collections);

            //! @brief Sets the engine that searches the chunks of the enabled collections (search_docs)
            //! @details The engine is shared with the requests in progress, so that it can be replaced at any time.
            //! @param engine The engine, or null if the models are not loaded
            void setEngine(std::shared_ptr<Rag::Engine> engine);

            //! @brief Sets the options of the searches (the options of the profile of the models of the engine)
            //! @details The maximum number of chunks is replaced by the argument of search_docs.
            //! @param options The options
            void setSearchOptions(Rag::SearchOptions const& options);

            //! @brief Sets the limits of the images returned as data by load_docs
            //! @param limits The limits
            void setImageLimits(Images::Limits const& limits);

            //! @brief Sets the enabled collections that are being indexed
            //! @details search_docs searches the collections already indexed and tells the model which collections are
            //! not searched yet. If no collection is indexed yet, it answers with an error (instead of waiting for the
            //! end of the indexation). The status reports these collections as indexing.
            //! @param collectionIds The identifiers of the collections being indexed
            void setIndexingCollections(juce::StringArray const& collectionIds);

            //! @brief Gets the instructions for the model (the instructions of the initialize result)
            //! @details The clients read them once per connection: they list the collections enabled at connection
            //! time, and say that search_docs searches the collections enabled when it is called.
            juce::String getInstructions() const;

            //! @brief Gets the state of the server and of the enabled collections (GET /status)
            //! @return The version, whether the documentation can be searched, and the state of each collection
            //! (ready, indexing, or unavailable when the models are not loaded or the indexation failed)
            nlohmann::json getStatus() const;

            //! @brief Handles a JSON-RPC message
            //! @param message The message
            //! @return The response, or null if the message does not expect a response (a notification or a response
            //! of the client)
            nlohmann::json handleMessage(nlohmann::json const& message);

            //! @brief Handles a JSON-RPC message serialized in JSON
            //! @param message The message
            //! @return The serialized response (a parse error if the message is not valid JSON), or an empty string if
            //! the message does not expect a response
            std::string handleMessage(std::string const& message);

        private:
            //! @brief Gets the enabled collections (shared with the requests in progress)
            std::shared_ptr<std::vector<Collection> const> getCollections() const;
            //! @brief Gets the result of a request (throws a protocol error if the request is not valid)
            nlohmann::json getResult(nlohmann::json const& request);
            //! @brief Calls a tool (the invalid arguments are tool errors so that the model can correct them)
            nlohmann::json callTool(nlohmann::json const& params);
            //! @brief Searches the documentation (search_docs)
            nlohmann::json searchDocs(juce::String const& query, size_t maxNumDocuments) const;
            //! @brief Loads the chunks designated by identifiers (load_docs) with their images (none, links, or data)
            nlohmann::json loadDocs(std::vector<juce::String> const& ids, std::string const& mode) const;
            //! @brief Lists the documents of the enabled collections
            nlohmann::json listResources() const;
            //! @brief Reads a resource of an enabled collection
            nlohmann::json readResource(nlohmann::json const& params) const;

            juce::StringArray mIndexingCollections;
            mutable std::mutex mMutex;
            std::shared_ptr<std::vector<Collection> const> mCollections = std::make_shared<std::vector<Collection> const>();
            std::shared_ptr<Rag::Engine> mEngine;
            Rag::SearchOptions mSearchOptions;
            Images::Limits mImageLimits;
        };
    } // namespace Mcp
} // namespace Sake
