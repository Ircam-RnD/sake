#pragma once

#include "SakeMcp.h"
#include <iosfwd>

namespace Sake
{
    namespace Server
    {
        //! @brief The default port of the MCP server
        static auto constexpr defaultPort = 3940;

        //! @brief The options of the HTTP server
        struct Options
        {
            int port = defaultPort; //!< The port on the loopback interface (0 for any available port)
        };

        //! @brief The MCP server with the Streamable HTTP transport, on the loopback interface
        //! @details The server is stateless and answers with JSON (no SSE stream): POST /mcp handles a JSON-RPC message
        //! with the dispatcher, and GET /status returns the status of the dispatcher. Only the local web pages can call
        //! the server from a browser: the requests whose Origin header is not a local origin (http or https, localhost,
        //! 127.0.0.1, or [::1], with any port) or whose Host header is not a local host are rejected with the status
        //! 403 (to prevent DNS rebinding attacks), the requests without Origin (the clients that are not browsers) are
        //! accepted, and the CORS headers are returned to the local origins. The requests are handled on the threads of
        //! the server.
        class HttpServer final
        {
        public:
            //! @brief Creates the server and starts listening
            //! @param dispatcher The dispatcher of the messages (it must outlive the server)
            //! @param options The options of the server
            //! @throws Error if the port is not available
            HttpServer(Mcp::Dispatcher& dispatcher, Options const& options);
            //! @brief Stops the server (defined in the implementation file, where Impl is complete)
            ~HttpServer();

            //! @brief Gets the port of the server
            int getPort() const;
            //! @brief Gets the URL of the MCP endpoint (for instance http://127.0.0.1:3940/mcp)
            juce::String getUrl() const;
            //! @brief Gets the URL of the status (for instance http://127.0.0.1:3940/status)
            juce::String getStatusUrl() const;

        private:
            struct Impl;
            std::unique_ptr<Impl> mImpl;
        };

        //! @brief The content of the discovery file, which lets the clients find the running server
        struct Discovery
        {
            juce::String version;   //!< The version of Sake
            int pid = 0;            //!< The identifier of the process of the server
            juce::String url;       //!< The URL of the MCP endpoint
            juce::String statusUrl; //!< The URL of the status

            friend void to_json(nlohmann::json& json, Discovery const& discovery);
            friend void from_json(nlohmann::json const& json, Discovery& discovery);
        };

        //! @brief Gets the discovery file of the data directory (server.json)
        juce::File getDiscoveryFile();

        //! @brief The discovery file of a server, written while the object exists
        class DiscoveryFile final
        {
        public:
            //! @brief Writes the discovery file of a server
            //! @param file The discovery file
            //! @param server The server
            //! @throws Error if the file cannot be written
            DiscoveryFile(juce::File const& file, HttpServer const& server);
            //! @brief Removes the discovery file if it still describes the server (another server may have replaced it)
            ~DiscoveryFile();

        private:
            juce::File mFile;
            Discovery mDiscovery;
        };

        //! @brief Finds the URL of the running server
        //! @details A discovery file that is not valid, or whose status URL does not answer, is ignored.
        //! @param file The discovery file
        //! @return The URL of the MCP endpoint, or an empty string if no server is running
        juce::String findServerUrl(juce::File const& file);

        //! @brief Relays the MCP messages of a stdio client to the HTTP server (stdio bridge)
        //! @details The messages are newline-delimited JSON-RPC messages. When no server is running, the bridge launches
        //! the server (if it has a launcher) and waits for it. When the server cannot be reached, the requests are
        //! answered with an error that explains that Sake must be started, and the notifications are ignored.
        class Bridge final
        {
        public:
            //! @brief Creates a bridge
            //! @param getUrl The function that gets the URL of the server (empty if no server is running), called again
            //! when the server cannot be reached, so that the server can be started after the bridge
            //! @param launch The function that launches the server and returns whether the launch has started (can be
            //! null). It is called when no server is running, and not again until a server has been found, so that a
            //! server that cannot be started does not delay each message.
            //! @param launchTimeoutMs The time to wait for the server once it has been launched
            explicit Bridge(std::function<juce::String()> getUrl, std::function<bool()> launch = nullptr, int launchTimeoutMs = 30000);
            ~Bridge() = default;

            //! @brief Relays a message to the server
            //! @param message The message (a JSON-RPC message on a single line)
            //! @return The response on a single line, or an empty string if the message does not expect a response
            std::string relay(std::string const& message);

            //! @brief Relays the lines of an input stream until its end, and writes the responses to an output stream
            //! @param input The input stream (for instance the standard input)
            //! @param output The output stream (for instance the standard output)
            void run(std::istream& input, std::ostream& output);

        private:
            //! @brief The state of the launch of the server
            // clang-format off
            enum class Launch
            {
                  none    //!< The server has not been launched since it was last found
                , started //!< The server has been launched but has not been found
                , failed  //!< The server cannot be launched
            };
            // clang-format on

            //! @brief Gets the URL of the server, and launches it and waits for it if no server is running
            juce::String findUrl();
            //! @brief Gets the error message when no server can be reached
            std::string getUnavailableMessage() const;

            std::function<juce::String()> mGetUrl;
            std::function<bool()> mLaunch;
            int mLaunchTimeoutMs;
            Launch mLaunchState = Launch::none;
            juce::String mUrl;
        };
    } // namespace Server
} // namespace Sake
