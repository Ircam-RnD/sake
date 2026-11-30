#include "SakeTooltipWindow.h"

Sake::Application::TooltipWindow::TooltipWindow(juce::Component& owner)
: juce::TooltipWindow(nullptr)
, mOwner(owner)
{
}

juce::String Sake::Application::TooltipWindow::getTipFor(juce::Component& component)
{
    return &component == &mOwner || mOwner.isParentOf(&component) ? juce::TooltipWindow::getTipFor(component) : juce::String();
}
