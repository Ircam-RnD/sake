#pragma once

#include "SakeResource.h"

namespace Sake
{
    namespace Ast
    {
        //! @brief A part of the content of a section: a text, or a link or an image (with the image of a link), which is
        //! never split
        struct Span
        {
            juce::String markdown;   //!< The part of the content formatted as Markdown (the links and the images with their resolved destination and their title)
            juce::String text;       //!< The text of the part (the links and the images are replaced by their text and their title between parentheses)
            std::vector<Link> links; //!< The link or the image of the part, followed by the image of a link (empty for a text)
        };

        //! @brief A part of a Markdown document that starts with a heading
        struct Section
        {
            std::vector<Span> spans;             //!< The content of the section (without its heading), in the order of the section
            std::vector<juce::String> hierarchy; //!< The non-empty headings from the top level to the heading of the section
            juce::String heading;                //!< The text of the heading of the section (empty for the content before the first heading)
            int level = 0;                       //!< The level of the heading of the section (0 for the content before the first heading)

            //! @brief Gets the content of the section formatted as Markdown (the Markdown of its spans)
            juce::String getContent() const;
            //! @brief Gets the text of the section (the text of its spans)
            juce::String getText() const;
        };

        //! @brief A Markdown document split into sections
        struct Document
        {
            juce::String name;             //!< The name of the document
            std::vector<Section> sections; //!< The sections in the order of the document
        };

        //! @brief The function that resolves the destination of a link or an image of a document
        //! @details It receives the type and the destination written in the document (for instance a relative path or
        //! an anchor) and returns the destination written in the content of the section (for instance the URI of the
        //! resource), or an empty string to only keep the text of the link or the alternative text of the image (for
        //! instance if the destination is not valid).
        using LinkResolver = std::function<juce::String(Link::Type type, juce::String const& destination)>;

        //! @brief Parses a Markdown text and splits it into sections at each heading
        //! @details The content before the first heading is stored in a section whose hierarchy is the name of the
        //! document. The headings only keep the text of their links and images, the autolinks only keep their text,
        //! and the HTML is ignored. The links and the images of the content are kept as Markdown links and images
        //! whose destination is resolved by the resolver (each one in its own span, with its text and its title), or
        //! replaced by their text. Without resolver, the images are replaced by their alternative text, the internal
        //! links (anchors) only keep their text, and the other links keep their destination.
        //! @param content The Markdown text
        //! @param name The name of the document
        //! @param resolveLink The function that resolves the destinations of the links and the images (can be null)
        //! @return The parsed document
        Document parseMarkdown(juce::String const& content, juce::String const& name, LinkResolver const& resolveLink = nullptr);
    } // namespace Ast
} // namespace Sake
