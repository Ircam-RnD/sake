#include "SakeApplications.h"

std::vector<Sake::Applications::Application> Sake::Applications::getApplications()
{
    // The collection of an application is independent of the collection of the same software in the repository
    return {{"partiels-app", "Partiels", {"--mcp-host"}}};
}

juce::Array<juce::File> Sake::Applications::getInstallationDirectories()
{
    auto const home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
#if JUCE_MAC
    return {juce::File("/Applications"), home.getChildFile("Applications")};
#elif JUCE_WINDOWS
    return {juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory), juce::File::getSpecialLocation(juce::File::globalApplicationsDirectoryX86), home.getChildFile("AppData").getChildFile("Local").getChildFile("Programs")};
#else
    return {juce::File("/opt"), juce::File("/usr/bin"), juce::File("/usr/local/bin"), home.getChildFile(".local").getChildFile("bin")};
#endif
}

juce::File Sake::Applications::findExecutable(Application const& application, juce::Array<juce::File> const& directories)
{
    for(auto const& directory : directories)
    {
#if JUCE_MAC
        auto const executable = directory.getChildFile(application.name + ".app").getChildFile("Contents").getChildFile("MacOS").getChildFile(application.name);
#elif JUCE_WINDOWS
        auto const executable = directory.getChildFile(application.name).getChildFile(application.name + ".exe");
#else
        auto executable = directory.getChildFile(application.name);
        if(executable.isDirectory())
        {
            executable = executable.getChildFile(application.name);
        }
#endif
        if(executable.existsAsFile())
        {
            return executable;
        }
    }
    return {};
}

juce::StringArray Sake::Applications::findCollections(juce::Array<juce::File> const& directories)
{
    juce::StringArray collections;
    for(auto const& application : getApplications())
    {
        if(findExecutable(application, directories).existsAsFile())
        {
            collections.addIfNotAlreadyThere(application.collection);
        }
    }
    return collections;
}

std::vector<Sake::Sources::Source> Sake::Applications::findSources(juce::Array<juce::File> const& directories)
{
    std::vector<Sources::Source> sources;
    for(auto const& application : getApplications())
    {
        auto const executable = findExecutable(application, directories);
        if(application.mcpArguments.isEmpty() || !executable.existsAsFile())
        {
            continue;
        }
        Sources::Source source;
        source.name = application.collection;
        source.collection = application.collection;
        source.command = executable.getFullPathName();
        source.arguments = application.mcpArguments;
        sources.push_back(std::move(source));
    }
    return sources;
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class ApplicationsTest
: public juce::UnitTest
{
public:
    ApplicationsTest()
    : juce::UnitTest("Applications", "Applications")
    {
    }

    ~ApplicationsTest() override = default;

    void runTest() override
    {
        namespace Applications = Sake::Applications;
        beginTest("Applications");

        juce::TemporaryFile const temporary;
        auto const directory = temporary.getFile();
        juce::Array<juce::File> const directories{directory.getChildFile("missing"), directory};

        testCase("Not Installed", [&]()
                 {
                     expect(Applications::findCollections(directories).isEmpty());
                     expect(Applications::findSources(directories).empty());
                     expect(!Applications::getInstallationDirectories().isEmpty());
                 });
        testCase("Installed", [&]()
                 {
#if JUCE_MAC
                     auto const executable = directory.getChildFile("Partiels.app/Contents/MacOS/Partiels");
#elif JUCE_WINDOWS
                     auto const executable = directory.getChildFile("Partiels/Partiels.exe");
#else
                     auto const executable = directory.getChildFile("Partiels/Partiels");
#endif
                     expect(executable.getParentDirectory().createDirectory().wasOk() && executable.replaceWithText("executable"));
                     expect(Applications::findCollections(directories) == juce::StringArray{"partiels-app"});
                     auto const sources = Applications::findSources(directories);
                     expect(sources.size() == 1_z);
                     if(sources.size() == 1_z)
                     {
                         expectEquals(sources.front().command, executable.getFullPathName());
                         expect(sources.front().arguments == juce::StringArray{"--mcp-host"});
                         expectEquals(sources.front().collection, juce::String("partiels-app"));
                     }
                 });
        directory.deleteRecursively();
    }
};

static ApplicationsTest applicationsTest;

#endif
