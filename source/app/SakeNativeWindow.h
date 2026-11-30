#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief The native features of the windows that JUCE does not provide (macOS)
        namespace NativeWindow
        {
            //! @brief Shows the blurred desktop behind a window on the desktop
            //! @details On macOS, the native view of the window is placed in an NSVisualEffectView (the material of the
            //! popovers, which follows the light and dark modes of the system) whose corners are rounded, and the
            //! window must not be opaque: its component only paints a translucent tint over the blur. The function
            //! does nothing if the blur is already shown, and must be called again if the window is added to the
            //! desktop again.
            //! @param window The component of the window (on the desktop)
            //! @param cornerSize The radius of the corners of the window
            //! @return Whether the blur is shown (false on the other platforms, or if the window is not on the desktop)
            bool applyVibrancy(juce::Component& window, float cornerSize);

            //! @brief Places a window that is always on top below the popup menus (the panel of the icon)
            //! @details On macOS, JUCE places the temporary windows that are always on top (the panel and the menus)
            //! at the level of the menus of the system, but lowers the menu that is the current modal component to
            //! the level of the modal panels, which is below: a menu that becomes modal again when its submenu closes
            //! goes behind the panel. The window is therefore placed at the level of the floating windows, below the
            //! levels of the menus (and above the windows of the applications). The function does nothing on the
            //! other platforms, or if the window is not on the desktop, and must be called again if the window is
            //! added to the desktop again.
            //! @param window The component of the window (on the desktop)
            void setBelowMenus(juce::Component& window);
        } // namespace NativeWindow
    } // namespace Application
} // namespace Sake
