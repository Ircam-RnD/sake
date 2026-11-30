#include "SakeMenuRow.h"
#include "SakeLookAndFeel.h"

Sake::Application::MenuRow::MenuRow()
: juce::Button({})
, mDetailColourId(LookAndFeel::secondaryTextColourId)
{
}

void Sake::Application::MenuRow::setShortcut(juce::KeyPress const& key)
{
    setDetail(key.isValid() ? key.getTextDescriptionWithIcons() : juce::String(), LookAndFeel::secondaryTextColourId);
}

void Sake::Application::MenuRow::setDetail(juce::String const& detail, int colourId)
{
    if(mDetail != detail || mDetailColourId != colourId)
    {
        mDetail = detail;
        mDetailColourId = colourId;
        repaint();
    }
}

void Sake::Application::MenuRow::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    // The row is drawn like the items of the popup menus
    auto const area = getLocalBounds().toFloat().reduced(static_cast<float>(LookAndFeel::focusMargin));
    LookAndFeel::MenuItemAppearance item;
    item.text = getButtonText();
    item.detail = mDetail;
    item.detailColourId = mDetailColourId;
    item.isEnabled = isEnabled();
    item.isHighlighted = shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown;
    LookAndFeel::drawMenuItem(g, getLookAndFeel(), area, item);
    if(LookAndFeel::isFocusVisible(*this))
    {
        LookAndFeel::drawFocusRing(g, area, 4.0f, findColour(LookAndFeel::accentColourId));
    }
}
