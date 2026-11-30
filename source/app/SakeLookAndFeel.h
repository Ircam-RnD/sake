#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief The look and feel of the application: flat surfaces, rounded controls, switches, and the indigo accent
        //! of the icon, in light or dark mode according to the system
        //! @details The colours change when the system switches between the light and the dark modes, and the windows
        //! are notified so that they repaint. The components use the colour identifiers of JUCE and those of ColourIds.
        //! The knobs of the switches (the toggle buttons) slide to their new position when their state changes.
        class LookAndFeel final
        : public juce::LookAndFeel_V4
        , private juce::DarkModeSettingListener
        , private juce::FocusChangeListener
        , private juce::Timer
        {
        public:
            //! @brief The colours of the application that JUCE does not define
            // clang-format off
            enum ColourIds
            {
                  secondaryTextColourId = 0x53414b01 //!< The colour of the secondary texts (descriptions, states)
                , accentColourId                     //!< The colour of the accent (primary buttons, switches, focus)
                , surfaceColourId                    //!< The colour of the surfaces over the background (cards, fields)
                , borderColourId                     //!< The colour of the borders and the separators
                , successColourId                    //!< The colour of a successful state (ready, success)
                , warningColourId                    //!< The colour of a warning state (loading, warnings)
                , errorColourId                      //!< The colour of an error state (failure)
            };
            // clang-format on

            //! @brief Creates the look and feel with the colours of the mode of the system
            LookAndFeel();
            //! @brief Stops listening to the mode of the system
            ~LookAndFeel() override;

            //! @brief Whether the colours are those of the dark mode
            bool isDark() const noexcept;

            //! @brief Marks a button as the primary button of its window (filled with the accent colour)
            static void setPrimary(juce::Button& button);

            //! @brief The space around the controls (buttons, fields, and combo boxes) in which their focus ring is
            //! drawn, outside their border like the focus ring of the switches: a control is drawn inside its bounds
            //! reduced by this margin, so the bounds can be expanded by this margin to keep the visible size
            static constexpr int focusMargin = 2;
            //! @brief Whether the focus ring of a control is drawn: the control has the keyboard focus, and the focus
            //! was given by the tab key (like the buttons of macOS, a click does not show the focus, the keyboard does)
            //! @param component The control (whose look and feel is a LookAndFeel)
            static bool isFocusVisible(juce::Component& component);
            //! @brief Draws a focus ring outside an area
            //! @param g The graphics context
            //! @param area The area of the control (the ring is drawn around it)
            //! @param radius The radius of the corners of the area
            //! @param colour The colour of the focus (drawn with half its opacity)
            static void drawFocusRing(juce::Graphics& g, juce::Rectangle<float> const& area, float radius, juce::Colour const& colour);
            //! @brief The appearance of an item of a menu (see drawMenuItem)
            struct MenuItemAppearance
            {
                juce::String text;                          //!< The text on the left
                juce::String detail;                        //!< The text on the right (a shortcut, a state, a tick, or an arrow)
                int detailColourId = secondaryTextColourId; //!< The colour of the detail
                bool isEnabled = true;                      //!< Whether the item can be chosen (drawn with half its opacity otherwise)
                bool isHighlighted = false;                 //!< Whether the item is highlighted (the mouse is over it)
                bool isEmphasized = false;                  //!< Whether the text is in the colour of the accent
            };
            //! @brief The opacity of the tint of the background of the windows over the native blur of the desktop (the
            //! panel and the popup menus, see NativeWindow::applyVibrancy)
            static constexpr float vibrancyTintAlpha = 0.4f;
            //! @brief The height of the items of the menus (the rows of the panel and the items of the popup menus)
            static constexpr int menuItemHeight = 22;
            //! @brief Draws an item of a menu, so that the rows of the panel (see MenuRow) and the items of the popup
            //! menus look the same: the font of the popup menus, the text on the left, the detail on the right, and a
            //! rounded highlight
            //! @param g The graphics context
            //! @param lookAndFeel The look and feel (its colours and the font of its popup menus)
            //! @param area The area of the highlight (the texts are inside it)
            //! @param item The appearance of the item
            static void drawMenuItem(juce::Graphics& g, juce::LookAndFeel& lookAndFeel, juce::Rectangle<float> const& area, MenuItemAppearance const& item);
            //! @brief Places the text of the editor of a label like the text of the label (its justification, its
            //! border, and no indents), so that the text does not move when the edition starts
            //! @param label The label
            //! @param editor The editor of the label
            static void alignEditor(juce::Label& label, juce::TextEditor& editor);

            // juce::LookAndFeel_V4
            void drawButtonBackground(juce::Graphics& g, juce::Button& button, juce::Colour const& backgroundColour, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
            void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
            juce::Font getTextButtonFont(juce::TextButton& button, int buttonHeight) override;
            void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
            void drawLabel(juce::Graphics& g, juce::Label& label) override;
            void fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& editor) override;
            void drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& editor) override;
            void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown, int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox& box) override;
            void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;
            void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;
            void preparePopupMenuWindow(juce::Component& newWindow) override;
            juce::Font getPopupMenuFont() override;
            int getPopupMenuBorderSize() override;
            void getIdealPopupMenuItemSize(juce::String const& text, bool isSeparator, int standardMenuItemHeight, int& idealWidth, int& idealHeight) override;
            void drawPopupMenuItem(juce::Graphics& g, juce::Rectangle<int> const& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu, juce::String const& text, juce::String const& shortcutKeyText, juce::Drawable const* icon, juce::Colour const* textColour) override;
            void drawCallOutBoxBackground(juce::CallOutBox& box, juce::Graphics& g, juce::Path const& path, juce::Image& cachedImage) override;
            int getCallOutBoxBorderSize(juce::CallOutBox const& box) override;
            juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& box, juce::Label& label) override;
            void drawScrollbar(juce::Graphics& g, juce::ScrollBar& scrollbar, int x, int y, int width, int height, bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
            int getDefaultScrollbarWidth() override;
            void drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& header) override;
            void drawTableHeaderColumn(juce::Graphics& g, juce::TableHeaderComponent& header, juce::String const& columnName, int columnId, int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags) override;
            void drawPropertyPanelSectionHeader(juce::Graphics& g, juce::String const& name, bool isOpen, int width, int height) override;
            void drawPropertyComponentBackground(juce::Graphics& g, int width, int height, juce::PropertyComponent& component) override;
            void drawPropertyComponentLabel(juce::Graphics& g, int width, int height, juce::PropertyComponent& component) override;
            juce::Rectangle<int> getPropertyComponentContentPosition(juce::PropertyComponent& component) override;
            juce::Rectangle<int> getTooltipBounds(juce::String const& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
            void drawTooltip(juce::Graphics& g, juce::String const& text, int width, int height) override;
            void drawProgressBar(juce::Graphics& g, juce::ProgressBar& bar, int width, int height, double progress, juce::String const& textToShow) override;

        private:
            // juce::DarkModeSettingListener
            void darkModeSettingChanged() override;

            // juce::FocusChangeListener
            void globalFocusChanged(juce::Component* focusedComponent) override;

            // juce::Timer
            void timerCallback() override;

            //! @brief Sets the colours of a mode
            void setColours(bool dark);

            bool mIsDark = false;
            bool mHasMenuVibrancy = false;
            bool mIsFocusFromKeyboard = false;
            juce::Component::SafePointer<juce::Component> mFocusedComponent;
            // The switches whose knob is moving, and the time of the last step of the animation
            std::vector<juce::Component::SafePointer<juce::ToggleButton>> mAnimatedSwitches;
            double mLastAnimationTime = 0.0;
        };
    } // namespace Application
} // namespace Sake
