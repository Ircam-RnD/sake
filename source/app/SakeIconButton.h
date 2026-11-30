#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief A button drawn with a monochrome SVG icon (the icons of Partiels), coloured by the look and feel
        //! @details The icon is rendered at the resolution of the screen and used as a mask: it takes the colour of
        //! the secondary texts, the colour of the texts when the mouse is over the button (with a background that
        //! fades in), and the colour of the accent when the button is pressed. The button is drawn inside the margin
        //! of the focus ring (LookAndFeel::focusMargin).
        class IconButton final
        : public juce::Button
        {
        public:
            //! @brief Creates the button
            //! @param name The name of the button (also its title for the accessibility)
            //! @param svgData The SVG data of the icon
            //! @param svgSize The size of the SVG data in bytes
            IconButton(juce::String const& name, void const* svgData, int svgSize);
            ~IconButton() override = default;

            // juce::Button
            void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
            void mouseEnter(juce::MouseEvent const& event) override;
            void mouseExit(juce::MouseEvent const& event) override;

        private:
            //! @brief Gets the icon rendered at a size (cached)
            juce::Image getImage(int width, int height);

            std::unique_ptr<juce::Drawable> const mDrawable;
            juce::Image mImage;
            float mOverRatio = 0.0f;
            float mOverTarget = 0.0f;
            double mLastTimestamp = 0.0;
            // Declared last so that it is destroyed first
            juce::VBlankAttachment mVBlankAttachment;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(IconButton)
        };
    } // namespace Application
} // namespace Sake
