#include "SakeService.h"
#include <juce_cryptography/juce_cryptography.h>

namespace
{
    // A model shared by the engines of the service (the documentation and the evaluations): the backends are not
    // thread-safe, so their calls are serialized by the mutex of the models, and an engine can abort its calls
    class SharedEmbedder final
    : public Sake::Rag::Embedder
    {
    public:
        SharedEmbedder(Sake::Rag::Embedder& embedder, std::mutex& mutex, std::function<bool()> shouldAbort = nullptr)
        : mEmbedder(embedder)
        , mMutex(mutex)
        , mShouldAbort(std::move(shouldAbort))
        {
        }

        ~SharedEmbedder() override = default;

        std::vector<float> computeEmbedding(juce::String const& text) override
        {
            if(mShouldAbort != nullptr && mShouldAbort())
            {
                throw Sake::Error(juce::translate("The evaluation has been aborted."));
            }
            std::lock_guard<std::mutex> lock(mMutex);
            return mEmbedder.computeEmbedding(text);
        }

    private:
        Sake::Rag::Embedder& mEmbedder;
        std::mutex& mMutex;
        std::function<bool()> const mShouldAbort;
    };

    // See SharedEmbedder
    class SharedReranker final
    : public Sake::Rag::Reranker
    {
    public:
        SharedReranker(Sake::Rag::Reranker& reranker, std::mutex& mutex, std::function<bool()> shouldAbort = nullptr)
        : mReranker(reranker)
        , mMutex(mutex)
        , mShouldAbort(std::move(shouldAbort))
        {
        }

        ~SharedReranker() override = default;

        float computeScore(juce::String const& query, juce::String const& document) override
        {
            if(mShouldAbort != nullptr && mShouldAbort())
            {
                throw Sake::Error(juce::translate("The evaluation has been aborted."));
            }
            std::lock_guard<std::mutex> lock(mMutex);
            return mReranker.computeScore(query, document);
        }

    private:
        Sake::Rag::Reranker& mReranker;
        std::mutex& mMutex;
        std::function<bool()> const mShouldAbort;
    };

    // Whether the documentation must be loaded again (the other settings apply immediately)
    bool haveSameDocumentation(Sake::Settings const& lhs, Sake::Settings const& rhs)
    {
        return lhs.directories == rhs.directories && lhs.enabledCollections == rhs.enabledCollections;
    }

    // Gets a fingerprint of the chunks of a collection, which changes when a chunk that is embedded changes
    juce::String getFingerprint(std::vector<Sake::Chunk> const& chunks)
    {
        juce::MemoryOutputStream stream;
        for(auto const& chunk : chunks)
        {
            for(auto const* field : {&chunk.id, &chunk.collection, &chunk.document, &chunk.section, &chunk.text})
            {
                stream << *field;
                stream.writeByte(0);
            }
        }
        return juce::SHA256(stream.getData(), stream.getDataSize()).toHexString();
    }

    // Gets a fingerprint of the files of directories (their paths, sizes, and modification times)
    juce::String getFingerprint(juce::StringArray const& directories)
    {
        juce::MemoryOutputStream stream;
        for(auto const& path : directories)
        {
            juce::File const directory(path);
            stream << path;
            stream.writeByte(0);
            if(!directory.isDirectory())
            {
                continue;
            }
            for(auto const& entry : juce::RangedDirectoryIterator(directory, true, "*", juce::File::findFiles))
            {
                stream << entry.getFile().getFullPathName();
                stream.writeInt64(entry.getFileSize());
                stream.writeInt64(entry.getModificationTime().toMilliseconds());
            }
        }
        return juce::SHA256(stream.getData(), stream.getDataSize()).toHexString();
    }
} // namespace

// The models and the engine that indexes the chunks with them: the engine is shared with the requests in progress
// through an aliasing pointer, so that the models live as long as the engine is used, and the models are shared with
// the evaluations through the mutex of their calls. The fingerprints of the indexed collections are only used by the
// thread of the worker.
struct Sake::Service::Index
{
    explicit Index(std::unique_ptr<Models::Backends> modelBackends, std::shared_ptr<Rag::EmbeddingCache> embeddingCache)
    : backends(std::move(modelBackends))
    , cache(std::move(embeddingCache))
    , embedder(backends->getEmbedder(), mutex)
    , reranker(backends->getReranker(), mutex)
    , engine(embedder, reranker, cache)
    {
    }

    std::unique_ptr<Models::Backends> backends;
    std::shared_ptr<Rag::EmbeddingCache> const cache;
    std::mutex mutex;
    SharedEmbedder embedder;
    SharedReranker reranker;
    Rag::Engine engine;
    std::map<juce::String, juce::String> fingerprints;
};

juce::String Sake::Service::Status::getDescription() const
{
    switch(state)
    {
        case State::loading:
        {
            auto const numIndexing = std::count_if(collections.cbegin(), collections.cend(), [](auto const& collection)
                                                   {
                                                       return collection.state == CollectionState::indexing;
                                                   });
            return numIndexing > 0 ? juce::translate("Indexing the documentation...") : juce::translate("Loading the documentation...");
        }
        case State::ready:
        {
            return numChunks > 0 ? juce::translate("Ready: NUM chunks of documentation").replace("NUM", juce::String(numChunks)) : juce::translate("Ready: no documentation is enabled");
        }
        case State::modelsNotInstalled:
        {
            return juce::translate("The RAG models are not installed");
        }
        case State::failed:
        {
            return juce::translate("Error: MESSAGE").replace("MESSAGE", message);
        }
    }
    return {};
}

Sake::Service::CollectionStatus Sake::Service::Status::getCollectionStatus(juce::String const& id) const
{
    auto const it = std::find_if(collections.cbegin(), collections.cend(), [&](auto const& collection)
                                 {
                                     return collection.id == id;
                                 });
    return it != collections.cend() ? *it : CollectionStatus{id, CollectionState::disabled, {}, CollectionOrigin::repository};
}

Sake::Service::Options Sake::Service::createDefaultOptions(std::function<juce::File()> getRepositoryDirectory)
{
    Options options;
    options.getRepositoryDirectory = std::move(getRepositoryDirectory);
    options.applicationCollectionsDirectory = getApplicationCollectionsDirectory();
    options.sourcesFile = Sources::getConfigurationFile();
    options.sourcesCacheDirectory = Sources::getCacheDirectory();
    options.createCache = createDefaultCache;
    options.watchIntervalMs = 2000;
    return options;
}

juce::File Sake::Service::getApplicationCollectionsDirectory()
{
    auto const executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
#if JUCE_MAC
    return executable.getParentDirectory().getSiblingFile("Resources").getChildFile("Collections");
#else
    return executable.getSiblingFile("Collections");
#endif
}

std::unique_ptr<Sake::Models::Backends> Sake::Service::createDefaultBackends(std::function<bool()> const& shouldAbort)
{
    if(!Models::getDefaultEmbeddingModelFile().existsAsFile() || !Models::getDefaultRerankerModelFile().existsAsFile())
    {
        return nullptr;
    }
    return std::make_unique<Models::Backends>(shouldAbort);
}

std::shared_ptr<Sake::Rag::EmbeddingCache> Sake::Service::createDefaultCache()
{
    // The cache is keyed by the file of the embedding model
    auto const file = Models::getDefaultEmbeddingModelFile();
    auto const key = "file:" + file.getFileName() + "|" + juce::String(file.getSize());
    return std::make_shared<Rag::EmbeddingCache>(Rag::EmbeddingCache::getFile(key));
}

Sake::Service::Service()
: Service(Options{})
{
}

Sake::Service::Service(Options options)
: mOptions(std::move(options))
{
    mDispatcher.setSearchOptions(mOptions.searchOptions);
    mWorker = std::thread([this]()
                          {
                              runWorker();
                          });
    if(mOptions.watchIntervalMs > 0)
    {
        mWatcher = std::thread([this]()
                               {
                                   runWatcher();
                               });
    }
    reloadSources();
}

Sake::Service::~Service()
{
    // The sources are stopped first, since they request the loading of the documentation (and the watcher cannot
    // restart them)
    {
        std::unique_ptr<Sources::Manager> sources;
        {
            std::lock_guard<std::mutex> reloadLock(mReloadMutex);
            mAreSourcesStopped = true;
            std::lock_guard<std::mutex> lock(mSourcesMutex);
            sources = std::move(mSources);
        }
    }
    {
        std::lock_guard<std::mutex> lock(mWorkerMutex);
        mShouldStop = true;
        mShouldAbort.store(true);
    }
    mWorkerCondition.notify_all();
    mWorker.join();
    if(mWatcher.joinable())
    {
        mWatcher.join();
    }
    mDiscovery.reset();
    mServer.reset();
}

void Sake::Service::setSettings(Settings const& settings)
{
    auto const [hadSettings, previous] = [&]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        auto const result = std::make_pair(mHasSettings, mSettings);
        mHasSettings = true;
        mSettings = settings;
        return result;
    }();
    if(mServer == nullptr || previous.port != settings.port)
    {
        restartServer(settings);
    }
    if(!hadSettings || !haveSameDocumentation(previous, settings))
    {
        requestLoading(settings);
    }
}

void Sake::Service::reload()
{
    requestLoading(getSettings());
}

void Sake::Service::reloadSources()
{
    std::lock_guard<std::mutex> reloadLock(mReloadMutex);
    if(mAreSourcesStopped)
    {
        return;
    }
    // The previous sources are stopped outside the lock, since their callbacks use the service
    {
        std::unique_ptr<Sources::Manager> previous;
        {
            std::lock_guard<std::mutex> lock(mSourcesMutex);
            previous = std::move(mSources);
            mSourcesList.clear();
            mSourcesErrors.clear();
        }
    }
    if(mOptions.sourcesFile == juce::File())
    {
        return;
    }
    mSourcesFileContent = readSourcesFile();
    Outcome<std::vector<Sources::Source>> sources;
    try
    {
        sources = Sources::loadConfiguration(mOptions.sourcesFile);
        // The caches of the sources removed from the configuration are deleted (once the previous sources are
        // stopped, so that no source writes into them)
        sources.errors.addArray(Sources::removeUnusedCaches(mOptions.sourcesFile, mOptions.sourcesCacheDirectory).errors);
    }
    catch(Error const& error)
    {
        sources.errors.add(juce::String::fromUTF8(error.what()));
    }
    auto manager = std::make_unique<Sources::Manager>(
        sources.value, mOptions.sourcesCacheDirectory, [this]()
        {
            auto const hasSettings = [this]()
            {
                std::lock_guard<std::mutex> lock(mMutex);
                return mHasSettings;
            }();
            if(hasSettings)
            {
                requestLoading(getSettings());
            }
        },
        [this]()
        {
            notifyListener();
        },
        mOptions.sourcesRetryIntervalMs, mOptions.watchIntervalMs);
    {
        std::lock_guard<std::mutex> lock(mSourcesMutex);
        mSources = std::move(manager);
        mSourcesList = sources.value;
        mSourcesErrors = sources.errors;
    }
    auto const hasSettings = [this]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mHasSettings;
    }();
    if(hasSettings)
    {
        requestLoading(getSettings());
    }
}

void Sake::Service::synchronizeSources()
{
    std::lock_guard<std::mutex> lock(mSourcesMutex);
    if(mSources != nullptr)
    {
        mSources->synchronize();
    }
}

Sake::Settings Sake::Service::getSettings() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mSettings;
}

Sake::Service::Status Sake::Service::getStatus() const
{
    auto status = [this]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mStatus;
    }();
    std::lock_guard<std::mutex> lock(mSourcesMutex);
    if(mSources != nullptr)
    {
        status.sources = mSources->getStatus();
    }
    return status;
}

std::vector<Sake::Collection> Sake::Service::getCollections() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mCollections;
}

std::shared_ptr<Sake::Rag::Engine> Sake::Service::getEngine() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mIndex != nullptr ? std::shared_ptr<Rag::Engine>(mIndex, &mIndex->engine) : nullptr;
}

Sake::Rag::SearchOptions const& Sake::Service::getSearchOptions() const noexcept
{
    return mOptions.searchOptions;
}

Sake::Evaluation::Report Sake::Service::evaluate(juce::String const& collectionId, std::function<bool()> const& shouldAbort) const
{
    auto const [index, collections] = [&]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return std::make_pair(mIndex, mCollections);
    }();
    if(index == nullptr)
    {
        throw Error(juce::translate("The RAG models are not loaded."));
    }
    auto const it = std::find_if(collections.cbegin(), collections.cend(), [&](auto const& collection)
                                 {
                                     return collection.getId() == collectionId;
                                 });
    if(it == collections.cend())
    {
        throw Error(juce::translate("The collection IDSTR is not found.").replace("IDSTR", collectionId));
    }
    auto const& collection = *it;
    auto const queries = Evaluation::loadQueries({collection});
    if(!queries.errors.isEmpty())
    {
        throw Error(queries.errors.joinIntoString("\n"));
    }
    if(queries.value.empty())
    {
        throw Error(juce::translate("The collection IDSTR has no judged query (queries.json).").replace("IDSTR", collectionId));
    }

    // The collection is indexed with the other collections that its queries reference (a reference to a collection
    // that is not found makes its query invalid), by its own engine with the models of the documentation (the index
    // keeps them alive) and the cache of their embeddings
    std::set<juce::String> ids{collectionId};
    for(auto const& query : queries.value)
    {
        for(auto const* references : {&query.relevant, &query.notRelevant})
        {
            for(auto const& reference : *references)
            {
                ids.insert(reference.collection);
            }
        }
    }
    std::vector<Collection> indexedCollections;
    std::copy_if(collections.cbegin(), collections.cend(), std::back_inserter(indexedCollections), [&](auto const& other)
                 {
                     return ids.count(other.getId()) > 0_z;
                 });
    SharedEmbedder embedder(index->backends->getEmbedder(), index->mutex, shouldAbort);
    SharedReranker reranker(index->backends->getReranker(), index->mutex, shouldAbort);
    Rag::Engine engine(embedder, reranker, index->cache);
    engine.setChunks(Collection::getChunks(indexedCollections), shouldAbort);
    auto report = Evaluation::evaluate(engine, queries.value, mOptions.searchOptions);
    report.name = collection.getTitle();
    return report;
}

Sake::Mcp::Dispatcher& Sake::Service::getDispatcher()
{
    return mDispatcher;
}

void Sake::Service::setListener(std::function<void()> listener)
{
    std::lock_guard<std::mutex> lock(mListenerMutex);
    mListener = std::move(listener);
}

void Sake::Service::waitUntilIdle()
{
    std::unique_lock<std::mutex> lock(mWorkerMutex);
    mWorkerCondition.wait(lock, [this]()
                          {
                              return mShouldStop || (!mRequestedSettings.has_value() && !mIsLoading);
                          });
}

void Sake::Service::requestLoading(Settings const& settings)
{
    {
        std::lock_guard<std::mutex> lock(mWorkerMutex);
        mRequestedSettings = settings;
        mShouldAbort.store(true);
    }
    mWorkerCondition.notify_all();
}

void Sake::Service::runWorker()
{
    while(true)
    {
        Settings settings;
        {
            std::unique_lock<std::mutex> lock(mWorkerMutex);
            mWorkerCondition.wait(lock, [this]()
                                  {
                                      return mShouldStop || mRequestedSettings.has_value();
                                  });
            if(mShouldStop)
            {
                return;
            }
            settings = *mRequestedSettings;
            mRequestedSettings.reset();
            mShouldAbort.store(false);
            mIsLoading = true;
        }
        load(settings);
        {
            std::lock_guard<std::mutex> lock(mWorkerMutex);
            mIsLoading = false;
        }
        mWorkerCondition.notify_all();
    }
}

void Sake::Service::runWatcher()
{
    juce::StringArray directories;
    juce::String fingerprint;
    while(true)
    {
        {
            std::unique_lock<std::mutex> lock(mWorkerMutex);
            if(mWorkerCondition.wait_for(lock, std::chrono::milliseconds(mOptions.watchIntervalMs), [this]()
                                         {
                                             return mShouldStop;
                                         }))
            {
                return;
            }
        }
        auto const [hasSettings, settings] = [this]()
        {
            std::lock_guard<std::mutex> lock(mMutex);
            return std::make_pair(mHasSettings, mSettings);
        }();
        // The sources are restarted when their configuration file changes (for instance once it is edited)
        if(mOptions.sourcesFile != juce::File())
        {
            auto const hasSourcesFileChanged = [this]()
            {
                std::lock_guard<std::mutex> lock(mReloadMutex);
                return readSourcesFile() != mSourcesFileContent;
            }();
            if(hasSourcesFileChanged)
            {
                reloadSources();
            }
        }
        if(!hasSettings)
        {
            continue;
        }
        // The documentation is loaded again when the files of the same directories change (a change of the directories
        // is applied by the settings)
        auto const current = getFingerprint(settings.directories);
        if(directories == settings.directories && fingerprint.isNotEmpty() && current != fingerprint)
        {
            requestLoading(settings);
        }
        directories = settings.directories;
        fingerprint = current;
    }
}

juce::String Sake::Service::readSourcesFile() const
{
    return mOptions.sourcesFile.existsAsFile() ? mOptions.sourcesFile.loadFileAsString() : juce::String();
}

void Sake::Service::notifyListener()
{
    // The listener is called with its own lock, so that it is not called anymore once it is replaced
    std::lock_guard<std::mutex> lock(mListenerMutex);
    if(mListener != nullptr)
    {
        mListener();
    }
}

void Sake::Service::updateStatus(std::function<void(Status&)> const& update)
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        update(mStatus);
    }
    notifyListener();
}

void Sake::Service::restartServer(Settings const& settings)
{
    // The discovery file is removed before the server that it describes
    mDiscovery.reset();
    mServer.reset();
    juce::String url;
    juce::String serverError;
    try
    {
        mServer = std::make_unique<Server::HttpServer>(mDispatcher, Server::Options{settings.port});
        url = mServer->getUrl();
    }
    catch(Error const& error)
    {
        serverError = juce::String::fromUTF8(error.what());
    }
    juce::String discoveryError;
    if(mServer != nullptr && mOptions.discoveryFile != juce::File())
    {
        try
        {
            mDiscovery = std::make_unique<Server::DiscoveryFile>(mOptions.discoveryFile, *mServer);
        }
        catch(Error const& error)
        {
            discoveryError = juce::String::fromUTF8(error.what());
        }
    }
    updateStatus([&](Status& status)
                 {
                     status.url = url;
                     status.serverError = serverError;
                     if(discoveryError.isNotEmpty())
                     {
                         status.warnings.addIfNotAlreadyThere(discoveryError);
                     }
                 });
}

Sake::Outcome<std::vector<Sake::Collection>> Sake::Service::loadCollections(Settings const& settings) const
{
    // The first collection of an identifier is kept: the local directories (so that the authors can test the documents
    // of the repository), then the repository, then the collections shipped with the application (so that the
    // repository can provide a newer version)
    Outcome<std::vector<Collection>> collections;
    auto const addCollections = [&](juce::File const& directory)
    {
        auto found = Collection::findCollections(directory, Rag::defaultMaxChunkLength);
        collections.errors.addArray(found.errors);
        for(auto& collection : found.value)
        {
            auto const isDuplicate = std::any_of(collections.value.cbegin(), collections.value.cend(), [&](auto const& other)
                                                 {
                                                     return other.getId() == collection.getId();
                                                 });
            if(isDuplicate)
            {
                collections.errors.add(juce::translate("The collection IDSTR of DIRNAME is ignored: its identifier is already used.").replace("IDSTR", collection.getId()).replace("DIRNAME", directory.getFullPathName()));
                continue;
            }
            collections.value.push_back(std::move(collection));
        }
    };
    for(auto const& path : settings.directories)
    {
        juce::File const directory(path);
        if(!directory.isDirectory())
        {
            collections.errors.add(juce::translate("The directory DIRNAME does not exist.").replace("DIRNAME", path));
            continue;
        }
        addCollections(directory);
    }
    auto const repository = mOptions.getRepositoryDirectory != nullptr ? mOptions.getRepositoryDirectory() : juce::File();
    if(repository != juce::File() && repository.isDirectory())
    {
        addCollections(repository);
    }
    if(mOptions.applicationCollectionsDirectory != juce::File() && mOptions.applicationCollectionsDirectory.isDirectory())
    {
        addCollections(mOptions.applicationCollectionsDirectory);
    }

    // The caches of the MCP sources are collections of their own: a collection whose identifier is already used is
    // ignored
    auto const [sources, sourcesErrors] = [this]()
    {
        std::lock_guard<std::mutex> lock(mSourcesMutex);
        return std::make_pair(mSourcesList, mSourcesErrors);
    }();
    collections.errors.addArray(sourcesErrors);
    for(auto const& source : sources)
    {
        auto const directory = Sources::getSourceDirectory(mOptions.sourcesCacheDirectory, source);
        if(!directory.getChildFile(Collection::manifestFileName).existsAsFile())
        {
            continue;
        }
        auto found = Collection::findCollections(directory, Rag::defaultMaxChunkLength);
        collections.errors.addArray(found.errors);
        for(auto& collection : found.value)
        {
            if(collection.getId() != source.collection)
            {
                continue;
            }
            auto const isDuplicate = std::any_of(collections.value.cbegin(), collections.value.cend(), [&](auto const& other)
                                                 {
                                                     return other.getId() == collection.getId();
                                                 });
            if(isDuplicate)
            {
                collections.errors.add(juce::translate("The collection IDSTR of the MCP source NAME is ignored: its identifier is already used.").replace("IDSTR", collection.getId()).replace("NAME", source.name));
                continue;
            }
            collections.value.push_back(std::move(collection));
        }
    }
    return collections;
}

void Sake::Service::load(Settings const& settings)
{
    auto const shouldAbort = [this]()
    {
        return mShouldAbort.load();
    };
    updateStatus([](Status& status)
                 {
                     status.state = State::loading;
                     status.message.clear();
                 });
    try
    {
        auto const collections = loadCollections(settings);
        std::vector<std::pair<Collection const*, std::vector<Chunk>>> enabledChunks;
        std::vector<Collection> enabledCollections;
        auto numChunks = 0_z;
        for(auto const& collection : collections.value)
        {
            if(settings.enabledCollections.contains(collection.getId()))
            {
                enabledChunks.emplace_back(&collection, collection.getChunks());
                numChunks += enabledChunks.back().second.size();
                enabledCollections.push_back(collection);
            }
        }
        mDispatcher.setCollections(enabledCollections);
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mCollections = collections.value;
        }

        // The models are loaded once (or again if they were not installed or failed to load)
        auto index = [&]()
        {
            std::lock_guard<std::mutex> lock(mMutex);
            return mIndex;
        }();
        auto const shouldLoadModels = index == nullptr;
        auto const isIndexed = [&](Collection const& collection, std::vector<Chunk> const& chunks)
        {
            if(shouldLoadModels)
            {
                return false;
            }
            auto const it = index->fingerprints.find(collection.getId());
            return it != index->fingerprints.cend() && it->second == getFingerprint(chunks);
        };
        // The origin of a collection is given by its directory
        auto const getOrigin = [&](Collection const& collection)
        {
            auto const directory = collection.getDirectory();
            if(mOptions.sourcesCacheDirectory != juce::File() && directory.isAChildOf(mOptions.sourcesCacheDirectory))
            {
                return CollectionOrigin::source;
            }
            auto const isLocal = std::any_of(settings.directories.begin(), settings.directories.end(), [&](juce::String const& path)
                                             {
                                                 return directory == juce::File(path) || directory.isAChildOf(juce::File(path));
                                             });
            if(isLocal)
            {
                return CollectionOrigin::directory;
            }
            auto const& applicationDirectory = mOptions.applicationCollectionsDirectory;
            return applicationDirectory != juce::File() && directory.isAChildOf(applicationDirectory) ? CollectionOrigin::application : CollectionOrigin::repository;
        };
        updateStatus([&](Status& status)
                     {
                         status.numChunks = numChunks;
                         status.warnings = collections.errors;
                         status.directoriesWithoutCollection.clear();
                         for(auto const& path : settings.directories)
                         {
                             juce::File const directory(path);
                             auto const hasCollection = std::any_of(collections.value.cbegin(), collections.value.cend(), [&](Collection const& collection)
                                                                    {
                                                                        return collection.getDirectory() == directory || collection.getDirectory().isAChildOf(directory);
                                                                    });
                             if(!hasCollection)
                             {
                                 status.directoriesWithoutCollection.add(path);
                             }
                         }
                         status.collections.clear();
                         for(auto const& collection : collections.value)
                         {
                             auto const enabled = std::find_if(enabledChunks.cbegin(), enabledChunks.cend(), [&](auto const& entry)
                                                               {
                                                                   return entry.first->getId() == collection.getId();
                                                               });
                             auto const state = enabled == enabledChunks.cend() ? CollectionState::disabled : (isIndexed(collection, enabled->second) ? CollectionState::ready : CollectionState::waiting);
                             status.collections.push_back({collection.getId(), state, {}, getOrigin(collection)});
                         }
                     });

        if(shouldLoadModels)
        {
            mDispatcher.setEngine(nullptr);
            {
                std::lock_guard<std::mutex> lock(mMutex);
                mIndex.reset();
            }
            index.reset();
            auto backends = mOptions.createBackends(shouldAbort);
            if(backends == nullptr)
            {
                mDispatcher.setIndexingCollections({});
                updateStatus([](Status& status)
                             {
                                 status.state = State::modelsNotInstalled;
                             });
                return;
            }
            auto cache = mOptions.createCache != nullptr ? mOptions.createCache() : nullptr;
            index = std::make_shared<Index>(std::move(backends), std::move(cache));
            std::lock_guard<std::mutex> lock(mMutex);
            mIndex = index;
        }
        mDispatcher.setEngine(std::shared_ptr<Rag::Engine>(index, &index->engine));

        // The collections that are not enabled anymore are removed immediately
        for(auto const& id : index->engine.getCollections())
        {
            auto const isEnabled = std::any_of(enabledChunks.cbegin(), enabledChunks.cend(), [&](auto const& entry)
                                               {
                                                   return entry.first->getId() == id;
                                               });
            if(!isEnabled)
            {
                index->engine.removeCollection(id);
                index->fingerprints.erase(id);
            }
        }

        // The collections that are new or have changed are indexed, one after the other
        juce::StringArray pending;
        for(auto const& [collection, chunks] : enabledChunks)
        {
            auto const it = index->fingerprints.find(collection->getId());
            if(it == index->fingerprints.cend() || it->second != getFingerprint(chunks))
            {
                pending.add(collection->getId());
            }
        }
        mDispatcher.setIndexingCollections(pending);
        auto const setCollectionState = [&](juce::String const& id, CollectionState state, juce::String const& message)
        {
            updateStatus([&](Status& status)
                         {
                             for(auto& collectionStatus : status.collections)
                             {
                                 if(collectionStatus.id == id)
                                 {
                                     collectionStatus.state = state;
                                     collectionStatus.message = message;
                                 }
                             }
                         });
        };
        juce::String firstError;
        for(auto const& [collection, chunks] : enabledChunks)
        {
            auto const& id = collection->getId();
            if(!pending.contains(id))
            {
                continue;
            }
            setCollectionState(id, CollectionState::indexing, {});
            try
            {
                index->engine.setCollection(id, chunks, shouldAbort);
                index->fingerprints[id] = getFingerprint(chunks);
                setCollectionState(id, CollectionState::ready, {});
            }
            catch(std::exception const& exception)
            {
                if(shouldAbort())
                {
                    mDispatcher.setIndexingCollections({});
                    return;
                }
                auto const message = juce::String::fromUTF8(exception.what());
                setCollectionState(id, CollectionState::failed, message);
                if(firstError.isEmpty())
                {
                    firstError = collection->getTitle() + ": " + message;
                }
            }
            pending.removeString(id);
            mDispatcher.setIndexingCollections(pending);
        }
        updateStatus([&](Status& status)
                     {
                         status.state = firstError.isEmpty() ? State::ready : State::failed;
                         status.message = firstError;
                     });
    }
    catch(std::exception const& exception)
    {
        mDispatcher.setIndexingCollections({});
        // An aborted operation is replaced by the operation of the new settings
        if(shouldAbort())
        {
            return;
        }
        auto const message = juce::String::fromUTF8(exception.what());
        updateStatus([&](Status& status)
                     {
                         status.state = State::failed;
                         status.message = message;
                     });
    }
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class ServiceTest
: public juce::UnitTest
{
public:
    ServiceTest()
    : juce::UnitTest("Service", "Service")
    {
    }

    ~ServiceTest() override = default;

    void runTest() override
    {
        testDocumentation();
        testCollections();
        testSources();
        testEvaluation();
        testModels();
        testServer();
    }

private:
    //! @brief A factory of test doubles that counts the loadings of the models
    //! @brief An embedder that counts the embeddings that it computes
    class CountingEmbedder final
    : public Sake::Rag::Embedder
    {
    public:
        explicit CountingEmbedder(std::atomic<int>& numEmbeddings)
        : mNumEmbeddings(numEmbeddings)
        {
        }

        ~CountingEmbedder() override = default;

        std::vector<float> computeEmbedding(juce::String const& text) override
        {
            ++mNumEmbeddings;
            return mEmbedder.computeEmbedding(text);
        }

    private:
        std::atomic<int>& mNumEmbeddings;
        Sake::Tests::WordEmbedder mEmbedder;
    };

    struct Factory
    {
        std::atomic<int> numLoadings{0};
        std::atomic<int> numEmbeddings{0};
        juce::String error;
        bool isInstalled = true;

        Sake::Service::BackendsFactory get()
        {
            return [this](std::function<bool()> const&) -> std::unique_ptr<Sake::Models::Backends>
            {
                ++numLoadings;
                if(error.isNotEmpty())
                {
                    throw Sake::Error(error);
                }
                if(!isInstalled)
                {
                    return nullptr;
                }
                return std::make_unique<Sake::Models::Backends>(std::make_unique<CountingEmbedder>(numEmbeddings), std::make_unique<Sake::Tests::WordReranker>());
            };
        }
    };

    // The options of the searches with permissive thresholds for the test doubles
    static auto constexpr searchOptions = Sake::Rag::SearchOptions{.maxChunks = 10_z, .minScore = 0.01f, .maxDistance = 2.0f, .numCandidates = 100_z};

    static Sake::Service::Options createOptions(juce::File const& discoveryFile, Sake::Service::BackendsFactory factory)
    {
        Sake::Service::Options options;
        options.discoveryFile = discoveryFile;
        options.createBackends = std::move(factory);
        options.searchOptions = searchOptions;
        return options;
    }

    static Sake::Settings createSettings(juce::StringArray const& enabledCollections)
    {
        Sake::Settings settings;
        settings.directories = {Sake::Tests::getResourcesDirectory().getChildFile("repository").getFullPathName()};
        settings.enabledCollections = enabledCollections;
        settings.port = 0;
        return settings;
    }

    juce::String search(Sake::Service& service, std::string const& query)
    {
        auto const response = service.getDispatcher().handleMessage(nlohmann::json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", "search_docs"}, {"arguments", {{"query", query}}}}}});
        return Sake::Tests::getText(response.value("result", nlohmann::json::object()));
    }

    void testDocumentation()
    {
        beginTest("Documentation");

        Factory factory;
        Sake::Service service(createOptions(juce::File(), factory.get()));
        std::atomic<int> numChanges{0};
        service.setListener([&]()
                            {
                                ++numChanges;
                            });

        testCase("Enabled Collections", [&]()
                 {
                     service.setSettings(createSettings({"partiels"}));
                     service.waitUntilIdle();
                     auto const status = service.getStatus();
                     expect(status.state == Sake::Service::State::ready, status.message);
                     expect(status.warnings.isEmpty(), status.warnings.joinIntoString("\n"));
                     expect(numChanges.load() > 0);
                     // All the collections are available, and only the enabled ones are indexed
                     auto const collections = service.getCollections();
                     expectEquals(static_cast<int>(collections.size()), 2);
                     auto const partiels = std::find_if(collections.cbegin(), collections.cend(), [](auto const& collection)
                                                        {
                                                            return collection.getId() == "partiels";
                                                        });
                     expect(partiels != collections.cend() && status.numChunks == partiels->getChunks().size());
                     auto const text = search(service, "window size samples fourier transform");
                     expect(text.contains("sake://partiels/Spectrogram#window-size.1") && !text.contains("sake://spectral-analysis"), text);
                 });
        testCase("Other Collections", [&]()
                 {
                     // The models are not loaded again when the collections change
                     service.setSettings(createSettings({"spectral-analysis"}));
                     service.waitUntilIdle();
                     expect(service.getStatus().state == Sake::Service::State::ready);
                     expectEquals(factory.numLoadings.load(), 1);
                     auto const text = search(service, "time frequency resolution trade-off");
                     expect(text.contains("sake://spectral-analysis/") && !text.contains("sake://partiels/"), text);
                 });
        testCase("No Collection", [&]()
                 {
                     service.setSettings(createSettings({}));
                     service.waitUntilIdle();
                     expect(service.getStatus().state == Sake::Service::State::ready && service.getStatus().numChunks == 0_z);
                     expect(search(service, "window").contains("not indexed"));
                 });
        testCase("Missing Directory", [&]()
                 {
                     auto settings = createSettings({"partiels"});
                     settings.directories.add("/missing/directory");
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     auto const status = service.getStatus();
                     expect(status.state == Sake::Service::State::ready);
                     expect(status.warnings.size() == 1 && status.warnings[0].contains("/missing/directory"), status.warnings.joinIntoString("\n"));
                     // The directories that give no collection can be dereferenced
                     expectEquals(status.directoriesWithoutCollection.joinIntoString("|"), juce::String("/missing/directory"));
                 });
        testCase("Directory Without Collection", [&]()
                 {
                     // A directory whose collection cannot be loaded (here, without documents directory) gives no
                     // collection, unlike the directory of the repository
                     juce::TemporaryFile const temporary;
                     auto const directory = temporary.getFile();
                     expect(directory.getChildFile("old").createDirectory().wasOk());
                     expect(directory.getChildFile("old/collection.json").replaceWithText(R"({"id": "old", "title": "Old"})"));
                     auto settings = createSettings({"partiels"});
                     settings.directories.add(directory.getFullPathName());
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     auto const status = service.getStatus();
                     expectEquals(status.directoriesWithoutCollection.joinIntoString("|"), directory.getFullPathName());
                     expect(status.warnings.joinIntoString("\n").contains("has no documents directory"), status.warnings.joinIntoString("\n"));
                     directory.deleteRecursively();
                 });
        testCase("Search Options", [&]()
                 {
                     // The searches use the options of the service
                     expectWithinAbsoluteError(service.getSearchOptions().maxDistance, searchOptions.maxDistance, 1e-6f);
                     Factory strictFactory;
                     auto options = createOptions(juce::File(), strictFactory.get());
                     options.searchOptions.minScore = 1.1f;
                     Sake::Service strictService(options);
                     strictService.setSettings(createSettings({"partiels"}));
                     strictService.waitUntilIdle();
                     expect(search(strictService, "window size samples fourier transform").contains("No relevant document"));
                 });
        testCase("Reload", [&]()
                 {
                     numChanges.store(0);
                     service.reload();
                     service.waitUntilIdle();
                     expect(numChanges.load() > 0 && service.getStatus().state == Sake::Service::State::ready);
                     expectEquals(factory.numLoadings.load(), 1);
                 });
        testCase("Settings Changed During The Indexation", [&]()
                 {
                     // The operations in progress are aborted and replaced by those of the new settings
                     service.setSettings(createSettings({"partiels"}));
                     service.setSettings(createSettings({"partiels", "spectral-analysis"}));
                     service.waitUntilIdle();
                     expect(service.getStatus().state == Sake::Service::State::ready);
                     expect(search(service, "time frequency resolution trade-off").contains("sake://spectral-analysis/"));
                     expect(service.getSettings() == createSettings({"partiels", "spectral-analysis"}));
                 });
    }

    static bool waitFor(std::function<bool()> const& condition)
    {
        for(auto i = 0; i < 500 && !condition(); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return condition();
    }

    static size_t getNumChunks(Sake::Service const& service, juce::String const& id)
    {
        for(auto const& collection : service.getCollections())
        {
            if(collection.getId() == id)
            {
                return collection.getChunks().size();
            }
        }
        return 0_z;
    }

    void testCollections()
    {
        beginTest("Collections");

        juce::TemporaryFile const temporary;
        auto const directory = temporary.getFile();
        auto const write = [&](juce::String const& path, juce::String const& content)
        {
            auto const file = directory.getChildFile(path);
            return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText(content, false, false, "\n");
        };

        testCase("Enabled And Disabled Collections", [&]()
                 {
                     // Only the chunks of a collection that is enabled are embedded, and a disabled collection is removed
                     Factory factory;
                     Sake::Service service(createOptions(juce::File(), factory.get()));
                     service.setSettings(createSettings({"partiels"}));
                     service.waitUntilIdle();
                     auto status = service.getStatus();
                     expect(status.getCollectionStatus("partiels").state == Sake::Service::CollectionState::ready);
                     expect(status.getCollectionStatus("spectral-analysis").state == Sake::Service::CollectionState::disabled);
                     auto const numEmbeddings = factory.numEmbeddings.load();
                     expectEquals(numEmbeddings, static_cast<int>(getNumChunks(service, "partiels")));

                     service.setSettings(createSettings({"partiels", "spectral-analysis"}));
                     service.waitUntilIdle();
                     status = service.getStatus();
                     expect(status.state == Sake::Service::State::ready && status.getCollectionStatus("spectral-analysis").state == Sake::Service::CollectionState::ready);
                     expectEquals(factory.numEmbeddings.load() - numEmbeddings, static_cast<int>(getNumChunks(service, "spectral-analysis")));
                     expect(service.getEngine()->getCollections() == juce::StringArray{"partiels", "spectral-analysis"});

                     auto const numAfter = factory.numEmbeddings.load();
                     service.setSettings(createSettings({"spectral-analysis"}));
                     service.waitUntilIdle();
                     expect(service.getEngine()->getCollections() == juce::StringArray{"spectral-analysis"});
                     expectEquals(factory.numEmbeddings.load(), numAfter);
                     expect(!search(service, "window size samples fourier transform").contains("sake://partiels/"));
                 });
        testCase("Embedding Cache", [&]()
                 {
                     // The embeddings of the cache are not computed again (for instance at the next launch)
                     auto const cacheFile = directory.getChildFile("cache.bin");
                     auto const run = [&]()
                     {
                         Factory factory;
                         auto options = createOptions(juce::File(), factory.get());
                         options.createCache = [&]()
                         {
                             return std::make_shared<Sake::Rag::EmbeddingCache>(cacheFile);
                         };
                         Sake::Service service(options);
                         service.setSettings(createSettings({"partiels"}));
                         service.waitUntilIdle();
                         expect(service.getStatus().state == Sake::Service::State::ready);
                         return factory.numEmbeddings.load();
                     };
                     expect(run() > 0);
                     expectEquals(run(), 0);
                 });
        testCase("Repository", [&]()
                 {
                     // The collections of the repository, and the local directories that replace them
                     expect(write("repository/notes/collection.json", R"({"id": "notes", "title": "Notes"})"));
                     expect(write("repository/notes/documents/Notes.md", "# Notes\n\nThe notes of the repository.\n"));
                     expect(write("local/notes/collection.json", R"({"id": "notes", "title": "Local Notes"})"));
                     expect(write("local/notes/documents/Notes.md", "# Notes\n\nThe notes of the author.\n"));
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.getRepositoryDirectory = [&]()
                     {
                         return directory.getChildFile("repository");
                     };
                     Sake::Service service(options);
                     auto settings = createSettings({"notes"});
                     settings.directories.clear();
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     expect(service.getStatus().getCollectionStatus("notes").state == Sake::Service::CollectionState::ready);
                     expect(search(service, "notes of the repository").contains("sake://notes/Notes"));
                     settings.directories = {directory.getChildFile("local").getFullPathName()};
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     auto const collections = service.getCollections();
                     expect(collections.size() == 1_z && collections.front().getTitle() == "Local Notes");
                     expect(service.getStatus().warnings.joinIntoString("\n").contains("already used"), service.getStatus().warnings.joinIntoString("\n"));
                 });
        testCase("Application Collections", [&]()
                 {
                     // The collections shipped with the application come after the repository, which can replace them
                     expect(write("application/guide/collection.json", R"({"id": "guide", "title": "Guide"})"));
                     expect(write("application/guide/documents/Guide.md", "# Guide\n\nThe guide shipped with the application.\n"));
                     expect(write("newer/guide/collection.json", R"({"id": "guide", "title": "Newer Guide"})"));
                     expect(write("newer/guide/documents/Guide.md", "# Guide\n\nThe guide of the repository.\n"));
                     juce::File repository;
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.getRepositoryDirectory = [&]()
                     {
                         return repository;
                     };
                     options.applicationCollectionsDirectory = directory.getChildFile("application");
                     Sake::Service service(options);
                     auto settings = createSettings({"guide"});
                     settings.directories.clear();
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     auto const status = service.getStatus();
                     expect(status.getCollectionStatus("guide").state == Sake::Service::CollectionState::ready);
                     expect(status.getCollectionStatus("guide").origin == Sake::Service::CollectionOrigin::application);
                     expect(search(service, "guide shipped with the application").contains("sake://guide/Guide"));
                     repository = directory.getChildFile("newer");
                     service.reload();
                     service.waitUntilIdle();
                     auto const collections = service.getCollections();
                     expect(collections.size() == 1_z && collections.front().getTitle() == "Newer Guide");
                     expect(service.getStatus().getCollectionStatus("guide").origin == Sake::Service::CollectionOrigin::repository);
                 });
        testCase("Shipped Collections", [&]()
                 {
                     // The collections shipped with the application load without warning, with valid judged queries
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.applicationCollectionsDirectory = Sake::Tests::getApplicationCollectionsDirectory();
                     Sake::Service service(options);
                     auto settings = createSettings({"sake-collections"});
                     settings.directories.clear();
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     auto const status = service.getStatus();
                     expect(status.warnings.isEmpty(), status.warnings.joinIntoString("\n"));
                     expect(status.getCollectionStatus("sake-collections").origin == Sake::Service::CollectionOrigin::application);
                     expect(status.getCollectionStatus("sake-collections").state == Sake::Service::CollectionState::ready);
                     auto const queries = Sake::Evaluation::loadQueries(service.getCollections());
                     expect(queries.errors.isEmpty(), queries.errors.joinIntoString("\n"));
                     expect(!queries.value.empty());
                     // The references of the queries match sections (the successes depend on the models, see the
                     // Llama tests)
                     auto const report = service.evaluate("sake-collections", nullptr);
                     expectEquals(report.results.size(), queries.value.size());
                     expectEquals(report.numInvalid, 0_z, Sake::Evaluation::toMarkdown(report));
                 });
        testCase("Watched Directories", [&]()
                 {
                     // The documentation is loaded again when the files of a local directory change
                     expect(write("watched/notes/collection.json", R"({"id": "notes", "title": "Notes"})"));
                     expect(write("watched/notes/documents/Notes.md", "# Notes\n\nThe first version.\n"));
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.watchIntervalMs = 50;
                     Sake::Service service(options);
                     auto settings = createSettings({"notes"});
                     settings.directories = {directory.getChildFile("watched").getFullPathName()};
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     // The watcher records the files once before it detects their changes
                     std::this_thread::sleep_for(std::chrono::milliseconds(200));
                     expect(write("watched/notes/documents/Tempo.md", "# Tempo\n\nThe beat tracking estimates the tempo.\n"));
                     expect(waitFor([&]()
                                    {
                                        return search(service, "beat tracking tempo").contains("sake://notes/Tempo");
                                    }));
                 });
        directory.deleteRecursively();
    }

    void testSources()
    {
        beginTest("Sources");

        juce::TemporaryFile const temporary;
        auto const directory = temporary.getFile();
        auto const sourcesFile = directory.getChildFile("mcp-sources.json");
        // A source whose resources are the documents of the practices, in its own collection
        Sake::Sources::Source source;
        source.name = "test";
        source.collection = "test-source";
        source.command = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        source.arguments = {"--mcp-server", Sake::Tests::getResourcesDirectory().getChildFile("repository/practices").getFullPathName()};
        Sake::Sources::setSource(sourcesFile, source);

        testCase("Independent Source", [&]()
                 {
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.sourcesFile = sourcesFile;
                     options.sourcesCacheDirectory = directory.getChildFile("Sources");
                     options.sourcesRetryIntervalMs = 100;
                     Sake::Service service(options);
                     auto settings = createSettings({"partiels", "test-source"});
                     settings.directories = {Sake::Tests::getResourcesDirectory().getChildFile("repository/software").getFullPathName()};
                     service.setSettings(settings);
                     expect(waitFor([&]()
                                    {
                                        auto const status = service.getStatus();
                                        return status.sources.size() == 1_z && !status.sources.front().isSynchronizing && status.sources.front().error.isEmpty() && status.sources.front().lastSynchronization.toMilliseconds() > 0;
                                    }));
                     expect(waitFor([&]()
                                    {
                                        return search(service, "time frequency resolution trade-off").contains("sake://test-source/Fourier%20Transform");
                                    }),
                            search(service, "time frequency resolution trade-off"));
                     // The collection of the source is independent of the collection of the directory
                     expect(search(service, "window size samples fourier transform").contains("sake://partiels/Spectrogram"));
                     expectEquals(static_cast<int>(service.getCollections().size()), 2);
                     auto const status = service.getStatus();
                     expect(status.getCollectionStatus("test-source").origin == Sake::Service::CollectionOrigin::source);
                     expect(status.getCollectionStatus("partiels").origin == Sake::Service::CollectionOrigin::directory);
                 });
        testCase("Identifier Already Used", [&]()
                 {
                     // The collection of a source whose identifier is used by another collection is ignored
                     auto duplicate = source;
                     duplicate.collection = "partiels";
                     Sake::Sources::setSource(sourcesFile, duplicate);
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.sourcesFile = sourcesFile;
                     options.sourcesCacheDirectory = directory.getChildFile("Sources");
                     options.sourcesRetryIntervalMs = 100;
                     Sake::Service service(options);
                     auto settings = createSettings({"partiels"});
                     settings.directories = {Sake::Tests::getResourcesDirectory().getChildFile("repository/software").getFullPathName()};
                     service.setSettings(settings);
                     expect(waitFor([&]()
                                    {
                                        return service.getStatus().warnings.joinIntoString("\n").contains("identifier is already used");
                                    }),
                            service.getStatus().warnings.joinIntoString("\n"));
                     expectEquals(static_cast<int>(service.getCollections().size()), 1);
                 });
        testCase("Watched Configuration", [&]()
                 {
                     // The sources are restarted when their configuration file changes
                     expect(sourcesFile.replaceWithText("{\n  \"mcpServers\": {}\n}\n"));
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.sourcesFile = sourcesFile;
                     options.sourcesCacheDirectory = directory.getChildFile("Sources");
                     options.sourcesRetryIntervalMs = 100;
                     options.watchIntervalMs = 50;
                     Sake::Service service(options);
                     service.setSettings(createSettings({"test-source"}));
                     service.waitUntilIdle();
                     expect(service.getStatus().sources.empty());
                     Sake::Sources::setSource(sourcesFile, source);
                     expect(waitFor([&]()
                                    {
                                        auto const status = service.getStatus();
                                        return status.sources.size() == 1_z && !status.sources.front().isSynchronizing && status.sources.front().error.isEmpty() && status.sources.front().lastSynchronization.toMilliseconds() > 0;
                                    }));
                     expect(waitFor([&]()
                                    {
                                        return search(service, "time frequency resolution trade-off").contains("sake://test-source/Fourier%20Transform");
                                    }));
                     // The cache of the removed source is deleted
                     auto const cache = Sake::Sources::getSourceDirectory(options.sourcesCacheDirectory, source);
                     expect(cache.isDirectory());
                     expect(sourcesFile.replaceWithText("{\n  \"mcpServers\": {}\n}\n"));
                     expect(waitFor([&]()
                                    {
                                        return !cache.exists();
                                    }));
                     expect(waitFor([&]()
                                    {
                                        return service.getStatus().sources.empty();
                                    }));
                     expect(waitFor([&]()
                                    {
                                        return !search(service, "time frequency resolution trade-off").contains("sake://test-source/");
                                    }));
                 });
        testCase("Invalid Configuration", [&]()
                 {
                     expect(sourcesFile.replaceWithText("{"));
                     Factory factory;
                     auto options = createOptions(juce::File(), factory.get());
                     options.sourcesFile = sourcesFile;
                     options.sourcesCacheDirectory = directory.getChildFile("Sources");
                     Sake::Service service(options);
                     service.setSettings(createSettings({"partiels"}));
                     service.waitUntilIdle();
                     expect(service.getStatus().warnings.joinIntoString("\n").contains("is not valid"), service.getStatus().warnings.joinIntoString("\n"));
                 });
        directory.deleteRecursively();
    }

    void testEvaluation()
    {
        beginTest("Evaluation");

        Factory factory;
        Sake::Service service(createOptions(juce::File(), factory.get()));
        auto const queriesFile = Sake::Tests::getResourcesDirectory().getChildFile("repository/practices/spectral-analysis/queries.json");
        auto const numQueries = nlohmann::json::parse(queriesFile.loadFileAsString().toStdString()).at("queries").size();

        testCase("Models Not Loaded", [&]()
                 {
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           service.evaluate("spectral-analysis", nullptr);
                                                                       });
                     expect(message.contains("not loaded"), message);
                 });
        service.setSettings(createSettings({"partiels"}));
        service.waitUntilIdle();
        expect(service.getStatus().state == Sake::Service::State::ready);
        auto const numChunks = service.getStatus().numChunks;

        testCase("Disabled Collection", [&]()
                 {
                     // The collection is indexed alone, even if it is not enabled, and the documentation does not change
                     auto const report = service.evaluate("spectral-analysis", nullptr);
                     expectEquals(report.name, juce::String("Spectral analysis"));
                     expectEquals(report.results.size(), numQueries);
                     expectEquals(report.numInvalid, 0_z);
                     expect(std::all_of(report.results.cbegin(), report.results.cend(), [](auto const& result)
                                        {
                                            return result.query.collection == "spectral-analysis";
                                        }));
                     expectEquals(service.getStatus().numChunks, numChunks);
                     expectEquals(factory.numLoadings.load(), 1);
                     auto const text = search(service, "time frequency resolution trade-off");
                     expect(!text.contains("sake://spectral-analysis/"), text);
                 });
        testCase("Concurrent Searches", [&]()
                 {
                     // The server keeps answering during the evaluation (the calls of the models are serialized)
                     Sake::Evaluation::Report report;
                     std::thread thread([&]()
                                        {
                                            report = service.evaluate("partiels", nullptr);
                                        });
                     for(auto i = 0; i < 5; ++i)
                     {
                         expect(search(service, "window size samples fourier transform").contains("sake://partiels/Spectrogram"));
                     }
                     thread.join();
                     expect(!report.results.empty() && report.numInvalid == 0_z);
                 });
        testCase("Errors", [&]()
                 {
                     auto message = Sake::Tests::getErrorMessage([&]()
                                                                 {
                                                                     service.evaluate("unknown", nullptr);
                                                                 });
                     expect(message.contains("is not found"), message);
                     message = Sake::Tests::getErrorMessage([&]()
                                                            {
                                                                service.evaluate("spectral-analysis", []()
                                                                                 {
                                                                                     return true;
                                                                                 });
                                                            });
                     expect(message.contains("aborted"), message);
                 });
        testCase("No Query", [&]()
                 {
                     juce::TemporaryFile const directory;
                     auto const collection = directory.getFile().getChildFile("notes");
                     expect(collection.createDirectory().wasOk());
                     expect(collection.getChildFile("collection.json").replaceWithText(R"({"id": "notes", "title": "Notes", "description": "Notes"})"));
                     expect(collection.getChildFile("documents/Notes.md").create().wasOk() && collection.getChildFile("documents/Notes.md").replaceWithText("# Notes\n\nSome notes.\n"));
                     auto settings = createSettings({"partiels"});
                     settings.directories.add(directory.getFile().getFullPathName());
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           service.evaluate("notes", nullptr);
                                                                       });
                     expect(message.contains("has no judged query"), message);
                     directory.getFile().deleteRecursively();
                 });
    }

    void testModels()
    {
        beginTest("Models");

        testCase("Models Not Installed", [&]()
                 {
                     Factory factory;
                     factory.isInstalled = false;
                     Sake::Service service(createOptions(juce::File(), factory.get()));
                     service.setSettings(createSettings({"partiels"}));
                     service.waitUntilIdle();
                     expect(service.getStatus().state == Sake::Service::State::modelsNotInstalled);
                     expect(service.getEngine() == nullptr);
                     // The documentation can still be loaded
                     auto const response = service.getDispatcher().handleMessage(nlohmann::json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", "load_docs"}, {"arguments", {{"ids", {"sake://partiels/Export"}}}}}}});
                     expect(!response.at("result").value("isError", true));
                     expect(search(service, "window").contains("RAG models are not installed"));
                 });
        testCase("Models That Fail", [&]()
                 {
                     Factory factory;
                     factory.error = "The server is down.";
                     Sake::Service service(createOptions(juce::File(), factory.get()));
                     service.setSettings(createSettings({"partiels"}));
                     service.waitUntilIdle();
                     auto const status = service.getStatus();
                     expect(status.state == Sake::Service::State::failed && status.message == "The server is down.", status.message);
                 });
        testCase("Same Models", [&]()
                 {
                     // The models are not loaded again when the settings change
                     Factory factory;
                     Sake::Service service(createOptions(juce::File(), factory.get()));
                     auto settings = createSettings({"partiels"});
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     auto const engine = service.getEngine();
                     expect(engine != nullptr);
                     settings.enabledCollections.add("spectral-analysis");
                     service.setSettings(settings);
                     service.waitUntilIdle();
                     expectEquals(factory.numLoadings.load(), 1);
                     expect(service.getEngine() == engine);
                 });
    }

    void testServer()
    {
        beginTest("Server");

        juce::TemporaryFile const discoveryFile(".json");
        Factory factory;
        Sake::Service service(createOptions(discoveryFile.getFile(), factory.get()));

        testCase("Discovery", [&]()
                 {
                     service.setSettings(createSettings({}));
                     service.waitUntilIdle();
                     auto const status = service.getStatus();
                     expect(status.url.startsWith("http://127.0.0.1:") && status.serverError.isEmpty(), status.serverError);
                     expectEquals(Sake::Server::findServerUrl(discoveryFile.getFile()), status.url);
                 });
        testCase("Port Unavailable", [&]()
                 {
                     auto const port = juce::URL(service.getStatus().url).getPort();
                     Sake::Service other(createOptions(juce::File(), factory.get()));
                     auto settings = createSettings({});
                     settings.port = port;
                     other.setSettings(settings);
                     other.waitUntilIdle();
                     auto const status = other.getStatus();
                     expect(status.url.isEmpty() && status.serverError.contains(juce::String(port)), status.serverError);
                     // The documentation is loaded without server
                     expect(status.state == Sake::Service::State::ready);
                 });
        testCase("Stop", [&]()
                 {
                     // The discovery file is removed when the service stops
                     {
                         juce::TemporaryFile const otherFile(".json");
                         {
                             Sake::Service other(createOptions(otherFile.getFile(), factory.get()));
                             other.setSettings(createSettings({}));
                             expect(otherFile.getFile().existsAsFile());
                         }
                         expect(!otherFile.getFile().existsAsFile());
                     }
                 });
    }
};

static ServiceTest serviceTest;

#endif
