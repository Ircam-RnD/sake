#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief A tooltip window on the desktop that only shows the tooltips of the components of a window
        //! @details A tooltip window with a parent component is a child of this component, and its tooltips are
        //! therefore clipped by the window (for instance the small panel of the icon). A tooltip window on the desktop
        //! is not clipped, but shows the tooltips of the components of every window: each window has its own
        //! tooltip window, which only shows the tooltips of its own components, so that a tooltip is never shown
        //! twice.
        class TooltipWindow final
        : public juce::TooltipWindow
        {
        public:
            //! @brief Creates the tooltip window of a window
            //! @param owner The component of the window (or its content), whose components show their tooltips
            explicit TooltipWindow(juce::Component& owner);
            ~TooltipWindow() override = default;

            // juce::TooltipWindow
            juce::String getTipFor(juce::Component& component) override;

        private:
            juce::Component& mOwner;
        };
    } // namespace Application
} // namespace Sake
