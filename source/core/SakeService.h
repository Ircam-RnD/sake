#pragma once

#include "SakeEvaluation.h"
#include "SakeModels.h"
#include "SakeSettings.h"
#include "SakeSources.h"

namespace Sake
{
    //! @brief The documentation service of the application: the MCP server and the documentation of the settings
    //! @details The service owns the dispatcher, the HTTP server, and the discovery file, and applies the settings: it
    //! restarts the server when the port or the origins change, and loads the documentation on a background thread, so
    //! that the server keeps answering. The documentation is made of the collections of the local directories of the
    //! settings, of the repository (the installed release), of the application (the collections shipped with it), and
    //! of the caches of the MCP sources (the first collection of an identifier is kept). Each enabled collection has its own index: when a collection is enabled
    //! or changes, only its chunks are embedded (the embeddings of the cache are not computed again), while the other
    //! collections remain searchable, and a disabled collection is removed immediately. The models are loaded once
    //! (again only if they were not installed or could not be loaded), and the operations in progress are aborted when the settings change
    //! again. The local directories are watched, and loaded again when their files change, like the configuration file
    //! of the MCP sources, whose sources are restarted when it changes. The methods must be called from a single thread
    //! (for instance the message thread), except evaluate, and the listener is called from any thread.
    class Service final
    {
    public:
        //! @brief The state of the documentation
        // clang-format off
        enum class State
        {
              loading            //!< The collections and the models are being loaded or the chunks indexed
            , ready              //!< The documentation can be searched (it can be empty if no collection is enabled)
            , modelsNotInstalled //!< The default models are not installed (the documentation can be loaded but not searched)
            , failed             //!< The models cannot be loaded or a collection cannot be indexed
        };

        //! @brief The state of a collection
        enum class CollectionState
        {
              disabled    //!< The collection is not enabled
            , waiting     //!< The collection is enabled but cannot be indexed yet (the models are being loaded or are not installed)
            , indexing    //!< The chunks of the collection are being embedded (the previous index, if any, is searched)
            , ready       //!< The collection is indexed and searched
            , failed      //!< The collection cannot be indexed
        };
        // clang-format on

        //! @brief Where a collection comes from
        // clang-format off
        enum class CollectionOrigin
        {
              repository  //!< The installed release of the documentation repository
            , directory   //!< A local directory of the settings
            , application //!< The collections shipped with the application
            , source      //!< The cache of an MCP source
        };
        // clang-format on

        //! @brief The status of a collection
        struct CollectionStatus
        {
            juce::String id;                                        //!< The identifier of the collection
            CollectionState state = CollectionState::disabled;      //!< The state of the collection
            juce::String message;                                   //!< The reason of the failure (CollectionState::failed)
            CollectionOrigin origin = CollectionOrigin::repository; //!< Where the collection comes from
        };

        //! @brief The status of the service
        struct Status
        {
            State state = State::loading;                   //!< The state of the documentation
            juce::String message;                           //!< The reason of the failure (State::failed)
            size_t numChunks = 0_z;                         //!< The number of chunks of the enabled collections
            juce::String url;                               //!< The URL of the MCP endpoint (empty if the server does not listen)
            juce::String serverError;                       //!< The reason why the server does not listen (for instance an unavailable port)
            juce::StringArray warnings;                     //!< The errors of the parts of the documentation that are ignored (collections, links, images, sources)
            std::vector<CollectionStatus> collections;      //!< The states of the collections of the documentation
            juce::StringArray directoriesWithoutCollection; //!< The local directories of the settings that give no collection (moved, deleted, or whose collections cannot be loaded), so that they can be dereferenced
            std::vector<Sources::Status> sources;           //!< The states of the MCP sources

            //! @brief Gets a description of the state of the documentation for the user
            juce::String getDescription() const;
            //! @brief Gets the status of a collection (disabled if it is not found)
            CollectionStatus getCollectionStatus(juce::String const& id) const;
        };

        //! @brief The function that loads the models
        //! @details It returns null if the default models are not installed, and throws an Error if the models cannot
        //! be loaded.
        using BackendsFactory = std::function<std::unique_ptr<Models::Backends>(std::function<bool()> const& shouldAbort)>;

        //! @brief The function that creates the cache of the embeddings of the models (null for no cache)
        using CacheFactory = std::function<std::shared_ptr<Rag::EmbeddingCache>()>;

        //! @brief The options of the service
        //! @details Only the discovery file and the models are those of the application by default, so that the tests
        //! never use the repository, the sources, or the cache of the data directory (see createDefaultOptions).
        struct Options
        {
            juce::File discoveryFile = Server::getDiscoveryFile();  //!< The discovery file written while the server listens (none if invalid)
            BackendsFactory createBackends = createDefaultBackends; //!< The function that loads the models
            Rag::SearchOptions searchOptions;                       //!< The options of the searches and of the evaluations (the default parameters of the retrieval)
            std::function<juce::File()> getRepositoryDirectory;     //!< The function that gets the directory of the repository (none if null or invalid)
            juce::File applicationCollectionsDirectory;             //!< The directory of the collections shipped with the application (none if invalid)
            juce::File sourcesFile;                                 //!< The configuration file of the MCP sources (none if invalid)
            juce::File sourcesCacheDirectory;                       //!< The directory of the caches of the MCP sources
            CacheFactory createCache;                               //!< The function that creates the cache of the embeddings (none if null)
            int watchIntervalMs = 0;                                //!< The interval between two checks of the local directories, of the configuration file of the MCP sources, and of the executables of the stdio MCP sources (0 to disable the watching)
            int sourcesRetryIntervalMs = 30000;                     //!< The interval between the attempts to connect to a Streamable HTTP MCP source
        };

        //! @brief Gets the options of the application: the repository of a function, the collections shipped with the
        //! application, the MCP sources and the cache of the embeddings of the data directory, and the watching of the
        //! local directories
        //! @param getRepositoryDirectory The function that gets the directory of the repository
        static Options createDefaultOptions(std::function<juce::File()> getRepositoryDirectory);

        //! @brief Gets the directory of the collections shipped with the application (Collections, in the resources of
        //! the bundle on macOS, next to the executable elsewhere)
        static juce::File getApplicationCollectionsDirectory();

        //! @brief Loads the default models, or returns null if they are not installed
        static std::unique_ptr<Models::Backends> createDefaultBackends(std::function<bool()> const& shouldAbort);

        //! @brief Creates the cache of the embeddings in the data directory (keyed by the file of the embedding model)
        static std::shared_ptr<Rag::EmbeddingCache> createDefaultCache();

        //! @brief Creates the service with the default options (the settings must be set to start the server)
        Service();
        //! @brief Creates the service (the settings must be set to start the server)
        //! @param options The options
        explicit Service(Options options);
        //! @brief Aborts the operations in progress and stops the server
        ~Service();

        //! @brief Applies settings
        //! @details The server is restarted if the port or the origins change (or if it does not listen), and the
        //! documentation is loaded again in the background if the directories, the enabled collections, the models,
        //! or the length of the chunks change (or the first time). The other options of the searches apply
        //! immediately.
        //! @param settings The settings
        void setSettings(Settings const& settings);
        //! @brief Loads the documentation again in the background (for instance once the models are installed or a new
        //! release of the repository is installed)
        void reload();
        //! @brief Reads the configuration of the MCP sources again and restarts their synchronization
        //! @details The configuration is also read again when its file changes, if the watching is enabled (see
        //! Options::watchIntervalMs).
        void reloadSources();
        //! @brief Synchronizes the MCP sources now (in the background)
        void synchronizeSources();
        //! @brief Gets the settings
        Settings getSettings() const;

        //! @brief Gets the status of the service
        Status getStatus() const;
        //! @brief Gets the collections of the documentation, enabled or not (once they are loaded)
        std::vector<Collection> getCollections() const;
        //! @brief Gets the engine of the documentation (null if the models are not loaded)
        //! @details The engine is shared, so that it can be used while the settings change (for instance by the
        //! search tester).
        std::shared_ptr<Rag::Engine> getEngine() const;
        //! @brief Evaluates the judged queries of a collection (its queries.json file) with the models of the
        //! documentation
        //! @details The collection is indexed apart from the documentation, with the other collections that its
        //! queries reference, so that the results do not depend on the enabled collections and that a collection can
        //! be evaluated even if it is not enabled. The models already loaded are shared with the documentation: their
        //! calls are serialized with those of the server, which keeps answering. The method can be called from any
        //! thread.
        //! @param collectionId The identifier of a collection of the documentation
        //! @param shouldAbort The function that returns whether the evaluation must be aborted (can be null)
        //! @return The report, whose name is the title of the collection
        //! @throws Error if the models are not loaded, if the collection is not found, if its queries.json file is not
        //! valid or has no query, or if the evaluation fails or is aborted
        Evaluation::Report evaluate(juce::String const& collectionId, std::function<bool()> const& shouldAbort) const;

        //! @brief Gets the options of the searches and of the evaluations (see Options::searchOptions)
        Rag::SearchOptions const& getSearchOptions() const noexcept;
        //! @brief Gets the dispatcher of the MCP messages
        Mcp::Dispatcher& getDispatcher();

        //! @brief Sets the function called when the status changes (from any thread)
        //! @details Once the function returns, the previous listener is not called anymore (so that it can be deleted).
        void setListener(std::function<void()> listener);

        //! @brief Waits for the end of the background operations (the loadings requested before the call)
        void waitUntilIdle();

    private:
        struct Index;

        //! @brief Restarts the server with the port and the origins of the settings
        void restartServer(Settings const& settings);
        //! @brief Requests the loading of the documentation of settings (the loading in progress is aborted)
        void requestLoading(Settings const& settings);
        //! @brief Loads the documentation of the settings requested (on the thread of the worker)
        void runWorker();
        //! @brief Loads the documentation of settings (on the thread of the worker)
        void load(Settings const& settings);
        //! @brief Loads the collections of the local directories, of the repository, and of the sources
        Outcome<std::vector<Collection>> loadCollections(Settings const& settings) const;
        //! @brief Watches the local directories of the settings and the configuration file of the MCP sources (on the
        //! thread of the watcher)
        void runWatcher();
        //! @brief Gets the content of the configuration file of the MCP sources (empty if it does not exist)
        juce::String readSourcesFile() const;
        //! @brief Changes the status and calls the listener
        void updateStatus(std::function<void(Status&)> const& update);
        //! @brief Calls the listener
        void notifyListener();

        Options const mOptions;
        Mcp::Dispatcher mDispatcher;
        std::unique_ptr<Server::HttpServer> mServer;
        std::unique_ptr<Server::DiscoveryFile> mDiscovery;

        mutable std::mutex mMutex;
        bool mHasSettings = false;
        Settings mSettings;
        Status mStatus;
        std::vector<Collection> mCollections;
        std::shared_ptr<Index> mIndex;
        std::mutex mListenerMutex;
        std::function<void()> mListener;

        std::mutex mReloadMutex;          //!< Serializes the reloadings of the sources (the message thread and the watcher)
        bool mAreSourcesStopped = false;  //!< Whether the sources are stopped for good (the service is deleted)
        juce::String mSourcesFileContent; //!< The content of the configuration file of the sources that is applied
        mutable std::mutex mSourcesMutex;
        std::unique_ptr<Sources::Manager> mSources;
        std::vector<Sources::Source> mSourcesList;
        juce::StringArray mSourcesErrors;

        std::mutex mWorkerMutex;
        std::condition_variable mWorkerCondition;
        std::optional<Settings> mRequestedSettings;
        bool mIsLoading = false;
        bool mShouldStop = false;
        std::atomic<bool> mShouldAbort{false};
        std::thread mWorker;
        std::thread mWatcher;
    };
} // namespace Sake
