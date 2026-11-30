#include "SakeWindow.h"

void Sake::Application::showMessage(juce::MessageBoxIconType type, juce::String const& title, juce::String const& message)
{
    juce::Process::makeForegroundProcess();
    juce::NativeMessageBox::showForOptionsAsync(juce::MessageBoxOptions().withIconType(type).withTitle(title).withMessage(message).withButton(juce::translate("OK"), 1), std::function<void(int)>{});
}

Sake::Application::Window::Window(juce::String const& name, juce::Component& content, int width, int height)
: juce::DocumentWindow(name, juce::LookAndFeel::getDefaultLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId), juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton)
{
    setUsingNativeTitleBar(true);
    setContentNonOwned(&content, false);
    setResizable(true, false);
    setResizeLimits(360, 300, 4096, 4096);
    centreWithSize(width, height);
}

void Sake::Application::Window::show()
{
    // The application has no Dock icon, so it must become the foreground process to show its windows in front
    juce::Process::makeForegroundProcess();
    if(isMinimised())
    {
        setMinimised(false);
    }
    setVisible(true);
    toFront(true);
}

void Sake::Application::Window::closeButtonPressed()
{
    setVisible(false);
}

void Sake::Application::Window::lookAndFeelChanged()
{
    juce::DocumentWindow::lookAndFeelChanged();
    // The background follows the mode of the system
    setBackgroundColour(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
}

juce::String Sake::Application::getStageText(Rag::Stage stage)
{
    switch(stage)
    {
        case Rag::Stage::accepted:
        {
            return juce::translate("Returned");
        }
        case Rag::Stage::rejectedByMaxChunks:
        {
            return juce::translate("Beyond the maximum chunks");
        }
        case Rag::Stage::rejectedByMinScore:
        {
            return juce::translate("Below the minimum score");
        }
        case Rag::Stage::rejectedByMaxDistance:
        {
            return juce::translate("Beyond the maximum distance");
        }
        case Rag::Stage::rejectedByNumCandidates:
        {
            return juce::translate("Not a candidate");
        }
    }
    return {};
}

juce::String Sake::Application::getChunkDescription(Chunk const& chunk)
{
    juce::StringArray parts{chunk.collection, chunk.document, chunk.section};
    parts.removeEmptyStrings();
    return parts.joinIntoString(" > ");
}
