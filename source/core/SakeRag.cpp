#include "SakeRag.h"
#include "SakeCollection.h"
#include <juce_cryptography/juce_cryptography.h>

JUCE_BEGIN_IGNORE_WARNINGS_MSVC(4018 4100 4127 4244 4245 4267 4305 4389 4457 4458 4505 4701)
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wunused-parameter", "-Wunused-function", "-Wextra-semi", "-Wshadow", "-Wsign-conversion", "-Wshorten-64-to-32", "-Wimplicit-int-float-conversion", "-Wimplicit-int-conversion", "-Wconditional-uninitialized", "-Wcast-align", "-Winconsistent-missing-destructor-override", "-Wzero-as-null-pointer-constant", "-Wfloat-conversion", "-Wsign-compare")
#include <hnswlib/hnswlib.h>
// MSVC reports the warnings of a template where it is instantiated: the index is instantiated here (with all its
// member functions), where the warnings of hnswlib are ignored
template class hnswlib::HierarchicalNSW<float>;
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
JUCE_END_IGNORE_WARNINGS_MSVC

void Sake::Rag::to_json(nlohmann::json& json, SearchOptions const& options)
{
    json["maxChunks"] = options.maxChunks;
    json["minScore"] = options.minScore;
    json["maxDistance"] = options.maxDistance;
    json["numCandidates"] = options.numCandidates;
}

juce::String Sake::Rag::toString(Stage stage)
{
    switch(stage)
    {
        case Stage::accepted:
            return "accepted";
        case Stage::rejectedByMaxChunks:
            return "beyond the maximum number of chunks";
        case Stage::rejectedByMinScore:
            return "below the minimum score";
        case Stage::rejectedByMaxDistance:
            return "beyond the maximum distance";
        case Stage::rejectedByNumCandidates:
            return "not a candidate of the vector search";
    }
    return {};
}

std::vector<Sake::Rag::Diagnostic> Sake::Rag::sortDiagnostics(std::vector<Diagnostic> diagnostics)
{
    std::stable_sort(diagnostics.begin(), diagnostics.end(), [](Diagnostic const& lhs, Diagnostic const& rhs)
                     {
                         return std::make_tuple(static_cast<int>(lhs.stage), lhs.rank, -lhs.score, lhs.distance) < std::make_tuple(static_cast<int>(rhs.stage), rhs.rank, -rhs.score, rhs.distance);
                     });
    return diagnostics;
}

namespace
{
    // Gets the text of a chunk that is embedded and reranked: the content of a chunk often depends on its heading (for
    // instance, a "Window Size" section that only describes the effect), so the text is the content preceded by the
    // collection (if any), the document, and the section, and the text of the chunk replaces the links and the images
    // with their text and their title, so that their destinations do not affect the retrieval
    juce::String getTextWithContext(Sake::Chunk const& chunk)
    {
        auto const prefix = chunk.collection.isEmpty() ? juce::String() : chunk.collection + " > ";
        return juce::String("[") + prefix + chunk.document + " > " + chunk.section + "]\n" + chunk.text;
    }
} // namespace

namespace
{
    // The magic number and the version of the files of the embedding caches
    auto constexpr cacheMagic = "SAKEEMB1";
    // The number of days after which an unused embedding is removed from the cache
    auto constexpr cacheRetentionDays = 90u;

    uint32_t getCurrentDay()
    {
        return static_cast<uint32_t>(juce::Time::currentTimeMillis() / (24 * 60 * 60 * 1000));
    }

    juce::String getHash(juce::String const& text)
    {
        return juce::SHA256(text.toUTF8()).toHexString();
    }
} // namespace

Sake::Rag::EmbeddingCache::EmbeddingCache(juce::File file)
: mFile(std::move(file))
{
    juce::FileInputStream stream(mFile);
    if(!stream.openedOk())
    {
        return;
    }
    char magic[8];
    if(stream.read(magic, 8) != 8 || std::memcmp(magic, cacheMagic, 8) != 0)
    {
        return;
    }
    auto const numEntries = stream.readInt();
    std::map<juce::String, Entry> entries;
    for(auto i = 0; i < numEntries; ++i)
    {
        juce::MemoryBlock hash;
        if(stream.readIntoMemoryBlock(hash, 32) != 32)
        {
            return;
        }
        Entry entry;
        entry.day = static_cast<uint32_t>(stream.readInt());
        auto const size = stream.readInt();
        if(size <= 0 || size > 65536)
        {
            return;
        }
        entry.embedding.resize(static_cast<size_t>(size));
        auto const numBytes = static_cast<int>(entry.embedding.size() * sizeof(float));
        if(stream.read(entry.embedding.data(), numBytes) != numBytes)
        {
            return;
        }
        entries.emplace(juce::String::toHexString(hash.getData(), 32, 0), std::move(entry));
    }
    mEntries = std::move(entries);
}

std::vector<float> Sake::Rag::EmbeddingCache::get(juce::String const& text)
{
    auto const hash = getHash(text);
    std::lock_guard<std::mutex> lock(mMutex);
    auto const it = mEntries.find(hash);
    if(it == mEntries.end())
    {
        return {};
    }
    auto const day = getCurrentDay();
    if(it->second.day != day)
    {
        it->second.day = day;
        mHasChanged = true;
    }
    return it->second.embedding;
}

void Sake::Rag::EmbeddingCache::set(juce::String const& text, std::vector<float> const& embedding)
{
    if(embedding.empty())
    {
        return;
    }
    auto const hash = getHash(text);
    std::lock_guard<std::mutex> lock(mMutex);
    mEntries[hash] = {embedding, getCurrentDay()};
    mHasChanged = true;
}

size_t Sake::Rag::EmbeddingCache::size() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mEntries.size();
}

void Sake::Rag::EmbeddingCache::save()
{
    std::lock_guard<std::mutex> lock(mMutex);
    if(!mHasChanged)
    {
        return;
    }
    auto const day = getCurrentDay();
    for(auto it = mEntries.begin(); it != mEntries.end();)
    {
        it = day > it->second.day + cacheRetentionDays ? mEntries.erase(it) : std::next(it);
    }
    auto const error = juce::translate("The cache of the embeddings FLNAME cannot be written.").replace("FLNAME", mFile.getFullPathName());
    if(mFile.getParentDirectory().createDirectory().failed())
    {
        throw Error(error);
    }
    juce::TemporaryFile temporary(mFile);
    {
        juce::FileOutputStream stream(temporary.getFile());
        if(!stream.openedOk())
        {
            throw Error(error);
        }
        stream.write(cacheMagic, 8);
        stream.writeInt(static_cast<int>(mEntries.size()));
        for(auto const& [hash, entry] : mEntries)
        {
            juce::MemoryBlock block;
            block.loadFromHexString(hash);
            stream.write(block.getData(), 32);
            stream.writeInt(static_cast<int>(entry.day));
            stream.writeInt(static_cast<int>(entry.embedding.size()));
            stream.write(entry.embedding.data(), entry.embedding.size() * sizeof(float));
        }
        stream.flush();
        if(stream.getStatus().failed())
        {
            throw Error(error);
        }
    }
    if(!temporary.overwriteTargetFileWithTemporary())
    {
        throw Error(error);
    }
    mHasChanged = false;
}

juce::File Sake::Rag::EmbeddingCache::getFile(juce::String const& modelKey)
{
    return getDataDirectory().getChildFile("Cache").getChildFile("Embeddings").getChildFile(getHash(modelKey).substring(0, 16) + ".bin");
}

// The index of the chunks of a collection (the labels of the index are the indices of the chunks)
struct Sake::Rag::Engine::Index
{
    juce::String collection;
    std::vector<Chunk> chunks;
    std::unique_ptr<hnswlib::InnerProductSpace> space;
    std::unique_ptr<hnswlib::HierarchicalNSW<float>> index;
    size_t dimension = 0_z;
};

Sake::Rag::Engine::Engine(Embedder& embedder, Reranker& reranker, std::shared_ptr<EmbeddingCache> cache)
: mEmbedder(embedder)
, mReranker(reranker)
, mCache(std::move(cache))
{
}

// Defined here, where Index is complete
Sake::Rag::Engine::~Engine() = default;

juce::String Sake::Rag::Engine::getCollectionId(Chunk const& chunk)
{
    if(!chunk.id.startsWith(Collection::scheme))
    {
        return {};
    }
    return chunk.id.substring(static_cast<int>(std::strlen(Collection::scheme))).upToFirstOccurrenceOf("/", false, false).upToFirstOccurrenceOf("#", false, false);
}

std::vector<float> Sake::Rag::Engine::computeEmbedding(juce::String const& text)
{
    std::lock_guard<std::mutex> lock(mModelMutex);
    return mEmbedder.computeEmbedding(text);
}

float Sake::Rag::Engine::computeScore(juce::String const& query, juce::String const& document)
{
    std::lock_guard<std::mutex> lock(mModelMutex);
    return mReranker.computeScore(query, document);
}

std::shared_ptr<Sake::Rag::Engine::Index const> Sake::Rag::Engine::createIndex(juce::String const& collectionId, std::vector<Chunk> const& chunks, std::function<bool()> const& shouldAbort)
{
    if(chunks.empty())
    {
        return nullptr;
    }
    auto result = std::make_shared<Index>();
    result->collection = collectionId;
    result->chunks.reserve(chunks.size());
    std::vector<float> matrix;
    std::set<juce::String> ids;
    for(auto const& chunk : chunks)
    {
        if(shouldAbort != nullptr && shouldAbort())
        {
            throw Error(juce::translate("The indexation of the documentation has been aborted."));
        }
        // The identifiers are the URIs of the chunks, which designate them
        if(!ids.insert(chunk.id).second)
        {
            throw Error(juce::translate("The chunk IDSTR of the documentation is not unique.").replace("IDSTR", chunk.id));
        }
        // The chunks whose text cannot be embedded are ignored (the failures of the embedder are thrown), and the
        // embeddings of the cache are not computed again
        auto const text = getTextWithContext(chunk);
        auto embedding = mCache != nullptr ? mCache->get(text) : std::vector<float>{};
        if(embedding.empty())
        {
            embedding = computeEmbedding(text);
            if(mCache != nullptr)
            {
                mCache->set(text, embedding);
            }
        }
        if(embedding.empty())
        {
            continue;
        }
        if(result->dimension == 0_z)
        {
            result->dimension = embedding.size();
            matrix.reserve(chunks.size() * result->dimension);
        }
        if(embedding.size() != result->dimension)
        {
            throw Error(juce::translate("The embeddings of the documentation do not have the same size."));
        }
        matrix.insert(matrix.end(), embedding.begin(), embedding.end());
        result->chunks.push_back(chunk);
    }
    if(result->chunks.empty())
    {
        throw Error(juce::translate("No chunk of the documentation can be indexed."));
    }

    try
    {
        result->space = std::make_unique<hnswlib::InnerProductSpace>(result->dimension);
        result->index = std::make_unique<hnswlib::HierarchicalNSW<float>>(result->space.get(), result->chunks.size(), 16, 100);
        for(auto i = 0_z; i < result->chunks.size(); ++i)
        {
            result->index->addPoint(matrix.data() + (i * result->dimension), i);
        }
        result->index->setEf(std::clamp(result->chunks.size(), 32_z, 128_z));
    }
    catch(std::exception const& exception)
    {
        throw Error(juce::translate("The index of the documentation cannot be built: MESSAGE").replace("MESSAGE", juce::String::fromUTF8(exception.what())));
    }
    return result;
}

void Sake::Rag::Engine::setChunks(std::vector<Chunk> const& chunks, std::function<bool()> const& shouldAbort)
{
    // The chunks are grouped by collection, in the order of their first chunk
    std::vector<std::pair<juce::String, std::vector<Chunk>>> groups;
    std::set<juce::String> ids;
    for(auto const& chunk : chunks)
    {
        if(!ids.insert(chunk.id).second)
        {
            {
                std::lock_guard<std::mutex> lock(mMutex);
                mIndexes.clear();
            }
            throw Error(juce::translate("The chunk IDSTR of the documentation is not unique.").replace("IDSTR", chunk.id));
        }
        auto const collectionId = getCollectionId(chunk);
        auto it = std::find_if(groups.begin(), groups.end(), [&](auto const& group)
                               {
                                   return group.first == collectionId;
                               });
        if(it == groups.end())
        {
            groups.emplace_back(collectionId, std::vector<Chunk>{});
            it = std::prev(groups.end());
        }
        it->second.push_back(chunk);
    }

    // The indexes are built aside, so that no chunk is indexed if the indexation fails
    std::vector<std::shared_ptr<Index const>> indexes;
    try
    {
        for(auto const& [collectionId, collectionChunks] : groups)
        {
            try
            {
                indexes.push_back(createIndex(collectionId, collectionChunks, shouldAbort));
            }
            catch(Error const& error)
            {
                // A collection whose chunks cannot be embedded is ignored if other chunks can be indexed
                if(juce::String::fromUTF8(error.what()) != juce::translate("No chunk of the documentation can be indexed."))
                {
                    throw;
                }
            }
        }
        if(!chunks.empty() && indexes.empty())
        {
            throw Error(juce::translate("No chunk of the documentation can be indexed."));
        }
    }
    catch(...)
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mIndexes.clear();
        throw;
    }
    if(mCache != nullptr)
    {
        mCache->save();
    }
    std::lock_guard<std::mutex> lock(mMutex);
    mIndexes = std::move(indexes);
}

void Sake::Rag::Engine::setCollection(juce::String const& collectionId, std::vector<Chunk> const& chunks, std::function<bool()> const& shouldAbort)
{
    auto index = createIndex(collectionId, chunks, shouldAbort);
    if(mCache != nullptr)
    {
        mCache->save();
    }
    std::lock_guard<std::mutex> lock(mMutex);
    auto it = std::find_if(mIndexes.begin(), mIndexes.end(), [&](auto const& other)
                           {
                               return other->collection == collectionId;
                           });
    if(index == nullptr)
    {
        if(it != mIndexes.end())
        {
            mIndexes.erase(it);
        }
    }
    else if(it != mIndexes.end())
    {
        *it = std::move(index);
    }
    else
    {
        mIndexes.push_back(std::move(index));
    }
}

void Sake::Rag::Engine::removeCollection(juce::String const& collectionId)
{
    std::lock_guard<std::mutex> lock(mMutex);
    mIndexes.erase(std::remove_if(mIndexes.begin(), mIndexes.end(), [&](auto const& index)
                                  {
                                      return index->collection == collectionId;
                                  }),
                   mIndexes.end());
}

juce::StringArray Sake::Rag::Engine::getCollections() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    juce::StringArray collections;
    for(auto const& index : mIndexes)
    {
        collections.add(index->collection);
    }
    return collections;
}

bool Sake::Rag::Engine::isIndexed() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return !mIndexes.empty();
}

std::vector<Sake::Rag::Result> Sake::Rag::Engine::search(juce::String const& query, SearchOptions const& options)
{
    auto diagnostics = searchIndexes(query, options, nullptr, false);
    std::sort(diagnostics.begin(), diagnostics.end(), [](auto const& lhs, auto const& rhs)
              {
                  return lhs.rank < rhs.rank;
              });
    std::vector<Result> results;
    results.reserve(diagnostics.size());
    for(auto& diagnostic : diagnostics)
    {
        results.push_back({std::move(diagnostic.chunk), diagnostic.score});
    }
    return results;
}

std::vector<Sake::Rag::Diagnostic> Sake::Rag::Engine::searchWithDiagnostics(juce::String const& query, SearchOptions const& options, std::function<bool(Chunk const&)> const& selector)
{
    return searchIndexes(query, options, selector, true);
}

std::vector<Sake::Rag::Diagnostic> Sake::Rag::Engine::searchIndexes(juce::String const& query, SearchOptions const& options, std::function<bool(Chunk const&)> const& selector, bool includeRejected)
{
    // The indexes are shared with the search, so that a collection can be indexed in the meantime
    auto const indexes = [this]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mIndexes;
    }();
    auto const trimmedQuery = query.trim();
    if(trimmedQuery.isEmpty() || indexes.empty())
    {
        return {};
    }

    // The chunks of the indexes are numbered in the order of the indexes: the offsets are the numbers of their first
    // chunks
    std::vector<size_t> offsets;
    auto numChunks = 0_z;
    for(auto const& index : indexes)
    {
        offsets.push_back(numChunks);
        numChunks += index->chunks.size();
    }
    auto const locate = [&](size_t number)
    {
        auto const position = static_cast<size_t>(std::distance(offsets.cbegin(), std::prev(std::upper_bound(offsets.cbegin(), offsets.cend(), number))));
        return std::make_pair(indexes.at(position).get(), number - offsets.at(position));
    };
    auto const getChunk = [&](size_t number) -> Chunk const&
    {
        auto const [index, label] = locate(number);
        return index->chunks.at(label);
    };

    auto const queryEmbedding = computeEmbedding(trimmedQuery);
    if(queryEmbedding.empty())
    {
        return {};
    }

    // The candidates of the indexes are merged by distance
    std::vector<std::pair<float, size_t>> ranked;
    for(auto position = 0_z; position < indexes.size(); ++position)
    {
        auto const& index = *indexes.at(position);
        if(queryEmbedding.size() != index.dimension)
        {
            continue;
        }
        auto matches = [&]()
        {
            try
            {
                return index.index->searchKnn(queryEmbedding.data(), std::min(options.numCandidates, index.chunks.size()));
            }
            catch(std::exception const& exception)
            {
                throw Error(juce::translate("The index of the documentation cannot be searched: MESSAGE").replace("MESSAGE", juce::String::fromUTF8(exception.what())));
            }
        }();
        while(!matches.empty())
        {
            ranked.emplace_back(matches.top().first, offsets.at(position) + static_cast<size_t>(matches.top().second));
            matches.pop();
        }
    }
    std::sort(ranked.begin(), ranked.end());
    if(ranked.size() > options.numCandidates)
    {
        ranked.resize(options.numCandidates);
    }

    // The numbers of the kept chunks (the close candidates and their adjacent chunks) in the order of the search
    std::vector<size_t> keptIndices;
    std::set<size_t> addedIndices;
    auto const addChunk = [&](size_t index)
    {
        if(index < numChunks && addedIndices.insert(index).second)
        {
            keptIndices.push_back(index);
        }
    };

    // The chunks are stored in the order of the documents, and the chunks of a section share the URI of their document
    // and their section (the chunks of two collections never do)
    auto const isSameSection = [&](size_t lhs, size_t rhs)
    {
        auto const& lhsChunk = getChunk(lhs);
        auto const& rhsChunk = getChunk(rhs);
        return lhsChunk.id.upToFirstOccurrenceOf("#", false, false) == rhsChunk.id.upToFirstOccurrenceOf("#", false, false) && lhsChunk.section == rhsChunk.section;
    };

    for(auto const& [distance, label] : ranked)
    {
        // The candidates are sorted by distance, so the next ones are also too far
        if(distance > options.maxDistance)
        {
            break;
        }
        addChunk(label);
        // Add the adjacent chunks of the same section so that the reranker can also consider the continuation of the passage
        if(label > 0_z && isSameSection(label, label - 1_z))
        {
            addChunk(label - 1_z);
        }
        if(label + 1_z < numChunks && isSameSection(label, label + 1_z))
        {
            addChunk(label + 1_z);
        }
    }

    // Re-rank the kept chunks (descending score), the chunks with the same score keep the order of the vector search
    std::vector<std::pair<size_t, float>> scoredIndices;
    scoredIndices.reserve(keptIndices.size());
    for(auto const index : keptIndices)
    {
        scoredIndices.emplace_back(index, computeScore(trimmedQuery, getTextWithContext(getChunk(index))));
    }
    std::stable_sort(scoredIndices.begin(), scoredIndices.end(), [](auto const& lhs, auto const& rhs)
                     {
                         return lhs.second > rhs.second;
                     });

    // Keep only confident matches, up to the maximum number of chunks
    std::map<size_t, std::tuple<Stage, size_t, float>> keptStages;
    auto numAccepted = 0_z;
    for(auto const& [index, score] : scoredIndices)
    {
        if(score < options.minScore)
        {
            keptStages[index] = {Stage::rejectedByMinScore, 0_z, score};
        }
        else if(numAccepted < options.maxChunks)
        {
            keptStages[index] = {Stage::accepted, ++numAccepted, score};
        }
        else
        {
            keptStages[index] = {Stage::rejectedByMaxChunks, 0_z, score};
        }
    }

    // The diagnostics cover the accepted chunks and, if the rejected ones are included, the candidates of the vector
    // search (with the kept adjacent chunks) and the selected chunks. They are all scored by the reranker (even the
    // rejected ones), so that a chunk lost by the vector search but well scored by the reranker can be identified.
    auto const isCandidate = [&](size_t index)
    {
        return keptStages.count(index) > 0_z || std::any_of(ranked.cbegin(), ranked.cend(), [&](auto const& candidate)
                                                            {
                                                                return candidate.second == index;
                                                            });
    };
    std::vector<Diagnostic> diagnostics;
    for(auto number = 0_z; number < numChunks; ++number)
    {
        auto const& chunk = getChunk(number);
        auto const it = keptStages.find(number);
        auto const isAccepted = it != keptStages.cend() && std::get<0>(it->second) == Stage::accepted;
        if(!isAccepted && (!includeRejected || (!isCandidate(number) && (selector == nullptr || !selector(chunk)))))
        {
            continue;
        }
        Diagnostic diagnostic;
        diagnostic.chunk = chunk;
        auto const embedding = [&]()
        {
            auto const [index, label] = locate(number);
            try
            {
                return index->index->getDataByLabel<float>(label);
            }
            catch(std::exception const& exception)
            {
                throw Error(juce::translate("The index of the documentation cannot be searched: MESSAGE").replace("MESSAGE", juce::String::fromUTF8(exception.what())));
            }
        }();
        diagnostic.distance = embedding.size() == queryEmbedding.size() ? 1.0f - std::inner_product(queryEmbedding.cbegin(), queryEmbedding.cend(), embedding.cbegin(), 0.0f) : 2.0f;
        if(it != keptStages.cend())
        {
            std::tie(diagnostic.stage, diagnostic.rank, diagnostic.score) = it->second;
        }
        else
        {
            diagnostic.stage = isCandidate(number) ? Stage::rejectedByMaxDistance : Stage::rejectedByNumCandidates;
            diagnostic.score = computeScore(trimmedQuery, getTextWithContext(chunk));
        }
        diagnostics.push_back(std::move(diagnostic));
    }
    return diagnostics;
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class RagTest
: public juce::UnitTest
{
public:
    RagTest()
    : juce::UnitTest("Rag", "Rag")
    {
    }

    ~RagTest() override = default;

    void runTest() override
    {
        testTextWithContext();
        testSearchOptionsSerialization();
        testEngine();
        testEngineErrors();
        testCollections();
        testEmbeddingCache();
    }

private:
    void testTextWithContext()
    {
        beginTest("Text With Context");

        auto const chunk = Sake::Tests::createChunk("sake://partiels/Guide#section-1", "Content", "Guide > Section", "Guide", "Partiels");
        testCase("Text With Context", [&]()
                 {
                     expectEquals(getTextWithContext(chunk), juce::String("[Partiels > Guide > Guide > Section]\nContent"));
                     auto withoutCollection = chunk;
                     withoutCollection.collection.clear();
                     expectEquals(getTextWithContext(withoutCollection), juce::String("[Guide > Guide > Section]\nContent"));
                     // The text that is embedded and reranked is the text of the chunk, not its content
                     auto withImage = withoutCollection;
                     withImage.content = "See ![the window size](sake://partiels/images/window%20size.png \"Window size\").";
                     withImage.text = "See the window size (Window size).";
                     expectEquals(getTextWithContext(withImage), juce::String("[Guide > Guide > Section]\nSee the window size (Window size)."));
                 });
    }

    void testSearchOptionsSerialization()
    {
        namespace Rag = Sake::Rag;
        beginTest("Search Options Serialization");

        testCase("Default Options", [&]()
                 {
                     // The default options are the parameters calibrated for the default models
                     auto const options = Rag::SearchOptions{};
                     expectEquals(options.maxChunks, Rag::defaultMaxChunks);
                     expectWithinAbsoluteError(options.minScore, Rag::defaultMinScore, 1e-6f);
                     expectWithinAbsoluteError(options.maxDistance, Rag::defaultMaxDistance, 1e-6f);
                     expectEquals(options.numCandidates, Rag::defaultNumCandidates);
                 });
        testCase("JSON", [&]()
                 {
                     nlohmann::json const json = Rag::SearchOptions{.maxChunks = 5_z, .minScore = 0.2f, .maxDistance = 0.5f, .numCandidates = 50_z};
                     expectEquals(json.at("maxChunks").get<size_t>(), 5_z);
                     expectWithinAbsoluteError(json.at("minScore").get<float>(), 0.2f, 1e-6f);
                     expectWithinAbsoluteError(json.at("maxDistance").get<float>(), 0.5f, 1e-6f);
                     expectEquals(json.at("numCandidates").get<size_t>(), 50_z);
                 });
    }

    void testEngine()
    {
        namespace Rag = Sake::Rag;
        using Sake::Tests::createChunk;
        using Sake::Tests::getIds;
        beginTest("Engine");

        Sake::Tests::WordEmbedder embedder;
        Sake::Tests::WordReranker reranker;
        Rag::Engine engine(embedder, reranker);

        // clang-format off
        std::vector<Sake::Chunk> const guide
        {
              createChunk("sake://partiels/Guide#spectrogram-1", "To display a spectrogram, create a track with a Fourier transform plugin.", "Guide > Spectrogram", "Guide", "Partiels")
            , createChunk("sake://partiels/Guide#tempo-1", "To estimate the tempo, create a track with a beat tracking plugin.", "Guide > Tempo", "Guide", "Partiels")
            , createChunk("sake://partiels/Guide#export-1", "To export the results, use the export command of the file menu.", "Guide > Export", "Guide", "Partiels")
        };
        // clang-format on
        static auto const query = juce::String("How do I display a spectrogram?");
        static auto const lenientOptions = Rag::SearchOptions{.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f};

        testCase("Without Index", [&]()
                 {
                     expect(!engine.isIndexed());
                     expect(engine.search(query, lenientOptions).empty());
                     // No chunk is an empty index
                     engine.setChunks({});
                     expect(!engine.isIndexed());
                 });
        testCase("Relevant Chunk First", [&]()
                 {
                     engine.setChunks(guide);
                     expect(engine.isIndexed());
                     auto const results = engine.search(query, lenientOptions);
                     expectEquals(results.size(), guide.size());
                     if(!results.empty())
                     {
                         expectEquals(results.front().chunk.id, juce::String("sake://partiels/Guide#spectrogram-1"));
                         expect(results.front().chunk == guide.front());
                     }
                     for(auto i = 1_z; i < results.size(); ++i)
                     {
                         expect(results.at(i - 1_z).score >= results.at(i).score);
                     }
                 });
        testCase("Options", [&]()
                 {
                     // The options are given to each search, without indexing the chunks again
                     expect(engine.search("   ", lenientOptions).empty());
                     expectEquals(engine.search(query, {.maxChunks = 1_z, .minScore = 0.0f, .maxDistance = 2.0f}).size(), 1_z);
                     expectEquals(engine.search(query, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f, .numCandidates = 1_z}).size(), 1_z);
                     expect(engine.search(query, {.maxChunks = 10_z, .minScore = 1.1f, .maxDistance = 2.0f}).empty());
                     expect(engine.search(query, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = -1.0f}).empty());
                     expectEquals(engine.search(query, lenientOptions).size(), guide.size());
                 });
        testCase("Adjacent Chunks", [&]()
                 {
                     // Three chunks of the same section: only the first one is close to the query
                     // clang-format off
                     std::vector<Sake::Chunk> const notes
                     {
                           createChunk("sake://test/Notes#section-1", "spectrogram window size samples fourier", "Section", "Notes")
                         , createChunk("sake://test/Notes#section-2", "weather sunny children garden afternoon", "Section", "Notes")
                         , createChunk("sake://test/Notes#section-3", "recipe eggs flour sugar salt", "Section", "Notes")
                     };
                     // clang-format on
                     engine.setChunks(notes);

                     static auto const notesQuery = juce::String("spectrogram window size samples fourier");
                     auto const queryEmbedding = embedder.computeEmbedding(notesQuery);
                     auto const getDistance = [&](Sake::Chunk const& chunk)
                     {
                         auto const embedding = embedder.computeEmbedding(getTextWithContext(chunk));
                         return 1.0f - std::inner_product(queryEmbedding.cbegin(), queryEmbedding.cend(), embedding.cbegin(), 0.0f);
                     };
                     auto const relevantDistance = getDistance(notes.at(0));
                     auto const otherDistance = std::min(getDistance(notes.at(1)), getDistance(notes.at(2)));
                     expect(relevantDistance < otherDistance, juce::String(relevantDistance) + " >= " + juce::String(otherDistance));

                     // Only the first chunk is close enough, its neighbor is added but not the neighbor of its neighbor
                     auto const maxDistance = (relevantDistance + otherDistance) / 2.0f;
                     auto const ids = getIds(engine.search(notesQuery, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = maxDistance}));
                     expect(ids.contains("sake://test/Notes#section-1") && ids.contains("sake://test/Notes#section-2") && !ids.contains("sake://test/Notes#section-3"), ids.joinIntoString(", "));

                     // The chunks of another document are not adjacent, even with the same section
                     auto otherDocument = notes;
                     otherDocument.at(1).id = "sake://test/Other#section-1";
                     engine.setChunks(otherDocument);
                     auto const otherIds = getIds(engine.search(notesQuery, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = maxDistance}));
                     expect(otherIds.contains("sake://test/Notes#section-1") && !otherIds.contains("sake://test/Other#section-1"), otherIds.joinIntoString(", "));
                 });
        testCase("Diagnostics", [&]()
                 {
                     engine.setChunks(guide);
                     // The rejected candidates and the selected chunks are diagnosed
                     auto const diagnostics = engine.searchWithDiagnostics(query, {.maxChunks = 1_z, .minScore = 0.0f, .maxDistance = 2.0f}, nullptr);
                     expectEquals(diagnostics.size(), guide.size());
                     auto const numAccepted = std::count_if(diagnostics.cbegin(), diagnostics.cend(), [](auto const& diagnostic)
                                                            {
                                                                return diagnostic.stage == Rag::Stage::accepted;
                                                            });
                     expectEquals(static_cast<int>(numAccepted), 1);
                     // The nearest candidate is rejected by the maximum distance, and the selected chunk is not a
                     // candidate
                     auto const selected = engine.searchWithDiagnostics(query, {.maxChunks = 1_z, .minScore = 0.0f, .maxDistance = -1.0f, .numCandidates = 1_z}, [](Sake::Chunk const& chunk)
                                                                        {
                                                                            return chunk.id.endsWith("#export-1");
                                                                        });
                     juce::StringArray stages;
                     for(auto const& diagnostic : selected)
                     {
                         stages.add(diagnostic.chunk.id.fromFirstOccurrenceOf("#", false, false) + " " + Rag::toString(diagnostic.stage));
                     }
                     expectEquals(stages.joinIntoString(", "), juce::String("spectrogram-1 beyond the maximum distance, export-1 not a candidate of the vector search"));
                 });
        testCase("Sorted Diagnostics", [&]()
                 {
                     // The accepted chunks by rank, then the rejected chunks by stage, score, and distance
                     // clang-format off
                     std::vector<Rag::Diagnostic> const diagnostics
                     {
                           {createChunk("a", "", "", ""), 0.9f, 0.5f, Rag::Stage::rejectedByMaxDistance, 0_z}
                         , {createChunk("b", "", "", ""), 0.2f, 0.3f, Rag::Stage::accepted, 2_z}
                         , {createChunk("c", "", "", ""), 0.1f, 0.4f, Rag::Stage::rejectedByMinScore, 0_z}
                         , {createChunk("d", "", "", ""), 0.8f, 0.2f, Rag::Stage::accepted, 1_z}
                         , {createChunk("e", "", "", ""), 0.1f, 0.3f, Rag::Stage::rejectedByMinScore, 0_z}
                         , {createChunk("f", "", "", ""), 0.3f, 0.4f, Rag::Stage::rejectedByMinScore, 0_z}
                     };
                     // clang-format on
                     juce::StringArray ids;
                     for(auto const& diagnostic : Rag::sortDiagnostics(diagnostics))
                     {
                         ids.add(diagnostic.chunk.id);
                     }
                     expectEquals(ids.joinIntoString(""), juce::String("dbfeca"));
                 });
        testCase("Duplicated Identifiers", [&]()
                 {
                     // The identifiers designate the chunks, so they must be unique
                     auto duplicated = guide;
                     duplicated.at(1).id = duplicated.at(0).id;
                     auto const error = Sake::Tests::getErrorMessage([&]()
                                                                     {
                                                                         engine.setChunks(duplicated);
                                                                     });
                     expect(error.contains("is not unique"), error);
                     expect(!engine.isIndexed());
                 });
        testCase("Abort", [&]()
                 {
                     auto const error = Sake::Tests::getErrorMessage([&]()
                                                                     {
                                                                         engine.setChunks(guide, []()
                                                                                          {
                                                                                              return true;
                                                                                          });
                                                                     });
                     expect(error.contains("aborted"), error);
                     expect(!engine.isIndexed());
                 });
    }

    void testEngineErrors()
    {
        namespace Rag = Sake::Rag;
        beginTest("Engine Errors");

        auto const chunk = Sake::Tests::createChunk("sake://partiels/Guide#section-1", "To display a spectrogram, create a track.", "Guide > Section", "Guide");
        testCase("Backend Errors", [&]()
                 {
                     // A backend that fails (for instance a server that stops) stops the indexation and the search
                     struct FailingEmbedder
                     : public Rag::Embedder
                     {
                         std::vector<float> computeEmbedding(juce::String const&) override
                         {
                             throw Sake::Error("The server is down.");
                         }
                     };
                     FailingEmbedder embedder;
                     Sake::Tests::WordReranker reranker;
                     Rag::Engine engine(embedder, reranker);
                     expectEquals(Sake::Tests::getErrorMessage([&]()
                                                               {
                                                                   engine.setChunks({chunk});
                                                               }),
                                  juce::String("The server is down."));
                     // The index stays empty
                     expect(!engine.isIndexed());
                     expect(engine.search("display a spectrogram", {}).empty());
                 });
        testCase("Internal Errors", [&]()
                 {
                     // The exceptions that are not a Sake::Error (for instance std::bad_alloc or a bug) are propagated
                     // to the caller (the MCP tools convert them into error responses)
                     struct ThrowingReranker
                     : public Rag::Reranker
                     {
                         float computeScore(juce::String const&, juce::String const&) override
                         {
                             throw std::runtime_error("unexpected failure");
                         }
                     };
                     Sake::Tests::WordEmbedder embedder;
                     ThrowingReranker reranker;
                     Rag::Engine engine(embedder, reranker);
                     engine.setChunks({chunk});
                     expectThrowsType(engine.search("display a spectrogram", {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f}), std::runtime_error);
                 });
    }

    //! @brief An embedder that counts its calls
    class CountingEmbedder final
    : public Sake::Rag::Embedder
    {
    public:
        CountingEmbedder() = default;
        ~CountingEmbedder() override = default;

        std::vector<float> computeEmbedding(juce::String const& text) override
        {
            ++numCalls;
            return mEmbedder.computeEmbedding(text);
        }

        std::atomic<int> numCalls{0};

    private:
        Sake::Tests::WordEmbedder mEmbedder;
    };

    void testCollections()
    {
        namespace Rag = Sake::Rag;
        using Sake::Tests::createChunk;
        using Sake::Tests::getIds;
        beginTest("Collections");

        CountingEmbedder embedder;
        Sake::Tests::WordReranker reranker;
        Rag::Engine engine(embedder, reranker);
        // clang-format off
        std::vector<Sake::Chunk> const partiels
        {
              createChunk("sake://partiels/Guide#spectrogram-1", "To display a spectrogram, create a track with a Fourier transform plugin.", "Guide > Spectrogram", "Guide", "Partiels")
            , createChunk("sake://partiels/Guide#tempo-1", "To estimate the tempo, create a track with a beat tracking plugin.", "Guide > Tempo", "Guide", "Partiels")
        };
        std::vector<Sake::Chunk> const bach
        {
              createChunk("sake://bach/Notation#score-1", "To display a score, create a bach.roll object with the notes.", "Notation > Score", "Notation", "bach")
            , createChunk("sake://bach/Notation#spectrogram-1", "bach does not display a spectrogram of a sound file.", "Notation > Spectrogram", "Notation", "bach")
        };
        // clang-format on
        static auto const options = Rag::SearchOptions{.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f};

        testCase("Collection Identifier", [&]()
                 {
                     expectEquals(Rag::Engine::getCollectionId(partiels.front()), juce::String("partiels"));
                     expectEquals(Rag::Engine::getCollectionId(createChunk("sake://bach#top", "Text", "Top", "Top")), juce::String("bach"));
                     expectEquals(Rag::Engine::getCollectionId(createChunk("chunk-1", "Text", "Top", "Top")), juce::String());
                 });
        testCase("Set Chunks", [&]()
                 {
                     // The chunks of several collections are indexed by collection, and searched together
                     auto chunks = partiels;
                     chunks.insert(chunks.end(), bach.cbegin(), bach.cend());
                     engine.setChunks(chunks);
                     expect(engine.getCollections() == juce::StringArray{"partiels", "bach"}, engine.getCollections().joinIntoString(", "));
                     auto const results = engine.search("display a spectrogram", options);
                     expectEquals(results.size(), chunks.size());
                     expect(getIds(results).contains("sake://partiels/Guide#spectrogram-1") && getIds(results).contains("sake://bach/Notation#score-1"));
                     auto const limited = engine.search("display a spectrogram", {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f, .numCandidates = 1_z});
                     expectEquals(limited.size(), 1_z);
                 });
        testCase("Remove And Add Collections", [&]()
                 {
                     engine.removeCollection("bach");
                     expect(engine.getCollections() == juce::StringArray{"partiels"}, engine.getCollections().joinIntoString(", "));
                     expect(!getIds(engine.search("display a score", options)).joinIntoString(" ").contains("sake://bach/"));
                     auto const numCalls = embedder.numCalls.load();
                     engine.setCollection("bach", bach);
                     expectEquals(embedder.numCalls.load(), numCalls + static_cast<int>(bach.size()));
                     expect(engine.getCollections() == juce::StringArray{"partiels", "bach"}, engine.getCollections().joinIntoString(", "));
                     expect(getIds(engine.search("display a score", options)).contains("sake://bach/Notation#score-1"));
                     // An empty collection is removed, and an unknown collection is ignored
                     engine.setCollection("bach", {});
                     engine.removeCollection("unknown");
                     expect(engine.getCollections() == juce::StringArray{"partiels"}, engine.getCollections().joinIntoString(", "));
                 });
        testCase("Failed Collection", [&]()
                 {
                     // The previous index of a collection is kept if its indexation fails
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           engine.setCollection("partiels", partiels, []()
                                                                                                {
                                                                                                    return true;
                                                                                                });
                                                                       });
                     expect(message.contains("aborted"), message);
                     expect(engine.getCollections() == juce::StringArray{"partiels"}, engine.getCollections().joinIntoString(", "));
                     expect(!engine.search("display a spectrogram", options).empty());
                 });
        testCase("Indexation During Searches", [&]()
                 {
                     // A collection is indexed while the others are searched
                     std::atomic<bool> isDone{false};
                     std::thread thread([&]()
                                        {
                                            for(auto i = 0; i < 20; ++i)
                                            {
                                                engine.setCollection("bach", bach);
                                                engine.removeCollection("bach");
                                            }
                                            isDone.store(true);
                                        });
                     while(!isDone.load())
                     {
                         expect(getIds(engine.search("display a spectrogram", options)).contains("sake://partiels/Guide#spectrogram-1"));
                     }
                     thread.join();
                 });
    }

    void testEmbeddingCache()
    {
        namespace Rag = Sake::Rag;
        using Sake::Tests::createChunk;
        beginTest("Embedding Cache");

        juce::TemporaryFile const temporary;
        auto const file = temporary.getFile().getChildFile("Embeddings").getChildFile("model.bin");
        // clang-format off
        std::vector<Sake::Chunk> const chunks
        {
              createChunk("sake://partiels/Guide#spectrogram-1", "To display a spectrogram, create a track with a Fourier transform plugin.", "Guide > Spectrogram", "Guide", "Partiels")
            , createChunk("sake://partiels/Guide#tempo-1", "To estimate the tempo, create a track with a beat tracking plugin.", "Guide > Tempo", "Guide", "Partiels")
        };
        // clang-format on

        testCase("Cached Embeddings", [&]()
                 {
                     CountingEmbedder embedder;
                     Sake::Tests::WordReranker reranker;
                     auto const cache = std::make_shared<Rag::EmbeddingCache>(file);
                     expectEquals(cache->size(), 0_z);
                     Rag::Engine engine(embedder, reranker, cache);
                     engine.setChunks(chunks);
                     expectEquals(embedder.numCalls.load(), 2);
                     expectEquals(cache->size(), 2_z);
                     expect(file.existsAsFile());
                     // The embeddings of the chunks are not computed again, but the queries are always embedded
                     engine.setCollection("partiels", chunks);
                     expectEquals(embedder.numCalls.load(), 2);
                     engine.search("display a spectrogram", {});
                     expectEquals(embedder.numCalls.load(), 3);
                     expectEquals(cache->size(), 2_z);
                     // A modified chunk is embedded again
                     auto modified = chunks;
                     modified.front().text = "To display a spectrogram, create a new track.";
                     engine.setCollection("partiels", modified);
                     expectEquals(embedder.numCalls.load(), 4);
                 });
        testCase("Saved Cache", [&]()
                 {
                     // Another instance (for instance at the next launch) loads the embeddings of the file
                     Rag::EmbeddingCache cache(file);
                     expectEquals(cache.size(), 3_z);
                     Sake::Tests::WordEmbedder embedder;
                     auto const text = juce::String("[Partiels > Guide > Guide > Spectrogram]\nTo display a spectrogram, create a track with a Fourier transform plugin.");
                     expect(cache.get(text) == embedder.computeEmbedding(text));
                     expect(cache.get("unknown").empty());
                 });
        testCase("Invalid File", [&]()
                 {
                     // An invalid file gives an empty cache, which replaces it when it is saved
                     expect(file.replaceWithText("not a cache"));
                     Rag::EmbeddingCache cache(file);
                     expectEquals(cache.size(), 0_z);
                     cache.set("text", {1.0f, 0.0f});
                     cache.save();
                     expectEquals(Rag::EmbeddingCache(file).size(), 1_z);
                     expect(Rag::EmbeddingCache::getFile("model").getParentDirectory() == Sake::getDataDirectory().getChildFile("Cache").getChildFile("Embeddings"));
                 });
        temporary.getFile().deleteRecursively();
    }
};

static RagTest ragTest;

#endif
