#include "SakeSources.h"
#include "SakeCollection.h"
#include <juce_cryptography/juce_cryptography.h>

namespace
{
    // The version of the protocol requested by the client
    auto constexpr protocolVersion = "2025-06-18";
    // The interval between two synchronizations of a Streamable HTTP server that answers
    auto constexpr synchronizationIntervalMs = 10 * 60 * 1000;
    // The file of the cache directory that records the synchronization
    auto constexpr synchronizationFileName = "synchronization.json";

    std::map<juce::String, juce::String> toMap(nlohmann::json const& json)
    {
        std::map<juce::String, juce::String> map;
        if(json.is_object())
        {
            for(auto const& [key, value] : json.items())
            {
                if(value.is_string())
                {
                    map[juce::String::fromUTF8(key.c_str())] = juce::String::fromUTF8(value.get<std::string>().c_str());
                }
            }
        }
        return map;
    }

    nlohmann::json toJson(std::map<juce::String, juce::String> const& map)
    {
        auto json = nlohmann::json::object();
        for(auto const& [key, value] : map)
        {
            json[key.toStdString()] = value.toStdString();
        }
        return json;
    }

    nlohmann::json loadJson(juce::File const& file)
    {
        if(!file.existsAsFile())
        {
            return nlohmann::json::object();
        }
        try
        {
            auto json = nlohmann::json::parse(file.loadFileAsString().toStdString(), nullptr, true, true);
            if(!json.is_object() || (json.contains("mcpServers") && !json.at("mcpServers").is_object()))
            {
                throw Sake::Error(juce::translate("the MCP servers must be an object."));
            }
            return json;
        }
        catch(nlohmann::json::exception const& exception)
        {
            throw Sake::Error(juce::translate("The configuration FLNAME is not valid: MESSAGE").replace("FLNAME", file.getFullPathName()).replace("MESSAGE", juce::String::fromUTF8(exception.what())));
        }
        catch(Sake::Error const& error)
        {
            throw Sake::Error(juce::translate("The configuration FLNAME is not valid: MESSAGE").replace("FLNAME", file.getFullPathName()).replace("MESSAGE", juce::String::fromUTF8(error.what())));
        }
    }

    // Gets the relative path of the document of a resource: its title, whose characters that cannot be used in the
    // names of the files are replaced (the slashes separate the directories)
    juce::String getDocumentPath(juce::String const& title)
    {
        juce::StringArray segments;
        for(auto segment : juce::StringArray::fromTokens(title.replaceCharacter('\\', '/'), "/", ""))
        {
            segment = segment.replaceCharacters(":*?\"<>|", "-------").trim();
            if(segment.isNotEmpty() && segment != "." && segment != "..")
            {
                segments.add(segment);
            }
        }
        auto const path = segments.joinIntoString("/");
        return path.isEmpty() ? juce::String("resource") : path;
    }

    // Gets the Markdown document of a text content (the JSON contents and the scripts are written in a code block)
    juce::String getDocument(juce::String const& text, juce::String const& mimeType)
    {
        // clang-format off
        static std::vector<std::pair<juce::String, juce::String>> const languages
        {
              {"json", "json"}
            , {"python", "python"}
            , {"shellscript", "sh"}
            , {"x-sh", "sh"}
        };
        // clang-format on
        for(auto const& [type, language] : languages)
        {
            if(mimeType.containsIgnoreCase(type))
            {
                return "```" + language + "\n" + text.trimEnd() + "\n```\n";
            }
        }
        return text;
    }

    // Parses the JSON-RPC messages of the body of a response of a Streamable HTTP server (JSON or server-sent events)
    std::vector<nlohmann::json> parseMessages(juce::String const& content, juce::String const& contentType)
    {
        std::vector<nlohmann::json> messages;
        if(contentType.containsIgnoreCase("text/event-stream"))
        {
            juce::String data;
            auto const flush = [&]()
            {
                if(data.isNotEmpty())
                {
                    auto const message = nlohmann::json::parse(data.toStdString(), nullptr, false);
                    if(!message.is_discarded())
                    {
                        messages.push_back(message);
                    }
                    data.clear();
                }
            };
            for(auto const& line : juce::StringArray::fromLines(content))
            {
                if(line.isEmpty())
                {
                    flush();
                }
                else if(line.startsWith("data:"))
                {
                    data << (data.isEmpty() ? "" : "\n") << line.substring(5).trimStart();
                }
            }
            flush();
            return messages;
        }
        auto const message = nlohmann::json::parse(content.toStdString(), nullptr, false);
        if(message.is_array())
        {
            messages.insert(messages.end(), message.begin(), message.end());
        }
        else if(!message.is_discarded())
        {
            messages.push_back(message);
        }
        return messages;
    }

    // Gets the path of a file of a collection exposed by a server from the part of its URI that follows the root of the
    // collection (percent-decoded, the plus signs are not spaces): the paths outside the collection, and the files that
    // Sake does not read (other than collection.json, queries.json, and the files of the documents directory), give an
    // empty path
    juce::String getCollectionFilePath(juce::String const& relativeUri)
    {
        juce::StringArray segments;
        for(auto const& segment : juce::StringArray::fromTokens(relativeUri.upToFirstOccurrenceOf("?", false, false).upToFirstOccurrenceOf("#", false, false), "/", ""))
        {
            auto const decoded = juce::URL::removeEscapeChars(segment.replace("+", "%2B"));
            if(decoded.isEmpty() || decoded == "." || decoded == ".." || decoded.containsAnyOf("/\\:*?\"<>|"))
            {
                return {};
            }
            segments.add(decoded);
        }
        auto const path = segments.joinIntoString("/");
        auto const isManifest = path == Sake::Collection::manifestFileName || path == Sake::Collection::queriesFileName;
        auto const isDocumentsFile = segments.size() > 1 && segments[0] == Sake::Collection::documentsDirectoryName;
        return isManifest || isDocumentsFile ? path : juce::String();
    }

    // The root of the collection exposed by a server: the URI of its collection.json resource without the name of the
    // file (empty if the server does not expose a collection)
    juce::String getCollectionRoot(std::vector<nlohmann::json> const& resources, juce::String const& name)
    {
        juce::StringArray roots;
        for(auto const& resource : resources)
        {
            auto const uri = juce::String::fromUTF8(resource.at("uri").get<std::string>().c_str());
            if(uri.endsWith(juce::String("/") + Sake::Collection::manifestFileName))
            {
                roots.addIfNotAlreadyThere(uri.dropLastCharacters(juce::String(Sake::Collection::manifestFileName).length()));
            }
        }
        if(roots.size() > 1)
        {
            throw Sake::Error(juce::translate("The MCP server NAME exposes several collections.").replace("NAME", name));
        }
        return roots[0];
    }

    // The fingerprint of a source: its configuration and the modification time and the size of its executable (when
    // the command is an absolute path), hashed since the environment and the headers can contain secrets
    juce::String getFingerprint(Sake::Sources::Source const& source)
    {
        std::vector<std::string> arguments;
        for(auto const& argument : source.arguments)
        {
            arguments.push_back(argument.toStdString());
        }
        nlohmann::json json;
        json["collection"] = source.collection.toStdString();
        json["command"] = source.command.toStdString();
        json["arguments"] = arguments;
        json["environment"] = toJson(source.environment);
        json["url"] = source.url.toStdString();
        json["headers"] = toJson(source.headers);
        if(juce::File::isAbsolutePath(source.command))
        {
            juce::File const executable(source.command);
            if(executable.existsAsFile())
            {
                json["modified"] = executable.getLastModificationTime().toMilliseconds();
                json["size"] = executable.getSize();
            }
        }
        return juce::SHA256(juce::String::fromUTF8(json.dump().c_str()).toUTF8()).toHexString();
    }

    // The fingerprint recorded by the last synchronization of a cache (empty if none)
    juce::String getRecordedFingerprint(juce::File const& directory)
    {
        auto const synchronization = nlohmann::json::parse(directory.getChildFile(synchronizationFileName).loadFileAsString().toStdString(), nullptr, false);
        return synchronization.is_object() ? juce::String::fromUTF8(synchronization.value("fingerprint", std::string()).c_str()) : juce::String();
    }
} // namespace

bool Sake::Sources::Source::operator==(Source const& rhs) const
{
    return std::tie(name, collection, command, arguments, environment, url, headers) == std::tie(rhs.name, rhs.collection, rhs.command, rhs.arguments, rhs.environment, rhs.url, rhs.headers);
}

juce::File Sake::Sources::getConfigurationFile()
{
    return getDataDirectory().getChildFile("mcp-sources.json");
}

juce::File Sake::Sources::getCacheDirectory()
{
    return getDataDirectory().getChildFile("Sources");
}

juce::File Sake::Sources::getSourceDirectory(juce::File const& cacheDirectory, Source const& source)
{
    return cacheDirectory.getChildFile(juce::File::createLegalFileName(source.name));
}

Sake::Outcome<std::vector<Sake::Sources::Source>> Sake::Sources::loadConfiguration(juce::File const& file)
{
    Outcome<std::vector<Source>> outcome;
    auto const json = loadJson(file);
    if(!json.contains("mcpServers"))
    {
        return outcome;
    }
    for(auto const& [key, entry] : json.at("mcpServers").items())
    {
        auto const name = juce::String::fromUTF8(key.c_str());
        auto const error = [&](juce::String const& reason)
        {
            return juce::translate("The MCP source NAME of FLNAME is ignored: MESSAGE").replace("NAME", name).replace("FLNAME", file.getFullPathName()).replace("MESSAGE", reason);
        };
        if(!entry.is_object())
        {
            outcome.errors.add(error(juce::translate("the entry must be an object.")));
            continue;
        }
        Source source;
        source.name = name;
        source.collection = juce::String::fromUTF8(entry.value("collection", std::string()).c_str());
        source.command = juce::String::fromUTF8(entry.value("command", std::string()).c_str());
        source.url = juce::String::fromUTF8(entry.value("url", std::string()).c_str());
        if(entry.contains("args") && entry.at("args").is_array())
        {
            for(auto const& argument : entry.at("args"))
            {
                if(argument.is_string())
                {
                    source.arguments.add(juce::String::fromUTF8(argument.get<std::string>().c_str()));
                }
            }
        }
        source.environment = toMap(entry.value("env", nlohmann::json::object()));
        source.headers = toMap(entry.value("headers", nlohmann::json::object()));
        if(source.collection.isEmpty())
        {
            outcome.errors.add(error(juce::translate("the collection of the documents is not defined.")));
            continue;
        }
        if(source.command.isEmpty() == source.url.isEmpty())
        {
            outcome.errors.add(error(juce::translate("the entry must have a command or a URL.")));
            continue;
        }
        outcome.value.push_back(std::move(source));
    }
    return outcome;
}

Sake::Outcome<juce::Array<juce::File>> Sake::Sources::removeUnusedCaches(juce::File const& file, juce::File const& cacheDirectory)
{
    Outcome<juce::Array<juce::File>> outcome;
    auto const json = loadJson(file);
    if(!cacheDirectory.isDirectory())
    {
        return outcome;
    }
    // The caches of all the entries are kept, even the entries that are not valid
    juce::Array<juce::File> used;
    if(json.contains("mcpServers"))
    {
        for(auto const& item : json.at("mcpServers").items())
        {
            Source source;
            source.name = juce::String::fromUTF8(item.key().c_str());
            used.add(getSourceDirectory(cacheDirectory, source));
        }
    }
    for(auto const& directory : cacheDirectory.findChildFiles(juce::File::findDirectories, false))
    {
        auto const isCache = directory.getChildFile("collection.json").existsAsFile() || directory.getChildFile(synchronizationFileName).existsAsFile();
        if(!isCache || used.contains(directory))
        {
            continue;
        }
        if(directory.deleteRecursively())
        {
            outcome.value.add(directory);
        }
        else
        {
            outcome.errors.add(juce::translate("The cache DIRNAME of a removed MCP source cannot be deleted.").replace("DIRNAME", directory.getFullPathName()));
        }
    }
    return outcome;
}

void Sake::Sources::setSource(juce::File const& file, Source const& source)
{
    auto json = loadJson(file);
    auto& entry = json["mcpServers"][source.name.toStdString()];
    if(!entry.is_object())
    {
        entry = nlohmann::json::object();
    }
    entry["collection"] = source.collection.toStdString();
    if(source.url.isNotEmpty())
    {
        entry["url"] = source.url.toStdString();
        entry.erase("command");
        entry.erase("args");
        if(!source.headers.empty())
        {
            entry["headers"] = toJson(source.headers);
        }
    }
    else
    {
        entry["command"] = source.command.toStdString();
        entry["args"] = nlohmann::json::array();
        for(auto const& argument : source.arguments)
        {
            entry["args"].push_back(argument.toStdString());
        }
        entry.erase("url");
        if(!source.environment.empty())
        {
            entry["env"] = toJson(source.environment);
        }
    }
    if(file.getParentDirectory().createDirectory().failed() || !file.replaceWithText(juce::String::fromUTF8(json.dump(2).c_str()) + "\n", false, false, "\n"))
    {
        throw Error(juce::translate("The configuration FLNAME cannot be written.").replace("FLNAME", file.getFullPathName()));
    }
}

void Sake::Sources::removeSource(juce::File const& file, juce::String const& name)
{
    auto json = loadJson(file);
    if(!json.contains("mcpServers") || !json.at("mcpServers").contains(name.toStdString()))
    {
        return;
    }
    json.at("mcpServers").erase(name.toStdString());
    if(!file.replaceWithText(juce::String::fromUTF8(json.dump(2).c_str()) + "\n", false, false, "\n"))
    {
        throw Error(juce::translate("The configuration FLNAME cannot be written.").replace("FLNAME", file.getFullPathName()));
    }
}

Sake::Sources::Client::Client(Source const& source, int timeoutMs)
: mSource(source)
, mTimeoutMs(timeoutMs)
, mTitle(source.name)
{
    if(mSource.url.isEmpty())
    {
        mProcess = std::make_unique<Process>(mSource.command, mSource.arguments, mSource.environment);
    }
    nlohmann::json params;
    params["protocolVersion"] = protocolVersion;
    params["capabilities"] = nlohmann::json::object();
    params["clientInfo"] = {{"name", "sake"}, {"title", "Sake"}, {"version", getVersion().toStdString()}};
    auto const result = request("initialize", params);
    if(result.contains("serverInfo") && result.at("serverInfo").is_object())
    {
        auto const& information = result.at("serverInfo");
        auto const title = information.value("title", information.value("name", std::string()));
        if(!title.empty())
        {
            mTitle = juce::String::fromUTF8(title.c_str());
        }
    }
    send({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}, false);
}

Sake::Sources::Client::~Client() = default;

juce::String const& Sake::Sources::Client::getTitle() const noexcept
{
    return mTitle;
}

bool Sake::Sources::Client::isAlive() const
{
    return mProcess == nullptr || mProcess->isRunning();
}

nlohmann::json Sake::Sources::Client::request(std::string const& method, nlohmann::json const& params)
{
    auto const response = send({{"jsonrpc", "2.0"}, {"id", mNextId++}, {"method", method}, {"params", params}}, true);
    if(response.contains("error"))
    {
        auto const& error = response.at("error");
        auto const message = error.is_object() ? error.value("message", std::string()) : std::string();
        throw Error(juce::translate("The MCP server NAME answered METHOD with an error: MESSAGE").replace("NAME", mSource.name).replace("METHOD", juce::String(method)).replace("MESSAGE", juce::String::fromUTF8(message.c_str())));
    }
    if(!response.contains("result"))
    {
        throw Error(juce::translate("The MCP server NAME answered METHOD with an invalid response.").replace("NAME", mSource.name).replace("METHOD", juce::String(method)));
    }
    return response.at("result");
}

nlohmann::json Sake::Sources::Client::send(nlohmann::json const& message, bool isRequest)
{
    auto const noAnswer = juce::translate("The MCP server NAME does not answer.").replace("NAME", mSource.name);
    if(mProcess != nullptr)
    {
        mProcess->writeLine(message.dump());
        if(!isRequest)
        {
            return nullptr;
        }
        auto const deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(mTimeoutMs);
        while(juce::Time::getMillisecondCounter() < deadline)
        {
            auto const line = mProcess->readLine(static_cast<int>(deadline - juce::Time::getMillisecondCounter()));
            if(!line.has_value())
            {
                if(mProcess->isOutputClosed())
                {
                    break;
                }
                continue;
            }
            auto const received = nlohmann::json::parse(*line, nullptr, false);
            if(received.is_object() && received.contains("id") && received.at("id") == message.at("id") && !received.contains("method"))
            {
                return received;
            }
            handleMessage(received);
        }
        throw Error(noAnswer);
    }

    // Streamable HTTP: the response is a JSON message or a stream of server-sent events
    juce::String headers = "Content-Type: application/json\r\nAccept: application/json, text/event-stream\r\nMCP-Protocol-Version: ";
    headers << protocolVersion;
    if(mSessionId.isNotEmpty())
    {
        headers << "\r\nMcp-Session-Id: " << mSessionId;
    }
    for(auto const& [name, value] : mSource.headers)
    {
        headers << "\r\n"
                << name << ": " << value;
    }
    auto statusCode = 0;
    juce::StringPairArray responseHeaders;
    auto const options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inPostData)
                             .withExtraHeaders(headers)
                             .withConnectionTimeoutMs(mTimeoutMs)
                             .withStatusCode(&statusCode)
                             .withResponseHeaders(&responseHeaders);
    auto stream = juce::URL(mSource.url).withPOSTData(juce::String::fromUTF8(message.dump().c_str())).createInputStream(options);
    if(stream == nullptr)
    {
        throw Error(noAnswer);
    }
    auto const content = stream->readEntireStreamAsString();
    if(statusCode < 200 || statusCode >= 300)
    {
        throw Error(juce::translate("The MCP server NAME returned the status STATUS.").replace("NAME", mSource.name).replace("STATUS", juce::String(statusCode)));
    }
    for(auto const& key : responseHeaders.getAllKeys())
    {
        if(key.equalsIgnoreCase("Mcp-Session-Id"))
        {
            mSessionId = responseHeaders[key].trim();
        }
    }
    if(!isRequest)
    {
        return nullptr;
    }
    auto contentType = juce::String();
    for(auto const& key : responseHeaders.getAllKeys())
    {
        if(key.equalsIgnoreCase("Content-Type"))
        {
            contentType = responseHeaders[key];
        }
    }
    for(auto const& received : parseMessages(content, contentType))
    {
        if(received.is_object() && received.contains("id") && received.at("id") == message.at("id") && !received.contains("method"))
        {
            return received;
        }
        handleMessage(received);
    }
    throw Error(juce::translate("The MCP server NAME answered METHOD with an invalid response.").replace("NAME", mSource.name).replace("METHOD", juce::String::fromUTF8(message.value("method", std::string()).c_str())));
}

void Sake::Sources::Client::handleMessage(nlohmann::json const& message)
{
    if(!message.is_object() || !message.contains("method"))
    {
        return;
    }
    // The notifications are ignored
    if(!message.contains("id"))
    {
        return;
    }
    auto const method = message.value("method", std::string());
    // The requests of the server: ping is answered, the others are not supported
    if(mProcess != nullptr)
    {
        auto const response = method == "ping" ? nlohmann::json{{"jsonrpc", "2.0"}, {"id", message.at("id")}, {"result", nlohmann::json::object()}} : nlohmann::json{{"jsonrpc", "2.0"}, {"id", message.at("id")}, {"error", {{"code", -32601}, {"message", "Method not found"}}}};
        try
        {
            mProcess->writeLine(response.dump());
        }
        catch(Error const&)
        {
        }
    }
}

bool Sake::Sources::synchronize(Client& client, Source const& source, juce::File const& directory)
{
    // The fingerprint of the source when the synchronization starts (an executable modified meanwhile is synchronized
    // again)
    auto const fingerprint = getFingerprint(source);
    // The resources of the server (all the pages of the list)
    std::vector<nlohmann::json> resources;
    nlohmann::json cursor;
    do
    {
        auto const result = client.request("resources/list", cursor.is_null() ? nlohmann::json::object() : nlohmann::json{{"cursor", cursor}});
        cursor = result.contains("nextCursor") && result.at("nextCursor").is_string() ? result.at("nextCursor") : nlohmann::json();
        if(!result.contains("resources") || !result.at("resources").is_array())
        {
            throw Error(juce::translate("The MCP server NAME answered resources/list with an invalid response.").replace("NAME", source.name));
        }
        for(auto const& resource : result.at("resources"))
        {
            if(resource.is_object() && resource.contains("uri") && resource.at("uri").is_string())
            {
                resources.push_back(resource);
            }
        }
    } while(!cursor.is_null());

    // The text (with Unix line endings, without the carriage returns, for instance of a server on Windows) or the
    // decoded binary data of the contents of a resource, with the MIME type of its contents
    auto const read = [&](nlohmann::json const& resource, bool acceptsBlobs)
    {
        auto mimeType = juce::String::fromUTF8(resource.value("mimeType", std::string()).c_str());
        auto const result = client.request("resources/read", {{"uri", resource.at("uri")}});
        juce::MemoryOutputStream stream;
        for(auto const& content : result.value("contents", nlohmann::json::array()))
        {
            auto const isText = content.is_object() && content.contains("text") && content.at("text").is_string();
            auto const isBlob = acceptsBlobs && content.is_object() && content.contains("blob") && content.at("blob").is_string();
            if(isText)
            {
                stream << juce::String::fromUTF8(content.at("text").get<std::string>().c_str()).removeCharacters("\r");
            }
            if(isBlob && !juce::Base64::convertFromBase64(stream, content.at("blob").get<std::string>()))
            {
                throw Error(juce::translate("The MCP server NAME answered METHOD with an invalid response.").replace("NAME", source.name).replace("METHOD", "resources/read"));
            }
            if(isText || isBlob)
            {
                mimeType = juce::String::fromUTF8(content.value("mimeType", mimeType.toStdString()).c_str());
            }
        }
        return std::make_pair(stream.getMemoryBlock(), mimeType);
    };

    // The files of the cache (relative to the directory), and the number of documents
    std::map<juce::String, juce::MemoryBlock> files;
    auto numDocuments = 0_z;
    auto const addText = [&](juce::String const& path, juce::String const& text)
    {
        files[path] = juce::MemoryBlock(text.toRawUTF8(), text.getNumBytesAsUTF8());
    };
    auto const root = getCollectionRoot(resources, source.name);
    if(root.isNotEmpty())
    {
        // The server exposes a collection: its files are the resources under the root of the collection, written at
        // their paths, and the manifest takes the identifier of the collection of the source
        for(auto const& resource : resources)
        {
            auto const uri = juce::String::fromUTF8(resource.at("uri").get<std::string>().c_str());
            auto const path = uri.startsWith(root) ? getCollectionFilePath(uri.substring(root.length())) : juce::String();
            if(path.isEmpty())
            {
                continue;
            }
            auto const content = read(resource, path.startsWith(juce::String(Collection::documentsDirectoryName) + "/"));
            files[path] = content.first;
            numDocuments += path.startsWith(juce::String(Collection::documentsDirectoryName) + "/") && path.endsWithIgnoreCase(".md") ? 1_z : 0_z;
        }
        auto manifest = nlohmann::json::parse(files[Collection::manifestFileName].toString().toStdString(), nullptr, false);
        if(!manifest.is_object())
        {
            throw Error(juce::translate("The MCP server NAME exposes a collection whose manifest is not valid.").replace("NAME", source.name));
        }
        manifest["id"] = source.collection.toStdString();
        if(!manifest.contains("title"))
        {
            manifest["title"] = client.getTitle().toStdString();
        }
        addText(Collection::manifestFileName, juce::String::fromUTF8(manifest.dump(2).c_str()) + "\n");
    }
    else
    {
        // The text resources of the server are the documents of the collection, named after their titles
        std::map<juce::String, juce::String> documents;
        for(auto const& resource : resources)
        {
            auto const mimeType = juce::String::fromUTF8(resource.value("mimeType", std::string()).c_str());
            if(mimeType.isNotEmpty() && !mimeType.startsWithIgnoreCase("text/") && !mimeType.containsIgnoreCase("json"))
            {
                continue;
            }
            auto const title = juce::String::fromUTF8(resource.value("title", resource.value("name", resource.at("uri").get<std::string>())).c_str());
            auto const content = read(resource, false);
            auto const text = content.first.toString();
            auto const& contentMimeType = content.second;
            if(text.trim().isEmpty() || (contentMimeType.isNotEmpty() && !contentMimeType.startsWithIgnoreCase("text/") && !contentMimeType.containsIgnoreCase("json")))
            {
                continue;
            }
            auto path = getDocumentPath(title);
            for(auto index = 2; documents.count(path) > 0_z; ++index)
            {
                path = getDocumentPath(title) + " (" + juce::String(index) + ")";
            }
            documents[path] = getDocument(text, contentMimeType);
        }
        addText(Collection::manifestFileName, juce::String::fromUTF8(nlohmann::json{{"id", source.collection.toStdString()}, {"title", client.getTitle().toStdString()}}.dump(2).c_str()) + "\n");
        for(auto const& [path, text] : documents)
        {
            addText(juce::String(Collection::documentsDirectoryName) + "/" + path + ".md", text);
        }
        numDocuments = documents.size();
    }

    // The directory is replaced only if its files change
    auto const hasChanged = [&]()
    {
        auto const existing = directory.findChildFiles(juce::File::TypesOfFileToFind::findFiles, true);
        auto const numFiles = std::count_if(existing.begin(), existing.end(), [&](juce::File const& file)
                                            {
                                                return file.getFileName() != synchronizationFileName;
                                            });
        if(static_cast<size_t>(numFiles) != files.size())
        {
            return true;
        }
        return std::any_of(files.cbegin(), files.cend(), [&](auto const& file)
                           {
                               auto const existingFile = directory.getChildFile(file.first);
                               juce::MemoryBlock data;
                               return !existingFile.existsAsFile() || !existingFile.loadFileAsData(data) || data != file.second;
                           });
    }();
    auto const error = juce::translate("The cache of the MCP server NAME cannot be written in DIRNAME.").replace("NAME", source.name).replace("DIRNAME", directory.getFullPathName());
    if(hasChanged)
    {
        auto const temporary = directory.getSiblingFile("." + directory.getFileName() + ".partial");
        temporary.deleteRecursively();
        for(auto const& [path, data] : files)
        {
            auto const file = temporary.getChildFile(path);
            if(file.getParentDirectory().createDirectory().failed() || !file.replaceWithData(data.getData(), data.getSize()))
            {
                temporary.deleteRecursively();
                throw Error(error);
            }
        }
        if(!directory.deleteRecursively() || !temporary.moveFileTo(directory))
        {
            temporary.deleteRecursively();
            throw Error(error);
        }
    }
    // The documents directory exists even without document, so that the cache is a collection
    if(directory.getChildFile(Collection::documentsDirectoryName).createDirectory().failed())
    {
        throw Error(error);
    }
    nlohmann::json synchronization;
    synchronization["time"] = juce::Time::getCurrentTime().toISO8601(true).toStdString();
    synchronization["numDocuments"] = numDocuments;
    synchronization["fingerprint"] = fingerprint.toStdString();
    if(!directory.getChildFile(synchronizationFileName).replaceWithText(juce::String::fromUTF8(synchronization.dump(2).c_str())))
    {
        throw Error(error);
    }
    return hasChanged;
}

Sake::Sources::Manager::Manager(std::vector<Source> sources, juce::File cacheDirectory, std::function<void()> onCacheChange, std::function<void()> onStatusChange, int retryIntervalMs, int watchIntervalMs)
: mSources(std::move(sources))
, mCacheDirectory(std::move(cacheDirectory))
, mOnCacheChange(std::move(onCacheChange))
, mOnStatusChange(std::move(onStatusChange))
, mRetryIntervalMs(retryIntervalMs)
, mWatchIntervalMs(watchIntervalMs)
{
    // The states start with the last synchronizations of the caches
    for(auto const& source : mSources)
    {
        Status status;
        status.name = source.name;
        status.collection = source.collection;
        auto const synchronization = nlohmann::json::parse(getSourceDirectory(mCacheDirectory, source).getChildFile(synchronizationFileName).loadFileAsString().toStdString(), nullptr, false);
        if(synchronization.is_object())
        {
            status.lastSynchronization = juce::Time::fromISO8601(juce::String::fromUTF8(synchronization.value("time", std::string()).c_str()));
            status.numDocuments = synchronization.value("numDocuments", 0_z);
        }
        mStatus.push_back(status);
    }
    for(auto index = 0_z; index < mSources.size(); ++index)
    {
        mThreads.emplace_back([this, index]()
                              {
                                  run(index);
                              });
    }
}

Sake::Sources::Manager::~Manager()
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        mShouldStop = true;
    }
    mCondition.notify_all();
    for(auto& thread : mThreads)
    {
        thread.join();
    }
}

std::vector<Sake::Sources::Status> Sake::Sources::Manager::getStatus() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mStatus;
}

void Sake::Sources::Manager::synchronize()
{
    {
        std::lock_guard<std::mutex> lock(mMutex);
        ++mNumRequests;
    }
    mCondition.notify_all();
}

bool Sake::Sources::Manager::wait(int durationMs, size_t& numRequests)
{
    std::unique_lock<std::mutex> lock(mMutex);
    auto const isAwakened = [&]()
    {
        return mShouldStop || mNumRequests != numRequests;
    };
    if(durationMs < 0)
    {
        mCondition.wait(lock, isAwakened);
    }
    else
    {
        mCondition.wait_for(lock, std::chrono::milliseconds(durationMs), isAwakened);
    }
    numRequests = mNumRequests;
    return mShouldStop;
}

void Sake::Sources::Manager::run(size_t index)
{
    auto const& source = mSources.at(index);
    auto const directory = getSourceDirectory(mCacheDirectory, source);
    auto const setStatus = [&](std::function<void(Status&)> const& update)
    {
        {
            std::lock_guard<std::mutex> lock(mMutex);
            update(mStatus.at(index));
        }
        if(mOnStatusChange != nullptr)
        {
            mOnStatusChange();
        }
    };
    auto numRequests = [this]()
    {
        std::lock_guard<std::mutex> lock(mMutex);
        return mNumRequests;
    }();
    // Synchronizes the cache with the client (connected if needed), and returns whether it succeeds
    auto const attempt = [&](std::unique_ptr<Client>& client)
    {
        setStatus([](Status& status)
                  {
                      status.isSynchronizing = true;
                  });
        try
        {
            if(client == nullptr || !client->isAlive())
            {
                client.reset();
                client = std::make_unique<Client>(source, 10000);
            }
            auto const hasChanged = Sources::synchronize(*client, source, directory);
            auto const numDocuments = static_cast<size_t>(directory.getChildFile(Collection::documentsDirectoryName).findChildFiles(juce::File::TypesOfFileToFind::findFiles, true, "*.md").size());
            setStatus([&](Status& status)
                      {
                          status.isSynchronizing = false;
                          status.lastSynchronization = juce::Time::getCurrentTime();
                          status.numDocuments = numDocuments;
                          status.error.clear();
                      });
            if(hasChanged && mOnCacheChange != nullptr)
            {
                mOnCacheChange();
            }
            return true;
        }
        catch(std::exception const& exception)
        {
            // The server is stopped, so that it is started again at the next attempt (the cache is kept)
            client.reset();
            auto const message = juce::String::fromUTF8(exception.what());
            setStatus([&](Status& status)
                      {
                          status.isSynchronizing = false;
                          status.error = message;
                      });
            return false;
        }
    };

    // A Streamable HTTP server is synchronized at the start, periodically, and on demand (its session is kept), and
    // tried again after the retry interval when it does not answer
    if(source.url.isNotEmpty())
    {
        std::unique_ptr<Client> client;
        while(true)
        {
            auto const hasSucceeded = attempt(client);
            if(wait(hasSucceeded ? synchronizationIntervalMs : mRetryIntervalMs, numRequests))
            {
                return;
            }
        }
    }

    // A stdio server (for instance an application) is started only to synchronize its cache, then stopped: when the
    // cache does not match the fingerprint of the source, and on demand. A modified fingerprint (for instance an
    // executable modified by an update) is synchronized once it is stable, and only once, so that a server that fails
    // is not started again and again.
    auto attempted = getRecordedFingerprint(directory);
    auto observed = getFingerprint(source);
    auto shouldSynchronize = observed != attempted;
    while(true)
    {
        if(shouldSynchronize)
        {
            attempted = observed;
            std::unique_ptr<Client> client;
            attempt(client);
        }
        auto const previousRequests = numRequests;
        if(wait(mWatchIntervalMs > 0 ? mWatchIntervalMs : -1, numRequests))
        {
            return;
        }
        auto const current = getFingerprint(source);
        shouldSynchronize = numRequests != previousRequests || (current == observed && current != attempted);
        observed = current;
    }
}

#if SAKE_UNIT_TESTS

#include <SakeMcp.h>
#include <SakeServer.h>
#include <SakeTestUtils.h>

class SourcesTest
: public juce::UnitTest
{
public:
    SourcesTest()
    : juce::UnitTest("Sources", "Sources")
    {
    }

    ~SourcesTest() override = default;

    void runTest() override
    {
        testConfiguration();
        testDocuments();
        testClients();
        testManager();
    }

private:
    // The source of the fake stdio server of the test executable, whose resources are the documents of a directory
    static Sake::Sources::Source createStdioSource(juce::File const& directory, juce::String const& collection = "notes")
    {
        Sake::Sources::Source source;
        source.name = "test";
        source.collection = collection;
        source.command = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        source.arguments = {"--mcp-server", directory.getFullPathName()};
        return source;
    }

    void testConfiguration()
    {
        namespace Sources = Sake::Sources;
        beginTest("Configuration");

        juce::TemporaryFile const temporary;
        auto const file = temporary.getFile();

        testCase("Missing File", [&]()
                 {
                     auto const sources = Sources::loadConfiguration(file);
                     expect(sources.value.empty() && sources.errors.isEmpty());
                 });
        testCase("Entries", [&]()
                 {
                     expect(file.replaceWithText(R"({
    // The servers of Cursor and llama-server, with a collection
    "mcpServers": {
        "partiels": {"command": "/Applications/Partiels.app/Contents/MacOS/Partiels", "args": ["--mcp-host"], "collection": "partiels"},
        "remote": {"url": "http://127.0.0.1:8080/mcp", "headers": {"Authorization": "Bearer key"}, "collection": "notes"},
        "without-collection": {"command": "server"},
        "without-command": {"collection": "notes"},
        "invalid": []
    },
    "other": true
})"));
                     auto const sources = Sources::loadConfiguration(file);
                     expectEquals(static_cast<int>(sources.value.size()), 2);
                     expectEquals(sources.errors.size(), 3);
                     if(sources.value.size() == 2_z)
                     {
                         expectEquals(sources.value.at(0).name, juce::String("partiels"));
                         expect(sources.value.at(0).arguments == juce::StringArray{"--mcp-host"});
                         expectEquals(sources.value.at(1).url, juce::String("http://127.0.0.1:8080/mcp"));
                         expectEquals(sources.value.at(1).headers.at("Authorization"), juce::String("Bearer key"));
                     }
                 });
        testCase("Set Source", [&]()
                 {
                     // The other entries and fields are kept
                     Sources::Source source;
                     source.name = "partiels";
                     source.collection = "partiels";
                     source.command = "/Applications/Partiels 2.app/Contents/MacOS/Partiels";
                     source.arguments = {"--mcp-host"};
                     Sources::setSource(file, source);
                     auto const json = nlohmann::json::parse(file.loadFileAsString().toStdString());
                     expect(json.value("other", false));
                     expect(json.at("mcpServers").contains("remote"));
                     auto const sources = Sources::loadConfiguration(file);
                     expect(sources.value.size() == 2_z && sources.value.at(0) == source);
                 });
        testCase("Remove Source", [&]()
                 {
                     // The other entries and fields are kept, and an unknown source changes nothing
                     auto const content = file.loadFileAsString();
                     Sources::removeSource(file, "unknown");
                     expectEquals(file.loadFileAsString(), content);
                     Sources::removeSource(file, "remote");
                     auto const json = nlohmann::json::parse(file.loadFileAsString().toStdString());
                     expect(json.value("other", false));
                     expect(!json.at("mcpServers").contains("remote") && json.at("mcpServers").contains("partiels"));
                     auto const sources = Sources::loadConfiguration(file);
                     expect(sources.value.size() == 1_z && sources.value.at(0).name == "partiels");
                 });
        testCase("Unused Caches", [&]()
                 {
                     // The caches of the removed sources are deleted, those of the entries (valid or not) and the
                     // other directories are kept
                     juce::TemporaryFile const temporaryDirectory;
                     auto const cacheDirectory = temporaryDirectory.getFile();
                     for(auto const* name : {"partiels", "remote", "invalid", "removed"})
                     {
                         expect(cacheDirectory.getChildFile(name).getChildFile("collection.json").create().wasOk());
                     }
                     expect(cacheDirectory.getChildFile("other").createDirectory().wasOk());
                     auto const removed = Sources::removeUnusedCaches(file, cacheDirectory);
                     expect(removed.errors.isEmpty(), removed.errors.joinIntoString("\n"));
                     expect(removed.value.size() == 2 && removed.value.contains(cacheDirectory.getChildFile("removed")) && removed.value.contains(cacheDirectory.getChildFile("remote")));
                     expect(!cacheDirectory.getChildFile("remote").exists());
                     for(auto const* name : {"partiels", "invalid", "other"})
                     {
                         expect(cacheDirectory.getChildFile(name).isDirectory(), name);
                     }
                     expect(!cacheDirectory.getChildFile("removed").exists());
                     cacheDirectory.deleteRecursively();
                 });
        testCase("Invalid File", [&]()
                 {
                     expect(file.replaceWithText(R"({"mcpServers": []})"));
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           Sources::loadConfiguration(file);
                                                                       });
                     expect(message.contains("is not valid"), message);
                     // No cache is removed when the file is not valid
                     juce::TemporaryFile const temporaryDirectory;
                     auto const cacheDirectory = temporaryDirectory.getFile();
                     expect(cacheDirectory.getChildFile("partiels").getChildFile("collection.json").create().wasOk());
                     expect(Sake::Tests::getErrorMessage([&]()
                                                         {
                                                             Sources::removeUnusedCaches(file, cacheDirectory);
                                                         })
                                .contains("is not valid"));
                     expect(cacheDirectory.getChildFile("partiels").isDirectory());
                     cacheDirectory.deleteRecursively();
                 });
        file.deleteFile();
    }

    void testDocuments()
    {
        beginTest("Documents");

        testCase("Paths", [&]()
                 {
                     // The titles are the paths of the documents, whose invalid characters and segments are replaced
                     expectEquals(getDocumentPath("Guides/Analysis: Workflow"), juce::String("Guides/Analysis- Workflow"));
                     expectEquals(getDocumentPath("../Guides\\README"), juce::String("Guides/README"));
                     expectEquals(getDocumentPath(" / "), juce::String("resource"));
                 });
        testCase("Contents", [&]()
                 {
                     // The JSON contents and the scripts are written in a code block
                     expectEquals(getDocument("# Guide\n", "text/markdown"), juce::String("# Guide\n"));
                     expectEquals(getDocument("{}\n", "application/json"), juce::String("```json\n{}\n```\n"));
                     expectEquals(getDocument("print(1)", "text/x-python"), juce::String("```python\nprint(1)\n```\n"));
                     expectEquals(getDocument("echo 1\n\n", "text/x-shellscript"), juce::String("```sh\necho 1\n```\n"));
                 });
        testCase("Collection Paths", [&]()
                 {
                     // The paths are percent-decoded (the plus signs are not spaces), and only the files that Sake
                     // reads are kept
                     expectEquals(getCollectionFilePath("collection.json"), juce::String("collection.json"));
                     expectEquals(getCollectionFilePath("queries.json"), juce::String("queries.json"));
                     expectEquals(getCollectionFilePath("documents/User%20Manual.md"), juce::String("documents/User Manual.md"));
                     expectEquals(getCollectionFilePath("documents/images/a+b.png"), juce::String("documents/images/a+b.png"));
                     for(auto const* uri : {"README.md", "documents", "other/Guide.md", "documents/../collection.json", "documents//Guide.md", "documents/a%2Fb.md", "documents/a%3Ab.md"})
                     {
                         expectEquals(getCollectionFilePath(uri), juce::String(), uri);
                     }
                 });
        testCase("Collection Root", [&]()
                 {
                     // The root of the collection is the URI of collection.json without its name
                     std::vector<nlohmann::json> resources{{{"uri", "app://manual"}}, {{"uri", "app://collection/collection.json"}}, {{"uri", "app://collection/documents/Guide.md"}}};
                     expectEquals(getCollectionRoot(resources, "app"), juce::String("app://collection/"));
                     expectEquals(getCollectionRoot({{{"uri", "app://manual"}}}, "app"), juce::String());
                     resources.push_back({{"uri", "app://other/collection.json"}});
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           getCollectionRoot(resources, "app");
                                                                       });
                     expect(message.contains("several collections"), message);
                 });
    }

    void testClients()
    {
        namespace Sources = Sake::Sources;
        beginTest("Clients");

        auto const repository = Sake::Tests::getResourcesDirectory().getChildFile("repository");
        juce::TemporaryFile const temporary;
        auto const directory = temporary.getFile().getChildFile("cache");

        testCase("Stdio Server", [&]()
                 {
                     auto const source = createStdioSource(repository.getChildFile("practices"));
                     Sources::Client client(source, 10000);
                     expectEquals(client.getTitle(), juce::String("Sake"));
                     expect(client.isAlive());
                     expect(Sources::synchronize(client, source, directory));
                     // The documents of the resources (not the images), named after their titles, with the manifest of
                     // the collection
                     expect(directory.getChildFile("collection.json").existsAsFile());
                     expect(directory.getChildFile("documents/Fourier Transform.md").existsAsFile());
                     auto const collections = Sake::Collection::findCollections(directory, 1200);
                     expect(collections.value.size() == 1_z && collections.value.front().getId() == "notes", collections.errors.joinIntoString("\n"));
                     // The directory does not change if the documents do not change
                     expect(!Sources::synchronize(client, source, directory));
                 });
        testCase("Collection Server", [&]()
                 {
                     // The files of the collection exposed by the server are written as they are (the images, the
                     // judged queries), with the identifier of the source, and the other resources are ignored
                     auto const collectionDirectory = Sake::Tests::getResourcesDirectory().getChildFile("collections/partiels");
                     auto source = createStdioSource(collectionDirectory, "partiels-app");
                     source.arguments.set(0, "--mcp-collection-server");
                     Sources::Client client(source, 10000);
                     auto const cache = temporary.getFile().getChildFile("collection");
                     expect(Sources::synchronize(client, source, cache));
                     auto const manifest = nlohmann::json::parse(cache.getChildFile("collection.json").loadFileAsString().toStdString(), nullptr, false);
                     expect(manifest.is_object() && manifest.value("id", std::string()) == "partiels-app" && manifest.value("title", std::string()) == "Partiels" && manifest.contains("description"));
                     // The text files are written with Unix line endings (the files of the tests have Windows line
                     // endings when Git converts them), and the binary files as they are
                     auto const getText = [](juce::File const& file)
                     {
                         return file.loadFileAsString().removeCharacters("\r");
                     };
                     expectEquals(getText(cache.getChildFile("queries.json")), getText(collectionDirectory.getChildFile("queries.json")));
                     for(auto const& file : collectionDirectory.getChildFile("documents").findChildFiles(juce::File::findFiles, true))
                     {
                         auto const cached = cache.getChildFile(file.getRelativePathFrom(collectionDirectory));
                         if(file.hasFileExtension(".md;.json"))
                         {
                             expect(cached.existsAsFile() && getText(cached) == getText(file), cached.getFullPathName());
                         }
                         else
                         {
                             expect(cached.hasIdenticalContentTo(file), cached.getFullPathName());
                         }
                     }
                     expect(!cache.getChildFile("documents/Other.md").exists());
                     auto const synchronization = nlohmann::json::parse(cache.getChildFile("synchronization.json").loadFileAsString().toStdString(), nullptr, false);
                     expect(synchronization.is_object() && synchronization.value("numDocuments", 0_z) == 1_z);
                     // The cache is a collection whose images are resolved
                     auto const collections = Sake::Collection::findCollections(cache, 1200);
                     expect(collections.errors.isEmpty(), collections.errors.joinIntoString("\n"));
                     expect(collections.value.size() == 1_z && collections.value.front().getId() == "partiels-app" && !collections.value.front().getChunks().empty());
                     expect(!Sources::synchronize(client, source, cache));
                 });
        testCase("Errors", [&]()
                 {
                     auto source = createStdioSource(repository);
                     source.command = "/missing/server";
                     auto message = Sake::Tests::getErrorMessage([&]()
                                                                 {
                                                                     Sources::Client client(source, 2000);
                                                                 });
                     expect(message.contains("cannot be started"), message);
                     Sources::Client client(createStdioSource(repository), 10000);
                     message = Sake::Tests::getErrorMessage([&]()
                                                            {
                                                                client.request("resources/read", {{"uri", "sake://unknown/Document"}});
                                                            });
                     expect(message.contains("with an error"), message);
                 });
        testCase("Streamable HTTP Server", [&]()
                 {
                     Sake::Mcp::Dispatcher dispatcher;
                     dispatcher.setCollections(Sake::Collection::findCollections(repository.getChildFile("software"), 1200).value);
                     Sake::Server::HttpServer server(dispatcher, Sake::Server::Options{0});
                     Sources::Source source;
                     source.name = "remote";
                     source.collection = "notes";
                     source.url = server.getUrl();
                     Sources::Client client(source, 10000);
                     auto const httpDirectory = temporary.getFile().getChildFile("http");
                     expect(Sources::synchronize(client, source, httpDirectory));
                     expect(httpDirectory.getChildFile("documents/Guides").isDirectory());
                     auto const collections = Sake::Collection::findCollections(httpDirectory, 1200);
                     expect(collections.value.size() == 1_z && !collections.value.front().getChunks().empty(), collections.errors.joinIntoString("\n"));
                 });
        temporary.getFile().deleteRecursively();
    }

    void testManager()
    {
        namespace Sources = Sake::Sources;
        beginTest("Manager");

        auto const repository = Sake::Tests::getResourcesDirectory().getChildFile("repository");
        juce::TemporaryFile const temporary;
        auto const cacheDirectory = temporary.getFile();
        auto const waitFor = [](std::function<bool()> const& condition)
        {
            for(auto i = 0; i < 500 && !condition(); ++i)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            return condition();
        };

        // Whether the last attempt to synchronize the source succeeded after a time
        auto const isSynchronized = [](Sources::Manager const& manager, juce::Time const& time)
        {
            auto const status = manager.getStatus().front();
            return !status.isSynchronizing && status.error.isEmpty() && status.lastSynchronization > time;
        };

        testCase("Stdio Server", [&]()
                 {
                     // The cache is missing: the server is started to synchronize it
                     auto const source = createStdioSource(repository.getChildFile("practices"));
                     std::atomic<int> numCacheChanges{0};
                     std::atomic<int> numStatusChanges{0};
                     {
                         Sources::Manager manager({source}, cacheDirectory, [&]()
                                                  {
                                                      ++numCacheChanges;
                                                  },
                                                  [&]()
                                                  {
                                                      ++numStatusChanges;
                                                  },
                                                  50, 50);
                         expect(waitFor([&]()
                                        {
                                            return isSynchronized(manager, juce::Time());
                                        }));
                         expect(manager.getStatus().front().numDocuments == 1_z);
                         expectEquals(numCacheChanges.load(), 1);
                         expect(Sources::getSourceDirectory(cacheDirectory, source).getChildFile("documents/Fourier Transform.md").existsAsFile());
                         // The server is not started again while the source does not change
                         auto const numChanges = numStatusChanges.load();
                         std::this_thread::sleep_for(std::chrono::milliseconds(300));
                         expectEquals(numStatusChanges.load(), numChanges);
                         // On demand
                         auto const time = manager.getStatus().front().lastSynchronization;
                         manager.synchronize();
                         expect(waitFor([&]()
                                        {
                                            return isSynchronized(manager, time);
                                        }));
                         expectEquals(numCacheChanges.load(), 1);
                     }
                     // At the next start, the server is not started while the source does not change
                     {
                         numStatusChanges = 0;
                         Sources::Manager manager({source}, cacheDirectory, nullptr, [&]()
                                                  {
                                                      ++numStatusChanges;
                                                  },
                                                  50, 50);
                         std::this_thread::sleep_for(std::chrono::milliseconds(300));
                         expectEquals(numStatusChanges.load(), 0);
                         auto const status = manager.getStatus().front();
                         expect(status.lastSynchronization.toMilliseconds() > 0 && status.numDocuments == 1_z && status.error.isEmpty());
                     }
                     // The server is started when its configuration changes
                     {
                         auto modified = source;
                         modified.environment["SAKE_TEST"] = "1";
                         Sources::Manager manager({modified}, cacheDirectory, nullptr, nullptr, 50, 50);
                         auto const time = manager.getStatus().front().lastSynchronization;
                         expect(waitFor([&]()
                                        {
                                            return isSynchronized(manager, time);
                                        }));
                     }
                 });
#if !JUCE_WINDOWS
        testCase("Modified Executable", [&]()
                 {
                     // The server is started again when its executable is modified (for instance by an update)
                     juce::TemporaryFile const temporaryScript(".sh");
                     auto const script = temporaryScript.getFile();
                     auto const executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
                     expect(script.replaceWithText("#!/bin/sh\nexec \"" + executable.getFullPathName() + "\" --mcp-server \"" + repository.getChildFile("practices").getFullPathName() + "\"\n", false, false, "\n"));
                     expect(script.setExecutePermission(true));
                     Sources::Source source;
                     source.name = "script";
                     source.collection = "notes";
                     source.command = script.getFullPathName();
                     Sources::Manager manager({source}, cacheDirectory, nullptr, nullptr, 50, 50);
                     expect(waitFor([&]()
                                    {
                                        return isSynchronized(manager, juce::Time());
                                    }),
                            manager.getStatus().front().error);
                     auto const time = manager.getStatus().front().lastSynchronization;
                     expect(script.setLastModificationTime(juce::Time::getCurrentTime() + juce::RelativeTime::hours(1.0)));
                     expect(waitFor([&]()
                                    {
                                        return isSynchronized(manager, time);
                                    }));
                 });
#endif
        testCase("Stdio Server Not Available", [&]()
                 {
                     // The cache of the previous synchronization is kept, and the server is not started again until a
                     // synchronization is requested
                     auto source = createStdioSource(repository.getChildFile("practices"));
                     source.command = "/missing/server";
                     std::atomic<int> numStatusChanges{0};
                     Sources::Manager manager({source}, cacheDirectory, nullptr, [&]()
                                              {
                                                  ++numStatusChanges;
                                              },
                                              50, 50);
                     expect(manager.getStatus().front().lastSynchronization.toMilliseconds() > 0);
                     expect(waitFor([&]()
                                    {
                                        return numStatusChanges.load() >= 2;
                                    }));
                     std::this_thread::sleep_for(std::chrono::milliseconds(300));
                     expectEquals(numStatusChanges.load(), 2);
                     auto const status = manager.getStatus().front();
                     expect(!status.isSynchronizing && status.error.contains("cannot be started") && status.numDocuments == 1_z);
                     expect(Sources::getSourceDirectory(cacheDirectory, source).getChildFile("documents/Fourier Transform.md").existsAsFile());
                     manager.synchronize();
                     expect(waitFor([&]()
                                    {
                                        return numStatusChanges.load() >= 4;
                                    }));
                 });
        testCase("Streamable HTTP Server Not Available", [&]()
                 {
                     // The server is tried again after the retry interval
                     Sources::Source source;
                     source.name = "remote";
                     source.collection = "notes";
                     source.url = "http://127.0.0.1:1/mcp";
                     std::atomic<int> numStatusChanges{0};
                     Sources::Manager manager({source}, cacheDirectory, nullptr, [&]()
                                              {
                                                  ++numStatusChanges;
                                              },
                                              50, 50);
                     expect(waitFor([&]()
                                    {
                                        return numStatusChanges.load() >= 6;
                                    }));
                     expect(manager.getStatus().front().error.isNotEmpty());
                 });
        cacheDirectory.deleteRecursively();
    }
};

static SourcesTest sourcesTest;

#endif
