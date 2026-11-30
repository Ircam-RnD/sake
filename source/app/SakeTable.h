#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief A table whose columns fit its width (the search tester and the evaluator)
        //! @details The columns fit the width without the vertical scroll bar, even when the scroll bar is hidden, so
        //! that the table does not scroll horizontally when the number of rows makes the scroll bar appear. The
        //! headers of the columns only react to the mouse if the columns can be sorted (see
        //! LookAndFeel::drawTableHeaderColumn).
        class Table final
        : public juce::TableListBox
        {
        public:
            //! @brief Creates the table (without model)
            Table();
            ~Table() override = default;

            // juce::Component
            void resized() override;

        private:
            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Table)
        };
    } // namespace Application
} // namespace Sake
