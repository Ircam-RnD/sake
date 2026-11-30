#pragma once

#include "SakeSources.h"

namespace Sake
{
    //! @brief The applications whose documentation is a collection (for instance Partiels), found on the system
    //! @details At the first launch, Sake enables the collections of the applications that are installed, and
    //! configures the MCP sources of the applications that expose their documentation (Partiels with --mcp-host).
    namespace Applications
    {
        //! @brief An application whose documentation is a collection
        struct Application
        {
            juce::String collection;        //!< The identifier of the collection of the documentation
            juce::String name;              //!< The name of the application (and of its bundle or executable)
            juce::StringArray mcpArguments; //!< The arguments of the stdio MCP server of the executable (none if it has no server)
        };

        //! @brief Gets the applications known by Sake
        std::vector<Application> getApplications();

        //! @brief Gets the directories where the applications are installed on the platform
        juce::Array<juce::File> getInstallationDirectories();

        //! @brief Finds the executable of an application
        //! @param application The application
        //! @param directories The directories where the applications are installed
        //! @return The executable, or an empty file if the application is not found
        juce::File findExecutable(Application const& application, juce::Array<juce::File> const& directories);

        //! @brief Gets the collections of the applications that are installed
        juce::StringArray findCollections(juce::Array<juce::File> const& directories);

        //! @brief Gets the MCP sources of the applications that are installed and expose their documentation
        std::vector<Sources::Source> findSources(juce::Array<juce::File> const& directories);
    } // namespace Applications
} // namespace Sake
