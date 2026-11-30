#include "SakeLoginItem.h"

Sake::LoginItem::LoginItem(juce::String identifier, juce::File executable, juce::String location)
: mIdentifier(std::move(identifier))
, mExecutable(std::move(executable))
, mLocation(std::move(location))
{
}

Sake::LoginItem Sake::LoginItem::getDefault()
{
    auto const executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
#if JUCE_MAC
    auto const location = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library").getChildFile("LaunchAgents").getFullPathName();
#elif JUCE_WINDOWS
    juce::String const location = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\";
#else
    auto const configHome = juce::SystemStats::getEnvironmentVariable("XDG_CONFIG_HOME", {});
    auto const configDirectory = juce::File::isAbsolutePath(configHome) ? juce::File(configHome) : juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".config");
    auto const location = configDirectory.getChildFile("autostart").getFullPathName();
#endif
    return {"fr.ircam.sake", executable, location};
}

juce::String Sake::LoginItem::getContent() const
{
#if JUCE_MAC
    // A launch agent that launches the executable when the user logs in
    juce::XmlElement plist("plist");
    plist.setAttribute("version", "1.0");
    auto* dictionary = plist.createNewChildElement("dict");
    auto const addString = [&](juce::String const& key, juce::String const& value)
    {
        dictionary->createNewChildElement("key")->addTextElement(key);
        dictionary->createNewChildElement("string")->addTextElement(value);
    };
    addString("Label", mIdentifier);
    dictionary->createNewChildElement("key")->addTextElement("ProgramArguments");
    dictionary->createNewChildElement("array")->createNewChildElement("string")->addTextElement(mExecutable.getFullPathName());
    dictionary->createNewChildElement("key")->addTextElement("RunAtLoad");
    dictionary->createNewChildElement("true");
    addString("ProcessType", "Interactive");
    juce::XmlElement::TextFormat format;
    format.dtd = R"(<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">)";
    format.newLineChars = "\n";
    return plist.toString(format);
#elif JUCE_WINDOWS
    return "\"" + mExecutable.getFullPathName() + "\"";
#else
    // The path is quoted and its reserved characters escaped (Desktop Entry Specification)
    auto const path = mExecutable.getFullPathName().replace("\\", "\\\\").replace("\"", "\\\"").replace("`", "\\`").replace("$", "\\$");
    // The backslashes of the value are escaped again since the value of the key is a string
    auto const command = ("\"" + path + "\"").replace("\\", "\\\\");
    return "[Desktop Entry]\nType=Application\nName=Sake\nExec=" + command + "\nTerminal=false\nX-GNOME-Autostart-enabled=true\n";
#endif
}

#if !JUCE_WINDOWS
juce::File Sake::LoginItem::getFile() const
{
#if JUCE_MAC
    return juce::File(mLocation).getChildFile(mIdentifier + ".plist");
#else
    return juce::File(mLocation).getChildFile(mIdentifier + ".desktop");
#endif
}
#endif

bool Sake::LoginItem::isEnabled() const
{
#if JUCE_WINDOWS
    auto const path = mLocation + mIdentifier;
    return juce::WindowsRegistry::valueExists(path) && juce::WindowsRegistry::getValue(path) == getContent();
#else
    auto const file = getFile();
    return file.existsAsFile() && file.loadFileAsString() == getContent();
#endif
}

void Sake::LoginItem::setEnabled(bool shouldBeEnabled) const
{
#if JUCE_WINDOWS
    auto const path = mLocation + mIdentifier;
    if(shouldBeEnabled)
    {
        if(!juce::WindowsRegistry::setValue(path, getContent()))
        {
            throw Error(juce::translate("The application cannot be added to the items launched at login (REGPATH).").replace("REGPATH", path));
        }
    }
    else if(juce::WindowsRegistry::valueExists(path) && !juce::WindowsRegistry::deleteValue(path))
    {
        throw Error(juce::translate("The application cannot be removed from the items launched at login (REGPATH).").replace("REGPATH", path));
    }
#else
    auto const file = getFile();
    if(shouldBeEnabled)
    {
        if(file.getParentDirectory().createDirectory().failed() || !file.replaceWithText(getContent(), false, false, "\n"))
        {
            throw Error(juce::translate("The application cannot be added to the items launched at login (FLNAME).").replace("FLNAME", file.getFullPathName()));
        }
    }
    else if(file.exists() && !file.deleteFile())
    {
        throw Error(juce::translate("The application cannot be removed from the items launched at login (FLNAME).").replace("FLNAME", file.getFullPathName()));
    }
#endif
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class LoginItemTest
: public juce::UnitTest
{
public:
    LoginItemTest()
    : juce::UnitTest("LoginItem", "LoginItem")
    {
    }

    ~LoginItemTest() override = default;

    void runTest() override
    {
        beginTest("Login Item");

#if JUCE_WINDOWS
        // A key of the registry of the user that is removed after the tests
        juce::String const key = "HKEY_CURRENT_USER\\Software\\Ircam\\Sake Tests\\";
        juce::String const location = key;
#else
        juce::TemporaryFile const temporaryDirectory;
        auto const location = temporaryDirectory.getFile().getChildFile("Launch Agents").getFullPathName();
#endif
        auto const executable = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("My \"Apps\" & $Tools").getChildFile("Sake <1>");
        Sake::LoginItem const item("fr.ircam.sake.tests", executable, location);

        testCase("Disabled By Default", [&]()
                 {
                     expect(!item.isEnabled());
                     // Removing an item that does not exist does nothing
                     item.setEnabled(false);
                     expect(!item.isEnabled());
                 });
        testCase("Enable", [&]()
                 {
                     item.setEnabled(true);
                     expect(item.isEnabled());
                     item.setEnabled(true);
                     expect(item.isEnabled());
#if JUCE_MAC
                     // The launch agent is a valid property list that launches the executable
                     auto const file = juce::File(location).getChildFile("fr.ircam.sake.tests.plist");
                     juce::ChildProcess plutil;
                     expect(plutil.start(juce::StringArray{"/usr/bin/plutil", "-lint", file.getFullPathName()}) && plutil.waitForProcessToFinish(10000) && plutil.getExitCode() == 0, plutil.readAllProcessOutput());
                     auto const xml = juce::parseXML(file);
                     expect(xml != nullptr && xml->hasTagName("plist"));
                     if(xml != nullptr)
                     {
                         auto const* dictionary = xml->getChildByName("dict");
                         expect(dictionary != nullptr);
                         if(dictionary != nullptr)
                         {
                             expectEquals(dictionary->getChildByName("array")->getChildByName("string")->getAllSubText(), executable.getFullPathName());
                             expect(dictionary->getChildByName("true") != nullptr);
                         }
                     }
#elif JUCE_LINUX
                     auto const content = juce::File(location).getChildFile("fr.ircam.sake.tests.desktop").loadFileAsString();
                     expect(content.contains("Exec=\"" + executable.getFullPathName().replace("\"", "\\\\\"").replace("$", "\\\\$") + "\"\n"), content);
#endif
                 });
        testCase("Other Executable", [&]()
                 {
                     // The item of another executable is not the item of the executable, and is replaced by it
                     Sake::LoginItem const other("fr.ircam.sake.tests", executable.getSiblingFile("Other"), location);
                     expect(!other.isEnabled());
                     other.setEnabled(true);
                     expect(other.isEnabled() && !item.isEnabled());
                     item.setEnabled(true);
                     expect(item.isEnabled() && !other.isEnabled());
                 });
        testCase("Disable", [&]()
                 {
                     item.setEnabled(false);
                     expect(!item.isEnabled());
                 });

#if JUCE_WINDOWS
        juce::WindowsRegistry::deleteKey(key.dropLastCharacters(1));
#else
        temporaryDirectory.getFile().deleteRecursively();
#endif
    }
};

static LoginItemTest loginItemTest;

#endif
