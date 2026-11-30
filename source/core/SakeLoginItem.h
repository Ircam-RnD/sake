#pragma once

#include "SakeBase.h"

namespace Sake
{
    //! @brief The item that launches an application when the user logs in
    //! @details The item is a launch agent on macOS (a property list in ~/Library/LaunchAgents, supported by all the
    //! versions of macOS, unlike SMAppService), a value of the Run key of the registry of the user on Windows, and a
    //! desktop entry of the XDG autostart directory on Linux. Only the items written by the application are changed.
    class LoginItem final
    {
    public:
        //! @brief Creates the item of an executable
        //! @param identifier The identifier of the item (the label of the launch agent, the name of the value of the
        //! registry, or the name of the desktop entry)
        //! @param executable The executable launched at login
        //! @param location The directory of the item (the directory of the launch agents on macOS, the autostart
        //! directory on Linux), or the registry key that contains the item on Windows (ending with a backslash)
        LoginItem(juce::String identifier, juce::File executable, juce::String location);
        ~LoginItem() = default;

        //! @brief Gets the item of the application (fr.ircam.sake, the current executable, the default location)
        static LoginItem getDefault();

        //! @brief Whether the item exists and launches the executable
        bool isEnabled() const;

        //! @brief Adds or removes the item
        //! @details Adding the item replaces the previous one, so that the item launches the current executable if
        //! the application has moved.
        //! @param shouldBeEnabled Whether the item must exist
        //! @throws Error if the item cannot be written or removed
        void setEnabled(bool shouldBeEnabled) const;

    private:
        //! @brief Gets the content of the item (the property list on macOS, the desktop entry on Linux, the command
        //! on Windows)
        juce::String getContent() const;
#if !JUCE_WINDOWS
        //! @brief Gets the file of the item
        juce::File getFile() const;
#endif

        juce::String mIdentifier;
        juce::File mExecutable;
        juce::String mLocation;
    };
} // namespace Sake
