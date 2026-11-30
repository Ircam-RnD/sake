#pragma once

#include <SakeRag.h>
#include <juce_gui_extra/juce_gui_extra.h>

namespace Sake
{
    namespace Application
    {
        //! @brief Shows a message to the user without waiting for the answer
        //! @param type The type of the icon
        //! @param title The title of the message
        //! @param message The message
        void showMessage(juce::MessageBoxIconType type, juce::String const& title, juce::String const& message);

        //! @brief Gets the text of the stage of a chunk in a search for the user
        juce::String getStageText(Rag::Stage stage);

        //! @brief Gets the description of a chunk for the user (its collection, its document, and its section)
        juce::String getChunkDescription(Chunk const& chunk);

        //! @brief A window of the application (for instance the settings), hidden rather than deleted when it is
        //! closed, so that its content is kept until the window is shown again
        class Window final
        : public juce::DocumentWindow
        {
        public:
            //! @brief Creates the window (hidden)
            //! @param name The name of the window
            //! @param content The content of the window (it must outlive the window)
            //! @param width The initial width
            //! @param height The initial height
            Window(juce::String const& name, juce::Component& content, int width, int height);
            ~Window() override = default;

            //! @brief Shows the window in front of the other applications
            void show();

            // juce::DocumentWindow
            void closeButtonPressed() override;
            void lookAndFeelChanged() override;

        private:
            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Window)
        };
    } // namespace Application
} // namespace Sake
