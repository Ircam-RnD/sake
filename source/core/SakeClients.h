#pragma once

#include "SakeBase.h"

namespace Sake
{
    //! @brief The configuration of the MCP clients (see the specification §6)
    //! @details The clients that read a configuration file (VS Code, Claude Code, llama-server) are configured with an
    //! entry named sake in the section of their MCP servers, and the other entries of the file are kept, in their order
    //! (the comments of the file are accepted but not kept). The other clients are configured by the user with the URL
    //! of the server.
    namespace Clients
    {
        //! @brief The name of the entry of Sake in the configurations of the clients
        static auto constexpr serverName = "sake";
        //! @brief The time given to a call of a tool in the entry of a client of the stdio transport (timeout_ms)
        static auto constexpr stdioTimeoutMs = 120000;

        //! @brief A configuration file of a client and the section of its MCP servers
        struct ConfigurationFile
        {
            juce::File file;     //!< The file
            std::string section; //!< The section of the MCP servers (for instance servers or mcpServers)
        };

        //! @brief Gets the user configuration of VS Code (mcp.json, section servers)
        ConfigurationFile getVsCodeConfiguration();
        //! @brief Gets the configuration of Claude Code (~/.claude.json, section mcpServers), whose MCP servers of the
        //! user scope are shared by its command line, the extensions of the IDEs, and Claude Desktop
        ConfigurationFile getClaudeCodeConfiguration();
        //! @brief Gets the configuration of llama-server written by Sake in its data directory (section mcpServers),
        //! given to llama-server with --mcp-servers-config
        ConfigurationFile getLlamaServerConfiguration();
        //! @brief Gets the command line that relays the stdio clients to the server (sake-cli, in Contents/Helpers of
        //! the bundle on macOS, next to the executable of the application elsewhere)
        juce::File getBridgeExecutable();
        //! @brief Gets the extension of Claude Desktop shipped with the application (Sake.mcpb, in the resources of
        //! the bundle on macOS, next to the executable elsewhere), which Claude Desktop installs when it opens it
        juce::File getClaudeDesktopExtension();

        //! @brief Creates the entry of a client of the HTTP transport (VS Code)
        //! @param url The URL of the MCP endpoint
        nlohmann::json createHttpEntry(juce::String const& url);
        //! @brief Creates the entry of a client of the stdio transport (llama-server, Cursor-compatible format)
        //! @details The entry gives the time of a call of a tool (timeout_ms, stdioTimeoutMs), since the bridge may
        //! launch the application first.
        //! @param bridge The command line that relays the messages (see getBridgeExecutable)
        nlohmann::json createStdioEntry(juce::File const& bridge);

        //! @brief Creates the entry of Claude Code (the stdio entry of claude mcp add --scope user sake -- <bridge> mcp)
        //! @details Claude Code starts the bridge, which finds the server with the discovery file, so that the entry
        //! does not depend on the port, and launches the application if it is not running.
        //! @param bridge The command line that relays the messages (see getBridgeExecutable)
        nlohmann::json createClaudeCodeEntry(juce::File const& bridge);

        //! @brief Gets the entry of Sake in a configuration
        //! @return The entry, or null if the file or the entry does not exist
        //! @throws Error if the file is not valid
        nlohmann::json getEntry(ConfigurationFile const& configuration);
        //! @brief Adds, replaces, or removes the entry of Sake in a configuration (the other entries are kept)
        //! @details The file is replaced at once (a temporary file is moved), so that a client never reads a partial
        //! file, and keeps the order of its fields and its permissions (for instance ~/.claude.json is only readable by
        //! its user).
        //! @param configuration The configuration (the file and its directory are created if necessary)
        //! @param entry The entry, or null to remove it
        //! @throws Error if the file is not valid or cannot be written
        void setEntry(ConfigurationFile const& configuration, nlohmann::json const& entry);
        //! @brief Replaces the HTTP entry of Sake written for a previous URL (for instance when the port changes)
        //! @details An entry that Sake has not written for the previous URL is not changed.
        //! @return Whether the entry has been replaced
        //! @throws Error if the file is not valid or cannot be written
        bool updateHttpEntry(ConfigurationFile const& configuration, juce::String const& previousUrl, juce::String const& url);
        //! @brief Replaces the entry of Claude Code written by Sake whose bridge does not exist anymore (for instance
        //! when the application has moved) by the entry of a bridge
        //! @details Only a stdio entry that runs a missing executable of the same name with the argument mcp is
        //! replaced, so that the bridge of another installation that exists is kept.
        //! @return Whether the entry has been replaced
        //! @throws Error if the file is not valid or cannot be written
        bool updateClaudeCodeEntry(ConfigurationFile const& configuration, juce::File const& bridge);

        //! @brief Gets the argument of llama-server that loads a configuration (--mcp-servers-config with the path)
        juce::String getLlamaServerArgument(juce::File const& file);
    } // namespace Clients
} // namespace Sake
