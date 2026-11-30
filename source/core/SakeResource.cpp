#include "SakeResource.h"

namespace
{
    juce::String toString(Sake::Link::Type type)
    {
        switch(type)
        {
            case Sake::Link::Type::link:
                return "link";
            case Sake::Link::Type::image:
                return "image";
        }
        return {};
    }
} // namespace

bool Sake::Link::operator==(Link const& rhs) const noexcept
{
    return type == rhs.type && destination == rhs.destination && text == rhs.text && title == rhs.title;
}

void Sake::to_json(nlohmann::json& json, Link const& link)
{
    // clang-format off
    json = nlohmann::json
    {
          {"type", toString(link.type)}
        , {"destination", link.destination}
        , {"text", link.text}
        , {"title", link.title}
    };
    // clang-format on
}

void Sake::from_json(nlohmann::json const& json, Link& link)
{
    auto const type = json.value("type", toString(link.type));
    link.type = type == toString(Link::Type::image) ? Link::Type::image : Link::Type::link;
    link.destination = json.value("destination", link.destination);
    link.text = json.value("text", link.text);
    link.title = json.value("title", link.title);
}

void Sake::to_json(nlohmann::json& json, Chunk const& chunk)
{
    // clang-format off
    json = nlohmann::json
    {
          {"id", chunk.id}
        , {"content", chunk.content}
        , {"text", chunk.text}
        , {"links", chunk.links}
        , {"section", chunk.section}
        , {"document", chunk.document}
        , {"collection", chunk.collection}
    };
    // clang-format on
}

void Sake::from_json(nlohmann::json const& json, Chunk& chunk)
{
    chunk.id = json.value("id", chunk.id).trim();
    chunk.content = json.value("content", chunk.content).trim();
    chunk.text = json.value("text", chunk.text).trim();
    chunk.links = json.value("links", chunk.links);
    chunk.section = json.value("section", chunk.section).trim();
    chunk.document = json.value("document", chunk.document).trim();
    chunk.collection = json.value("collection", chunk.collection).trim();
}

bool Sake::Chunk::operator==(Chunk const& rhs) const noexcept
{
    return id == rhs.id &&
           content == rhs.content &&
           text == rhs.text &&
           links == rhs.links &&
           section == rhs.section &&
           document == rhs.document &&
           collection == rhs.collection;
}

bool Sake::Chunk::operator<(Chunk const& rhs) const
{
    if(id.compareNatural(rhs.id) != 0)
    {
        return id.compareNatural(rhs.id) < 0;
    }
    if(collection.compareNatural(rhs.collection) != 0)
    {
        return collection.compareNatural(rhs.collection) < 0;
    }
    if(document.compareNatural(rhs.document) != 0)
    {
        return document.compareNatural(rhs.document) < 0;
    }
    if(section.compareNatural(rhs.section) != 0)
    {
        return section.compareNatural(rhs.section) < 0;
    }
    return content.compareNatural(rhs.content) < 0;
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class ResourceTest
: public juce::UnitTest
{
public:
    ResourceTest()
    : juce::UnitTest("Resource", "Resource")
    {
    }

    ~ResourceTest() override = default;

    void runTest() override
    {
        beginTest("Chunk Serialization");

        auto const chunk = Sake::Tests::createChunk("sake://partiels/Guide#section.1", "Content", "Guide > Section", "Guide", "Partiels");

        testCase("Round Trip", [&]()
                 {
                     auto withLinks = chunk;
                     withLinks.content = "See [the export](sake://partiels/Export \"Export\") and ![the window](sake://partiels/window.png).";
                     withLinks.text = "See the export (Export) and the window.";
                     withLinks.links = {{Sake::Link::Type::link, "sake://partiels/Export", "the export", "Export"}, {Sake::Link::Type::image, "sake://partiels/window.png", "the window", {}}};
                     nlohmann::json const json = withLinks;
                     expect(json.get<Sake::Chunk>() == withLinks, juce::String(json.dump()));
                     expectEquals(juce::String(json.at("links").at(1).at("type").get<std::string>()), juce::String("image"));
                 });
        testCase("Missing Fields", [&]()
                 {
                     auto const partial = nlohmann::json{{"id", " sake://partiels/Guide#section.2 "}}.get<Sake::Chunk>();
                     expectEquals(partial.id, juce::String("sake://partiels/Guide#section.2"));
                     expect(partial.content.isEmpty() && partial.section.isEmpty() && partial.document.isEmpty() && partial.collection.isEmpty());
                 });
        testCase("Comparison", [&]()
                 {
                     auto other = chunk;
                     other.id = "sake://partiels/Guide#section.2";
                     expect(!(other == chunk));
                     expect(chunk < other && !(other < chunk));
                     auto otherCollection = chunk;
                     otherCollection.collection = "bach";
                     expect(!(otherCollection == chunk));
                     auto otherLinks = chunk;
                     otherLinks.links.push_back({Sake::Link::Type::image, "sake://partiels/window.png", "the window", {}});
                     expect(!(otherLinks == chunk));
                 });
    }
};

static ResourceTest resourceTest;

#endif
