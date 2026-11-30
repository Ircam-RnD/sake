#include "SakeSettings.h"
#include "SakeCollection.h"
#include "SakeRag.h"

namespace
{
    nlohmann::json toJson(juce::StringArray const& values)
    {
        auto json = nlohmann::json::array();
        for(auto const& value : values)
        {
            json.push_back(value);
        }
        return json;
    }

    juce::StringArray fromJson(nlohmann::json const& json, char const* key, juce::StringArray const& defaultValues)
    {
        if(!json.contains(key))
        {
            return defaultValues;
        }
        juce::StringArray values;
        for(auto const& value : json.at(key).get<std::vector<juce::String>>())
        {
            values.add(value);
        }
        return values;
    }

    char const* toString(Sake::Settings::UpdateMode mode)
    {
        switch(mode)
        {
            case Sake::Settings::UpdateMode::automatic:
            {
                return "automatic";
            }
            case Sake::Settings::UpdateMode::ask:
            {
                return "ask";
            }
            case Sake::Settings::UpdateMode::never:
            {
                return "never";
            }
        }
        return "automatic";
    }

    Sake::Settings::UpdateMode toUpdateMode(std::string const& text)
    {
        for(auto const mode : {Sake::Settings::UpdateMode::automatic, Sake::Settings::UpdateMode::ask, Sake::Settings::UpdateMode::never})
        {
            if(text == toString(mode))
            {
                return mode;
            }
        }
        throw nlohmann::json::type_error::create(302, "the update mode must be \"automatic\", \"ask\", or \"never\"", nullptr);
    }
} // namespace

bool Sake::Settings::operator==(Settings const& rhs) const
{
    return nlohmann::json(*this) == nlohmann::json(rhs);
}

void Sake::to_json(nlohmann::json& json, Settings const& settings)
{
    json["directories"] = toJson(settings.directories);
    json["enabledCollections"] = toJson(settings.enabledCollections);
    json["port"] = settings.port;
    json["launchAtLogin"] = settings.launchAtLogin;
    json["updateMode"] = toString(settings.updateMode);
    json["includePrereleases"] = settings.includePrereleases;
}

void Sake::from_json(nlohmann::json const& json, Settings& settings)
{
    settings.directories = fromJson(json, "directories", settings.directories);
    settings.enabledCollections = fromJson(json, "enabledCollections", settings.enabledCollections);
    settings.port = json.value("port", settings.port);
    settings.launchAtLogin = json.value("launchAtLogin", settings.launchAtLogin);
    if(json.contains("updateMode"))
    {
        settings.updateMode = toUpdateMode(json.at("updateMode").get<std::string>());
    }
    settings.includePrereleases = json.value("includePrereleases", settings.includePrereleases);
}

void Sake::Settings::validate() const
{
    if(port < 1 || port > 65535)
    {
        throw Error(juce::translate("The port must be between 1 and 65535."));
    }
}

void Sake::Settings::addDirectory(juce::File const& directory)
{
    directories.addIfNotAlreadyThere(directory.getFullPathName());
    for(auto const& collection : Collection::findCollections(directory, Rag::defaultMaxChunkLength).value)
    {
        enabledCollections.addIfNotAlreadyThere(collection.getId());
    }
}

juce::File Sake::Settings::getFile()
{
    return getDataDirectory().getChildFile("settings.json");
}

Sake::Settings Sake::Settings::load(juce::File const& file)
{
    Settings settings;
    if(!file.existsAsFile())
    {
        return settings;
    }
    try
    {
        nlohmann::json::parse(file.loadFileAsString().toStdString()).get_to(settings);
    }
    catch(nlohmann::json::exception const& exception)
    {
        throw Error(juce::translate("The settings FLNAME are not valid: MESSAGE").replace("FLNAME", file.getFullPathName()).replace("MESSAGE", juce::String::fromUTF8(exception.what())));
    }
    try
    {
        settings.validate();
    }
    catch(Error const& error)
    {
        throw Error(juce::translate("The settings FLNAME are not valid: MESSAGE").replace("FLNAME", file.getFullPathName()).replace("MESSAGE", juce::String::fromUTF8(error.what())));
    }
    return settings;
}

void Sake::Settings::save(juce::File const& file) const
{
    auto const text = juce::String::fromUTF8(nlohmann::json(*this).dump(2).c_str());
    if(file.getParentDirectory().createDirectory().failed() || !file.replaceWithText(text, false, false, "\n"))
    {
        throw Error(juce::translate("The settings cannot be written to FLNAME.").replace("FLNAME", file.getFullPathName()));
    }
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class SettingsTest
: public juce::UnitTest
{
public:
    SettingsTest()
    : juce::UnitTest("Settings", "Settings")
    {
    }

    ~SettingsTest() override = default;

    void runTest() override
    {
        beginTest("Settings");

        juce::TemporaryFile const temporaryFile(".json");
        auto const& file = temporaryFile.getFile();

        testCase("Default Settings", [&]()
                 {
                     // A missing file gives the default settings
                     auto const settings = Sake::Settings::load(file);
                     expect(settings == Sake::Settings{});
                     expectEquals(settings.port, Sake::Server::defaultPort);
                     expect(settings.directories.isEmpty() && settings.enabledCollections.isEmpty());
                     // The application is not launched at login unless the user asks for it
                     expect(!settings.launchAtLogin);
                 });
        testCase("Round Trip", [&]()
                 {
                     Sake::Settings settings;
                     settings.directories = {"/path/to/resources", "/path/to/my notes"};
                     settings.enabledCollections = {"partiels"};
                     settings.port = 3941;
                     settings.launchAtLogin = true;
                     settings.updateMode = Sake::Settings::UpdateMode::ask;
                     settings.includePrereleases = true;
                     settings.save(file);
                     auto const loaded = Sake::Settings::load(file);
                     expect(loaded == settings, file.loadFileAsString());
                 });
        testCase("Missing Fields", [&]()
                 {
                     // The fields that are not defined keep their default values, and the other fields (for instance the
                     // retrieval profile or the repository of the previous versions) are ignored
                     expect(file.replaceWithText(R"({"enabledCollections": ["bach"], "profile": {"minScore": 0.3}, "repository": "Ircam-RnD/my-resources"})"));
                     auto const settings = Sake::Settings::load(file);
                     expect(settings.enabledCollections == juce::StringArray{"bach"});
                     expectEquals(settings.port, Sake::Server::defaultPort);
                 });
        testCase("Invalid Settings", [&]()
                 {
                     // clang-format off
                     std::vector<std::pair<juce::String, juce::String>> const contents
                     {
                           {"{", "parse_error"}
                         , {R"({"port": "3940"})", "type_error"}
                         , {R"({"directories": "/path"})", "type_error"}
                         , {R"({"launchAtLogin": "yes"})", "type_error"}
                         , {R"({"updateMode": "sometimes"})", "update mode"}
                         , {R"({"port": 0})", "The port must be between 1 and 65535."}
                     };
                     // clang-format on
                     for(auto const& [content, error] : contents)
                     {
                         expect(file.replaceWithText(content));
                         auto const message = Sake::Tests::getErrorMessage([&]()
                                                                           {
                                                                               Sake::Settings::load(file);
                                                                           });
                         expect(message.contains("are not valid") && message.contains(error), content + " -> " + message);
                     }
                 });
        testCase("Validation", [&]()
                 {
                     // clang-format off
                     std::vector<std::pair<std::function<void(Sake::Settings&)>, juce::String>> const changes
                     {
                           {[](Sake::Settings& settings) { settings.port = 65536; }, "port"}
                     };
                     // clang-format on
                     Sake::Settings{}.validate();
                     for(auto const& [change, error] : changes)
                     {
                         Sake::Settings settings;
                         change(settings);
                         auto const message = Sake::Tests::getErrorMessage([&]()
                                                                           {
                                                                               settings.validate();
                                                                           });
                         expect(message.contains(error), error + " -> " + message);
                     }
                 });
        testCase("Add Directory", [&]()
                 {
                     // The collections of a new directory are enabled
                     Sake::Settings settings;
                     settings.enabledCollections = {"bach"};
                     auto const repository = Sake::Tests::getResourcesDirectory().getChildFile("repository");
                     settings.addDirectory(repository);
                     settings.addDirectory(repository);
                     expect(settings.directories == juce::StringArray{repository.getFullPathName()});
                     auto enabledCollections = settings.enabledCollections;
                     enabledCollections.sort(false);
                     expect(enabledCollections == juce::StringArray{"bach", "partiels", "spectral-analysis"}, enabledCollections.joinIntoString(", "));
                 });
    }
};

static SettingsTest settingsTest;

#endif
