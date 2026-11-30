#include "SakeMarkdownView.h"
#include "SakeLookAndFeel.h"
#include <md4c.h>

namespace
{
    // The size of the text of the paragraphs
    auto constexpr baseFontSize = 14.0f;

    // Decodes the entities of the text (the common named entities and the numeric ones)
    juce::String decodeEntity(juce::String const& entity)
    {
        if(entity.startsWith("&#x") || entity.startsWith("&#X"))
        {
            return juce::String::charToString(static_cast<juce::juce_wchar>(entity.substring(3).dropLastCharacters(1).getHexValue32()));
        }
        if(entity.startsWith("&#"))
        {
            return juce::String::charToString(static_cast<juce::juce_wchar>(entity.substring(2).dropLastCharacters(1).getIntValue()));
        }
        static std::map<juce::String, juce::String> const entities{{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&nbsp;", juce::String::charToString(static_cast<juce::juce_wchar>(0xa0))}};
        auto const it = entities.find(entity);
        return it != entities.cend() ? it->second : entity;
    }
} // namespace

// The state of the rendering while md4c parses the Markdown
struct Sake::Application::MarkdownView::ParseState
{
    struct ListState
    {
        bool ordered = false;
        unsigned int index = 1u;
    };

    MarkdownView& view;
    juce::Colour const textColour;
    juce::Colour const secondaryColour;
    juce::Colour const linkColour;
    std::vector<ListState> listStack = {};
    int listItemDepth = 0;
    int headingLevel = 0;
    int emphasisDepth = 0;
    int strongDepth = 0;
    int quoteDepth = 0;
    int imageDepth = 0;
    bool isCode = false;
    bool isLink = false;
    bool isTableHead = false;
    bool isFirstCell = false;
    bool atLineStart = true;

    juce::Font getCurrentFont() const
    {
        if(isCode)
        {
            return juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), baseFontSize * 0.9f, juce::Font::plain));
        }
        auto const size = headingLevel > 0 ? std::max(baseFontSize, 22.0f - static_cast<float>(headingLevel - 1) * 2.0f) : baseFontSize;
        auto const isBold = headingLevel > 0 || strongDepth > 0 || isTableHead;
        auto const isItalic = emphasisDepth > 0 || imageDepth > 0;
        auto font = juce::Font(juce::FontOptions(size, (isBold ? juce::Font::bold : juce::Font::plain) | (isItalic ? juce::Font::italic : juce::Font::plain)));
        font.setUnderline(isLink);
        return font;
    }

    void insertText(juce::String const& text)
    {
        if(text.isEmpty())
        {
            return;
        }
        auto const colour = isLink ? linkColour : (quoteDepth > 0 || imageDepth > 0 ? secondaryColour : textColour);
        view.setColour(juce::TextEditor::textColourId, colour);
        view.setFont(getCurrentFont());
        view.insertTextAtCaret(text);
        atLineStart = text.endsWithChar('\n');
    }

    void insertLineBreak()
    {
        if(!atLineStart)
        {
            insertText("\n");
        }
    }

    // Separates the blocks of the top level by an empty line
    void insertBlockSeparator()
    {
        insertLineBreak();
        if(listItemDepth == 0 && !view.isEmpty() && !view.getText().endsWith("\n\n"))
        {
            insertText("\n");
        }
    }

    static int onEnterBlock(MD_BLOCKTYPE type, void* detail, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        switch(type)
        {
            case MD_BLOCK_UL:
            {
                if(state.listItemDepth == 0)
                {
                    state.insertBlockSeparator();
                }
                state.listStack.push_back({false, 1u});
                break;
            }
            case MD_BLOCK_OL:
            {
                if(state.listItemDepth == 0)
                {
                    state.insertBlockSeparator();
                }
                auto const* orderedDetail = static_cast<MD_BLOCK_OL_DETAIL const*>(detail);
                state.listStack.push_back({true, orderedDetail != nullptr ? orderedDetail->start : 1u});
                break;
            }
            case MD_BLOCK_LI:
            {
                ++state.listItemDepth;
                state.insertLineBreak();
                auto const nesting = std::max(0, static_cast<int>(state.listStack.size()) - 1);
                state.insertText(juce::String::repeatedString("    ", nesting));
                if(!state.listStack.empty())
                {
                    auto& list = state.listStack.back();
                    state.insertText(list.ordered ? (juce::String(list.index++) + ". ") : juce::String(juce::CharPointer_UTF8("\xe2\x80\xa2 "))); // 1. or •
                }
                auto const* listItemDetail = static_cast<MD_BLOCK_LI_DETAIL const*>(detail);
                if(listItemDetail != nullptr && listItemDetail->is_task)
                {
                    state.insertText(listItemDetail->task_mark == ' ' ? juce::String(juce::CharPointer_UTF8("\xe2\x98\x90 ")) : juce::String(juce::CharPointer_UTF8("\xe2\x98\x91 "))); // ☐ or ☑
                }
                break;
            }
            case MD_BLOCK_H:
            {
                state.insertBlockSeparator();
                auto const* headingDetail = static_cast<MD_BLOCK_H_DETAIL const*>(detail);
                state.headingLevel = headingDetail != nullptr ? static_cast<int>(headingDetail->level) : 1;
                break;
            }
            case MD_BLOCK_P:
            {
                if(state.listItemDepth == 0)
                {
                    state.insertBlockSeparator();
                }
                break;
            }
            case MD_BLOCK_CODE:
            {
                state.insertBlockSeparator();
                state.isCode = true;
                break;
            }
            case MD_BLOCK_QUOTE:
            {
                state.insertBlockSeparator();
                ++state.quoteDepth;
                break;
            }
            case MD_BLOCK_HR:
            {
                state.insertBlockSeparator();
                state.insertText(juce::String::repeatedString(juce::String(juce::CharPointer_UTF8("\xe2\x94\x80")), 24) + "\n"); // ─
                break;
            }
            case MD_BLOCK_TABLE:
            {
                state.insertBlockSeparator();
                break;
            }
            case MD_BLOCK_THEAD:
            {
                state.isTableHead = true;
                break;
            }
            case MD_BLOCK_TR:
            {
                state.insertLineBreak();
                state.isFirstCell = true;
                break;
            }
            case MD_BLOCK_TH:
            case MD_BLOCK_TD:
            {
                if(!state.isFirstCell)
                {
                    auto const wasHead = std::exchange(state.isTableHead, false);
                    state.insertText("  |  ");
                    state.isTableHead = wasHead;
                }
                state.isFirstCell = false;
                break;
            }
            case MD_BLOCK_DOC:
            case MD_BLOCK_HTML:
            case MD_BLOCK_TBODY:
            case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            case MD_BLOCK_FOOTNOTE_DEF:
            case MD_BLOCK_ADMONITION:
            case MD_BLOCK_BLANK:
                break;
        }
        return 0;
    }

    static int onLeaveBlock(MD_BLOCKTYPE type, [[maybe_unused]] void* detail, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        switch(type)
        {
            case MD_BLOCK_UL:
            case MD_BLOCK_OL:
            {
                if(!state.listStack.empty())
                {
                    state.listStack.pop_back();
                }
                state.insertLineBreak();
                break;
            }
            case MD_BLOCK_LI:
            {
                state.listItemDepth = std::max(0, state.listItemDepth - 1);
                state.insertLineBreak();
                break;
            }
            case MD_BLOCK_H:
            {
                state.headingLevel = 0;
                state.insertLineBreak();
                break;
            }
            case MD_BLOCK_CODE:
            {
                state.isCode = false;
                state.insertLineBreak();
                break;
            }
            case MD_BLOCK_QUOTE:
            {
                state.quoteDepth = std::max(0, state.quoteDepth - 1);
                break;
            }
            case MD_BLOCK_THEAD:
            {
                state.isTableHead = false;
                break;
            }
            case MD_BLOCK_P:
            case MD_BLOCK_TABLE:
            case MD_BLOCK_TR:
            {
                state.insertLineBreak();
                break;
            }
            case MD_BLOCK_DOC:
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

    static int onEnterSpan(MD_SPANTYPE type, [[maybe_unused]] void* detail, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        switch(type)
        {
            case MD_SPAN_EM:
            {
                ++state.emphasisDepth;
                break;
            }
            case MD_SPAN_STRONG:
            {
                ++state.strongDepth;
                break;
            }
            case MD_SPAN_CODE:
            {
                state.isCode = true;
                break;
            }
            case MD_SPAN_A:
            {
                state.isLink = true;
                break;
            }
            case MD_SPAN_IMG:
            {
                // The alternative text of the image, after an icon
                ++state.imageDepth;
                state.insertText(juce::String(juce::CharPointer_UTF8("\xf0\x9f\x96\xbc ")));
                break;
            }
            case MD_SPAN_WIKILINK:
            case MD_SPAN_DEL:
            case MD_SPAN_LATEXMATH:
            case MD_SPAN_LATEXMATH_DISPLAY:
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

    static int onLeaveSpan(MD_SPANTYPE type, [[maybe_unused]] void* detail, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        switch(type)
        {
            case MD_SPAN_EM:
            {
                state.emphasisDepth = std::max(0, state.emphasisDepth - 1);
                break;
            }
            case MD_SPAN_STRONG:
            {
                state.strongDepth = std::max(0, state.strongDepth - 1);
                break;
            }
            case MD_SPAN_CODE:
            {
                state.isCode = false;
                break;
            }
            case MD_SPAN_A:
            {
                state.isLink = false;
                break;
            }
            case MD_SPAN_IMG:
            {
                state.imageDepth = std::max(0, state.imageDepth - 1);
                break;
            }
            case MD_SPAN_WIKILINK:
            case MD_SPAN_DEL:
            case MD_SPAN_LATEXMATH:
            case MD_SPAN_LATEXMATH_DISPLAY:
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

    static int onText(MD_TEXTTYPE type, MD_CHAR const* text, MD_SIZE size, void* userdata)
    {
        auto& state = *static_cast<ParseState*>(userdata);
        auto const string = juce::String::fromUTF8(text, static_cast<int>(size));
        switch(type)
        {
            case MD_TEXT_BR:
            {
                state.insertText("\n");
                break;
            }
            case MD_TEXT_SOFTBR:
            {
                // A line break in the source of a code block, a space elsewhere
                state.insertText(state.isCode ? "\n" : " ");
                break;
            }
            case MD_TEXT_NULLCHAR:
            {
                state.insertText(juce::String(juce::CharPointer_UTF8("\xef\xbf\xbd"))); // �
                break;
            }
            case MD_TEXT_ENTITY:
            {
                state.insertText(decodeEntity(string));
                break;
            }
            case MD_TEXT_NORMAL:
            case MD_TEXT_CODE:
            case MD_TEXT_HTML:
            case MD_TEXT_LATEXMATH:
            {
                state.insertText(string);
                break;
            }
        }
        return 0;
    }
};

Sake::Application::MarkdownView::MarkdownView()
{
    setMultiLine(true, true);
    setReadOnly(true);
    setScrollbarsShown(true);
    setCaretVisible(false);
    setPopupMenuEnabled(true);
}

void Sake::Application::MarkdownView::setMarkdown(juce::String const& markdown)
{
    mMarkdown = markdown;
    render();
}

void Sake::Application::MarkdownView::lookAndFeelChanged()
{
    juce::TextEditor::lookAndFeelChanged();
    render();
}

void Sake::Application::MarkdownView::render()
{
    auto& currentLookAndFeel = getLookAndFeel();
    // The colour of the texts is changed for each part, then restored to the one of the look and feel
    removeColour(juce::TextEditor::textColourId);
    ParseState state{*this, findColour(juce::TextEditor::textColourId), currentLookAndFeel.findColour(LookAndFeel::secondaryTextColourId), currentLookAndFeel.findColour(LookAndFeel::accentColourId)};
    clear();

    MD_PARSER parser{};
    parser.abi_version = 0;
    parser.flags = MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_STRIKETHROUGH | MD_FLAG_TASKLISTS | MD_FLAG_TABLES;
    parser.enter_block = &ParseState::onEnterBlock;
    parser.leave_block = &ParseState::onLeaveBlock;
    parser.enter_span = &ParseState::onEnterSpan;
    parser.leave_span = &ParseState::onLeaveSpan;
    parser.text = &ParseState::onText;
    auto const utf8 = mMarkdown.trim().toUTF8();
    // The size excludes the null terminator, like the parser of the documentation (Ast::parseMarkdown)
    md_parse(utf8.getAddress(), static_cast<MD_SIZE>(utf8.sizeInBytes() - 1u), &parser, &state);

    removeColour(juce::TextEditor::textColourId);
    setFont(juce::FontOptions(baseFontSize));
    moveCaretToTop(false);
}
