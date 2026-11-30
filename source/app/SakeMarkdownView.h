#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief A read-only view that renders Markdown (like the chat history of Neuralyzer in Partiels)
        //! @details The Markdown is parsed with md4c and inserted as styled text: the headings, the emphases, the
        //! codes (monospaced), the lists, the quotes, the links (in the colour of the accent), the images (their
        //! alternative text), and the tables (one line per row, the cells separated by vertical bars). The text is
        //! rendered again when the look and feel changes, so that its colours follow the mode of the system.
        class MarkdownView final
        : public juce::TextEditor
        {
        public:
            //! @brief Creates the view (empty)
            MarkdownView();
            ~MarkdownView() override = default;

            //! @brief Sets the Markdown rendered by the view
            //! @param markdown The Markdown
            void setMarkdown(juce::String const& markdown);

            // juce::Component
            void lookAndFeelChanged() override;

        private:
            struct ParseState;

            //! @brief Renders the Markdown
            void render();

            juce::String mMarkdown;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MarkdownView)
        };
    } // namespace Application
} // namespace Sake
