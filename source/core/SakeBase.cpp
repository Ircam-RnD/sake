#include "SakeBase.h"

juce::String Sake::getVersion()
{
    return SAKE_VERSION;
}

juce::File Sake::getDataDirectory()
{
    auto const root = juce::File::getSpecialLocation(juce::File::SpecialLocationType::userApplicationDataDirectory);
#if JUCE_MAC
    // On macOS, the user application data directory is ~/Library
    return root.getChildFile("Application Support").getChildFile("Sake");
#else
    return root.getChildFile("Sake");
#endif
}

Sake::Error::Error(juce::String const& message)
: std::runtime_error(message.toStdString())
{
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class BaseTest
: public juce::UnitTest
{
public:
    BaseTest()
    : juce::UnitTest("Base", "Base")
    {
    }

    ~BaseTest() override = default;

    void runTest() override
    {
        beginTest("Error");

        testCase("Messages", [&]()
                 {
                     Sake::Error const error(juce::translate("The file FLNAME does not exist.").replace("FLNAME", "/models/model.gguf"));
                     expectEquals(juce::String::fromUTF8(error.what()), juce::String("The file /models/model.gguf does not exist."));
                 });
        testCase("Translations", [&]()
                 {
                     // The message is translated when the error is created, then the placeholders are replaced
                     juce::LocalisedStrings::setCurrentMappings(new juce::LocalisedStrings("language: French\n\"The file FLNAME does not exist.\" = \"Le fichier FLNAME n'existe pas.\"", false));
                     Sake::Error const error(juce::translate("The file FLNAME does not exist.").replace("FLNAME", "/models/model.gguf"));
                     juce::LocalisedStrings::setCurrentMappings(nullptr);
                     // The message is kept in UTF-8
                     expectEquals(juce::String::fromUTF8(error.what()), juce::String("Le fichier /models/model.gguf n'existe pas."));
                 });
    }
};

static BaseTest baseTest;

#endif
