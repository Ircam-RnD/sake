#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief The content of the "About Sake" window: the icon, the version, the authors, the license, the
        //! dependencies, and the models (like the about panel of Partiels)
        class About final
        : public juce::Component
        {
        public:
            //! @brief Creates the content
            About();
            ~About() override = default;

            // juce::Component
            void paint(juce::Graphics& g) override;
            void resized() override;

        private:
            //! @brief Gets the layout of the text for a width
            juce::TextLayout createTextLayout(float width) const;

            juce::Image const mIcon;
            juce::HyperlinkButton mWebsiteButton;
            juce::TextButton mLicensesButton;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(About)
        };
    } // namespace Application
} // namespace Sake
