#include "SakeNativeWindow.h"

// The implementation of macOS is in SakeNativeWindow.mm
#if !JUCE_MAC
bool Sake::Application::NativeWindow::applyVibrancy([[maybe_unused]] juce::Component& window, [[maybe_unused]] float cornerSize)
{
    return false;
}

void Sake::Application::NativeWindow::setBelowMenus([[maybe_unused]] juce::Component& window)
{
}
#endif
