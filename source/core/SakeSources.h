#pragma once

#include "SakeProcess.h"

namespace Sake
{
    //! @brief The MCP servers whose resources feed collections (for instance the manual of Partiels)
    //! @details Sake is an MCP client: it reads the resources of the servers declared in mcp-sources.json (the format of
    //! Cursor and of llama-server --mcp-servers-config, with a collection field) with resources/list and
    //! resources/read, and writes them into a cache directory per server, which is a collection directory. A server
    //! that exposes a collection (a collection.json resource, for instance Partiels) gives the files of the collection:
    //! the resources whose URIs start with the URI of collection.json without its name, written at their paths
    //! (collection.json, queries.json, and the documents, the images, and the scripts of the documents directory).
    //! The text contents of the other servers become Markdown documents named after the titles of the resources (the
    //! JSON contents and the scripts in a code block). The cache keeps the resources searchable when the server is not
    //! running (for instance an application that is closed). The collection of the cache is independent of the other
    //! collections: its identifier (the collection of the source) must not be used by another collection.
    namespace Sources
    {
        //! @brief An MCP server whose resources feed a collection (an entry of mcp-sources.json)
        struct Source
        {
            juce::String name;                                //!< The name of the server (its key in the configuration)
            juce::String collection;                          //!< The identifier of the collection fed by the server
            juce::String command;                             //!< The command of a stdio server
            juce::StringArray arguments;                      //!< The arguments of the command
            std::map<juce::String, juce::String> environment; //!< The variables of the environment of the command
            juce::String url;                                 //!< The URL of a Streamable HTTP server (instead of a command)
            std::map<juce::String, juce::String> headers;     //!< The headers of the requests to a Streamable HTTP server

            bool operator==(Source const& rhs) const;
        };

        //! @brief Gets the configuration file of the sources (mcp-sources.json in the data directory)
        juce::File getConfigurationFile();
        //! @brief Gets the directory of the caches of the sources (Sources in the data directory)
        juce::File getCacheDirectory();
        //! @brief Gets the cache directory of a source
        juce::File getSourceDirectory(juce::File const& cacheDirectory, Source const& source);

        //! @brief Loads the sources of a configuration file
        //! @details The entries that are not valid (no collection, no command or URL) are ignored and reported.
        //! @param file The configuration file (no source if it does not exist)
        //! @return The sources, and the errors of the ignored entries
        //! @throws Error if the file cannot be parsed
        Outcome<std::vector<Source>> loadConfiguration(juce::File const& file);

        //! @brief Removes the caches of the sources that are not in a configuration file (for instance a server
        //! removed from the file)
        //! @details The entries of the file that are not valid keep their caches (an entry being edited), and the
        //! directories that are not caches (without collection.json or synchronization.json) are kept.
        //! @param file The configuration file (no source if it does not exist)
        //! @param cacheDirectory The directory of the caches of the sources
        //! @return The removed directories, and the errors of the directories that cannot be removed
        //! @throws Error if the file cannot be parsed (no cache is removed)
        Outcome<juce::Array<juce::File>> removeUnusedCaches(juce::File const& file, juce::File const& cacheDirectory);

        //! @brief Adds or replaces a source in a configuration file (the other entries and fields are kept)
        //! @throws Error if the file is not valid or cannot be written
        void setSource(juce::File const& file, Source const& source);
        //! @brief Removes a source from a configuration file (the other entries and fields are kept)
        //! @details Nothing is written if the file has no entry with this name. The service deletes the cache of the
        //! source when it reads the configuration again (see removeUnusedCaches).
        //! @param file The configuration file
        //! @param name The name of the source
        //! @throws Error if the file is not valid or cannot be written
        void removeSource(juce::File const& file, juce::String const& name);

        //! @brief A client of an MCP server, with the stdio transport (a process) or the Streamable HTTP transport
        //! @details The client is used by a single thread. The requests of a stdio server received while the client
        //! waits for a response are answered (ping) or rejected, and its notifications are ignored.
        class Client final
        {
        public:
            //! @brief Starts the server (stdio) and initializes the session
            //! @param source The source
            //! @param timeoutMs The timeout of the requests
            //! @throws Error if the server cannot be started or does not answer
            Client(Source const& source, int timeoutMs);
            ~Client();

            //! @brief Gets the title of the server (the title or the name of its information, or the name of the source)
            juce::String const& getTitle() const noexcept;
            //! @brief Sends a request and waits for its response
            //! @return The result of the response
            //! @throws Error if the server does not answer or answers with an error
            nlohmann::json request(std::string const& method, nlohmann::json const& params);
            //! @brief Whether the server is still available (the process of a stdio server is running)
            bool isAlive() const;

        private:
            //! @brief Sends a message and gets the response of a request (or nothing for a notification)
            nlohmann::json send(nlohmann::json const& message, bool isRequest);
            //! @brief Handles a message received from a stdio server that is not the expected response
            void handleMessage(nlohmann::json const& message);

            Source const mSource;
            int const mTimeoutMs;
            std::unique_ptr<Process> mProcess;
            juce::String mSessionId;
            juce::String mTitle;
            int mNextId = 1;
        };

        //! @brief Reads the resources of a server and writes them into the cache directory of the source
        //! @details The directory is replaced only if its files change. When the server exposes a collection, its files
        //! are written as they are (the text and the binary contents), except the identifier of its collection.json,
        //! which is the collection of the source. Otherwise, the text contents (text/markdown, text/plain, and JSON, in
        //! a code block) become the documents of the collection, named after the titles of the resources. The
        //! synchronization is recorded in the directory with the fingerprint of the source (its
        //! configuration and the modification time of its executable), so that a stdio server is not started again
        //! while it does not change (see Manager).
        //! @param client The client of the server (initialized)
        //! @param source The source
        //! @param directory The cache directory of the source
        //! @return Whether the documents have changed
        //! @throws Error if the resources cannot be read (or the server exposes several collections, or a manifest that
        //! is not valid) or the directory cannot be written
        bool synchronize(Client& client, Source const& source, juce::File const& directory);

        //! @brief The state of a source
        struct Status
        {
            juce::String name;              //!< The name of the source
            juce::String collection;        //!< The identifier of the collection fed by the source
            bool isSynchronizing = false;   //!< Whether the cache is being synchronized
            juce::Time lastSynchronization; //!< The time of the last synchronization (0 if never)
            size_t numDocuments = 0_z;      //!< The number of documents of the cache
            juce::String error;             //!< The reason why the last attempt failed (empty if it succeeded)
        };

        //! @brief Synchronizes the caches of sources in the background
        //! @details Each source has a thread that synchronizes its cache. A stdio server (for instance an application
        //! such as Partiels) is started only to synchronize its cache, then stopped: when its cache does not match its
        //! fingerprint (a missing cache, a modified configuration, or an executable modified by an update, checked at
        //! the watch interval once it is stable), and on demand. A stdio server that fails is not started again until
        //! its fingerprint changes or a synchronization is requested. A Streamable HTTP server is synchronized at the
        //! start, periodically, and on demand, and tried again after the retry interval when it does not answer. The
        //! callbacks are called (from any thread) when a cache or a state changes.
        class Manager final
        {
        public:
            //! @brief Starts the synchronization of sources
            //! @param sources The sources
            //! @param cacheDirectory The directory of the caches
            //! @param onCacheChange The function called when a cache changes (the documents must be loaded again)
            //! @param onStatusChange The function called when a state changes
            //! @param retryIntervalMs The interval between the attempts to connect to a Streamable HTTP server that does
            //! not answer
            //! @param watchIntervalMs The interval between two checks of the executables of the stdio servers (0 to
            //! check them only at the start)
            Manager(std::vector<Source> sources, juce::File cacheDirectory, std::function<void()> onCacheChange, std::function<void()> onStatusChange, int retryIntervalMs = 30000, int watchIntervalMs = 0);
            //! @brief Stops the synchronization (the servers are stopped)
            ~Manager();

            //! @brief Gets the states of the sources
            std::vector<Status> getStatus() const;
            //! @brief Synchronizes the sources now (in the background)
            void synchronize();

        private:
            //! @brief Synchronizes a source until the manager is deleted (on the thread of the source)
            void run(size_t index);
            //! @brief Waits until the manager is deleted, a synchronization is requested, or the duration expires
            //! @param durationMs The maximum duration to wait (no limit if negative)
            //! @param numRequests The number of requests already handled, updated with the current one
            //! @return Whether the manager is deleted
            bool wait(int durationMs, size_t& numRequests);

            std::vector<Source> const mSources;
            juce::File const mCacheDirectory;
            std::function<void()> const mOnCacheChange;
            std::function<void()> const mOnStatusChange;
            int const mRetryIntervalMs;
            int const mWatchIntervalMs;
            mutable std::mutex mMutex;
            std::condition_variable mCondition;
            bool mShouldStop = false;
            size_t mNumRequests = 0_z;
            std::vector<Status> mStatus;
            std::vector<std::thread> mThreads;
        };
    } // namespace Sources
} // namespace Sake
