#include "SakeServer.h"
#include <iostream>
#include <thread>

#if JUCE_WINDOWS
#include <process.h>
#else
#include <unistd.h>
#endif

JUCE_BEGIN_IGNORE_WARNINGS_MSVC(4100 4127 4244 4245 4267 4305 4456 4457 4505 4701 4996)
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wunused-parameter", "-Wshadow", "-Wshadow-all", "-Wsign-conversion", "-Wshorten-64-to-32", "-Wimplicit-int-conversion", "-Wzero-as-null-pointer-constant", "-Wfloat-conversion", "-Wextra-semi", "-Wfloat-equal", "-Wimplicit-float-conversion", "-Wconditional-uninitialized", "-Wcast-align", "-Wswitch-enum", "-Wmissing-field-initializers", "-Wnon-virtual-dtor", "-Wdeprecated", "-Wundef", "-Wmissing-prototypes", "-Wcomma")
#include <httplib.h>
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
JUCE_END_IGNORE_WARNINGS_MSVC

namespace
{
    // The maximum size of a message (the messages of MCP are small, the limit protects the server)
    static auto constexpr maxMessageSize = 16_z * 1024_z * 1024_z;

    int getProcessId()
    {
#if JUCE_WINDOWS
        return _getpid();
#else
        return static_cast<int>(getpid());
#endif
    }

    // Whether a host (with its optional port) is the loopback interface: localhost, 127.0.0.1, or [::1]
    bool isLocalHost(juce::String const& hostAndPort)
    {
        auto const value = hostAndPort.trim().toLowerCase();
        auto const host = value.startsWithChar('[') ? value.upToFirstOccurrenceOf("]", true, false) : value.upToFirstOccurrenceOf(":", false, false);
        auto const rest = value.substring(host.length());
        auto const hasValidPort = rest.isEmpty() || (rest.startsWithChar(':') && rest.length() > 1 && rest.substring(1).containsOnly("0123456789"));
        return hasValidPort && (host == "localhost" || host == "127.0.0.1" || host == "[::1]");
    }

    // Whether an origin (scheme://host[:port]) is a local web page: the origins of the other sites, and the null origin
    // of the files and of the sandboxed pages, are not local
    bool isLocalOrigin(juce::String const& origin)
    {
        auto const value = origin.trim().toLowerCase();
        for(auto const* scheme : {"http://", "https://"})
        {
            if(value.startsWith(scheme))
            {
                return isLocalHost(value.substring(juce::String(scheme).length()));
            }
        }
        return false;
    }

    // Splits a URL into its base (scheme://host:port), used to create an HTTP client, and its path
    std::pair<std::string, std::string> splitUrl(juce::String const& url)
    {
        auto const scheme = url.upToFirstOccurrenceOf("://", true, false);
        auto const rest = url.fromFirstOccurrenceOf("://", false, false);
        auto const authority = rest.upToFirstOccurrenceOf("/", false, false);
        auto const path = rest.containsChar('/') ? rest.fromFirstOccurrenceOf("/", true, false) : juce::String("/");
        return {(scheme + authority).toStdString(), path.toStdString()};
    }

    // Sets the options of the sockets of the server: the address can be bound again just after the server stops, but
    // another server cannot listen on the same port (the default options of cpp-httplib use SO_REUSEPORT, which allows
    // it), so that an unavailable port is reported
    void setSocketOptions(socket_t socket)
    {
#if JUCE_WINDOWS
        httplib::set_socket_opt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
        httplib::set_socket_opt(socket, SOL_SOCKET, SO_REUSEADDR, 1);
#endif
    }
} // namespace

struct Sake::Server::HttpServer::Impl
{
    httplib::Server server;
    std::thread thread;
    int port = 0;
};

Sake::Server::HttpServer::HttpServer(Mcp::Dispatcher& dispatcher, Options const& options)
: mImpl(std::make_unique<Impl>())
{
    auto& server = mImpl->server;

    server.set_socket_options(setSocketOptions);
    server.set_payload_max_length(maxMessageSize);

    // The browsers send the Origin header: only the local web pages can call the server (any other site could read the
    // documentation through a DNS rebinding attack, which also gives a host that is not local), and they receive the
    // CORS headers
    server.set_pre_routing_handler([](httplib::Request const& request, httplib::Response& response)
                                   {
                                       auto const reject = [&](char const* message)
                                       {
                                           response.status = 403;
                                           response.set_content(message, "text/plain");
                                           return httplib::Server::HandlerResponse::Handled;
                                       };
                                       if(request.has_header("Host") && !isLocalHost(juce::String::fromUTF8(request.get_header_value("Host").c_str())))
                                       {
                                           return reject("The host is not allowed.");
                                       }
                                       if(!request.has_header("Origin"))
                                       {
                                           return httplib::Server::HandlerResponse::Unhandled;
                                       }
                                       auto const origin = request.get_header_value("Origin");
                                       if(!isLocalOrigin(juce::String::fromUTF8(origin.c_str())))
                                       {
                                           return reject("The origin is not allowed.");
                                       }
                                       response.set_header("Access-Control-Allow-Origin", origin);
                                       response.set_header("Vary", "Origin");
                                       response.set_header("Access-Control-Expose-Headers", "Mcp-Session-Id, Mcp-Protocol-Version");
                                       return httplib::Server::HandlerResponse::Unhandled;
                                   });
    server.Options(R"(/.*)", []([[maybe_unused]] httplib::Request const& request, httplib::Response& response)
                   {
                       response.set_header("Access-Control-Allow-Methods", "GET, POST, DELETE, OPTIONS");
                       response.set_header("Access-Control-Allow-Headers", "Content-Type, Accept, Authorization, Mcp-Session-Id, Mcp-Protocol-Version, Last-Event-ID");
                       response.set_header("Access-Control-Max-Age", "86400");
                       response.status = 204;
                   });

    // The server is stateless and answers with JSON: a message that is not valid JSON is rejected with the status 400
    // (with a parse error), a notification or a response of the client is accepted with the status 202
    server.Post("/mcp", [&dispatcher](httplib::Request const& request, httplib::Response& response)
                {
                    auto const isValid = nlohmann::json::accept(request.body);
                    auto const body = dispatcher.handleMessage(request.body);
                    if(body.empty())
                    {
                        response.status = 202;
                        return;
                    }
                    response.status = isValid ? 200 : 400;
                    response.set_content(body, "application/json");
                });
    // The server does not open SSE streams and has no session
    auto const rejectMethod = []([[maybe_unused]] httplib::Request const& request, httplib::Response& response)
    {
        response.status = 405;
        response.set_header("Allow", "POST, OPTIONS");
    };
    server.Get("/mcp", rejectMethod);
    server.Delete("/mcp", rejectMethod);
    server.Get("/status", [&dispatcher]([[maybe_unused]] httplib::Request const& request, httplib::Response& response)
               {
                   response.set_content(dispatcher.getStatus().dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), "application/json");
               });

    // The dispatcher catches the exceptions of the requests, this handler catches those of the server
    server.set_exception_handler([]([[maybe_unused]] httplib::Request const& request, httplib::Response& response, std::exception_ptr exception)
                                 {
                                     juce::String message("unknown exception");
                                     try
                                     {
                                         std::rethrow_exception(exception);
                                     }
                                     catch(std::exception const& error)
                                     {
                                         message = juce::String::fromUTF8(error.what());
                                     }
                                     catch(...)
                                     {
                                     }
                                     juce::Logger::writeToLog("Sake HTTP server: internal error: " + message);
                                     response.status = 500;
                                     response.set_content("Internal error.", "text/plain");
                                 });

    // The server only listens on the loopback interface
    if(options.port == 0)
    {
        mImpl->port = server.bind_to_any_port("127.0.0.1");
    }
    else if(server.bind_to_port("127.0.0.1", options.port))
    {
        mImpl->port = options.port;
    }
    if(mImpl->port <= 0)
    {
        throw Error(juce::translate("The port PORT is not available: another application may be using it.").replace("PORT", juce::String(options.port)));
    }
    mImpl->thread = std::thread([&server]()
                                {
                                    server.listen_after_bind();
                                });
    server.wait_until_ready();
}

// The destructor is defined here, where Impl is complete
Sake::Server::HttpServer::~HttpServer()
{
    mImpl->server.stop();
    if(mImpl->thread.joinable())
    {
        mImpl->thread.join();
    }
}

int Sake::Server::HttpServer::getPort() const
{
    return mImpl->port;
}

juce::String Sake::Server::HttpServer::getUrl() const
{
    return "http://127.0.0.1:" + juce::String(mImpl->port) + "/mcp";
}

juce::String Sake::Server::HttpServer::getStatusUrl() const
{
    return "http://127.0.0.1:" + juce::String(mImpl->port) + "/status";
}

void Sake::Server::to_json(nlohmann::json& json, Discovery const& discovery)
{
    json["version"] = discovery.version;
    json["pid"] = discovery.pid;
    json["url"] = discovery.url;
    json["statusUrl"] = discovery.statusUrl;
}

void Sake::Server::from_json(nlohmann::json const& json, Discovery& discovery)
{
    discovery.version = json.value("version", discovery.version);
    discovery.pid = json.value("pid", discovery.pid);
    discovery.url = json.value("url", discovery.url);
    discovery.statusUrl = json.value("statusUrl", discovery.statusUrl);
}

juce::File Sake::Server::getDiscoveryFile()
{
    return getDataDirectory().getChildFile("server.json");
}

Sake::Server::DiscoveryFile::DiscoveryFile(juce::File const& file, HttpServer const& server)
: mFile(file)
, mDiscovery({getVersion(), getProcessId(), server.getUrl(), server.getStatusUrl()})
{
    auto const json = nlohmann::json(mDiscovery);
    if(file.getParentDirectory().createDirectory().failed() || !file.replaceWithText(juce::String::fromUTF8(json.dump(2).c_str()), false, false, "\n"))
    {
        throw Error(juce::translate("The discovery file FLNAME cannot be written.").replace("FLNAME", file.getFullPathName()));
    }
}

Sake::Server::DiscoveryFile::~DiscoveryFile()
{
    auto const json = nlohmann::json::parse(mFile.loadFileAsString().toStdString(), nullptr, false);
    if(json.is_object() && json.value("pid", 0) == mDiscovery.pid && json.value("url", std::string()) == mDiscovery.url.toStdString())
    {
        mFile.deleteFile();
    }
}

juce::String Sake::Server::findServerUrl(juce::File const& file)
{
    if(!file.existsAsFile())
    {
        return {};
    }
    auto const json = nlohmann::json::parse(file.loadFileAsString().toStdString(), nullptr, false);
    if(!json.is_object())
    {
        return {};
    }
    Discovery discovery;
    try
    {
        json.get_to(discovery);
    }
    catch(nlohmann::json::exception const&)
    {
        return {};
    }
    if(discovery.url.isEmpty() || discovery.statusUrl.isEmpty())
    {
        return {};
    }
    // The file of a server that has stopped without removing it is ignored
    auto const [base, path] = splitUrl(discovery.statusUrl);
    httplib::Client client(base);
    client.set_connection_timeout(1);
    client.set_read_timeout(2);
    auto const result = client.Get(path);
    return result && result->status == 200 ? discovery.url : juce::String();
}

Sake::Server::Bridge::Bridge(std::function<juce::String()> getUrl, std::function<bool()> launch, int launchTimeoutMs)
: mGetUrl(std::move(getUrl))
, mLaunch(std::move(launch))
, mLaunchTimeoutMs(launchTimeoutMs)
{
}

juce::String Sake::Server::Bridge::findUrl()
{
    auto url = mGetUrl != nullptr ? mGetUrl() : juce::String();
    if(url.isEmpty() && mLaunch != nullptr && mLaunchState == Launch::none)
    {
        mLaunchState = mLaunch() ? Launch::started : Launch::failed;
        auto const deadline = juce::Time::getMillisecondCounterHiRes() + static_cast<double>(mLaunchTimeoutMs);
        while(mLaunchState == Launch::started && url.isEmpty() && juce::Time::getMillisecondCounterHiRes() < deadline)
        {
            juce::Thread::sleep(250);
            url = mGetUrl != nullptr ? mGetUrl() : juce::String();
        }
    }
    if(url.isNotEmpty())
    {
        // The server can be launched again if it stops
        mLaunchState = Launch::none;
    }
    return url;
}

std::string Sake::Server::Bridge::getUnavailableMessage() const
{
    switch(mLaunchState)
    {
        case Launch::started:
        {
            return "Sake has been started but its server does not answer: check the state of the server in the menu of Sake, then try again.";
        }
        case Launch::failed:
        {
            return "Sake is not running and cannot be started: install and start the Sake application (or sake-cli serve), then try again.";
        }
        case Launch::none:
            break;
    }
    return "Sake is not running: start the Sake application (or sake-cli serve), then try again.";
}

std::string Sake::Server::Bridge::relay(std::string const& message)
{
    auto const json = nlohmann::json::parse(message, nullptr, false);
    // The notifications and the responses of the client have no response (a message that is not valid JSON is
    // answered by the server with a parse error)
    auto const expectsResponse = !json.is_object() || (json.contains("id") && json.contains("method"));
    auto const id = json.is_object() && json.contains("id") && (json.at("id").is_string() || json.at("id").is_number_integer()) ? json.at("id") : nlohmann::json(nullptr);
    try
    {
        // The URL is searched again when the server cannot be reached, since it may have been started or restarted
        // on another port
        for(auto attempt = 0; attempt < 2; ++attempt)
        {
            if(mUrl.isEmpty() || attempt > 0)
            {
                mUrl = findUrl();
            }
            if(mUrl.isEmpty())
            {
                break;
            }
            auto const [base, path] = splitUrl(mUrl);
            httplib::Client client(base);
            client.set_connection_timeout(2);
            // A search can wait for the end of the loading of the models
            client.set_read_timeout(600);
            auto const result = client.Post(path, httplib::Headers{{"Accept", "application/json, text/event-stream"}}, message, "application/json");
            if(!result)
            {
                mUrl = {};
                continue;
            }
            if(result->body.empty())
            {
                return {};
            }
            // The response is written on a single line
            auto const response = nlohmann::json::parse(result->body, nullptr, false);
            if(!response.is_discarded())
            {
                return response.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            }
            if(!expectsResponse)
            {
                return {};
            }
            return Mcp::createErrorResponse(id, Mcp::ErrorCode::internalError, "The server of Sake answered with the HTTP status " + std::to_string(result->status) + ".").dump();
        }
    }
    catch(std::exception const& exception)
    {
        if(!expectsResponse)
        {
            return {};
        }
        return Mcp::createErrorResponse(id, Mcp::ErrorCode::internalError, std::string("The message cannot be relayed to the server of Sake: ") + exception.what()).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
    if(!expectsResponse)
    {
        return {};
    }
    return Mcp::createErrorResponse(id, Mcp::ErrorCode::internalError, getUnavailableMessage()).dump();
}

void Sake::Server::Bridge::run(std::istream& input, std::ostream& output)
{
    std::string line;
    while(std::getline(input, line))
    {
        if(!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if(line.find_first_not_of(" \t") == std::string::npos)
        {
            continue;
        }
        auto const response = relay(line);
        if(!response.empty())
        {
            output << response << '\n'
                   << std::flush;
        }
    }
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>
#include <sstream>

class ServerTest
: public juce::UnitTest
{
public:
    ServerTest()
    : juce::UnitTest("Server", "Server")
    {
    }

    ~ServerTest() override = default;

    void runTest() override
    {
        beginTest("Setup");
        auto const collections = Sake::Collection::findCollections(Sake::Tests::getResourcesDirectory().getChildFile("repository"), 1200).value;
        Sake::Tests::WordEmbedder embedder;
        Sake::Tests::WordReranker reranker;
        auto const engine = std::make_shared<Sake::Rag::Engine>(embedder, reranker);
        auto const chunks = Sake::Collection::getChunks(collections);
        engine->setChunks(chunks);
        Sake::Mcp::Dispatcher dispatcher;
        dispatcher.setSearchOptions({.maxChunks = 10_z, .minScore = 0.01f, .maxDistance = 2.0f, .numCandidates = 100_z});
        dispatcher.setCollections(collections);
        dispatcher.setEngine(engine);
        Sake::Server::HttpServer server(dispatcher, {.port = 0});

        testHttp(server);
        testOrigins(server);
        testPort(dispatcher, server);
        testDiscovery(server);
        testBridge(dispatcher);
    }

private:
    static auto constexpr initializeMessage = R"({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "test", "version": "1.0"}}})";

    void testHttp(Sake::Server::HttpServer& server)
    {
        beginTest("HTTP");

        httplib::Client client("127.0.0.1", server.getPort());
        expectEquals(server.getUrl(), "http://127.0.0.1:" + juce::String(server.getPort()) + "/mcp");
        testCase("Requests", [&]()
                 {
                     auto const result = client.Post("/mcp", initializeMessage, "application/json");
                     expect(result && result->status == 200);
                     if(result)
                     {
                         expectEquals(juce::String(result->get_header_value("Content-Type")), juce::String("application/json"));
                         auto const response = nlohmann::json::parse(result->body);
                         expectEquals(response.at("result").at("serverInfo").value("name", std::string()), std::string("sake"));
                     }
                     auto const search = client.Post("/mcp", R"({"jsonrpc": "2.0", "id": "search", "method": "tools/call", "params": {"name": "search_docs", "arguments": {"query": "window size"}}})", "application/json");
                     expect(search && search->status == 200);
                     if(search)
                     {
                         auto const response = nlohmann::json::parse(search->body);
                         expectEquals(response.value("id", std::string()), std::string("search"));
                         expect(!response.at("result").value("isError", true), search->body);
                     }
                 });
        testCase("Notifications And Errors", [&]()
                 {
                     auto const notification = client.Post("/mcp", R"({"jsonrpc": "2.0", "method": "notifications/initialized"})", "application/json");
                     expect(notification && notification->status == 202 && notification->body.empty());
                     auto const invalid = client.Post("/mcp", "{invalid", "application/json");
                     expect(invalid && invalid->status == 400);
                     if(invalid)
                     {
                         expectEquals(nlohmann::json::parse(invalid->body).at("error").value("code", 0), Sake::Mcp::ErrorCode::parseError);
                     }
                     auto const get = client.Get("/mcp");
                     expect(get && get->status == 405);
                     auto const status = client.Get("/status");
                     expect(status && status->status == 200);
                     if(status)
                     {
                         expect(nlohmann::json::parse(status->body).value("ready", false), status->body);
                     }
                 });
    }

    void testOrigins(Sake::Server::HttpServer& server)
    {
        beginTest("Origins");

        httplib::Client client("127.0.0.1", server.getPort());
        testCase("Rejected", [&]()
                 {
                     // The other sites, the hosts that only look local, and the null origin are rejected
                     for(auto const* origin : {"http://evil.example", "http://localhost.evil.example", "http://127.0.0.1.evil.example:8080", "http://localhost:80a", "file://localhost", "null"})
                     {
                         auto const result = client.Post("/mcp", httplib::Headers{{"Origin", origin}}, initializeMessage, "application/json");
                         expect(result && result->status == 403, origin);
                     }
                     auto const preflight = client.Options("/mcp", httplib::Headers{{"Origin", "http://evil.example"}, {"Access-Control-Request-Method", "POST"}});
                     expect(preflight && preflight->status == 403);
                     // A DNS rebinding attack gives the host of the other site, even without Origin
                     auto const rebinding = client.Get("/status", httplib::Headers{{"Host", "evil.example:" + std::to_string(server.getPort())}});
                     expect(rebinding && rebinding->status == 403);
                 });
        testCase("Allowed", [&]()
                 {
                     // The local web pages are allowed whatever their port and their scheme
                     for(auto const* origin : {"http://localhost:5173", "https://localhost", "http://127.0.0.1:8080", "http://[::1]:3000"})
                     {
                         auto const result = client.Post("/mcp", httplib::Headers{{"Origin", origin}}, initializeMessage, "application/json");
                         expect(result && result->status == 200, origin);
                     }
                     auto const result = client.Post("/mcp", httplib::Headers{{"Origin", "http://LOCALHOST:8080"}}, initializeMessage, "application/json");
                     expect(result && result->status == 200);
                     if(result)
                     {
                         expectEquals(juce::String(result->get_header_value("Access-Control-Allow-Origin")), juce::String("http://LOCALHOST:8080"));
                     }
                     auto const preflight = client.Options("/mcp", httplib::Headers{{"Origin", "http://localhost:8080"}, {"Access-Control-Request-Method", "POST"}});
                     expect(preflight && preflight->status == 204);
                     if(preflight)
                     {
                         expectEquals(juce::String(preflight->get_header_value("Access-Control-Allow-Origin")), juce::String("http://localhost:8080"));
                         expect(juce::String(preflight->get_header_value("Access-Control-Allow-Methods")).contains("POST"));
                         expect(juce::String(preflight->get_header_value("Access-Control-Allow-Headers")).contains("Mcp-Protocol-Version"));
                     }
                 });
    }

    void testPort(Sake::Mcp::Dispatcher& dispatcher, Sake::Server::HttpServer& server)
    {
        beginTest("Port");

        testCase("Unavailable", [&]()
                 {
                     auto const error = Sake::Tests::getErrorMessage([&]()
                                                                     {
                                                                         Sake::Server::HttpServer const other(dispatcher, {.port = server.getPort()});
                                                                     });
                     expect(error.contains("The port " + juce::String(server.getPort()) + " is not available"), error);
                 });
    }

    void testDiscovery(Sake::Server::HttpServer& server)
    {
        beginTest("Discovery");

        juce::TemporaryFile const temporaryFile(".json");
        auto const& file = temporaryFile.getFile();
        testCase("File", [&]()
                 {
                     expect(Sake::Server::findServerUrl(file).isEmpty());
                     {
                         Sake::Server::DiscoveryFile const discovery(file, server);
                         auto const json = nlohmann::json::parse(file.loadFileAsString().toStdString());
                         expectEquals(json.value("version", std::string()), Sake::getVersion().toStdString());
                         expect(json.value("pid", 0) > 0);
                         expectEquals(json.value("statusUrl", std::string()), server.getStatusUrl().toStdString());
                         expectEquals(Sake::Server::findServerUrl(file), server.getUrl());
                     }
                     // The file is removed with the object
                     expect(!file.existsAsFile());
                 });
        testCase("Stale And Invalid Files", [&]()
                 {
                     // A server that does not answer is ignored
                     expect(file.replaceWithText(R"({"version": "1.0.0", "pid": 1, "url": "http://127.0.0.1:1/mcp", "statusUrl": "http://127.0.0.1:1/status"})"));
                     expect(Sake::Server::findServerUrl(file).isEmpty());
                     expect(file.replaceWithText(R"({"pid": "invalid"})"));
                     expect(Sake::Server::findServerUrl(file).isEmpty());
                     expect(file.replaceWithText("{"));
                     expect(Sake::Server::findServerUrl(file).isEmpty());
                     // A file replaced by another server is kept
                     {
                         Sake::Server::DiscoveryFile const discovery(file, server);
                         expect(file.replaceWithText(R"({"pid": 1, "url": "http://127.0.0.1:1/mcp"})"));
                     }
                     expect(file.existsAsFile());
                 });
    }

    void testBridge(Sake::Mcp::Dispatcher& dispatcher)
    {
        beginTest("Bridge");

        testCase("Relay", [&]()
                 {
                     Sake::Server::HttpServer const server(dispatcher, {.port = 0});
                     auto numSearches = 0;
                     Sake::Server::Bridge bridge([&]()
                                                 {
                                                     ++numSearches;
                                                     return server.getUrl();
                                                 });
                     std::istringstream input(std::string(initializeMessage) + "\r\n\n" + R"({"jsonrpc": "2.0", "method": "notifications/initialized"})" + "\n" + R"({"jsonrpc": "2.0", "id": 2, "method": "tools/list"})" + "\n{invalid\n");
                     std::ostringstream output;
                     bridge.run(input, output);
                     auto const lines = juce::StringArray::fromLines(juce::String::fromUTF8(output.str().c_str()).trimEnd());
                     // The notification has no response, the other messages have one response per line
                     expectEquals(lines.size(), 3);
                     expectEquals(nlohmann::json::parse(lines[0].toStdString()).value("id", 0), 1);
                     expectEquals(static_cast<int>(nlohmann::json::parse(lines[1].toStdString()).at("result").at("tools").size()), 2);
                     expectEquals(nlohmann::json::parse(lines[2].toStdString()).at("error").value("code", 0), Sake::Mcp::ErrorCode::parseError);
                     // The URL is kept while the server answers
                     expectEquals(numSearches, 1);
                 });
        testCase("Server Not Running", [&]()
                 {
                     auto numSearches = 0;
                     Sake::Server::Bridge bridge([&]()
                                                 {
                                                     ++numSearches;
                                                     return numSearches == 1 ? juce::String("http://127.0.0.1:1/mcp") : juce::String();
                                                 });
                     auto const response = nlohmann::json::parse(bridge.relay(R"({"jsonrpc": "2.0", "id": "a", "method": "ping"})"));
                     expectEquals(response.value("id", std::string()), std::string("a"));
                     expectEquals(response.at("error").value("code", 0), Sake::Mcp::ErrorCode::internalError);
                     expect(juce::String(response.at("error").value("message", std::string())).contains("Sake is not running"));
                     // The URL is searched again when the server cannot be reached
                     expectEquals(numSearches, 2);
                     expect(bridge.relay(R"({"jsonrpc": "2.0", "method": "notifications/initialized"})").empty());
                 });
        testCase("Launch", [&]()
                 {
                     // The server is launched when it is not running, and the bridge waits for it
                     Sake::Server::HttpServer const server(dispatcher, {.port = 0});
                     auto numLaunches = 0;
                     std::atomic<bool> isLaunched{false};
                     Sake::Server::Bridge bridge([&]()
                                                 {
                                                     return isLaunched.load() ? server.getUrl() : juce::String();
                                                 },
                                                 [&]()
                                                 {
                                                     ++numLaunches;
                                                     isLaunched.store(true);
                                                     return true;
                                                 });
                     auto const response = nlohmann::json::parse(bridge.relay(R"({"jsonrpc": "2.0", "id": 1, "method": "ping"})"));
                     expect(response.contains("result"), response.dump());
                     expectEquals(numLaunches, 1);
                 });
        testCase("Launch Failure", [&]()
                 {
                     // A server that cannot be launched is launched once
                     auto numLaunches = 0;
                     Sake::Server::Bridge bridge([]()
                                                 {
                                                     return juce::String();
                                                 },
                                                 [&]()
                                                 {
                                                     ++numLaunches;
                                                     return false;
                                                 });
                     for(auto i = 0; i < 2; ++i)
                     {
                         auto const response = nlohmann::json::parse(bridge.relay(R"({"jsonrpc": "2.0", "id": 1, "method": "ping"})"));
                         expect(juce::String(response.at("error").value("message", std::string())).contains("cannot be started"), response.dump());
                     }
                     expectEquals(numLaunches, 1);
                 });
        testCase("Launch Timeout", [&]()
                 {
                     // A server launched that does not answer is reported
                     auto numLaunches = 0;
                     Sake::Server::Bridge bridge([]()
                                                 {
                                                     return juce::String();
                                                 },
                                                 [&]()
                                                 {
                                                     ++numLaunches;
                                                     return true;
                                                 },
                                                 300);
                     auto const response = nlohmann::json::parse(bridge.relay(R"({"jsonrpc": "2.0", "id": 1, "method": "ping"})"));
                     expect(juce::String(response.at("error").value("message", std::string())).contains("does not answer"), response.dump());
                     expectEquals(numLaunches, 1);
                 });
    }
};

static ServerTest serverTest;

#endif
