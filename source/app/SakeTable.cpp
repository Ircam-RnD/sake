#include "SakeTable.h"

Sake::Application::Table::Table()
{
    getHeader().setStretchToFitActive(true);
    setMultipleSelectionEnabled(false);
}

void Sake::Application::Table::resized()
{
    juce::TableListBox::resized();
    // The width of the vertical scroll bar is always reserved
    if(auto* tableViewport = getViewport())
    {
        getHeader().resizeAllColumnsToFit(std::max(tableViewport->getWidth() - tableViewport->getScrollBarThickness(), 0));
        setMinimumContentWidth(getHeader().getTotalWidth());
    }
}
