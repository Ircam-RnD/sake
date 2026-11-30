#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief A button that looks like an item of a menu (the items of the panel of the icon)
        //! @details The text of the button is on the left and a detail on the right (its shortcut or a state, in the colour of the secondary texts by default), and the item
        //! is highlighted like the items of the popup menus when the mouse is over it. The button is drawn inside the
        //! margin of its focus ring (see LookAndFeel::focusMargin).
        class MenuRow final
        : public juce::Button
        {
        public:
            //! @brief Creates the item (without text and detail)
            MenuRow();
            ~MenuRow() override = default;

            //! @brief Sets the key shown on the right of the item (the key itself is handled by the owner)
            //! @param key The key (an invalid key shows nothing)
            void setShortcut(juce::KeyPress const& key);
            //! @brief Sets the text shown on the right of the item
            //! @param detail The text (empty for nothing)
            //! @param colourId The identifier of the colour of the text
            void setDetail(juce::String const& detail, int colourId);
            // juce::Button
            void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

        private:
            juce::String mDetail;
            int mDetailColourId;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MenuRow)
        };
    } // namespace Application
} // namespace Sake
