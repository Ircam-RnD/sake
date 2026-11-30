#include "SakeMenuItem.h"

Sake::Application::MenuItem::MenuItem(juce::String text, juce::String const& tooltip, bool isEnabled, bool isTicked)
: juce::PopupMenu::CustomComponent(true)
, mText(std::move(text))
, mIsEnabled(isEnabled)
, mIsTicked(isTicked)
{
    setTooltip(tooltip);
}

void Sake::Application::MenuItem::add(juce::PopupMenu& menu, juce::String const& text, juce::String const& tooltip, bool isEnabled, bool isTicked, std::function<void()> action)
{
    juce::PopupMenu::Item item(text);
    item.setEnabled(isEnabled);
    item.setTicked(isTicked);
    item.setAction(std::move(action));
    item.setCustomComponent(new MenuItem(text, tooltip, isEnabled, isTicked));
    menu.addItem(std::move(item));
}

void Sake::Application::MenuItem::getIdealSize(int& idealWidth, int& idealHeight)
{
    getLookAndFeel().getIdealPopupMenuItemSize(mText, false, -1, idealWidth, idealHeight);
}

void Sake::Application::MenuItem::resized()
{
    fillParent();
}

void Sake::Application::MenuItem::moved()
{
    fillParent();
}

void Sake::Application::MenuItem::fillParent()
{
    if(auto* parent = getParentComponent(); parent != nullptr && getBounds() != parent->getLocalBounds())
    {
        setBounds(parent->getLocalBounds());
    }
}

void Sake::Application::MenuItem::paint(juce::Graphics& g)
{
    getLookAndFeel().drawPopupMenuItem(g, getLocalBounds(), false, mIsEnabled, isItemHighlighted(), mIsTicked, false, mText, {}, nullptr, nullptr);
}

Sake::Application::MenuItem::TooltipWindow::TooltipWindow()
: juce::TooltipWindow(nullptr)
{
}

juce::String Sake::Application::MenuItem::TooltipWindow::getTipFor(juce::Component& component)
{
    return dynamic_cast<MenuItem*>(&component) != nullptr ? juce::TooltipWindow::getTipFor(component) : juce::String();
}
