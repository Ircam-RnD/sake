#pragma once

#include "SakeServer.h"

namespace Sake
{
    //! @brief The settings of the application, stored in settings.json in the data directory
    //! @details The fields that are not defined in the file keep their default values and the other fields are
    //! ignored (for instance the retrieval profile or the repository of the previous versions), so that the settings
    //! of a previous version remain valid.
    struct Settings
    {
        //! @brief How the releases of the documentation repository are installed
        // clang-format off
        enum class UpdateMode
        {
              automatic //!< The new releases are installed automatically (default)
            , ask       //!< The user is asked before a new release is installed
            , never     //!< The releases are never checked
        };
        // clang-format on

        juce::StringArray directories;                 //!< The local directories of collections (repositories or collections)
        juce::StringArray enabledCollections;          //!< The identifiers of the enabled collections
        int port = Server::defaultPort;                //!< The port of the MCP server
        bool launchAtLogin = false;                    //!< Whether the application is launched when the user logs in (see LoginItem)
        UpdateMode updateMode = UpdateMode::automatic; //!< How the releases of the repository are installed
        bool includePrereleases = false;               //!< Whether the pre-releases of the repository are installed

        bool operator==(Settings const& rhs) const;

        //! @brief Checks the values of the settings (the port)
        //! @throws Error if a value is not valid
        void validate() const;

        //! @brief Adds a directory of collections and enables its collections
        //! @param directory The directory (a repository of collections or a collection)
        void addDirectory(juce::File const& directory);

        //! @brief Gets the file of the settings (settings.json in the data directory)
        static juce::File getFile();

        //! @brief Loads the settings of a file
        //! @param file The file
        //! @return The settings of the file, or the default settings if the file does not exist
        //! @throws Error if the file cannot be read or is not valid (see validate)
        static Settings load(juce::File const& file);

        //! @brief Saves the settings to a file (and creates its directory)
        //! @param file The file
        //! @throws Error if the file cannot be written
        void save(juce::File const& file) const;

        friend void to_json(nlohmann::json& json, Settings const& settings);
        //! @brief Converts JSON to settings (the fields that are not defined keep the values of the settings)
        friend void from_json(nlohmann::json const& json, Settings& settings);
    };
} // namespace Sake
