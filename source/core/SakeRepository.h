#pragma once

#include "SakeDownload.h"

namespace Sake
{
    //! @brief The releases of the documentation repository (GitHub releases of agentic-composition-rag-resources)
    //! @details The repository publishes releases tagged with a semantic version (v1.2.0, and v1.3.0-beta.1 for a
    //! pre-release). A release is installed by downloading its source archive (no Git installation is required) and
    //! extracting it into a directory named after its version, in the Resources directory of the data directory. The
    //! major version is the version of the format of the repository: the releases whose major version is not supported
    //! are ignored.
    namespace Repository
    {
        //! @brief The newest major version of the format of the repository that Sake supports (the versions 0 are the
        //! development versions of the format, also supported)
        static auto constexpr supportedMajorVersion = 1;

        //! @brief The GitHub repository of the documentation (owner/name), whose releases are the online collections
        //! (not configurable for now)
        static auto constexpr gitHubRepository = "Ircam-RnD/agentic-composition-rag-resources";

        //! @brief A semantic version (major.minor.patch with an optional pre-release identifier)
        struct Version
        {
            int major = 0;           //!< The major version (the version of the format)
            int minor = 0;           //!< The minor version
            int patch = 0;           //!< The patch version
            juce::String prerelease; //!< The pre-release identifiers (for instance beta.1), empty for a release

            //! @brief Parses a version (with or without the v prefix of the tags)
            //! @return The version, or nothing if the text is not a semantic version
            static std::optional<Version> parse(juce::String const& text);
            //! @brief Gets the text of the version (without prefix, for instance 1.3.0-beta.1)
            juce::String toString() const;
            //! @brief Whether the major version is supported (see supportedMajorVersion)
            bool isSupported() const;

            //! @brief Compares the versions by precedence (a pre-release precedes its release)
            bool operator<(Version const& rhs) const;
            bool operator==(Version const& rhs) const;
        };

        //! @brief A release of the repository
        struct Release
        {
            Version version;           //!< The version of the release
            bool isPrerelease = false; //!< Whether the release is a pre-release
            juce::URL archive;         //!< The URL of the source archive of the release (zip)
        };

        //! @brief Gets the URL of the list of the releases of a GitHub repository (GitHub API)
        //! @param repository The repository (owner/name)
        juce::URL getReleasesUrl(juce::String const& repository);

        //! @brief Gets the releases of a repository
        //! @details The drafts and the tags that are not semantic versions are ignored.
        //! @param url The URL of the list of the releases (see getReleasesUrl)
        //! @param timeoutMs The timeout of the connection
        //! @return The releases, sorted from the newest
        //! @throws Error if the releases cannot be read
        std::vector<Release> getReleases(juce::URL const& url, int timeoutMs);

        //! @brief Finds the newest release that can be installed
        //! @param releases The releases
        //! @param current The installed version (nothing if no version is installed)
        //! @param includePrereleases Whether the pre-releases can be installed
        //! @return The newest supported release newer than the installed version, or nothing
        std::optional<Release> findUpdate(std::vector<Release> const& releases, std::optional<Version> const& current, bool includePrereleases);

        //! @brief Finds the newest release that requires a newer version of Sake (its major version is not supported)
        //! @return The release, or nothing
        std::optional<Release> findUnsupported(std::vector<Release> const& releases, std::optional<Version> const& current, bool includePrereleases);

        //! @brief An installed version of the repository
        struct Installation
        {
            Version version;      //!< The version
            juce::File directory; //!< The directory of the documents
        };

        //! @brief Gets the directory of the installed versions (the Resources directory of the data directory)
        juce::File getDirectory();

        //! @brief Gets the newest supported version installed in a directory
        //! @param directory The directory of the installed versions
        //! @return The version, or nothing if no version is installed
        std::optional<Installation> getInstallation(juce::File const& directory);

        //! @brief Installs a release in a directory
        //! @details The archive is downloaded and extracted aside, then moved to the directory of its version only once
        //! it is complete, so that an interrupted installation never leaves an incomplete version.
        //! @param release The release
        //! @param directory The directory of the installed versions
        //! @param shouldAbort The function that returns whether the installation must be aborted (can be null)
        //! @param progress The function called with the progress of the download (can be null)
        //! @return The installation
        //! @throws Error if the release cannot be downloaded or extracted, or if the installation is aborted
        Installation install(Release const& release, juce::File const& directory, std::function<bool()> const& shouldAbort, Download::ProgressCallback const& progress);

        //! @brief Removes the installed versions other than a version (for instance once a new version is used)
        void removeOtherVersions(juce::File const& directory, Version const& version);
    } // namespace Repository
} // namespace Sake
