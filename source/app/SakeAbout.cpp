#include "SakeAbout.h"
#include "SakeLookAndFeel.h"
#include <SakeBase.h>
#include <SakeBinaryData.h>

namespace
{
    auto constexpr windowWidth = 560;
    auto constexpr margin = 24;
    auto constexpr iconSize = 88;
    auto constexpr titleHeight = 28;
    auto constexpr versionHeight = 18;
    auto constexpr buttonHeight = 26;

    // The file of the licenses of the dependencies, distributed with the application (in its resources on macOS, in
    // the directory of the installation elsewhere)
    juce::File getLicensesFile()
    {
        auto const executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
#if JUCE_MAC
        auto const directory = executable.getParentDirectory().getSiblingFile("Resources").getChildFile("Licenses");
#else
        auto const directory = executable.getSiblingFile("Licenses");
#endif
        return directory.getChildFile("ThirdPartyLicenses.txt");
    }

    // Gets the text of the window in the language of the translation in use (resources/translations/About<Language>.txt),
    // or in English
    juce::String getText()
    {
        auto size = 0;
        if(auto const* mappings = juce::LocalisedStrings::getCurrentMappings())
        {
            auto const name = "About" + mappings->getLanguageName().removeCharacters(" ") + "_txt";
            if(auto const* data = SakeBinaryData::getNamedResource(name.toRawUTF8(), size))
            {
                return juce::String::fromUTF8(data, size).trim();
            }
        }
        return juce::String::fromUTF8(SakeBinaryData::About_txt, SakeBinaryData::About_txtSize).trim();
    }
} // namespace

Sake::Application::About::About()
: mIcon(juce::ImageCache::getFromMemory(SakeBinaryData::icon512_png, SakeBinaryData::icon512_pngSize))
, mWebsiteButton("www.ircam.fr", juce::URL("https://www.ircam.fr/"))
{
    mWebsiteButton.setFont(juce::FontOptions(13.0f), false, juce::Justification::centredLeft);
    addAndMakeVisible(mWebsiteButton);
    mLicensesButton.setButtonText(juce::translate("Third-Party Licenses"));
    mLicensesButton.setTooltip(juce::translate("Opens the copyright notices and the license terms of the dependencies"));
    mLicensesButton.setEnabled(getLicensesFile().existsAsFile());
    mLicensesButton.onClick = []()
    {
        getLicensesFile().startAsProcess();
    };
    addAndMakeVisible(mLicensesButton);

    auto const textHeight = static_cast<int>(std::ceil(createTextLayout(static_cast<float>(windowWidth - 2 * margin)).getHeight()));
    setSize(windowWidth, margin + iconSize + 8 + titleHeight + versionHeight + 16 + textHeight + 16 + buttonHeight + margin);
}

juce::TextLayout Sake::Application::About::createTextLayout(float layoutWidth) const
{
    juce::AttributedString text;
    text.setJustification(juce::Justification::topLeft);
    text.setLineSpacing(2.0f);
    text.append(getText(), juce::FontOptions(13.0f), getLookAndFeel().findColour(juce::Label::textColourId));
    juce::TextLayout layout;
    layout.createLayout(text, layoutWidth);
    return layout;
}

void Sake::Application::About::paint(juce::Graphics& g)
{
    auto const& currentLookAndFeel = getLookAndFeel();
    auto bounds = getLocalBounds().reduced(margin);
    g.drawImage(mIcon, bounds.removeFromTop(iconSize).withSizeKeepingCentre(iconSize, iconSize).toFloat(), juce::RectanglePlacement::centred);
    bounds.removeFromTop(8);
    g.setColour(currentLookAndFeel.findColour(juce::Label::textColourId));
    g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText("Sake", bounds.removeFromTop(titleHeight), juce::Justification::centred);
    g.setColour(currentLookAndFeel.findColour(LookAndFeel::secondaryTextColourId));
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(juce::translate("Version VERSION").replace("VERSION", getVersion()), bounds.removeFromTop(versionHeight), juce::Justification::centred);
    bounds.removeFromTop(16);
    bounds.removeFromBottom(buttonHeight + 16);
    createTextLayout(static_cast<float>(bounds.getWidth())).draw(g, bounds.toFloat());
}

void Sake::Application::About::resized()
{
    auto row = getLocalBounds().reduced(margin).removeFromBottom(buttonHeight);
    // The button is drawn inside the margin of its focus ring
    mLicensesButton.setBounds(row.removeFromRight(180).expanded(LookAndFeel::focusMargin));
    mWebsiteButton.setBounds(row.removeFromLeft(120));
}
