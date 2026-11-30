#include "SakeRepository.h"

namespace
{
    // Compares the pre-release identifiers of two versions with the same numbers (semantic versioning: the numeric
    // identifiers are compared numerically and precede the alphanumeric ones, and a shorter list precedes a longer one)
    int comparePrereleases(juce::String const& lhs, juce::String const& rhs)
    {
        if(lhs == rhs)
        {
            return 0;
        }
        // A release follows its pre-releases
        if(lhs.isEmpty())
        {
            return 1;
        }
        if(rhs.isEmpty())
        {
            return -1;
        }
        auto const lhsParts = juce::StringArray::fromTokens(lhs, ".", "");
        auto const rhsParts = juce::StringArray::fromTokens(rhs, ".", "");
        for(auto i = 0; i < std::min(lhsParts.size(), rhsParts.size()); ++i)
        {
            auto const& lhsPart = lhsParts[i];
            auto const& rhsPart = rhsParts[i];
            auto const lhsIsNumber = lhsPart.containsOnly("0123456789");
            auto const rhsIsNumber = rhsPart.containsOnly("0123456789");
            if(lhsIsNumber && rhsIsNumber)
            {
                auto const lhsValue = lhsPart.getLargeIntValue();
                auto const rhsValue = rhsPart.getLargeIntValue();
                if(lhsValue != rhsValue)
                {
                    return lhsValue < rhsValue ? -1 : 1;
                }
            }
            else if(lhsIsNumber != rhsIsNumber)
            {
                return lhsIsNumber ? -1 : 1;
            }
            else if(lhsPart != rhsPart)
            {
                return lhsPart.compare(rhsPart) < 0 ? -1 : 1;
            }
        }
        return lhsParts.size() < rhsParts.size() ? -1 : (lhsParts.size() > rhsParts.size() ? 1 : 0);
    }

    // The name of the directory in which a version is extracted before it is complete
    juce::String getPartialName(Sake::Repository::Version const& version)
    {
        return "." + version.toString() + ".partial";
    }
} // namespace

std::optional<Sake::Repository::Version> Sake::Repository::Version::parse(juce::String const& text)
{
    auto const trimmed = text.trim();
    auto const value = trimmed.startsWithIgnoreCase("v") ? trimmed.substring(1) : trimmed;
    // The build metadata (+...) is ignored
    auto const core = value.upToFirstOccurrenceOf("+", false, false);
    auto const numbers = juce::StringArray::fromTokens(core.upToFirstOccurrenceOf("-", false, false), ".", "");
    if(numbers.size() != 3)
    {
        return std::nullopt;
    }
    for(auto const& number : numbers)
    {
        if(number.isEmpty() || !number.containsOnly("0123456789") || number.length() > 9)
        {
            return std::nullopt;
        }
    }
    Version version;
    version.major = numbers[0].getIntValue();
    version.minor = numbers[1].getIntValue();
    version.patch = numbers[2].getIntValue();
    version.prerelease = core.containsChar('-') ? core.fromFirstOccurrenceOf("-", false, false) : juce::String();
    if(core.containsChar('-') && (version.prerelease.isEmpty() || !version.prerelease.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.")))
    {
        return std::nullopt;
    }
    return version;
}

juce::String Sake::Repository::Version::toString() const
{
    auto text = juce::String(major) + "." + juce::String(minor) + "." + juce::String(patch);
    if(prerelease.isNotEmpty())
    {
        text << "-" << prerelease;
    }
    return text;
}

bool Sake::Repository::Version::isSupported() const
{
    return major >= 0 && major <= supportedMajorVersion;
}

bool Sake::Repository::Version::operator<(Version const& rhs) const
{
    if(std::tie(major, minor, patch) != std::tie(rhs.major, rhs.minor, rhs.patch))
    {
        return std::tie(major, minor, patch) < std::tie(rhs.major, rhs.minor, rhs.patch);
    }
    return comparePrereleases(prerelease, rhs.prerelease) < 0;
}

bool Sake::Repository::Version::operator==(Version const& rhs) const
{
    return std::tie(major, minor, patch, prerelease) == std::tie(rhs.major, rhs.minor, rhs.patch, rhs.prerelease);
}

juce::URL Sake::Repository::getReleasesUrl(juce::String const& repository)
{
    return juce::URL("https://api.github.com/repos/" + repository + "/releases").withParameter("per_page", "50");
}

std::vector<Sake::Repository::Release> Sake::Repository::getReleases(juce::URL const& url, int timeoutMs)
{
    auto statusCode = 0;
    auto const options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                             .withExtraHeaders("Accept: application/vnd.github+json\r\nUser-Agent: Sake")
                             .withConnectionTimeoutMs(timeoutMs)
                             .withStatusCode(&statusCode);
    auto stream = url.createInputStream(options);
    if(stream == nullptr)
    {
        throw Error(juce::translate("The releases of the documentation cannot be checked: the server URLSTR cannot be reached.").replace("URLSTR", url.toString(true)));
    }
    auto const content = stream->readEntireStreamAsString();
    if(statusCode < 200 || statusCode >= 300)
    {
        throw Error(juce::translate("The releases of the documentation cannot be checked: the server URLSTR returned the status STATUS.").replace("URLSTR", url.toString(true)).replace("STATUS", juce::String(statusCode)));
    }
    auto const json = nlohmann::json::parse(content.toStdString(), nullptr, false);
    if(!json.is_array())
    {
        throw Error(juce::translate("The releases of the documentation cannot be checked: the server URLSTR returned an invalid response.").replace("URLSTR", url.toString(true)));
    }
    std::vector<Release> releases;
    for(auto const& item : json)
    {
        if(!item.is_object() || item.value("draft", false) || !item.contains("tag_name") || !item.at("tag_name").is_string() || !item.contains("zipball_url") || !item.at("zipball_url").is_string())
        {
            continue;
        }
        auto const version = Version::parse(juce::String::fromUTF8(item.at("tag_name").get<std::string>().c_str()));
        if(!version.has_value())
        {
            continue;
        }
        releases.push_back({*version, item.value("prerelease", false) || version->prerelease.isNotEmpty(), juce::URL(juce::String::fromUTF8(item.at("zipball_url").get<std::string>().c_str()))});
    }
    std::sort(releases.begin(), releases.end(), [](auto const& lhs, auto const& rhs)
              {
                  return rhs.version < lhs.version;
              });
    return releases;
}

std::optional<Sake::Repository::Release> Sake::Repository::findUpdate(std::vector<Release> const& releases, std::optional<Version> const& current, bool includePrereleases)
{
    std::optional<Release> update;
    for(auto const& release : releases)
    {
        if((release.isPrerelease && !includePrereleases) || !release.version.isSupported() || (current.has_value() && !(*current < release.version)))
        {
            continue;
        }
        if(!update.has_value() || update->version < release.version)
        {
            update = release;
        }
    }
    return update;
}

std::optional<Sake::Repository::Release> Sake::Repository::findUnsupported(std::vector<Release> const& releases, std::optional<Version> const& current, bool includePrereleases)
{
    std::optional<Release> unsupported;
    for(auto const& release : releases)
    {
        if((release.isPrerelease && !includePrereleases) || release.version.isSupported() || (current.has_value() && !(*current < release.version)))
        {
            continue;
        }
        if(!unsupported.has_value() || unsupported->version < release.version)
        {
            unsupported = release;
        }
    }
    return unsupported;
}

juce::File Sake::Repository::getDirectory()
{
    return getDataDirectory().getChildFile("Resources");
}

std::optional<Sake::Repository::Installation> Sake::Repository::getInstallation(juce::File const& directory)
{
    std::optional<Installation> installation;
    for(auto const& child : directory.findChildFiles(juce::File::TypesOfFileToFind::findDirectories, false))
    {
        auto const version = Version::parse(child.getFileName());
        if(!version.has_value() || !version->isSupported() || child.getFileName().startsWithIgnoreCase("v"))
        {
            continue;
        }
        if(!installation.has_value() || installation->version < *version)
        {
            installation = Installation{*version, child};
        }
    }
    return installation;
}

Sake::Repository::Installation Sake::Repository::install(Release const& release, juce::File const& directory, std::function<bool()> const& shouldAbort, Download::ProgressCallback const& progress)
{
    auto const name = release.version.toString();
    auto const target = directory.getChildFile(name);
    if(target.isDirectory())
    {
        return {release.version, target};
    }
    auto const archive = directory.getChildFile(getPartialName(release.version) + ".zip");
    auto const partial = directory.getChildFile(getPartialName(release.version));
    // The previous partial extraction is removed (the archive is resumed by the download)
    partial.deleteRecursively();
    Download::downloadFile(release.archive, archive, shouldAbort, progress);
    if(shouldAbort != nullptr && shouldAbort())
    {
        throw Error(juce::translate("The installation of the documentation has been aborted."));
    }

    juce::ZipFile zip(archive);
    auto const extraction = zip.uncompressTo(partial, true);
    if(extraction.failed() || zip.getNumEntries() == 0)
    {
        archive.deleteFile();
        partial.deleteRecursively();
        throw Error(juce::translate("The archive of the documentation VERSION cannot be extracted: MESSAGE").replace("VERSION", name).replace("MESSAGE", extraction.failed() ? extraction.getErrorMessage() : juce::translate("the archive is empty.")));
    }
    // The source archives of GitHub contain a single directory (owner-name-commit), whose content is the repository
    auto const children = partial.findChildFiles(juce::File::TypesOfFileToFind::findFilesAndDirectories, false);
    auto const root = children.size() == 1 && children.getFirst().isDirectory() ? children.getFirst() : partial;
    if(!root.moveFileTo(target))
    {
        partial.deleteRecursively();
        throw Error(juce::translate("The documentation VERSION cannot be installed in DIRNAME.").replace("VERSION", name).replace("DIRNAME", target.getFullPathName()));
    }
    partial.deleteRecursively();
    archive.deleteFile();
    return {release.version, target};
}

void Sake::Repository::removeOtherVersions(juce::File const& directory, Version const& version)
{
    for(auto const& child : directory.findChildFiles(juce::File::TypesOfFileToFind::findDirectories, false))
    {
        auto const other = Version::parse(child.getFileName());
        if(other.has_value() && !(*other == version) && !child.getFileName().startsWithIgnoreCase("v"))
        {
            child.deleteRecursively();
        }
    }
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>
#include <thread>

JUCE_BEGIN_IGNORE_WARNINGS_MSVC(4100 4127 4244 4245 4267 4305 4456 4457 4505 4701 4996)
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wunused-parameter", "-Wshadow", "-Wshadow-all", "-Wsign-conversion", "-Wshorten-64-to-32", "-Wimplicit-int-conversion", "-Wzero-as-null-pointer-constant", "-Wfloat-conversion", "-Wextra-semi", "-Wfloat-equal", "-Wimplicit-float-conversion", "-Wconditional-uninitialized", "-Wcast-align", "-Wswitch-enum", "-Wmissing-field-initializers", "-Wnon-virtual-dtor", "-Wdeprecated", "-Wundef", "-Wmissing-prototypes", "-Wcomma")
#include <httplib.h>
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
JUCE_END_IGNORE_WARNINGS_MSVC

class RepositoryTest
: public juce::UnitTest
{
public:
    RepositoryTest()
    : juce::UnitTest("Repository", "Repository")
    {
    }

    ~RepositoryTest() override = default;

    void runTest() override
    {
        testVersions();
        testReleases();
    }

private:
    void testVersions()
    {
        namespace Repository = Sake::Repository;
        beginTest("Versions");

        testCase("Parse", [&]()
                 {
                     auto const version = Repository::Version::parse("v1.3.0-beta.1");
                     expect(version.has_value());
                     if(version.has_value())
                     {
                         expect(version->major == 1 && version->minor == 3 && version->patch == 0);
                         expectEquals(version->prerelease, juce::String("beta.1"));
                         expectEquals(version->toString(), juce::String("1.3.0-beta.1"));
                     }
                     expect(Repository::Version::parse("2.0.1+build.5").has_value());
                     for(auto const* text : {"", "1.2", "1.2.3.4", "v1.x.0", "1.2.3-", "1.2.3-beta!", "latest"})
                     {
                         expect(!Repository::Version::parse(text).has_value(), text);
                     }
                 });
        testCase("Precedence", [&]()
                 {
                     // Semantic versioning: 1.0.0-alpha < 1.0.0-alpha.1 < 1.0.0-alpha.beta < 1.0.0-beta < 1.0.0-beta.2 < 1.0.0-beta.11 < 1.0.0-rc.1 < 1.0.0 < 1.0.1 < 1.1.0 < 2.0.0
                     juce::StringArray const versions{"1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0"};
                     for(auto i = 1; i < versions.size(); ++i)
                     {
                         auto const lhs = *Repository::Version::parse(versions[i - 1]);
                         auto const rhs = *Repository::Version::parse(versions[i]);
                         expect(lhs < rhs && !(rhs < lhs), versions[i - 1] + " < " + versions[i]);
                     }
                     expect(Repository::Version::parse("1.0.0")->isSupported() && Repository::Version::parse("0.2.0")->isSupported());
                     expect(!Repository::Version::parse("2.0.0")->isSupported());
                 });
        testCase("Updates", [&]()
                 {
                     auto const release = [](juce::String const& tag, bool isPrerelease = false)
                     {
                         return Repository::Release{*Repository::Version::parse(tag), isPrerelease, juce::URL("https://example.com/" + tag + ".zip")};
                     };
                     std::vector<Repository::Release> const releases{release("v2.0.0"), release("v1.3.0-beta.1", true), release("v1.2.0"), release("v1.1.0")};
                     auto const current = Repository::Version::parse("1.1.0");
                     expectEquals(Repository::findUpdate(releases, current, false)->version.toString(), juce::String("1.2.0"));
                     expectEquals(Repository::findUpdate(releases, current, true)->version.toString(), juce::String("1.3.0-beta.1"));
                     expectEquals(Repository::findUpdate(releases, std::nullopt, false)->version.toString(), juce::String("1.2.0"));
                     expect(!Repository::findUpdate(releases, Repository::Version::parse("1.2.0"), false).has_value());
                     // The release of a major version that is not supported requires a newer version of Sake
                     expectEquals(Repository::findUnsupported(releases, current, false)->version.toString(), juce::String("2.0.0"));
                     expect(!Repository::findUnsupported(releases, Repository::Version::parse("2.0.0"), false).has_value());
                 });
    }

    void testReleases()
    {
        namespace Repository = Sake::Repository;
        beginTest("Releases");

        juce::TemporaryFile const temporary;
        auto const directory = temporary.getFile();

        // The source archive of a release: a single directory with a collection
        juce::MemoryOutputStream archive;
        {
            juce::ZipFile::Builder builder;
            auto const addEntry = [&](juce::String const& path, juce::String const& content)
            {
                builder.addEntry(std::make_unique<juce::MemoryInputStream>(juce::MemoryBlock(content.toRawUTF8(), content.getNumBytesAsUTF8()), true), 9, path, juce::Time::getCurrentTime());
            };
            addEntry("Ircam-RnD-agentic-composition-rag-resources-abc123/software/partiels/collection.json", R"({"id": "partiels", "title": "Partiels"})");
            addEntry("Ircam-RnD-agentic-composition-rag-resources-abc123/software/partiels/Guide.md", "# Guide\n\nCreate a track.\n");
            builder.writeToStream(archive, nullptr);
        }
        auto const archiveData = std::string(static_cast<char const*>(archive.getData()), archive.getDataSize());

        httplib::Server server;
        auto const port = server.bind_to_any_port("127.0.0.1");
        auto const baseUrl = "http://127.0.0.1:" + std::to_string(port);
        server.Get("/repos/owner/name/releases", [&](httplib::Request const&, httplib::Response& response)
                   {
                       auto const releases = nlohmann::json::array({{{"tag_name", "v1.1.0"}, {"prerelease", false}, {"draft", false}, {"zipball_url", baseUrl + "/archive/v1.1.0.zip"}},
                                                                    {{"tag_name", "v1.2.0"}, {"prerelease", false}, {"draft", true}, {"zipball_url", baseUrl + "/archive/v1.2.0.zip"}},
                                                                    {{"tag_name", "latest"}, {"prerelease", false}, {"draft", false}, {"zipball_url", baseUrl + "/archive/latest.zip"}},
                                                                    {{"tag_name", "v1.0.0"}, {"prerelease", false}, {"draft", false}, {"zipball_url", baseUrl + "/archive/v1.0.0.zip"}}});
                       response.set_content(releases.dump(), "application/json");
                   });
        server.Get("/archive/v1.1.0.zip", [&](httplib::Request const&, httplib::Response& response)
                   {
                       response.set_content(archiveData, "application/zip");
                   });
        server.Get("/archive/v1.0.0.zip", [&](httplib::Request const&, httplib::Response& response)
                   {
                       response.set_content("not an archive", "application/zip");
                   });
        server.Get("/missing/releases", [&](httplib::Request const&, httplib::Response& response)
                   {
                       response.status = 404;
                   });
        std::thread thread([&]()
                           {
                               server.listen_after_bind();
                           });
        server.wait_until_ready();
        std::vector<Repository::Release> releases;

        testCase("Get Releases", [&]()
                 {
                     // The drafts and the tags that are not versions are ignored, and the releases are sorted
                     releases = Repository::getReleases(juce::URL(juce::String(baseUrl) + "/repos/owner/name/releases"), 5000);
                     expectEquals(static_cast<int>(releases.size()), 2);
                     if(releases.size() == 2_z)
                     {
                         expectEquals(releases.front().version.toString(), juce::String("1.1.0"));
                     }
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           Repository::getReleases(juce::URL(juce::String(baseUrl) + "/missing/releases"), 5000);
                                                                       });
                     expect(message.contains("404"), message);
                     expect(Repository::getReleasesUrl("Ircam-RnD/agentic-composition-rag-resources").toString(false) == "https://api.github.com/repos/Ircam-RnD/agentic-composition-rag-resources/releases");
                 });
        testCase("Install", [&]()
                 {
                     expect(!Repository::getInstallation(directory).has_value());
                     auto const update = Repository::findUpdate(releases, std::nullopt, false);
                     expect(update.has_value());
                     if(!update.has_value())
                     {
                         return;
                     }
                     auto const installation = Repository::install(*update, directory, nullptr, nullptr);
                     expect(installation.directory == directory.getChildFile("1.1.0"));
                     expect(installation.directory.getChildFile("software/partiels/Guide.md").existsAsFile());
                     auto const installed = Repository::getInstallation(directory);
                     expect(installed.has_value() && installed->version.toString() == "1.1.0");
                     // Only the installed versions remain (no archive, no partial extraction)
                     expectEquals(directory.getNumberOfChildFiles(juce::File::TypesOfFileToFind::findFilesAndDirectories | juce::File::TypesOfFileToFind::ignoreHiddenFiles), 1);
                     expectEquals(directory.getNumberOfChildFiles(juce::File::TypesOfFileToFind::findFilesAndDirectories), 1);
                 });
        testCase("Invalid Archive", [&]()
                 {
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           Repository::install(releases.back(), directory, nullptr, nullptr);
                                                                       });
                     expect(message.contains("cannot be extracted"), message);
                     expect(!directory.getChildFile("1.0.0").exists());
                     expectEquals(Repository::getInstallation(directory)->version.toString(), juce::String("1.1.0"));
                 });
        testCase("Remove Other Versions", [&]()
                 {
                     expect(directory.getChildFile("1.0.0").createDirectory().wasOk());
                     expect(directory.getChildFile("notes").createDirectory().wasOk());
                     Repository::removeOtherVersions(directory, *Repository::Version::parse("1.1.0"));
                     expect(directory.getChildFile("1.1.0").isDirectory() && !directory.getChildFile("1.0.0").exists() && directory.getChildFile("notes").isDirectory());
                 });

        server.stop();
        thread.join();
        directory.deleteRecursively();
    }
};

static RepositoryTest repositoryTest;

#endif
