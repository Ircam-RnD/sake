#pragma once

#include "SakeResource.h"

namespace Sake
{
    //! @brief A set of resources about a subject (for instance a software or a practice)
    //! @details A collection is a directory that contains a collection.json file, Markdown documents, and the media
    //! files (images and sounds) of the documents. The resources and the chunks of the documents are created when the
    //! collection is loaded (see findCollections), and are designated by their URI:
    //! - sake://<collection>/<document> for a document (its relative path without extension),
    //! - sake://<collection>/<document>#<fragment> for a chunk of a document,
    //! - sake://<collection>/<file> for a media file (its relative path),
    //! whose segments are percent-encoded (for instance sake://partiels/Guides/Analysis%20Workflows).
    class Collection final
    {
    public:
        //! @brief The scheme of the URIs of the resources and of the chunks
        static auto constexpr scheme = "sake://";
        //! @brief The name of the file that identifies a collection
        static auto constexpr manifestFileName = "collection.json";
        //! @brief The name of the file of the judged queries of a collection
        static auto constexpr queriesFileName = "queries.json";

        //! @brief Finds and loads the collections of a directory
        //! @details A collection is a directory that contains a collection.json file: the directory itself, or its
        //! subdirectories at any depth (the subdirectories of a collection are part of it, so a collection.json file in
        //! a collection is ignored and reported). The collections that cannot be loaded, or whose identifier is already
        //! used, are ignored and reported.
        //! The resources of a collection are its Markdown documents (except the README.md files, meant for the
        //! contributors, and the empty files) and its media files. The documents are split into chunks: their links
        //! and images keep the URLs, and their relative paths and anchors are replaced by the URIs of the resources
        //! (a link to a section keeps its anchor as the fragment of the URI). A link or an image that is not a URL and
        //! does not designate a resource of the collection (outside the directory of the collection, missing file,
        //! unsupported format) only keeps its text and is reported.
        //! @param directory The directory
        //! @param maxChunkLength The maximum number of characters of a chunk (a single word can exceed it)
        //! @return The loaded collections sorted by identifier, and the errors of the ignored collections, links, and
        //! images
        static Outcome<std::vector<Collection>> findCollections(juce::File const& directory, int maxChunkLength);

        //! @brief Gets the identifier of the collection (a lowercase slug)
        juce::String const& getId() const noexcept;
        //! @brief Gets the name displayed to the user and to the model
        juce::String const& getTitle() const noexcept;
        //! @brief Gets the description displayed to the user (can be empty)
        juce::String const& getDescription() const noexcept;
        //! @brief Gets the directory of the collection
        juce::File const& getDirectory() const noexcept;
        //! @brief Gets the file of the judged queries of the collection (that might not exist)
        juce::File getQueriesFile() const;

        //! @brief Gets the resources of the collection, sorted by path
        std::vector<Resource> const& getResources() const noexcept;
        //! @brief Gets the chunks of the documents of the collection, in the order of the resources and of the documents
        std::vector<Chunk> getChunks() const;
        //! @brief Gets the chunks of collections (the chunks to index), in the order of the collections
        static std::vector<Chunk> getChunks(std::vector<Collection> const& collections);

        //! @brief Finds a resource of the collection
        //! @param uri The URI of the resource (its segments can be percent-encoded or not)
        //! @return The resource, or null if the URI does not designate a resource of the collection
        Resource const* findResource(juce::String const& uri) const;

        //! @brief Finds the chunks designated by a URI
        //! @param uri The URI of a chunk, of a section (the URI of a document with the anchor of the section, for
        //! instance the destination of a link), or of a document (its segments can be percent-encoded or not)
        //! @return The chunk, the chunks of the section, or the chunks of the document, in the order of the document
        //! (none if the URI does not designate a chunk, a section, or a document of the collection)
        std::vector<Chunk> findChunks(juce::String const& uri) const;

        //! @brief Gets the URI of a path of a collection (sake://<collection>/<path>)
        //! @param collectionId The identifier of the collection
        //! @param path The path in the collection (the relative path of a media file, or of a document without its
        //! extension), with slashes, whose segments are percent-encoded in the URI
        //! @return The URI (for instance sake://partiels/Guides/Analysis%20Workflows)
        static juce::String getUri(juce::String const& collectionId, juce::String const& path);

    private:
        Collection() = default;

        juce::String mId;
        juce::String mTitle;
        juce::String mDescription;
        juce::File mDirectory;
        std::vector<Resource> mResources;
    };
} // namespace Sake
