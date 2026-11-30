#include "SakeAst.h"
#include <md4c.h>
extern "C"
{
#include <entity.h>
}

namespace
{
    // A link or an image being written: its span (whose text is the text of the link or the alternative text of the
    // image until it is closed) and its link
    struct OpenLink
    {
        Sake::Ast::Span span;
        Sake::Link link;
    };

    struct ParseState
    {
        Sake::Ast::Document document;

        std::vector<juce::String> currentHierarchy;
        std::vector<std::optional<unsigned>> listIndices; // The next item number of ordered lists, nothing for unordered lists
        Sake::Ast::LinkResolver resolveLink;              // The resolver of the destinations of the links and the images (can be null)
        std::vector<OpenLink> openLinks;                  // The links and the images being written (an image can be in a link)
        std::vector<bool> writtenLinks;                   // Whether the entered links are written (in the order of the links)
        std::vector<bool> writtenImages;                  // Whether the entered images are written (in the order of the images)
        bool inHeading = false;
        bool inTable = false;
        bool inTableHead = false;
        bool rowHasHeaderCells = false;
        size_t currentRowCellCount = 0_z;
    };

    juce::String toString(MD_ATTRIBUTE const& attribute)
    {
        return juce::String::fromUTF8(attribute.text, static_cast<int>(attribute.size));
    }

    // Appends a part to the current heading (its text only, since the text of the headings is used to create the
    // identifiers of the chunks), to the link or the image being written, or to the last text span of the section
    void append(ParseState& state, juce::String const& markdown, juce::String const& text)
    {
        if(state.inHeading)
        {
            state.currentHierarchy.back() << text;
            return;
        }
        if(markdown.isEmpty() && text.isEmpty())
        {
            return;
        }
        auto& span = [&]() -> Sake::Ast::Span&
        {
            if(!state.openLinks.empty())
            {
                return state.openLinks.back().span;
            }
            auto& spans = state.document.sections.back().spans;
            if(spans.empty() || !spans.back().links.empty())
            {
                spans.emplace_back();
            }
            return spans.back();
        }();
        span.markdown << markdown;
        span.text << text;
    }

    // Appends a part whose Markdown is its text
    void append(ParseState& state, juce::String const& text)
    {
        append(state, text, text);
    }

    void ensureNewLine(ParseState& state)
    {
        auto const& spans = state.document.sections.back().spans;
        if(!spans.empty() && !spans.back().markdown.endsWithChar('\n'))
        {
            append(state, "\n");
        }
    }

    // Starts writing a link or an image
    void openLink(ParseState& state, Sake::Link::Type type, juce::String const& destination)
    {
        OpenLink openLink;
        openLink.link.type = type;
        openLink.link.destination = destination;
        openLink.span.markdown = type == Sake::Link::Type::image ? "![" : "[";
        state.openLinks.push_back(std::move(openLink));
    }

    // Ends writing a link or an image: its destination and its title are written, and its span is added to the link
    // that contains it or to the section
    void closeLink(ParseState& state, MD_ATTRIBUTE const& title)
    {
        auto openLink = std::move(state.openLinks.back());
        state.openLinks.pop_back();
        auto& [span, link] = openLink;
        link.text = span.text;
        link.title = toString(title);
        span.markdown << "](" << link.destination;
        if(link.title.isNotEmpty())
        {
            span.markdown << " \"" << link.title << "\"";
            span.text << " (" << link.title << ")";
        }
        span.markdown << ")";
        span.links.insert(span.links.begin(), link);
        if(!state.openLinks.empty())
        {
            auto& parent = state.openLinks.back().span;
            parent.markdown << span.markdown;
            parent.text << span.text;
            parent.links.insert(parent.links.end(), span.links.cbegin(), span.links.cend());
        }
        else
        {
            state.document.sections.back().spans.push_back(std::move(span));
        }
    }

    // Decodes an HTML entity that md4c reports without decoding it (MD_TEXT_ENTITY), so that the indexed text contains
    // the characters rather than their references: the numeric entities (&#233; and &#xE9;) are converted to their code
    // point (or to the replacement character U+FFFD if the code point is not valid), the named entities (&amp;) are
    // looked up in the table of the HTML entities of md4c, and the unknown entities are kept as they are
    juce::String decodeEntity(juce::String const& entity)
    {
        if(entity.length() > 3 && entity[1] == '#')
        {
            auto const isHexadecimal = entity[2] == 'x' || entity[2] == 'X';
            auto const digits = entity.substring(isHexadecimal ? 3 : 2, entity.length() - 1);
            auto const codepoint = isHexadecimal ? digits.getHexValue64() : digits.getLargeIntValue();
            auto const isValid = codepoint > 0 && codepoint <= 0x10FFFF && (codepoint < 0xD800 || codepoint > 0xDFFF);
            return juce::String::charToString(isValid ? static_cast<juce::juce_wchar>(codepoint) : static_cast<juce::juce_wchar>(0xFFFD));
        }
        auto const utf8 = entity.toUTF8();
        if(auto const* definition = entity_lookup(utf8.getAddress(), utf8.sizeInBytes() - 1_z))
        {
            juce::String result = juce::String::charToString(static_cast<juce::juce_wchar>(definition->codepoints[0]));
            if(definition->codepoints[1] != 0u)
            {
                result << juce::String::charToString(static_cast<juce::juce_wchar>(definition->codepoints[1]));
            }
            return result;
        }
        return entity;
    }

    int astEnterBlock(MD_BLOCKTYPE type, void* detail, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        // Start a new section for each heading.
        if(type == MD_BLOCK_H)
        {
            state.document.sections.emplace_back();
        }

        switch(type)
        {
            case MD_BLOCK_H:
            {
                state.inHeading = true;
                auto const* headingDetail = static_cast<MD_BLOCK_H_DETAIL const*>(detail);
                state.document.sections.back().level = headingDetail != nullptr ? static_cast<int>(headingDetail->level) : 1;
                state.currentHierarchy.resize(static_cast<size_t>(state.document.sections.back().level));
                state.currentHierarchy.back().clear();
                break;
            }
            case MD_BLOCK_UL:
            {
                state.listIndices.push_back(std::nullopt);
                ensureNewLine(state);
                break;
            }
            case MD_BLOCK_OL:
            {
                auto const* listDetail = static_cast<MD_BLOCK_OL_DETAIL const*>(detail);
                state.listIndices.push_back(listDetail != nullptr ? listDetail->start : 1u);
                ensureNewLine(state);
                break;
            }
            case MD_BLOCK_LI:
            {
                if(!state.listIndices.empty())
                {
                    auto const numList = static_cast<int>(state.listIndices.size());
                    ensureNewLine(state);
                    append(state, juce::String::repeatedString("  ", numList - 1));
                    auto& listIndex = state.listIndices.back();
                    if(!listIndex.has_value())
                    {
                        append(state, "- ");
                    }
                    else
                    {
                        append(state, juce::String(listIndex.value()) + ". ");
                        ++listIndex.value();
                    }
                    auto const* itemDetail = static_cast<MD_BLOCK_LI_DETAIL const*>(detail);
                    if(itemDetail != nullptr && itemDetail->is_task != 0)
                    {
                        append(state, itemDetail->task_mark == ' ' ? "[ ] " : "[x] ");
                    }
                }
                break;
            }
            case MD_BLOCK_CODE:
            {
                ensureNewLine(state);
                append(state, "```");
                if(auto const* codeDetail = static_cast<MD_BLOCK_CODE_DETAIL const*>(detail))
                {
                    append(state, toString(codeDetail->lang));
                }
                append(state, "\n");
                break;
            }
            case MD_BLOCK_TABLE:
            {
                state.inTable = true;
                ensureNewLine(state);
                break;
            }
            case MD_BLOCK_THEAD:
            {
                state.inTableHead = true;
                break;
            }
            case MD_BLOCK_TR:
            {
                state.currentRowCellCount = 0_z;
                state.rowHasHeaderCells = false;
                append(state, "| ");
                break;
            }
            case MD_BLOCK_TH:
            case MD_BLOCK_TD:
            {
                if(state.currentRowCellCount > 0_z)
                {
                    append(state, " | ");
                }
                state.rowHasHeaderCells = state.rowHasHeaderCells || type == MD_BLOCK_TH;
                ++state.currentRowCellCount;
                break;
            }
            case MD_BLOCK_DOC:
            case MD_BLOCK_QUOTE:
            case MD_BLOCK_HR:
            case MD_BLOCK_HTML:
            case MD_BLOCK_P:
            case MD_BLOCK_TBODY:
            case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            case MD_BLOCK_FOOTNOTE_DEF:
            case MD_BLOCK_ADMONITION:
            case MD_BLOCK_BLANK:
                break;
        }
        return 0;
    }

    int astLeaveBlock(MD_BLOCKTYPE type, void*, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        auto& section = state.document.sections.back();
        switch(type)
        {
            case MD_BLOCK_H:
            {
                // The empty headings (skipped levels) are ignored
                state.inHeading = false;
                section.heading = state.currentHierarchy.back();
                section.hierarchy.clear();
                std::copy_if(state.currentHierarchy.cbegin(), state.currentHierarchy.cend(), std::back_inserter(section.hierarchy), [](auto const& heading)
                             {
                                 return heading.isNotEmpty();
                             });
                break;
            }
            case MD_BLOCK_UL:
            case MD_BLOCK_OL:
            {
                state.listIndices.pop_back();
                break;
            }
            case MD_BLOCK_LI:
            case MD_BLOCK_P:
            {
                append(state, "\n");
                break;
            }
            case MD_BLOCK_CODE:
            {
                ensureNewLine(state);
                append(state, "```\n");
                break;
            }
            case MD_BLOCK_TABLE:
            {
                state.inTable = false;
                append(state, "\n");
                break;
            }
            case MD_BLOCK_THEAD:
            {
                state.inTableHead = false;
                break;
            }
            case MD_BLOCK_TR:
            {
                append(state, " |\n");
                // The row of the header is followed by the delimiter row
                if(state.inTableHead && state.rowHasHeaderCells)
                {
                    append(state, "|");
                    for(auto i = 0_z; i < state.currentRowCellCount; ++i)
                    {
                        append(state, " --- |");
                    }
                    append(state, "\n");
                }
                break;
            }
            case MD_BLOCK_DOC:
            case MD_BLOCK_QUOTE:
            case MD_BLOCK_HR:
            case MD_BLOCK_HTML:
            case MD_BLOCK_TBODY:
            case MD_BLOCK_TH:
            case MD_BLOCK_TD:
            case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            case MD_BLOCK_FOOTNOTE_DEF:
            case MD_BLOCK_ADMONITION:
            case MD_BLOCK_BLANK:
                break;
        }
        return 0;
    }

    int astEnterSpan(MD_SPANTYPE type, void* detail, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        switch(type)
        {
            case MD_SPAN_A:
            {
                // The autolinks (that already display the URL) only keep their text, and the links that are not
                // resolved only keep their text (without resolver, the internal links keep their text and the other
                // links their destination)
                auto const* link = static_cast<MD_SPAN_A_DETAIL const*>(detail);
                juce::String destination;
                if(!state.inHeading && link != nullptr && link->is_autolink == 0)
                {
                    auto const href = toString(link->href);
                    if(state.resolveLink != nullptr)
                    {
                        destination = state.resolveLink(Sake::Link::Type::link, href);
                    }
                    else if(!href.startsWithChar('#'))
                    {
                        destination = href;
                    }
                }
                state.writtenLinks.push_back(destination.isNotEmpty());
                if(state.writtenLinks.back())
                {
                    openLink(state, Sake::Link::Type::link, destination);
                }
                break;
            }
            case MD_SPAN_IMG:
            {
                // The images of the headings only keep their text, and the images that are not resolved only keep
                // their alternative text
                auto const* image = static_cast<MD_SPAN_IMG_DETAIL const*>(detail);
                auto const destination = !state.inHeading && image != nullptr && state.resolveLink != nullptr ? state.resolveLink(Sake::Link::Type::image, toString(image->src)) : juce::String();
                state.writtenImages.push_back(destination.isNotEmpty());
                if(state.writtenImages.back())
                {
                    openLink(state, Sake::Link::Type::image, destination);
                }
                break;
            }
            case MD_SPAN_CODE:
            {
                append(state, "`");
                break;
            }
            case MD_SPAN_DEL:
            {
                append(state, "~~");
                break;
            }
            case MD_SPAN_EM:
            case MD_SPAN_STRONG:
            case MD_SPAN_LATEXMATH:
            case MD_SPAN_LATEXMATH_DISPLAY:
            case MD_SPAN_WIKILINK:
            case MD_SPAN_U:
            case MD_SPAN_SPOILER:
            case MD_SPAN_SUPERSCRIPT:
            case MD_SPAN_SUBSCRIPT:
            case MD_SPAN_FOOTNOTE_REF:
            case MD_SPAN_MARK:
            case MD_SPAN_INS:
                break;
        }
        return 0;
    }

    int astLeaveSpan(MD_SPANTYPE type, void* detail, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        switch(type)
        {
            case MD_SPAN_A:
            {
                auto const isWritten = !state.writtenLinks.empty() && state.writtenLinks.back();
                if(!state.writtenLinks.empty())
                {
                    state.writtenLinks.pop_back();
                }
                if(isWritten)
                {
                    closeLink(state, static_cast<MD_SPAN_A_DETAIL const*>(detail)->title);
                }
                break;
            }
            case MD_SPAN_IMG:
            {
                auto const isWritten = !state.writtenImages.empty() && state.writtenImages.back();
                if(!state.writtenImages.empty())
                {
                    state.writtenImages.pop_back();
                }
                if(isWritten)
                {
                    closeLink(state, static_cast<MD_SPAN_IMG_DETAIL const*>(detail)->title);
                }
                break;
            }
            case MD_SPAN_CODE:
            {
                append(state, "`");
                break;
            }
            case MD_SPAN_DEL:
            {
                append(state, "~~");
                break;
            }
            case MD_SPAN_EM:
            case MD_SPAN_STRONG:
            case MD_SPAN_LATEXMATH:
            case MD_SPAN_LATEXMATH_DISPLAY:
            case MD_SPAN_WIKILINK:
            case MD_SPAN_U:
            case MD_SPAN_SPOILER:
            case MD_SPAN_SUPERSCRIPT:
            case MD_SPAN_SUBSCRIPT:
            case MD_SPAN_FOOTNOTE_REF:
            case MD_SPAN_MARK:
            case MD_SPAN_INS:
                break;
        }
        return 0;
    }

    int astText(MD_TEXTTYPE type, MD_CHAR const* text, MD_SIZE size, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        // The pipes of the cells are escaped so they are not interpreted as cell separators (the code spans already
        // contain the escaped pipes of the source)
        auto const escape = [&](juce::String const& value)
        {
            return state.inTable ? value.replace("|", "\\|") : value;
        };
        switch(type)
        {
            case MD_TEXT_BR:
            case MD_TEXT_SOFTBR:
            case MD_TEXT_NULLCHAR:
            {
                append(state, " ");
                break;
            }
            case MD_TEXT_ENTITY:
            {
                append(state, escape(decodeEntity(juce::String::fromUTF8(text, static_cast<int>(size)))));
                break;
            }
            case MD_TEXT_NORMAL:
            case MD_TEXT_LATEXMATH:
            {
                append(state, escape(juce::String::fromUTF8(text, static_cast<int>(size))));
                break;
            }
            case MD_TEXT_CODE:
            {
                append(state, juce::String::fromUTF8(text, static_cast<int>(size)));
                break;
            }
            case MD_TEXT_HTML:
                break;
        }
        return 0;
    }
} // namespace

juce::String Sake::Ast::Section::getContent() const
{
    juce::String content;
    for(auto const& span : spans)
    {
        content << span.markdown;
    }
    return content;
}

juce::String Sake::Ast::Section::getText() const
{
    juce::String text;
    for(auto const& span : spans)
    {
        text << span.text;
    }
    return text;
}

Sake::Ast::Document Sake::Ast::parseMarkdown(juce::String const& content, juce::String const& name, LinkResolver const& resolveLink)
{
    ParseState state;
    state.document.name = name;
    state.resolveLink = resolveLink;
    // The content before the first heading is stored in a section named after the document
    Section introduction;
    introduction.hierarchy = {name};
    state.document.sections.push_back(std::move(introduction));

    MD_PARSER parser{};
    parser.abi_version = 0;
    parser.flags = MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS | MD_FLAG_TABLES;
    parser.enter_block = &astEnterBlock;
    parser.leave_block = &astLeaveBlock;
    parser.enter_span = &astEnterSpan;
    parser.leave_span = &astLeaveSpan;
    parser.text = &astText;

    auto const trimmedContent = content.trim();
    auto const utf8 = trimmedContent.toUTF8();
    // The size must exclude the null terminator, otherwise it is parsed as a character of the last line
    [[maybe_unused]] auto const result = md_parse(utf8.getAddress(), static_cast<MD_SIZE>(utf8.sizeInBytes() - 1_z), &parser, &state);
    jassert(result == 0);

    if(state.document.sections.front().getContent().trim().isEmpty())
    {
        state.document.sections.erase(state.document.sections.begin());
    }
    return std::move(state.document);
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class AstTest
: public juce::UnitTest
{
public:
    AstTest()
    : juce::UnitTest("Ast", "Ast")
    {
    }

    ~AstTest() override = default;

    void runTest() override
    {
        namespace Ast = Sake::Ast;

        beginTest("Null Terminator");
        {
            auto const paragraph = Ast::parseMarkdown("# Title\nLast line", "Document");
            expect(paragraph.sections.size() == 1_z);
            expectEquals(paragraph.sections.front().getContent(), juce::String("Last line\n"));

            auto const code = Ast::parseMarkdown("# Title\nText\n\n```\nint a;\n```", "Document");
            expect(code.sections.size() == 1_z);
            auto const& content = code.sections.front().getContent();
            // The closing fence must not be parsed as a line of code
            expectEquals(content.fromFirstOccurrenceOf("int a;", false, false).trim(), juce::String("```"));
        }

        beginTest("Ordered List Start");
        {
            auto const document = Ast::parseMarkdown("# Title\n1. First\n\n- Item\n\n3. Third\n4. Fourth\n\nText\n\n0. Zero", "Document");
            expect(document.sections.size() == 1_z);
            auto const& content = document.sections.front().getContent();
            expect(content.contains("1. First"), content);
            expect(content.contains("- Item"), content);
            expect(content.contains("3. Third"), content);
            expect(content.contains("4. Fourth"), content);
            expect(content.contains("0. Zero"), content);
        }

        beginTest("Heading Spans");
        {
            // The headings only keep the text of the images, even if their destinations are resolved
            auto const document = Ast::parseMarkdown("# Use [the link](#anchor) and ![the image](image.png) here\nText", "Document", []([[maybe_unused]] Sake::Link::Type type, juce::String const& destination)
                                                     {
                                                         return destination;
                                                     });
            expect(document.sections.size() == 1_z);
            auto const& section = document.sections.front();
            expect(section.hierarchy.size() == 1_z);
            expectEquals(section.hierarchy.front(), juce::String("Use the link and the image here"));
        }

        beginTest("Links And Images");
        {
            auto const text = juce::String("# Title\nSee [the site](https://www.ircam.fr \"IRCAM\"), [the manual](https://partiels.ircam.fr), [the section](#section), https://ircam.fr and ![the logo](logo.png)");
            auto const withImages = Ast::parseMarkdown(text, "Document", []([[maybe_unused]] Sake::Link::Type type, juce::String const& destination)
                                                       {
                                                           return destination;
                                                       });
            expect(withImages.sections.size() == 1_z);
            expectEquals(withImages.sections.front().getContent(), juce::String("See [the site](https://www.ircam.fr \"IRCAM\"), [the manual](https://partiels.ircam.fr), [the section](#section), https://ircam.fr and ![the logo](logo.png)\n"));
            // Without resolver, the internal links only keep their text and the images their alternative text
            auto const withoutImages = Ast::parseMarkdown(text, "Document");
            expect(withoutImages.sections.size() == 1_z);
            expectEquals(withoutImages.sections.front().getContent(), juce::String("See [the site](https://www.ircam.fr \"IRCAM\"), [the manual](https://partiels.ircam.fr), the section, https://ircam.fr and the logo\n"));
        }

        beginTest("Link Resolution");
        {
            // The resolver receives the kind and the destination of the document and returns the destination of the
            // content, or an empty string to keep the text only
            juce::StringArray destinations;
            auto const resolver = [&](Sake::Link::Type type, juce::String const& destination)
            {
                destinations.add((type == Sake::Link::Type::image ? "image " : "link ") + destination);
                return destination.startsWith("missing") ? juce::String() : "sake://partiels/" + destination;
            };
            auto const document = Ast::parseMarkdown("# Title\n![The window](images/window.png \"Window\") and ![the missing image](missing.png)\nSee [the export](Export.md#csv \"CSV\"), [the section](#window) and [the missing document](missing.md).", "Document", resolver);
            expect(document.sections.size() == 1_z);
            expectEquals(document.sections.front().getContent(), juce::String("![The window](sake://partiels/images/window.png \"Window\") and the missing image See [the export](sake://partiels/Export.md#csv \"CSV\"), [the section](sake://partiels/#window) and the missing document.\n"));
            expectEquals(destinations.joinIntoString(", "), juce::String("image images/window.png, image missing.png, link Export.md#csv, link #window, link missing.md"));
        }

        beginTest("Spans");
        {
            // The links and the images are spans with their text and their title, and the text of the section
            // replaces them with their text and their title between parentheses
            auto const resolver = []([[maybe_unused]] Sake::Link::Type type, juce::String const& destination)
            {
                return "sake://partiels/" + destination;
            };
            auto const document = Ast::parseMarkdown("# Title\nSee [the **export**](Export.md \"CSV\") and ![the window](window.png).\nA [![logo](logo.png \"Logo\")](Home.md) link.", "Document", resolver);
            expect(document.sections.size() == 1_z);
            if(document.sections.size() != 1_z)
            {
                return;
            }
            auto const& section = document.sections.front();
            expectEquals(section.getContent(), juce::String("See [the export](sake://partiels/Export.md \"CSV\") and ![the window](sake://partiels/window.png). A [![logo](sake://partiels/logo.png \"Logo\")](sake://partiels/Home.md) link.\n"));
            expectEquals(section.getText(), juce::String("See the export (CSV) and the window. A logo (Logo) link.\n"));
            juce::StringArray spans;
            for(auto const& span : section.spans)
            {
                juce::StringArray links;
                for(auto const& link : span.links)
                {
                    links.add((link.type == Sake::Link::Type::image ? "image " : "link ") + link.destination + " [" + link.text + "] [" + link.title + "]");
                }
                spans.add(span.markdown.replace("\n", "\\n") + (links.isEmpty() ? juce::String() : " -> " + links.joinIntoString(", ")));
            }
            // clang-format off
            expectEquals(spans.joinIntoString("\n"), juce::String(
                "See \n"
                "[the export](sake://partiels/Export.md \"CSV\") -> link sake://partiels/Export.md [the export] [CSV]\n"
                " and \n"
                "![the window](sake://partiels/window.png) -> image sake://partiels/window.png [the window] []\n"
                ". A \n"
                "[![logo](sake://partiels/logo.png \"Logo\")](sake://partiels/Home.md) -> link sake://partiels/Home.md [logo (Logo)] [], image sake://partiels/logo.png [logo] [Logo]\n"
                " link.\\n"));
            // clang-format on
        }

        beginTest("Code Blocks");
        {
            auto const document = Ast::parseMarkdown("# Title\n- Item\n  ```json\n  {}\n  ```\n\nText", "Document");
            expect(document.sections.size() == 1_z);
            expectEquals(document.sections.front().getContent(), juce::String("- Item\n```json\n{}\n```\n\nText\n"));
        }

        beginTest("Extensions");
        {
            auto const document = Ast::parseMarkdown("# Title\n- [ ] To do\n- [x] Done\n\n~~Removed~~ &amp; &lt;kept&gt; &#233; &#x1F600; &unknown;", "Document");
            expect(document.sections.size() == 1_z);
            expectEquals(document.sections.front().getContent(), juce::String("- [ ] To do\n- [x] Done\n~~Removed~~ & <kept> ") + juce::String::charToString(0xE9) + " " + juce::String::charToString(0x1F600) + " &unknown;\n");
        }

        beginTest("Tables");
        {
            auto const document = Ast::parseMarkdown("# Title\n| Key | Value |\n| - | - |\n| a \\| b | `c \\| d` |", "Document");
            expect(document.sections.size() == 1_z);
            expectEquals(document.sections.front().getContent(), juce::String("| Key | Value |\n| --- | --- |\n| a \\| b | `c \\| d` |\n\n"));
        }

        beginTest("Hierarchy");
        {
            auto const document = Ast::parseMarkdown("Introduction\n# Title\n### Subsection\nText\n## Section\nText", "Document");
            expect(document.sections.size() == 4_z);
            if(document.sections.size() == 4_z)
            {
                expect(document.sections.at(0).hierarchy == std::vector<juce::String>{"Document"});
                expectEquals(document.sections.at(0).getContent(), juce::String("Introduction\n"));
                expect(document.sections.at(1).hierarchy == std::vector<juce::String>{"Title"});
                expect(document.sections.at(2).hierarchy == std::vector<juce::String>{"Title", "Subsection"});
                expect(document.sections.at(3).hierarchy == std::vector<juce::String>{"Title", "Section"});
                // The heading and the level of the section (none for the content before the first heading)
                expect(document.sections.at(0).heading.isEmpty() && document.sections.at(0).level == 0);
                expect(document.sections.at(1).heading == "Title" && document.sections.at(1).level == 1);
                expect(document.sections.at(2).heading == "Subsection" && document.sections.at(2).level == 3);
                expect(document.sections.at(3).heading == "Section" && document.sections.at(3).level == 2);
            }
            expect(Ast::parseMarkdown("<p>HTML</p>\n\n# Title\nText", "Document").sections.size() == 1_z);
            expect(Ast::parseMarkdown("Text without heading", "Document").sections.size() == 1_z);
        }
    }
};

static AstTest astTest;

#endif
