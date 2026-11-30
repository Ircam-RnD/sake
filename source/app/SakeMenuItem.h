#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief An item of a popup menu with a tooltip (the items of the menus of JUCE have none)
        //! @details The item is drawn like the other items (see LookAndFeel::drawPopupMenuItem), and its tooltip is
        //! shown by a MenuItem::TooltipWindow, since the tooltip windows of the other windows only show the tooltips
        //! of their own window.
        class MenuItem final
        : public juce::PopupMenu::CustomComponent
        , public juce::SettableTooltipClient
        {
        public:
            //! @brief Creates the item
            //! @param text The text of the item
            //! @param tooltip The tooltip of the item
            //! @param isEnabled Whether the item can be chosen
            //! @param isTicked Whether the item has a tick
            MenuItem(juce::String text, juce::String const& tooltip, bool isEnabled, bool isTicked);
            ~MenuItem() override = default;

            //! @brief Adds an item with a tooltip to a menu
            //! @param menu The menu
            //! @param text The text of the item
            //! @param tooltip The tooltip of the item
            //! @param isEnabled Whether the item can be chosen
            //! @param isTicked Whether the item has a tick
            //! @param action The function called when the item is chosen
            static void add(juce::PopupMenu& menu, juce::String const& text, juce::String const& tooltip, bool isEnabled, bool isTicked, std::function<void()> action);

            // juce::PopupMenu::CustomComponent
            void getIdealSize(int& idealWidth, int& idealHeight) override;
            void paint(juce::Graphics& g) override;
            void resized() override;
            void moved() override;

            //! @brief A tooltip window on the desktop that only shows the tooltips of the items of the menus (to keep
            //! while a menu is shown)
            class TooltipWindow final
            : public juce::TooltipWindow
            {
            public:
                TooltipWindow();
                ~TooltipWindow() override = default;

                // juce::TooltipWindow
                juce::String getTipFor(juce::Component& component) override;
            };

        private:
            //! @brief Takes the whole width of the parent (the menus inset the custom items by their border, but not
            //! their other items), so that the item is drawn like the other items (for instance the items of submenus)
            void fillParent();

            juce::String const mText;
            bool const mIsEnabled;
            bool const mIsTicked;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MenuItem)
        };
    } // namespace Application
} // namespace Sake
