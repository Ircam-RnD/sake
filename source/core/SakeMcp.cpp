#include "SakeMcp.h"
#include <array>

namespace
{
    // The versions of the protocol supported by the server, from the latest
    static std::array<std::string, 4_z> const supportedVersions{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};

    // An error of the protocol (an invalid request, or an unknown method, tool, or resource), answered with a JSON-RPC
    // error. The other exceptions are internal errors.
    class ProtocolError
    : public std::runtime_error
    {
    public:
        ProtocolError(int code, std::string const& message)
        : std::runtime_error(message)
        , mCode(code)
        {
        }

        int getCode() const noexcept
        {
            return mCode;
        }

    private:
        int mCode;
    };

    nlohmann::json createResultResponse(nlohmann::json const& id, nlohmann::json const& result)
    {
        nlohmann::json response;
        response["jsonrpc"] = "2.0";
        response["id"] = id;
        response["result"] = result;
        return response;
    }

    // The response of a tool with a text
    nlohmann::json createTextResponse(std::string const& text, bool isError)
    {
        nlohmann::json response;
        response["isError"] = isError;
        response["content"] = nlohmann::json::array({{{"type", "text"}, {"text", text}}});
        return response;
    }

    // The error response of a tool, so that the model can correct its call (the arguments are described in English
    // since the model reads them)
    nlohmann::json createToolErrorResponse(std::string const& text)
    {
        return createTextResponse(text, true);
    }

    // Creates the response of a tool and converts the exceptions into error responses, so that a failure (for instance
    // a server that stops, or an internal error such as std::bad_alloc) is reported to the model instead of an error of
    // the protocol
    nlohmann::json createToolResponse(std::function<nlohmann::json()> const& function)
    {
        try
        {
            return function();
        }
        catch(Sake::Error const& error)
        {
            return createToolErrorResponse(error.what());
        }
        catch(std::exception const& exception)
        {
            return createToolErrorResponse(juce::translate("The documentation cannot be searched because of an internal error: MESSAGE").replace("MESSAGE", juce::String::fromUTF8(exception.what())).toStdString());
        }
    }

    // The tools of the server. The list does not depend on the enabled collections, so that the clients that do not
    // support notifications/tools/list_changed keep working.
    nlohmann::json getTools()
    {
        // clang-format off
        static auto const tools = nlohmann::json::array(
        {
            {
                  {"name", "search_docs"}
                , {"title", "Search the documentation"}
                , {"description", "Perform a semantic search of the documentation related to a query/prompt and return the corresponding document IDs sorted by relevance with their collections, titles, and sections"}
                , {"inputSchema",
                    {
                          {"type", "object"}
                        , {"properties",
                            {
                                  {"query", {{"type", "string"}, {"description", "The search query or prompt to retrieve relevant documents"}}}
                                , {"maxNumDocuments", {{"type", "integer"}, {"minimum", 1}, {"default", 10}, {"description", "The maximum number of documents to retrieve (defaults to 10)"}}}
                            }}
                        , {"required", {"query"}}
                        , {"additionalProperties", false}
                    }}
                , {"annotations", {{"readOnlyHint", true}, {"openWorldHint", false}}}
            },
            {
                  {"name", "load_docs"}
                , {"title", "Load the documentation"}
                , {"description", "Load the content of specific documents by their IDs and return the corresponding document IDs with their collections, titles, sections, and contents"}
                , {"inputSchema",
                    {
                          {"type", "object"}
                        , {"properties",
                            {
                                  {"ids", {{"type", "array"}, {"items", {{"type", "string"}}}, {"minItems", 1}, {"description", "Array of document IDs to load (the IDs returned by search_docs, or the sake:// URIs of the documents, sections, and scripts linked in the contents)"}}}
                                , {"images", {{"type", "string"}, {"enum", {"none", "links", "data"}}, {"default", "none"}, {"description", "How the images of the documents are returned: none (the text only, the default), links (links to the image resources and their local files), or data (the images themselves, to see them)"}}}
                            }}
                        , {"required", {"ids"}}
                        , {"additionalProperties", false}
                    }}
                , {"annotations", {{"readOnlyHint", true}, {"openWorldHint", false}}}
            }
        });
        // clang-format on
        return {{"tools", tools}};
    }

    // Gets the parameters of a request (an empty object if they are not defined)
    nlohmann::json getParams(nlohmann::json const& request)
    {
        if(!request.contains("params"))
        {
            return nlohmann::json::object();
        }
        if(!request.at("params").is_object())
        {
            throw ProtocolError(Sake::Mcp::ErrorCode::invalidParams, "The 'params' field must be an object.");
        }
        return request.at("params");
    }

    // Gets the language of the code block of a script from its MIME type
    std::string getScriptLanguage(juce::String const& mimeType)
    {
        if(mimeType.containsIgnoreCase("python"))
        {
            return "python";
        }
        return mimeType.containsIgnoreCase("shellscript") ? "sh" : "";
    }

    // Gets the fence of a code block that contains a text: longer than the longest sequence of backticks of the text
    std::string getCodeFence(juce::String const& text)
    {
        auto longest = 0;
        auto current = 0;
        for(auto const character : text)
        {
            current = character == '`' ? current + 1 : 0;
            longest = std::max(longest, current);
        }
        return std::string(static_cast<size_t>(std::max(3, longest + 1)), '`');
    }

    // Creates a resource link to an image of a chunk (its file is invalid if the image is not available)
    nlohmann::json createImageLink(Sake::Link const& image, juce::File const& file)
    {
        nlohmann::json link;
        link["type"] = "resource_link";
        link["uri"] = image.destination;
        link["name"] = juce::URL::removeEscapeChars(image.destination.fromLastOccurrenceOf("/", false, false));
        if(file != juce::File())
        {
            link["mimeType"] = Sake::Images::getMimeType(file);
        }
        if(image.text.isNotEmpty())
        {
            link["description"] = image.text;
        }
        return link;
    }

    // Whether a JSON value is a positive integer (an integral number such as 3.0 is accepted, since some models write
    // the integers as numbers)
    bool isPositiveInteger(nlohmann::json const& value)
    {
        if(value.is_number_integer())
        {
            return value.get<long long>() >= 1;
        }
        if(value.is_number_float())
        {
            auto const number = value.get<double>();
            return number >= 1.0 && number <= 1.0e9 && std::floor(number) == number;
        }
        return false;
    }
} // namespace

nlohmann::json Sake::Mcp::createErrorResponse(nlohmann::json const& id, int code, std::string const& message)
{
    nlohmann::json response;
    response["jsonrpc"] = "2.0";
    response["id"] = id;
    response["error"]["code"] = code;
    response["error"]["message"] = message;
    return response;
}

void Sake::Mcp::Dispatcher::setCollections(std::vector<Collection> const& collections)
{
    auto copy = std::make_shared<std::vector<Collection> const>(collections);
    std::lock_guard<std::mutex> lock(mMutex);
    mCollections = std::move(copy);
}

std::shared_ptr<std::vector<Sake::Collection> const> Sake::Mcp::Dispatcher::getCollections() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mCollections;
}

void Sake::Mcp::Dispatcher::setEngine(std::shared_ptr<Rag::Engine> engine)
{
    std::lock_guard<std::mutex> lock(mMutex);
    mEngine = std::move(engine);
}

void Sake::Mcp::Dispatcher::setSearchOptions(Rag::SearchOptions const& options)
{
    std::lock_guard<std::mutex> lock(mMutex);
    mSearchOptions = options;
}

void Sake::Mcp::Dispatcher::setImageLimits(Images::Limits const& limits)
{
    std::lock_guard<std::mutex> lock(mMutex);
    mImageLimits = limits;
}

void Sake::Mcp::Dispatcher::setIndexingCollections(juce::StringArray const& collectionIds)
{
    std::lock_guard<std::mutex> lock(mMutex);
    mIndexingCollections = collectionIds;
}

juce::String Sake::Mcp::Dispatcher::getInstructions() const
{
    // The clients read the instructions once per connection (Claude Desktop keeps its connection for hours, across its
    // conversations), and MCP has no notification for their changes: they describe the collections enabled at
    // connection time, and tell the model that the tools always use the collections enabled when they are called.
    auto const collections = getCollections();
    if(collections->empty())
    {
        return "No documentation collection was enabled in Sake at connection time. The user can enable collections at any time: when the user asks about documentation provided by Sake, call search_docs, which searches the collections enabled when it is called (it returns an error if none is enabled).";
    }
    juce::StringArray titles;
    for(auto const& collection : *collections)
    {
        titles.add(collection.getTitle());
    }
    return "At connection time, documentation was available for: " + titles.joinIntoString(", ") + ". Call search_docs before answering questions about these topics, then load_docs with the relevant IDs. The user can enable or disable collections at any time: search_docs searches the collections enabled when it is called, and each result reports its collection.";
}

nlohmann::json Sake::Mcp::Dispatcher::getStatus() const
{
    auto const [engine, collections, indexing] = [&]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return std::make_tuple(mEngine, mCollections, mIndexingCollections);
    }();
    // A collection is ready once it is indexed (the previous index of a collection that is indexed again is searched)
    auto const indexed = engine != nullptr ? engine->getCollections() : juce::StringArray();
    nlohmann::json status;
    status["version"] = getVersion();
    status["ready"] = std::any_of(collections->cbegin(), collections->cend(), [&](auto const& collection)
                                  {
                                      return indexed.contains(collection.getId());
                                  });
    status["collections"] = nlohmann::json::array();
    for(auto const& collection : *collections)
    {
        auto const& id = collection.getId();
        auto const state = indexing.contains(id) ? "indexing" : (indexed.contains(id) ? "ready" : "unavailable");
        status["collections"].push_back({{"id", id.toStdString()}, {"state", state}});
    }
    return status;
}

nlohmann::json Sake::Mcp::Dispatcher::handleMessage(nlohmann::json const& message)
{
    // The notifications and the responses of the client (to requests that the server does not send) are ignored
    auto const isObject = message.is_object();
    if(isObject && !message.contains("id") && (message.contains("method") || message.contains("result") || message.contains("error")))
    {
        return {};
    }
    if(isObject && !message.contains("method") && (message.contains("result") || message.contains("error")))
    {
        return {};
    }
    // The batches of JSON-RPC are not supported (they have been removed from the protocol in its version 2025-06-18)
    if(!isObject)
    {
        return createErrorResponse(nullptr, ErrorCode::invalidRequest, "The message must be a JSON-RPC request object.");
    }
    auto const& id = message.at("id");
    if(!id.is_string() && !id.is_number_integer())
    {
        return createErrorResponse(nullptr, ErrorCode::invalidRequest, "The 'id' field must be a string or an integer.");
    }
    try
    {
        return createResultResponse(id, getResult(message));
    }
    catch(ProtocolError const& error)
    {
        return createErrorResponse(id, error.getCode(), error.what());
    }
    catch(std::exception const& exception)
    {
        // An internal error (for instance std::bad_alloc or a bug): the request fails, but the server keeps running
        juce::Logger::writeToLog("Sake MCP: internal error: " + juce::String::fromUTF8(exception.what()));
        return createErrorResponse(id, ErrorCode::internalError, std::string("Internal error: ") + exception.what());
    }
    catch(...)
    {
        juce::Logger::writeToLog("Sake MCP: internal error: unknown exception");
        return createErrorResponse(id, ErrorCode::internalError, "Internal error: unknown exception");
    }
}

std::string Sake::Mcp::Dispatcher::handleMessage(std::string const& message)
{
    auto const json = nlohmann::json::parse(message, nullptr, false);
    auto const response = json.is_discarded() ? createErrorResponse(nullptr, ErrorCode::parseError, "Parse error: the message is not valid JSON.") : handleMessage(json);
    // The invalid UTF-8 sequences are replaced, so that the serialization never throws
    return response.is_null() ? std::string() : response.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

nlohmann::json Sake::Mcp::Dispatcher::getResult(nlohmann::json const& request)
{
    if(!request.contains("method") || !request.at("method").is_string())
    {
        throw ProtocolError(ErrorCode::invalidRequest, "The 'method' field is required and must be a string.");
    }
    auto const method = request.at("method").get<std::string>();
    auto const params = getParams(request);
    if(method == "initialize")
    {
        // The version requested by the client is used if it is supported, otherwise the latest version is proposed
        auto const requestedVersion = params.contains("protocolVersion") && params.at("protocolVersion").is_string() ? params.at("protocolVersion").get<std::string>() : std::string();
        auto const isSupported = std::find(supportedVersions.cbegin(), supportedVersions.cend(), requestedVersion) != supportedVersions.cend();
        nlohmann::json result;
        result["protocolVersion"] = isSupported ? requestedVersion : supportedVersions.front();
        result["capabilities"]["tools"] = nlohmann::json::object();
        result["capabilities"]["resources"] = nlohmann::json::object();
        result["serverInfo"]["name"] = "sake";
        result["serverInfo"]["title"] = "Sake";
        result["serverInfo"]["version"] = getVersion();
        result["instructions"] = getInstructions();
        return result;
    }
    if(method == "ping")
    {
        return nlohmann::json::object();
    }
    if(method == "tools/list")
    {
        return getTools();
    }
    if(method == "tools/call")
    {
        return callTool(params);
    }
    if(method == "resources/list")
    {
        return listResources();
    }
    if(method == "resources/read")
    {
        return readResource(params);
    }
    if(method == "resources/templates/list")
    {
        return {{"resourceTemplates", nlohmann::json::array()}};
    }
    throw ProtocolError(ErrorCode::methodNotFound, "Method not found: " + method);
}

nlohmann::json Sake::Mcp::Dispatcher::callTool(nlohmann::json const& params)
{
    if(!params.contains("name") || !params.at("name").is_string())
    {
        throw ProtocolError(ErrorCode::invalidParams, "The 'name' field is required and must be a string.");
    }
    auto const name = params.at("name").get<std::string>();
    if(name != "search_docs" && name != "load_docs")
    {
        throw ProtocolError(ErrorCode::invalidParams, "Unknown tool: " + name);
    }

    // The invalid arguments are tool execution errors, so that the model can correct its call
    auto const arguments = params.contains("arguments") ? params.at("arguments") : nlohmann::json::object();
    if(!arguments.is_object())
    {
        return createToolErrorResponse("The 'arguments' field must be an object.");
    }
    if(name == "search_docs")
    {
        if(!arguments.contains("query") || !arguments.at("query").is_string())
        {
            return createToolErrorResponse("The 'query' argument is required and must be a string.");
        }
        auto maxNumDocuments = 10_z;
        if(arguments.contains("maxNumDocuments"))
        {
            auto const& value = arguments.at("maxNumDocuments");
            if(!isPositiveInteger(value))
            {
                return createToolErrorResponse("The 'maxNumDocuments' argument must be a positive integer.");
            }
            maxNumDocuments = static_cast<size_t>(value.get<double>());
        }
        return searchDocs(juce::String::fromUTF8(arguments.at("query").get<std::string>().c_str()), maxNumDocuments);
    }

    static auto constexpr idsError = "The 'ids' argument is required and must be a non-empty array of strings.";
    if(!arguments.contains("ids") || !arguments.at("ids").is_array() || arguments.at("ids").empty())
    {
        return createToolErrorResponse(idsError);
    }
    std::vector<juce::String> ids;
    for(auto const& id : arguments.at("ids"))
    {
        if(!id.is_string())
        {
            return createToolErrorResponse(idsError);
        }
        ids.push_back(juce::String::fromUTF8(id.get<std::string>().c_str()).trim());
    }
    auto const images = arguments.contains("images") && arguments.at("images").is_string() ? arguments.at("images").get<std::string>() : std::string();
    if(arguments.contains("images") && images != "none" && images != "links" && images != "data")
    {
        return createToolErrorResponse("The 'images' argument must be \"none\", \"links\", or \"data\".");
    }
    return loadDocs(ids, images.empty() ? std::string("none") : images);
}

nlohmann::json Sake::Mcp::Dispatcher::searchDocs(juce::String const& query, size_t maxNumDocuments) const
{
    // The engine is shared, so that it can be replaced while it searches
    std::shared_ptr<Rag::Engine> engine;
    Rag::SearchOptions options;
    std::shared_ptr<std::vector<Collection> const> collections;
    juce::StringArray indexing;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        engine = mEngine;
        options = mSearchOptions;
        collections = mCollections;
        indexing = mIndexingCollections;
    }
    // The enabled collections that are not searched yet, since they are being indexed
    juce::StringArray pendingTitles;
    auto const indexed = engine != nullptr ? engine->getCollections() : juce::StringArray();
    for(auto const& collection : *collections)
    {
        if(indexing.contains(collection.getId()) && !indexed.contains(collection.getId()))
        {
            pendingTitles.add(collection.getTitle());
        }
    }
    auto const pendingNote = pendingTitles.isEmpty() ? std::string() : "\n\nNote: the documentation of " + pendingTitles.joinIntoString(", ").toStdString() + " is being indexed and is not searched yet.";
    options.maxChunks = maxNumDocuments;
    return createToolResponse([&]()
                              {
                                  if(engine == nullptr)
                                  {
                                      throw Error(juce::translate("The documentation search is not available because the RAG models are not installed. The user can download the RAG models from the settings of Sake."));
                                  }
                                  if(!engine->isIndexed() && !pendingTitles.isEmpty())
                                  {
                                      throw Error(juce::translate("The documentation is being indexed: try again in a moment."));
                                  }
                                  if(!engine->isIndexed())
                                  {
                                      throw Error(juce::translate("The documentation search is not available because the documentation is not indexed (no documentation is enabled, or the indexation failed or was aborted)."));
                                  }
                                  auto const results = engine->search(query, options);
                                  if(results.empty())
                                  {
                                      return createTextResponse("No relevant document was found." + pendingNote, false);
                                  }
                                  std::string message = "Relevant documents:\n";
                                  for(auto index = 0_z; index < results.size(); ++index)
                                  {
                                      auto const& [chunk, score] = results.at(index);
                                      message += "\n";
                                      message += "[" + std::to_string(index + 1) + "]" + "\n";
                                      message += "ID: " + chunk.id.toStdString() + "\n";
                                      if(chunk.collection.isNotEmpty())
                                      {
                                          message += "Collection: " + chunk.collection.toStdString() + "\n";
                                      }
                                      message += "Title: " + chunk.document.toStdString() + "\n";
                                      message += "Section: " + chunk.section.toStdString() + "\n";
                                      message += "Score: " + std::to_string(score) + "\n";
                                  }
                                  message += "\nRetrieve the contents of the documentation using the load_docs tool with the IDs of the documents." + pendingNote;
                                  return createTextResponse(message, false);
                              });
}

nlohmann::json Sake::Mcp::Dispatcher::loadDocs(std::vector<juce::String> const& ids, std::string const& mode) const
{
    // The collections are shared, so that the images are encoded without the lock (no structured binding: the lambdas
    // below use the collections, and Clang 14 cannot capture a structured binding)
    std::shared_ptr<std::vector<Collection> const> collections;
    Images::Limits limits;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        collections = mCollections;
        limits = mImageLimits;
    }
    if(collections->empty())
    {
        return createToolErrorResponse(juce::translate("The documentation cannot be loaded because no documentation is enabled.").toStdString());
    }

    // Finds the script designated by a URI, with the title of its collection
    auto const findScript = [&](juce::String const& uri) -> std::pair<Resource const*, juce::String>
    {
        for(auto const& collection : *collections)
        {
            if(auto const* resource = collection.findResource(uri); resource != nullptr && resource->type == Resource::Type::script)
            {
                return {resource, collection.getTitle()};
            }
        }
        return {nullptr, {}};
    };

    // The chunks in the requested order (each chunk once): an identifier designates a chunk, or the chunks of a section
    // or of a document (the URIs of the links of the contents), or a script (the URI of a link of the contents)
    std::vector<Chunk> chunks;
    std::vector<std::pair<Resource const*, juce::String>> scripts;
    std::set<juce::String> addedIds;
    juce::StringArray unknownIds;
    for(auto const& id : ids)
    {
        auto isFound = false;
        for(auto const& collection : *collections)
        {
            for(auto const& chunk : collection.findChunks(id))
            {
                isFound = true;
                if(addedIds.insert(chunk.id).second)
                {
                    chunks.push_back(chunk);
                }
            }
        }
        if(isFound)
        {
            continue;
        }
        auto const script = findScript(id);
        if(script.first == nullptr)
        {
            unknownIds.addIfNotAlreadyThere(id);
        }
        else if(addedIds.insert(script.first->id).second)
        {
            scripts.push_back(script);
        }
    }
    static std::string const outdatedHint = "The IDs may be outdated: search the documentation again using the search_docs tool to get the current IDs.";
    if(chunks.empty() && scripts.empty())
    {
        return createToolErrorResponse("No document was found for the given ids. " + outdatedHint);
    }

    std::string text = "Relevant documents:\n";
    for(auto const& chunk : chunks)
    {
        text += "\n--------\n";
        text += "ID: " + chunk.id.toStdString() + "\n";
        if(chunk.collection.isNotEmpty())
        {
            text += "Collection: " + chunk.collection.toStdString() + "\n";
        }
        text += "Title: " + chunk.document.toStdString() + "\n";
        text += "Section: " + chunk.section.toStdString() + "\n";
        text += "Content:\n" + chunk.content.toStdString() + "\n";
    }
    // The scripts are returned as they are in a code block, with their local file, so that the agents that can run
    // commands can run them
    for(auto const& [script, collectionTitle] : scripts)
    {
        auto const fence = getCodeFence(script->content);
        text += "\n--------\n";
        text += "ID: " + script->id.toStdString() + "\n";
        text += "Collection: " + collectionTitle.toStdString() + "\n";
        text += "Script: " + script->title.toStdString() + "\n";
        text += "Local file: " + script->file.getFullPathName().toStdString() + "\n";
        text += "Content:\n" + fence + getScriptLanguage(script->mimeType) + "\n" + script->content.trimEnd().toStdString() + "\n" + fence + "\n";
    }
    if(!unknownIds.isEmpty())
    {
        text += "\nUnknown IDs: " + unknownIds.joinIntoString(", ").toStdString() + ". " + outdatedHint + "\n";
    }

    // The scripts linked by the chunks that are not loaded (in the order of the chunks, each script once)
    juce::StringArray linkedScripts;
    std::set<juce::String> scriptUris;
    for(auto const& chunk : chunks)
    {
        for(auto const& link : chunk.links)
        {
            auto const* script = link.type == Link::Type::link ? findScript(link.destination).first : nullptr;
            if(script != nullptr && addedIds.count(script->id) == 0_z && scriptUris.insert(script->id).second)
            {
                linkedScripts.add("- " + script->id + (link.text.isNotEmpty() ? ": " + link.text : juce::String()) + " (local file: " + script->file.getFullPathName() + ")");
            }
        }
    }
    if(!linkedScripts.isEmpty())
    {
        text += "\nThe documents link to scripts. To read a script, call load_docs with its URI; to run it, use its local file:\n" + linkedScripts.joinIntoString("\n").toStdString() + "\n";
    }
    text += "\nSearch for complementary documentation using the search_docs tool.";

    // The images of the chunks (in the order of the chunks, each image once), except the remote images, which are only
    // links in the text
    std::vector<Link> images;
    std::set<juce::String> uris;
    for(auto const& chunk : chunks)
    {
        for(auto const& image : chunk.links)
        {
            if(image.type == Link::Type::image && image.destination.startsWith(Collection::scheme) && uris.insert(image.destination).second)
            {
                images.push_back(image);
            }
        }
    }
    auto response = createTextResponse({}, false);
    auto& content = response["content"];
    if(images.empty())
    {
        content.at(0)["text"] = text;
        return response;
    }
    auto const numImages = std::to_string(images.size()) + (images.size() == 1_z ? " image" : " images");
    if(mode == "none")
    {
        text += "\nThe documents contain " + numImages + " (Markdown images whose destination is a sake:// URI). To get them, call load_docs again with the same IDs and the images argument \"links\" (links to the image resources and to their local files) or \"data\" (the images themselves).";
        content.at(0)["text"] = text;
        return response;
    }

    auto numData = 0_z;
    text += mode == "data" ? "\nImages (" + numImages + ", in the order of the contents that follow the text):\n" : "\nImages (" + numImages + ", in the order of the links that follow the text):\n";
    for(auto const& image : images)
    {
        // The file of the image is the file of its resource
        auto const file = [&]()
        {
            for(auto const& collection : *collections)
            {
                if(auto const* resource = collection.findResource(image.destination); resource != nullptr && resource->type == Resource::Type::image)
                {
                    return resource->file;
                }
            }
            return juce::File();
        }();
        auto line = "- " + image.destination.toStdString() + (image.text.isNotEmpty() ? ": " + image.text.toStdString() : std::string());
        if(file != juce::File())
        {
            line += " (local file: " + file.getFullPathName().toStdString() + ")";
        }
        if(mode == "links")
        {
            content.push_back(createImageLink(image, file));
            text += line + "\n";
            continue;
        }
        // The images beyond the limits are returned as links
        if(file == juce::File())
        {
            line += " [returned as a link: the image is not available]";
            content.push_back(createImageLink(image, file));
        }
        else if(numData >= limits.maxImages)
        {
            line += " [returned as a link: a response contains at most " + std::to_string(limits.maxImages) + " images]";
            content.push_back(createImageLink(image, file));
        }
        else
        {
            try
            {
                auto const data = Images::encode(file, limits);
                content.push_back({{"type", "image"}, {"data", juce::Base64::toBase64(data.data.getData(), data.data.getSize())}, {"mimeType", data.mimeType}});
                ++numData;
            }
            catch(Error const& error)
            {
                line += std::string(" [returned as a link: ") + error.what() + "]";
                content.push_back(createImageLink(image, file));
            }
        }
        text += line + "\n";
    }
    content.at(0)["text"] = text;
    return response;
}

nlohmann::json Sake::Mcp::Dispatcher::listResources() const
{
    nlohmann::json result;
    result["resources"] = nlohmann::json::array();
    for(auto const& collection : *getCollections())
    {
        for(auto const& resource : collection.getResources())
        {
            // The media files are not listed: they are readable resources, whose links are returned by load_docs
            if(resource.type != Resource::Type::text && resource.type != Resource::Type::script)
            {
                continue;
            }
            nlohmann::json item;
            item["uri"] = resource.id;
            item["name"] = resource.title;
            item["title"] = resource.title;
            item["description"] = collection.getTitle() + " documentation";
            item["mimeType"] = resource.mimeType;
            result["resources"].push_back(std::move(item));
        }
    }
    return result;
}

nlohmann::json Sake::Mcp::Dispatcher::readResource(nlohmann::json const& params) const
{
    if(!params.contains("uri") || !params.at("uri").is_string())
    {
        throw ProtocolError(ErrorCode::invalidParams, "The 'uri' field is required and must be a string.");
    }
    auto const uri = params.at("uri").get<std::string>();
    for(auto const& collection : *getCollections())
    {
        auto const* resource = collection.findResource(juce::String::fromUTF8(uri.c_str()));
        if(resource == nullptr)
        {
            continue;
        }
        nlohmann::json content;
        content["uri"] = uri;
        content["mimeType"] = resource->mimeType;
        if(resource->type == Resource::Type::text || resource->type == Resource::Type::script)
        {
            content["text"] = resource->content;
            return {{"contents", nlohmann::json::array({content})}};
        }
        // The media files are returned as they are (the clients that read them have asked for them)
        juce::MemoryBlock data;
        if(resource->file.loadFileAsData(data))
        {
            content["blob"] = juce::Base64::toBase64(data.getData(), data.getSize());
            return {{"contents", nlohmann::json::array({content})}};
        }
    }
    throw ProtocolError(ErrorCode::resourceNotFound, "Resource not found: " + uri);
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>
#include <juce_graphics/juce_graphics.h>

class McpTest
: public juce::UnitTest
{
public:
    McpTest()
    : juce::UnitTest("Mcp", "Mcp")
    {
    }

    ~McpTest() override = default;

    void runTest() override
    {
        beginTest("Setup");
        auto const found = Sake::Collection::findCollections(Sake::Tests::getResourcesDirectory().getChildFile("repository"), 1200);
        auto const& collections = found.value;
        Sake::Tests::WordEmbedder embedder;
        Sake::Tests::WordReranker reranker;
        auto const engine = std::make_shared<Sake::Rag::Engine>(embedder, reranker);
        Sake::Mcp::Dispatcher dispatcher;
        dispatcher.setSearchOptions({.maxChunks = 10_z, .minScore = 0.01f, .maxDistance = 2.0f, .numCandidates = 100_z});

        testProtocol(dispatcher);
        testUnavailable(dispatcher, engine, collections);
        auto const chunks = Sake::Collection::getChunks(collections);
        engine->setChunks(chunks);
        dispatcher.setCollections(collections);
        testTools(dispatcher);
        testLoadDocs(dispatcher);
        testInternalErrors(dispatcher, chunks);
        dispatcher.setEngine(engine);
        testImages(dispatcher);
        testResources(dispatcher, collections);
        testScripts();
    }

private:
    nlohmann::json request(Sake::Mcp::Dispatcher& dispatcher, std::string const& method, nlohmann::json const& params = nlohmann::json::object())
    {
        return dispatcher.handleMessage(nlohmann::json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}, {"params", params}});
    }

    int getErrorCode(nlohmann::json const& response)
    {
        return response.contains("error") ? response.at("error").value("code", 0) : 0;
    }

    nlohmann::json callTool(Sake::Mcp::Dispatcher& dispatcher, std::string const& toolName, nlohmann::json const& arguments)
    {
        auto const response = request(dispatcher, "tools/call", {{"name", toolName}, {"arguments", arguments}});
        return response.value("result", nlohmann::json::object());
    }

    void testProtocol(Sake::Mcp::Dispatcher& dispatcher)
    {
        beginTest("Protocol");

        testCase("Initialize", [&]()
                 {
                     auto const response = request(dispatcher, "initialize", {{"protocolVersion", "2025-06-18"}, {"capabilities", nlohmann::json::object()}});
                     expectEquals(response.value("id", 0), 1);
                     auto const& result = response.at("result");
                     expectEquals(result.value("protocolVersion", std::string()), std::string("2025-06-18"));
                     expectEquals(result.at("serverInfo").value("name", std::string()), std::string("sake"));
                     expect(result.at("capabilities").contains("tools") && result.at("capabilities").contains("resources"));
                     expect(juce::String(result.value("instructions", std::string())).contains("No documentation collection was enabled in Sake at connection time."));
                     // An unknown version is answered with the latest version
                     auto const unknown = request(dispatcher, "initialize", {{"protocolVersion", "1999-01-01"}});
                     expectEquals(unknown.at("result").value("protocolVersion", std::string()), std::string("2025-11-25"));
                 });
        testCase("Notifications And Responses", [&]()
                 {
                     expect(dispatcher.handleMessage(nlohmann::json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}).is_null());
                     expect(dispatcher.handleMessage(nlohmann::json{{"jsonrpc", "2.0"}, {"id", 3}, {"result", nlohmann::json::object()}}).is_null());
                     expect(dispatcher.handleMessage(std::string(R"({"jsonrpc": "2.0", "method": "notifications/cancelled"})")).empty());
                 });
        testCase("Errors", [&]()
                 {
                     expect(request(dispatcher, "ping").at("result") == nlohmann::json::object());
                     expectEquals(getErrorCode(request(dispatcher, "unknown")), Sake::Mcp::ErrorCode::methodNotFound);
                     expectEquals(getErrorCode(request(dispatcher, "tools/call", {{"name", "unknown"}})), Sake::Mcp::ErrorCode::invalidParams);
                     expectEquals(getErrorCode(request(dispatcher, "tools/call", nlohmann::json::object())), Sake::Mcp::ErrorCode::invalidParams);
                     expectEquals(getErrorCode(request(dispatcher, "resources/read", {{"uri", "sake://unknown/Document"}})), Sake::Mcp::ErrorCode::resourceNotFound);
                     expectEquals(getErrorCode(dispatcher.handleMessage(nlohmann::json{{"id", 2}})), Sake::Mcp::ErrorCode::invalidRequest);
                     expectEquals(getErrorCode(dispatcher.handleMessage(nlohmann::json{{"id", 2}, {"method", "ping"}, {"params", "invalid"}})), Sake::Mcp::ErrorCode::invalidParams);
                     expectEquals(getErrorCode(dispatcher.handleMessage(nlohmann::json{{"id", nlohmann::json::array()}, {"method", "ping"}})), Sake::Mcp::ErrorCode::invalidRequest);
                     expectEquals(getErrorCode(dispatcher.handleMessage(nlohmann::json::array({{{"id", 1}, {"method", "ping"}}}))), Sake::Mcp::ErrorCode::invalidRequest);
                     auto const parseError = nlohmann::json::parse(dispatcher.handleMessage(std::string("{invalid")));
                     expectEquals(getErrorCode(parseError), Sake::Mcp::ErrorCode::parseError);
                     expect(parseError.at("id").is_null());
                 });
        testCase("Tools List", [&]()
                 {
                     auto const tools = request(dispatcher, "tools/list").at("result").at("tools");
                     expectEquals(static_cast<int>(tools.size()), 2);
                     for(auto const& tool : tools)
                     {
                         expect(tool.at("inputSchema").value("type", std::string()) == "object");
                         expect(!tool.contains("outputSchema"));
                     }
                     expectEquals(tools.at(0).at("inputSchema").at("properties").at("maxNumDocuments").value("type", std::string()), std::string("integer"));
                     expectEquals(tools.at(1).at("inputSchema").at("properties").at("ids").value("minItems", 0), 1);
                 });
    }

    void testUnavailable(Sake::Mcp::Dispatcher& dispatcher, std::shared_ptr<Sake::Rag::Engine> const& engine, std::vector<Sake::Collection> const& collections)
    {
        beginTest("Unavailable");

        testCase("Models Not Loaded", [&]()
                 {
                     auto const search = callTool(dispatcher, "search_docs", {{"query", "spectrogram"}});
                     expect(search.value("isError", false));
                     expect(Sake::Tests::getText(search).contains("RAG models are not installed"), Sake::Tests::getText(search));
                     auto const load = callTool(dispatcher, "load_docs", {{"ids", {"sake://partiels/Spectrogram#window-size.1"}}});
                     expect(load.value("isError", false));
                     expect(Sake::Tests::getText(load).contains("no documentation is enabled"), Sake::Tests::getText(load));
                     expect(!dispatcher.getStatus().value("ready", true));
                 });
        testCase("Not Indexed", [&]()
                 {
                     dispatcher.setEngine(engine);
                     auto const search = callTool(dispatcher, "search_docs", {{"query", "spectrogram"}});
                     expect(search.value("isError", false));
                     expect(Sake::Tests::getText(search).contains("not indexed"), Sake::Tests::getText(search));
                     expect(!dispatcher.getStatus().value("ready", true));
                 });
        testCase("Indexing", [&]()
                 {
                     // No collection is searched yet
                     dispatcher.setCollections(collections);
                     dispatcher.setIndexingCollections({"partiels"});
                     auto const search = callTool(dispatcher, "search_docs", {{"query", "spectrogram"}});
                     expect(search.value("isError", false));
                     expect(Sake::Tests::getText(search).contains("being indexed"), Sake::Tests::getText(search));
                     auto const status = dispatcher.getStatus();
                     expect(!status.value("ready", true));
                     auto const& states = status.at("collections");
                     expect(std::any_of(states.begin(), states.end(), [](auto const& state)
                                        {
                                            return state.value("id", std::string()) == "partiels" && state.value("state", std::string()) == "indexing";
                                        }),
                            status.dump());
                     dispatcher.setIndexingCollections({});
                     dispatcher.setCollections({});
                 });
    }

    void testTools(Sake::Mcp::Dispatcher& dispatcher)
    {
        beginTest("Tools");

        testCase("Search And Load", [&]()
                 {
                     auto const search = callTool(dispatcher, "search_docs", {{"query", "window size samples fourier transform resolution"}, {"maxNumDocuments", 2}});
                     expect(!search.value("isError", true), Sake::Tests::getText(search));
                     auto const ids = Sake::Tests::getIdsFromSearch(search);
                     expectEquals(static_cast<int>(ids.size()), 2);
                     if(!ids.empty())
                     {
                         expectEquals(juce::String(ids.front()), juce::String("sake://partiels/Spectrogram#window-size.1"));
                     }
                     auto const text = Sake::Tests::getText(search);
                     expect(text.contains("Collection: Partiels") && text.contains("Title: Spectrogram") && text.contains("Section: Spectrogram > Window Size"), text);
                     auto const load = callTool(dispatcher, "load_docs", {{"ids", ids}});
                     expect(!load.value("isError", true), Sake::Tests::getText(load));
                     expect(Sake::Tests::getText(load).contains("Content:"), Sake::Tests::getText(load));
                     // An integral number is accepted as an integer
                     expect(!callTool(dispatcher, "search_docs", {{"query", "window"}, {"maxNumDocuments", 3.0}}).value("isError", true));
                     // The searches without relevant chunks are not errors
                     auto const nothing = callTool(dispatcher, "search_docs", {{"query", "weather"}});
                     expect(!nothing.value("isError", true));
                     expectEquals(Sake::Tests::getText(nothing), juce::String("No relevant document was found."));
                 });
        testCase("Invalid Arguments", [&]()
                 {
                     // clang-format off
                     std::vector<std::pair<std::string, nlohmann::json>> const calls
                     {
                           {"search_docs", nlohmann::json::object()}
                         , {"search_docs", {{"query", 1}}}
                         , {"search_docs", {{"query", "window"}, {"maxNumDocuments", 0}}}
                         , {"search_docs", {{"query", "window"}, {"maxNumDocuments", 2.5}}}
                         , {"search_docs", {{"query", "window"}, {"maxNumDocuments", "2"}}}
                         , {"search_docs", "window"}
                         , {"load_docs", nlohmann::json::object()}
                         , {"load_docs", {{"ids", nlohmann::json::array()}}}
                         , {"load_docs", {{"ids", "sake://partiels/Spectrogram#window-size.1"}}}
                         , {"load_docs", {{"ids", {1, 2}}}}
                         , {"load_docs", {{"ids", {"sake://partiels/Spectrogram#window-size.1"}}, {"images", "all"}}}
                         , {"load_docs", {{"ids", {"sake://partiels/Spectrogram#window-size.1"}}, {"images", true}}}
                     };
                     // clang-format on
                     for(auto const& [name, arguments] : calls)
                     {
                         auto const response = callTool(dispatcher, name, arguments);
                         expect(response.value("isError", false), name + " " + arguments.dump());
                     }
                 });
        testCase("Instructions And Status", [&]()
                 {
                     auto const instructions = dispatcher.getInstructions();
                     expect(instructions.contains("At connection time, documentation was available for: Partiels, Spectral analysis."), instructions);
                     auto const status = dispatcher.getStatus();
                     expect(status.value("ready", false));
                     expectEquals(status.value("version", std::string()), Sake::getVersion().toStdString());
                     expectEquals(static_cast<int>(status.at("collections").size()), 2);
                     expectEquals(status.at("collections").at(0).value("state", std::string()), std::string("ready"));
                 });
    }

    void testLoadDocs(Sake::Mcp::Dispatcher& dispatcher)
    {
        using Sake::Tests::getText;
        beginTest("Load Docs");

        static auto const windowSize = std::string("sake://partiels/Spectrogram#window-size.1");
        static auto const colorMap = std::string("sake://partiels/Spectrogram#color-map.1");
        testCase("Requested Order", [&]()
                 {
                     auto const load = callTool(dispatcher, "load_docs", {{"ids", {colorMap, windowSize, colorMap}}});
                     expect(!load.value("isError", true));
                     auto const text = getText(load);
                     auto const colorMapPosition = text.indexOf("ID: " + colorMap);
                     auto const windowSizePosition = text.indexOf("ID: " + windowSize);
                     expect(colorMapPosition >= 0 && windowSizePosition > colorMapPosition, text);
                     // The duplicated identifiers are loaded once
                     expect(text.indexOf(colorMapPosition + 1, "ID: " + colorMap) < 0, text);
                     expect(text.contains("Collection: Partiels") && text.contains("Title: Spectrogram") && text.contains("Section: Spectrogram > Color Map"), text);
                     expect(text.contains("Content:\nThe color map of the spectrogram track"), text);
                     expect(!text.contains("Unknown IDs"), text);
                 });
        testCase("Unknown Identifiers", [&]()
                 {
                     auto const mixed = callTool(dispatcher, "load_docs", {{"ids", {windowSize, "spectrogram-window-size-1", " " + colorMap + " "}}});
                     expect(!mixed.value("isError", true));
                     auto const text = getText(mixed);
                     expect(text.contains("ID: " + windowSize) && text.contains("ID: " + colorMap), text);
                     expect(text.contains("Unknown IDs: spectrogram-window-size-1."), text);
                     expect(text.contains("search_docs"), text);

                     auto const unknown = callTool(dispatcher, "load_docs", {{"ids", {"sake://partiels/Spectrogram#unknown.1"}}});
                     expect(unknown.value("isError", false));
                     expect(getText(unknown).startsWith("No document was found for the given ids."), getText(unknown));
                 });
        testCase("Documents And Sections", [&]()
                 {
                     // The URIs of the links of the contents designate the chunks of a document or of a section, and
                     // the URIs can be decoded
                     auto const document = getText(callTool(dispatcher, "load_docs", {{"ids", {"sake://spectral-analysis/Fourier Transform"}}}));
                     expect(document.contains("ID: sake://spectral-analysis/Fourier%20Transform#"), document);
                     auto const section = getText(callTool(dispatcher, "load_docs", {{"ids", {"sake://partiels/Spectrogram#window-size"}}}));
                     expect(section.contains("ID: " + windowSize) && !section.contains("ID: " + colorMap), section);
                 });
    }

    void testInternalErrors(Sake::Mcp::Dispatcher& dispatcher, std::vector<Sake::Chunk> const& chunks)
    {
        beginTest("Internal Errors");

        testCase("Search Docs", [&]()
                 {
                     // An exception that is not a Sake::Error (for instance std::bad_alloc or a bug) is reported to
                     // the model by the tools instead of being an error of the protocol
                     struct ThrowingReranker
                     : public Sake::Rag::Reranker
                     {
                         float computeScore(juce::String const&, juce::String const&) override
                         {
                             throw std::runtime_error("unexpected failure");
                         }
                     };
                     Sake::Tests::WordEmbedder embedder;
                     ThrowingReranker reranker;
                     auto const engine = std::make_shared<Sake::Rag::Engine>(embedder, reranker);
                     engine->setChunks(chunks);
                     dispatcher.setEngine(engine);
                     auto const search = callTool(dispatcher, "search_docs", {{"query", "window size"}});
                     expect(search.value("isError", false));
                     expect(Sake::Tests::getText(search).contains("internal error") && Sake::Tests::getText(search).contains("unexpected failure"), Sake::Tests::getText(search));
                     // The loading does not use the engine and still works
                     auto const load = callTool(dispatcher, "load_docs", {{"ids", {"sake://partiels/Spectrogram#window-size.1"}}});
                     expect(!load.value("isError", true), Sake::Tests::getText(load));
                     dispatcher.setEngine(nullptr);
                 });
    }

    void testImages(Sake::Mcp::Dispatcher& dispatcher)
    {
        beginTest("Images");

        static auto const uri = std::string("sake://partiels/images/window-size.png");
        auto const loadImages = [&](std::string const& mode)
        {
            return callTool(dispatcher, "load_docs", {{"ids", {"sake://partiels/Spectrogram#window-size.1"}}, {"images", mode}});
        };
        auto const decode = [](nlohmann::json const& content)
        {
            juce::MemoryOutputStream stream;
            juce::Base64::convertFromBase64(stream, content.value("data", std::string()));
            return juce::ImageFileFormat::loadFrom(stream.getData(), stream.getDataSize());
        };
        testCase("None", [&]()
                 {
                     // The images keep their place in the text, and a hint explains how to get them
                     auto const response = callTool(dispatcher, "load_docs", {{"ids", {"sake://partiels/Spectrogram#window-size.1"}}});
                     expectEquals(static_cast<int>(response.at("content").size()), 1);
                     auto const text = Sake::Tests::getText(response);
                     expect(text.contains("](" + uri + ")"), text);
                     expect(text.contains("The documents contain 1 image") && text.contains("\"data\""), text);
                     // The chunks without image have no hint
                     auto const ids = Sake::Tests::getIdsFromSearch(callTool(dispatcher, "search_docs", {{"query", "export results csv file"}, {"maxNumDocuments", 1}}));
                     expect(ids.size() == 1_z && ids.front() != "sake://partiels/Spectrogram#window-size.1");
                     auto const withoutImage = callTool(dispatcher, "load_docs", {{"ids", ids}, {"images", "data"}});
                     expect(!withoutImage.value("isError", true) && withoutImage.at("content").size() == 1_z, withoutImage.dump());
                     expect(!Sake::Tests::getText(withoutImage).contains("Images ("), Sake::Tests::getText(withoutImage));
                 });
        testCase("Links", [&]()
                 {
                     auto const response = loadImages("links");
                     expect(!response.value("isError", true));
                     auto const& content = response.at("content");
                     expectEquals(static_cast<int>(content.size()), 2);
                     if(content.size() == 2_z)
                     {
                         expectEquals(content.at(1).value("type", std::string()), std::string("resource_link"));
                         expectEquals(content.at(1).value("uri", std::string()), uri);
                         expectEquals(content.at(1).value("name", std::string()), std::string("window-size.png"));
                         expectEquals(content.at(1).value("mimeType", std::string()), std::string("image/png"));
                         expectEquals(content.at(1).value("description", std::string()), std::string("Window size parameter in the properties of the spectrogram track"));
                     }
                     auto const imageFile = Sake::Tests::getResourcesDirectory().getChildFile("repository/software/partiels/documents/images/window-size.png");
                     expect(Sake::Tests::getText(response).contains("(local file: " + imageFile.getFullPathName() + ")"), Sake::Tests::getText(response));
                 });
        testCase("Data", [&]()
                 {
                     auto const response = loadImages("data");
                     auto const& content = response.at("content");
                     expectEquals(static_cast<int>(content.size()), 2);
                     if(content.size() == 2_z)
                     {
                         expectEquals(content.at(1).value("type", std::string()), std::string("image"));
                         expectEquals(content.at(1).value("mimeType", std::string()), std::string("image/png"));
                         auto const image = decode(content.at(1));
                         expectEquals(image.getWidth(), 8);
                         expectEquals(image.getHeight(), 4);
                     }
                     // The images are reduced to the maximum dimension
                     dispatcher.setImageLimits({.maxDimension = 2});
                     auto const reduced = loadImages("data");
                     expect(reduced.at("content").size() == 2_z && decode(reduced.at("content").at(1)).getWidth() == 2);
                     // The images beyond the limits are returned as links, and the text says so
                     dispatcher.setImageLimits({.maxImages = 0_z});
                     auto const limited = loadImages("data");
                     expect(limited.at("content").size() == 2_z && limited.at("content").at(1).value("type", std::string()) == "resource_link");
                     expect(Sake::Tests::getText(limited).contains("[returned as a link: a response contains at most 0 images]"), Sake::Tests::getText(limited));
                     dispatcher.setImageLimits({.maxSize = 10_z});
                     auto const tooLarge = loadImages("data");
                     expect(tooLarge.at("content").size() == 2_z && tooLarge.at("content").at(1).value("type", std::string()) == "resource_link");
                     expect(Sake::Tests::getText(tooLarge).contains("is too large"), Sake::Tests::getText(tooLarge));
                     dispatcher.setImageLimits({});
                 });
    }

    void testResources(Sake::Mcp::Dispatcher& dispatcher, std::vector<Sake::Collection> const& collections)
    {
        beginTest("Resources");

        testCase("List And Read", [&]()
                 {
                     auto const resources = request(dispatcher, "resources/list").at("result").at("resources");
                     auto numDocuments = 0_z;
                     for(auto const& collection : collections)
                     {
                         for(auto const& resource : collection.getResources())
                         {
                             numDocuments += resource.type == Sake::Resource::Type::text || resource.type == Sake::Resource::Type::script ? 1_z : 0_z;
                         }
                     }
                     // The documents and the scripts are listed, but not the media files (readable resources whose
                     // links are returned by load_docs)
                     expectEquals(resources.size(), numDocuments);
                     auto const it = std::find_if(resources.cbegin(), resources.cend(), [](auto const& resource)
                                                  {
                                                      return resource.value("name", std::string()) == "Fourier Transform";
                                                  });
                     expect(it != resources.cend());
                     if(it == resources.cend())
                     {
                         return;
                     }
                     expectEquals(it->value("uri", std::string()), std::string("sake://spectral-analysis/Fourier%20Transform"));
                     expectEquals(it->value("mimeType", std::string()), std::string("text/markdown"));
                     auto const read = request(dispatcher, "resources/read", {{"uri", it->at("uri")}});
                     auto const& contents = read.at("result").at("contents");
                     expectEquals(static_cast<int>(contents.size()), 1);
                     expect(juce::String::fromUTF8(contents.at(0).value("text", std::string()).c_str()).contains("Fourier"));
                     expectEquals(getErrorCode(request(dispatcher, "resources/read", nlohmann::json::object())), Sake::Mcp::ErrorCode::invalidParams);

                     // The images are binary resources
                     auto const image = request(dispatcher, "resources/read", {{"uri", "sake://partiels/images/window-size.png"}});
                     auto const& imageContents = image.at("result").at("contents");
                     expectEquals(imageContents.at(0).value("mimeType", std::string()), std::string("image/png"));
                     juce::MemoryOutputStream stream;
                     expect(juce::Base64::convertFromBase64(stream, imageContents.at(0).value("blob", std::string())));
                     expectEquals(static_cast<juce::int64>(stream.getDataSize()), Sake::Tests::getResourcesDirectory().getChildFile("repository/software/partiels/documents/images/window-size.png").getSize());
                 });
    }

    void testScripts()
    {
        using Sake::Tests::getText;
        beginTest("Scripts");

        // A collection whose guide links to two scripts
        juce::TemporaryFile const temporary;
        auto const directory = temporary.getFile();
        auto const write = [&](juce::String const& path, juce::String const& content)
        {
            auto const file = directory.getChildFile(path);
            return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText(content, false, false, "\n");
        };
        expect(write("collection.json", R"({"id": "tools", "title": "Tools"})"));
        expect(write("documents/Guide.md", "# Guide\nRun [the analysis](scripts/analyze.py) then [the export](scripts/export.sh) and [the analysis](scripts/analyze.py) again."));
        expect(write("documents/scripts/analyze.py", "print('```')\n"));
        expect(write("documents/scripts/export.sh", "#!/bin/sh\necho export\n"));
        auto const found = Sake::Collection::findCollections(directory, 1200);
        expect(found.errors.isEmpty() && found.value.size() == 1_z, found.errors.joinIntoString("\n"));
        Sake::Mcp::Dispatcher dispatcher;
        dispatcher.setCollections(found.value);
        auto const scriptsDirectory = directory.getChildFile("documents/scripts");

        testCase("Linked Scripts", [&]()
                 {
                     // The scripts linked by the documents are listed once with their local files
                     auto const load = callTool(dispatcher, "load_docs", {{"ids", {"sake://tools/Guide"}}});
                     expect(!load.value("isError", true));
                     auto const text = getText(load);
                     auto const analyze = "- sake://tools/scripts/analyze.py: the analysis (local file: " + scriptsDirectory.getChildFile("analyze.py").getFullPathName() + ")";
                     auto const exportScript = "- sake://tools/scripts/export.sh: the export (local file: " + scriptsDirectory.getChildFile("export.sh").getFullPathName() + ")";
                     expect(text.contains("The documents link to scripts") && text.contains(analyze + "\n" + exportScript + "\n"), text);
                     expect(text.indexOf(text.indexOf(analyze) + 1, analyze) < 0, text);
                 });
        testCase("Load Scripts", [&]()
                 {
                     // The scripts are loaded as they are, in a code block whose fence is longer than their backticks,
                     // and are not listed again as linked scripts
                     auto const load = callTool(dispatcher, "load_docs", {{"ids", {"sake://tools/Guide", "sake://tools/scripts/analyze.py"}}});
                     expect(!load.value("isError", true));
                     auto const text = getText(load);
                     expect(text.contains("ID: sake://tools/scripts/analyze.py\nCollection: Tools\nScript: scripts/analyze.py\nLocal file: " + scriptsDirectory.getChildFile("analyze.py").getFullPathName() + "\nContent:\n````python\nprint('```')\n````\n"), text);
                     expect(!text.contains("- sake://tools/scripts/analyze.py") && text.contains("- sake://tools/scripts/export.sh"), text);

                     auto const script = callTool(dispatcher, "load_docs", {{"ids", {"sake://tools/scripts/export.sh"}}});
                     expect(!script.value("isError", true));
                     expect(getText(script).contains("Content:\n```sh\n#!/bin/sh\necho export\n```\n"), getText(script));
                 });
        testCase("Resources", [&]()
                 {
                     // The scripts are listed and read as text
                     auto const resources = request(dispatcher, "resources/list").at("result").at("resources");
                     expectEquals(resources.size(), 3_z);
                     auto const read = request(dispatcher, "resources/read", {{"uri", "sake://tools/scripts/export.sh"}});
                     auto const& contents = read.at("result").at("contents");
                     expect(contents.size() == 1_z && contents.at(0).value("mimeType", std::string()) == "text/x-shellscript" && contents.at(0).value("text", std::string()) == "#!/bin/sh\necho export\n", read.dump());
                 });
        directory.deleteRecursively();
    }
};

static McpTest mcpTest;

#endif
