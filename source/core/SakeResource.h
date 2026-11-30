#pragma once

#include "SakeBase.h"

namespace Sake
{
    //! @brief A link or an image of a document
    struct Link
    {
        //! @brief The type of a link
        // clang-format off
        enum class Type
        {
              link  //!< A link ([text](destination "title"))
            , image //!< An image (![alternative text](destination "title"))
        };
        // clang-format on

        Type type = Type::link;   //!< The type of the link
        juce::String destination; //!< The destination (the URI of a resource of the collection, or a URL)
        juce::String text;        //!< The text of the link, or the alternative text of the image
        juce::String title;       //!< The title of the link or the image (can be empty)

        bool operator==(Link const& rhs) const noexcept;

        friend void to_json(nlohmann::json& json, Link const& link);
        friend void from_json(nlohmann::json const& json, Link& link);
    };

    //! @brief A chunk of a document that can be indexed and retrieved
    struct Chunk
    {
        juce::String id;         //!< The URI of the chunk (sake://<collection>/<document>#<fragment of the section>.<index>), unique in the index
        juce::String content;    //!< The content of the chunk formatted as Markdown, whose links and images have the URIs of the resources (returned to the model)
        juce::String text;       //!< The text of the chunk that is embedded and reranked: the content whose links and images are replaced by their text and their title between parentheses
        std::vector<Link> links; //!< The links and the images of the content, in the order of the content (an image in a link follows the link)
        juce::String section;    //!< The hierarchy of the section (separated by " > ")
        juce::String document;   //!< The title of the document
        juce::String collection; //!< The title of the collection of the document, displayed and embedded (can be empty)

        bool operator==(Chunk const& rhs) const noexcept;
        bool operator<(Chunk const& rhs) const;

        friend void to_json(nlohmann::json& json, Chunk const& chunk);
        friend void from_json(nlohmann::json const& json, Chunk& chunk);
    };

    //! @brief A section of a document: the part of the document that starts at a heading, whose URI is the URI of the
    //! document followed by its fragment (sake://<collection>/<document>#<fragment>)
    struct Section
    {
        juce::String fragment; //!< The fragment of the URI of the section (unique in the document, without dot), followed by a dot and an index in the fragments of its chunks
        juce::String anchor;   //!< The anchor of the heading in the links of the documents, created like GitHub (empty for the content before the first heading)
        int level = 0;         //!< The level of the heading (0 for the content before the first heading)
    };

    //! @brief A resource of a collection: a document, a media file, or a script
    struct Resource
    {
        //! @brief The type of a resource
        // clang-format off
        enum class Type
        {
              text   //!< A Markdown document, split into chunks
            , image  //!< An image (PNG, JPEG, WebP, or GIF)
            , audio  //!< A sound (WAV, AIFF, FLAC, MP3, Ogg, or M4A)
            , script //!< A script that the agents can read or run (Python or shell), returned as it is
        };
        // clang-format on

        Type type = Type::text;        //!< The type of the resource
        juce::String id;               //!< The URI of the resource (sake://<collection>/<path>)
        juce::String title;            //!< The title of the resource (the relative path, without extension for a document)
        juce::String content;          //!< The text of a document or of a script as it is written (empty for a media file)
        juce::String mimeType;         //!< The MIME type of the resource (text/markdown for a document)
        juce::File file;               //!< The file of the resource
        std::vector<Chunk> chunks;     //!< The chunks of a document, in the order of the document (none for a media file or a script)
        std::vector<Section> sections; //!< The sections of a document, in the order of the document (none for a media file or a script)
    };
} // namespace Sake
