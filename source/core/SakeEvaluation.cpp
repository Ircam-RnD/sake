#include "SakeEvaluation.h"
#include <array>

void Sake::Evaluation::to_json(nlohmann::json& json, Reference const& reference)
{
    json["collection"] = reference.collection;
    json["document"] = reference.document;
    json["section"] = reference.section;
}

void Sake::Evaluation::from_json(nlohmann::json const& json, Reference& reference)
{
    reference.collection = json.value("collection", reference.collection);
    reference.document = json.value("document", reference.document);
    reference.section = json.value("section", reference.section);
}

void Sake::Evaluation::to_json(nlohmann::json& json, Query const& query)
{
    json["query"] = query.query;
    json["relevant"] = query.relevant;
    json["notRelevant"] = query.notRelevant;
    json["maxRank"] = query.maxRank;
}

void Sake::Evaluation::from_json(nlohmann::json const& json, Query& query)
{
    query.query = json.value("query", query.query);
    query.relevant = json.value("relevant", query.relevant);
    query.notRelevant = json.value("notRelevant", query.notRelevant);
    query.maxRank = json.value("maxRank", query.maxRank);
}

namespace
{
    // Gets the description of a section of a chunk (or of a reference) for the reports
    juce::String getDescription(juce::String const& collection, juce::String const& document, juce::String const& section)
    {
        juce::StringArray parts{collection, document, section};
        parts.removeEmptyStrings();
        return parts.joinIntoString(" > ");
    }

    // Gets the description of a reference with its collection
    juce::String getDescription(Sake::Evaluation::Reference const& reference)
    {
        return getDescription(reference.collection, reference.document, reference.section);
    }

    // Gets the description of a reference of a query, with its collection only if it is not the collection of the query
    juce::String getRelativeDescription(Sake::Evaluation::Reference const& reference, juce::String const& queryCollection)
    {
        return getDescription(reference.collection == queryCollection ? juce::String() : reference.collection, reference.document, reference.section);
    }

    // Gets the status of the result of a query
    juce::String getStatus(Sake::Evaluation::QueryResult const& result)
    {
        return !result.isValid() ? juce::String("Invalid") : (result.isSuccess ? juce::String("Pass") : juce::String("Fail"));
    }

    // Escapes the text of a cell of a Markdown table
    juce::String escapeCell(juce::String const& text)
    {
        return text.replace("|", "\\|").replace("\n", " ");
    }

    juce::String formatValue(float value)
    {
        return juce::String(value, 3);
    }

    nlohmann::json diagnosticToJson(Sake::Rag::Diagnostic const& diagnostic)
    {
        // clang-format off
        return nlohmann::json
        {
              {"id", diagnostic.chunk.id}
            , {"collection", diagnostic.chunk.collection}
            , {"document", diagnostic.chunk.document}
            , {"section", diagnostic.chunk.section}
            , {"rank", diagnostic.rank}
            , {"score", diagnostic.score}
            , {"distance", diagnostic.distance}
            , {"stage", Sake::Rag::toString(diagnostic.stage)}
        };
        // clang-format on
    }

    // Parses the content of a queries.json file, whose collection is the default collection of the references (throws an
    // error if the content is not valid)
    std::vector<Sake::Evaluation::Query> parseQueries(juce::String const& text, juce::String const& collectionId)
    {
        std::vector<Sake::Evaluation::Query> queries;
        auto index = 0;
        try
        {
            auto const json = nlohmann::json::parse(text.toStdString());
            for(auto const& item : json.at("queries"))
            {
                ++index;
                auto const indexString = juce::String(index);
                auto query = item.get<Sake::Evaluation::Query>();
                query.collection = collectionId;
                if(query.query.trim().isEmpty())
                {
                    throw Sake::Error(juce::translate("The field query of the query INDEX is empty.").replace("INDEX", indexString));
                }
                if(!item.contains("relevant"))
                {
                    throw Sake::Error(juce::translate("The field relevant of the query INDEX is missing (use an empty array for a negative query).").replace("INDEX", indexString));
                }
                if(query.maxRank < 1_z)
                {
                    throw Sake::Error(juce::translate("The field maxRank of the query INDEX must be a positive integer.").replace("INDEX", indexString));
                }
                for(auto* references : {&query.relevant, &query.notRelevant})
                {
                    for(auto& reference : *references)
                    {
                        if(reference.document.isEmpty())
                        {
                            throw Sake::Error(juce::translate("The references of the query INDEX must have a document.").replace("INDEX", indexString));
                        }
                        reference.collection = reference.collection.isEmpty() ? collectionId : reference.collection;
                    }
                }
                queries.push_back(std::move(query));
            }
        }
        catch(nlohmann::json::exception const& exception)
        {
            auto const message = juce::String::fromUTF8(exception.what());
            throw Sake::Error(index > 0 ? juce::translate("The query INDEX is not valid: MESSAGE").replace("INDEX", juce::String(index)).replace("MESSAGE", message) : message);
        }
        return queries;
    }
} // namespace

Sake::Outcome<std::vector<Sake::Evaluation::Query>> Sake::Evaluation::loadQueries(std::vector<Collection> const& collections)
{
    Outcome<std::vector<Query>> outcome;
    auto& queries = outcome.value;
    for(auto const& collection : collections)
    {
        auto const file = collection.getQueriesFile();
        if(!file.existsAsFile())
        {
            continue;
        }
        try
        {
            auto const collectionQueries = parseQueries(file.loadFileAsString(), collection.getId());
            queries.insert(queries.end(), collectionQueries.cbegin(), collectionQueries.cend());
        }
        catch(Error const& error)
        {
            outcome.errors.add(juce::translate("The judged queries FLNAME are not valid: MESSAGE").replace("FLNAME", file.getFullPathName()).replace("MESSAGE", juce::String::fromUTF8(error.what())));
        }
    }
    return outcome;
}

namespace
{
    // Checks whether a chunk belongs to a referenced section: the URI of the chunk is in the document of the collection,
    // and the section of the chunk ends with the section of the reference (as whole headings) if the reference has one
    bool matches(Sake::Evaluation::Reference const& reference, Sake::Chunk const& chunk)
    {
        if(!chunk.id.startsWith(Sake::Collection::getUri(reference.collection, reference.document) + "#"))
        {
            return false;
        }
        return reference.section.isEmpty() || chunk.section == reference.section || chunk.section.endsWith(" > " + reference.section);
    }
} // namespace

bool Sake::Evaluation::QueryResult::isValid() const
{
    return errors.isEmpty();
}

bool Sake::Evaluation::QueryResult::isNegative() const
{
    return query.relevant.empty();
}

size_t Sake::Evaluation::Report::getNumValid() const
{
    return results.size() - numInvalid;
}

Sake::Evaluation::Report Sake::Evaluation::evaluate(Rag::Engine& engine, std::vector<Query> const& queries, Rag::SearchOptions const& options)
{
    Report report;
    report.options = options;
    auto sumAt1 = 0.0f;
    auto sumAt3 = 0.0f;
    auto sumAtMaxRank = 0.0f;
    auto sumReciprocalRanks = 0.0f;
    auto numFalsePositives = 0_z;
    for(auto const& query : queries)
    {
        QueryResult result;
        result.query = query;

        auto const matchesAny = [](std::vector<Reference> const& references, Chunk const& chunk)
        {
            return std::any_of(references.cbegin(), references.cend(), [&](auto const& reference)
                               {
                                   return matches(reference, chunk);
                               });
        };
        auto const diagnostics = engine.searchWithDiagnostics(query.query, options, [&](Chunk const& chunk)
                                                              {
                                                                  return matchesAny(query.relevant, chunk) || matchesAny(query.notRelevant, chunk);
                                                              });

        // The chunks returned by the search are the accepted ones, sorted by rank
        auto accepted = diagnostics;
        std::erase_if(accepted, [](auto const& diagnostic)
                      {
                          return diagnostic.stage != Rag::Stage::accepted;
                      });
        std::sort(accepted.begin(), accepted.end(), [](auto const& lhs, auto const& rhs)
                  {
                      return lhs.rank < rhs.rank;
                  });
        for(auto const& diagnostic : accepted)
        {
            result.chunks.push_back({diagnostic.chunk, diagnostic.score});
        }

        // The mistakes of the authors make the query invalid
        if(query.maxRank > options.maxChunks)
        {
            result.errors.add("The maximum rank " + juce::String(query.maxRank) + " exceeds the maximum number of results of the search (" + juce::String(options.maxChunks) + ").");
        }
        if(query.relevant.empty() && !query.notRelevant.empty())
        {
            result.errors.add("A negative query (without relevant section) cannot have non-relevant sections.");
        }
        for(auto const* references : {&query.relevant, &query.notRelevant})
        {
            for(auto const& reference : *references)
            {
                // The selected chunks are diagnosed, so a reference that matches no diagnostic matches no chunk
                auto const isFound = std::any_of(diagnostics.cbegin(), diagnostics.cend(), [&](auto const& diagnostic)
                                                 {
                                                     return matches(reference, diagnostic.chunk);
                                                 });
                if(!isFound)
                {
                    result.errors.add("No chunk matches " + getDescription(reference) + " (the document or the section may be misspelled, or the collection may not be indexed).");
                }
            }
        }
        for(auto const& diagnostic : diagnostics)
        {
            if(matchesAny(query.relevant, diagnostic.chunk) && matchesAny(query.notRelevant, diagnostic.chunk))
            {
                result.errors.add("The chunk " + diagnostic.chunk.id + " is both relevant and not relevant.");
            }
        }

        // The best relevant chunk is the best ranked one, or the one that is the closest to be returned
        for(auto const& diagnostic : diagnostics)
        {
            if(matchesAny(query.relevant, diagnostic.chunk))
            {
                auto const isBetter = [&](Rag::Diagnostic const& current)
                {
                    auto const key = [](Rag::Diagnostic const& value)
                    {
                        return std::make_tuple(static_cast<int>(value.stage), value.rank, -value.score, value.distance);
                    };
                    return key(diagnostic) < key(current);
                };
                if(!result.relevant.has_value() || isBetter(*result.relevant))
                {
                    result.relevant = diagnostic;
                }
            }
            else if(matchesAny(query.notRelevant, diagnostic.chunk) && diagnostic.stage == Rag::Stage::accepted && (!result.notRelevant.has_value() || diagnostic.rank < result.notRelevant->rank))
            {
                result.notRelevant = diagnostic;
            }
        }

        if(!result.isValid())
        {
            ++report.numInvalid;
        }
        else if(result.isNegative())
        {
            ++report.numNegative;
            result.isSuccess = result.chunks.empty();
            numFalsePositives += result.isSuccess ? 0_z : 1_z;
        }
        else
        {
            ++report.numPositive;
            auto const rank = result.relevant.has_value() && result.relevant->stage == Rag::Stage::accepted ? result.relevant->rank : 0_z;
            auto const isReturned = rank > 0_z;
            sumAt1 += isReturned && rank <= 1_z ? 1.0f : 0.0f;
            sumAt3 += isReturned && rank <= 3_z ? 1.0f : 0.0f;
            sumAtMaxRank += isReturned && rank <= query.maxRank ? 1.0f : 0.0f;
            sumReciprocalRanks += isReturned ? 1.0f / static_cast<float>(rank) : 0.0f;
            auto const isPrecededByNotRelevant = result.notRelevant.has_value() && result.notRelevant->rank < rank;
            result.isSuccess = isReturned && rank <= query.maxRank && !isPrecededByNotRelevant;
        }
        report.numSuccess += result.isSuccess ? 1_z : 0_z;
        report.results.push_back(std::move(result));
    }

    if(report.numPositive > 0_z)
    {
        auto const numPositive = static_cast<float>(report.numPositive);
        report.hitAt1 = sumAt1 / numPositive;
        report.hitAt3 = sumAt3 / numPositive;
        report.hitAtMaxRank = sumAtMaxRank / numPositive;
        report.meanReciprocalRank = sumReciprocalRanks / numPositive;
    }
    if(report.numNegative > 0_z)
    {
        report.falsePositiveRate = static_cast<float>(numFalsePositives) / static_cast<float>(report.numNegative);
    }
    return report;
}

nlohmann::json Sake::Evaluation::toJson(Report const& report)
{
    nlohmann::json json;
    json["name"] = report.name.toStdString();
    json["options"] = report.options;
    // clang-format off
    json["summary"] = nlohmann::json
    {
          {"numQueries", report.results.size()}
        , {"numPositive", report.numPositive}
        , {"numNegative", report.numNegative}
        , {"numInvalid", report.numInvalid}
        , {"numSuccess", report.numSuccess}
        , {"hitAt1", report.hitAt1}
        , {"hitAt3", report.hitAt3}
        , {"hitAtMaxRank", report.hitAtMaxRank}
        , {"meanReciprocalRank", report.meanReciprocalRank}
        , {"falsePositiveRate", report.falsePositiveRate}
    };
    // clang-format on
    json["queries"] = nlohmann::json::array();
    for(auto const& result : report.results)
    {
        nlohmann::json item;
        item["collection"] = result.query.collection;
        item["query"] = result.query.query;
        item["maxRank"] = result.query.maxRank;
        item["valid"] = result.isValid();
        item["negative"] = result.isNegative();
        item["success"] = result.isSuccess;
        item["errors"] = nlohmann::json::array();
        for(auto const& error : result.errors)
        {
            item["errors"].push_back(error);
        }
        item["relevant"] = result.relevant.has_value() ? diagnosticToJson(*result.relevant) : nlohmann::json();
        item["notRelevant"] = result.notRelevant.has_value() ? diagnosticToJson(*result.notRelevant) : nlohmann::json();
        item["results"] = nlohmann::json::array();
        for(auto const& [chunk, score] : result.chunks)
        {
            // clang-format off
            item["results"].push_back(nlohmann::json
            {
                  {"id", chunk.id}
                , {"collection", chunk.collection}
                , {"document", chunk.document}
                , {"section", chunk.section}
                , {"score", score}
            });
            // clang-format on
        }
        json["queries"].push_back(std::move(item));
    }
    return json;
}

juce::String Sake::Evaluation::toMarkdown(Report const& report)
{
    juce::String text;
    text << "# Retrieval Evaluation\n\n";
    if(report.name.isNotEmpty())
    {
        text << "Documentation: " << report.name << ".\n\n";
    }
    text << "Search options: maxChunks = " << juce::String(report.options.maxChunks) << ", minScore = " << formatValue(report.options.minScore) << ", maxDistance = " << formatValue(report.options.maxDistance) << ", numCandidates = " << juce::String(report.options.numCandidates) << ".\n\n";

    text << "| Metric | Value |\n|---|---|\n";
    text << "| Queries | " << juce::String(report.results.size()) << " (" << juce::String(report.numPositive) << " positive, " << juce::String(report.numNegative) << " negative, " << juce::String(report.numInvalid) << " invalid) |\n";
    text << "| Successful queries | " << juce::String(report.numSuccess) << " / " << juce::String(report.getNumValid()) << " valid queries |\n";
    text << "| Hit@1 | " << formatValue(report.hitAt1) << " |\n";
    text << "| Hit@3 | " << formatValue(report.hitAt3) << " |\n";
    text << "| Hit@maxRank | " << formatValue(report.hitAtMaxRank) << " |\n";
    text << "| MRR | " << formatValue(report.meanReciprocalRank) << " |\n";
    text << "| False positive rate | " << formatValue(report.falsePositiveRate) << " |\n\n";

    text << "## Queries\n\n";
    text << "| Result | Collection | Query | Expected | Rank | Score | Distance | Stage |\n|---|---|---|---|---|---|---|---|\n";
    for(auto const& result : report.results)
    {
        juce::StringArray expected;
        for(auto const& reference : result.query.relevant)
        {
            expected.add(getRelativeDescription(reference, result.query.collection));
        }
        text << "| " << getStatus(result) << " | " << result.query.collection << " | " << escapeCell(result.query.query) << " | " << escapeCell(expected.isEmpty() ? juce::String("(nothing)") : expected.joinIntoString(", ")) << " | ";
        if(result.isNegative())
        {
            text << "- | - | - | " << juce::String(result.chunks.size()) << " results |\n";
        }
        else if(result.relevant.has_value())
        {
            auto const& relevant = *result.relevant;
            text << (relevant.rank > 0_z ? juce::String(relevant.rank) : juce::String("-")) << " | " << formatValue(relevant.score) << " | " << formatValue(relevant.distance) << " | " << Rag::toString(relevant.stage) << " |\n";
        }
        else
        {
            text << "- | - | - | - |\n";
        }
    }

    auto const hasFailures = std::any_of(report.results.cbegin(), report.results.cend(), [](auto const& result)
                                         {
                                             return !result.isSuccess;
                                         });
    if(!hasFailures)
    {
        return text;
    }
    text << "\n## Failures\n";
    for(auto const& result : report.results)
    {
        if(result.isSuccess)
        {
            continue;
        }
        text << "\n### " << getStatus(result) << ": " << result.query.query << " (" << result.query.collection << ")\n\n";
        for(auto const& error : result.errors)
        {
            text << "- Error: " << error << "\n";
        }
        if(result.relevant.has_value())
        {
            auto const& relevant = *result.relevant;
            text << "- Best relevant chunk: " << getDescription(relevant.chunk.collection, relevant.chunk.document, relevant.chunk.section) << " (" << relevant.chunk.id << "), " << Rag::toString(relevant.stage) << ", score " << formatValue(relevant.score) << ", distance " << formatValue(relevant.distance) << "\n";
        }
        if(result.notRelevant.has_value())
        {
            auto const& notRelevant = *result.notRelevant;
            text << "- Non-relevant chunk ranked " << juce::String(notRelevant.rank) << ": " << getDescription(notRelevant.chunk.collection, notRelevant.chunk.document, notRelevant.chunk.section) << " (" << notRelevant.chunk.id << "), score " << formatValue(notRelevant.score) << "\n";
        }
        if(result.chunks.empty())
        {
            text << "- No result\n";
        }
        else
        {
            text << "- Results:\n";
            for(auto index = 0_z; index < result.chunks.size(); ++index)
            {
                auto const& [chunk, score] = result.chunks.at(index);
                text << "  " << juce::String(index + 1_z) << ". " << getDescription(chunk.collection, chunk.document, chunk.section) << " (" << chunk.id << "), score " << formatValue(score) << "\n";
            }
        }
    }
    return text;
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class EvaluationTest
: public juce::UnitTest
{
public:
    EvaluationTest()
    : juce::UnitTest("Evaluation", "Evaluation")
    {
    }

    ~EvaluationTest() override = default;

    void runTest() override
    {
        testQueries();
        testMatches();
        testDiagnostics();
        testEvaluation();
    }

private:
    void testQueries()
    {
        namespace Evaluation = Sake::Evaluation;
        beginTest("Queries");

        testCase("Valid Queries", [&]()
                 {
                     auto const queries = parseQueries(R"({"queries": [
                         {"query": "How do I show a spectrogram?", "relevant": [{"document": "Guide", "section": "Spectrogram"}], "notRelevant": [{"collection": "bach", "document": "Roll"}], "maxRank": 2},
                         {"query": "What is the weather?", "relevant": []}
                     ]})",
                                                       "partiels");
                     expectEquals(queries.size(), 2_z);
                     if(queries.size() != 2_z)
                     {
                         return;
                     }
                     auto const& first = queries.at(0);
                     expectEquals(first.collection, juce::String("partiels"));
                     expectEquals(first.query, juce::String("How do I show a spectrogram?"));
                     expect(first.relevant.size() == 1_z && first.relevant.front().collection == "partiels" && first.relevant.front().document == "Guide" && first.relevant.front().section == "Spectrogram");
                     expect(first.notRelevant.size() == 1_z && first.notRelevant.front().collection == "bach" && first.notRelevant.front().section.isEmpty());
                     expectEquals(first.maxRank, 2_z);
                     // The default maximum rank is 5 and a query without relevant section is negative
                     expect(queries.at(1).relevant.empty());
                     expectEquals(queries.at(1).maxRank, 5_z);
                 });
        testCase("Invalid Queries", [&]()
                 {
                     // clang-format off
                     std::vector<std::pair<juce::String, juce::String>> const contents
                     {
                           {"{", "parse_error"}
                         , {"[]", "type_error"}
                         , {R"({"queries": [{"query": "Question?", "relevant": []}, {"query": 1, "relevant": []}]})", "The query 2 is not valid: [json.exception.type_error"}
                         , {R"({"queries": [{"query": "Question?", "relevant": {}}]})", "The query 1 is not valid"}
                         , {R"({"queries": [{"query": "Question?", "relevant": [{"document": "Guide", "section": 1}]}]})", "The query 1 is not valid"}
                         , {R"({"queries": [{"relevant": []}]})", "The field query of the query 1 is empty."}
                         , {R"({"queries": [{"query": "Question?", "relevant": []}, {"query": " ", "relevant": []}]})", "The field query of the query 2 is empty."}
                         , {R"({"queries": [{"query": "Question?"}]})", "relevant of the query 1 is missing"}
                         , {R"({"queries": [{"query": "Question?", "relevant": [{"section": "Section"}]}]})", "references of the query 1 must have a document"}
                         , {R"({"queries": [{"query": "Question?", "relevant": [], "maxRank": 0}]})", "maxRank of the query 1 must be a positive integer"}
                     };
                     // clang-format on
                     for(auto const& entry : contents)
                     {
                         auto const& content = entry.first;
                         auto const& error = entry.second;
                         auto const message = Sake::Tests::getErrorMessage([&]()
                                                                           {
                                                                               parseQueries(content, "partiels");
                                                                           });
                         expect(message.contains(error), content + " -> " + message);
                     }
                 });
        testCase("Repository Queries", [&]()
                 {
                     auto const collections = Sake::Collection::findCollections(Sake::Tests::getResourcesDirectory().getChildFile("repository"), 1200).value;
                     auto const loaded = Evaluation::loadQueries(collections);
                     auto const& queries = loaded.value;
                     expect(loaded.errors.isEmpty(), loaded.errors.joinIntoString("\n"));
                     expectEquals(queries.size(), 8_z);
                     if(queries.size() == 8_z)
                     {
                         // The references of another collection keep their collection
                         auto const& crossQuery = queries.back();
                         expectEquals(crossQuery.collection, juce::String("spectral-analysis"));
                         expect(crossQuery.relevant.size() == 2_z && crossQuery.relevant.front().collection == "partiels" && crossQuery.relevant.back().collection == "spectral-analysis");
                     }
                 });
    }

    void testMatches()
    {
        namespace Evaluation = Sake::Evaluation;
        beginTest("Matches");

        testCase("Sections", [&]()
                 {
                     auto const chunk = Sake::Tests::createChunk("sake://partiels/Guides/Spectrogram%20Track#window-size-1", "Content", "Spectrogram > Parameters > Window Size", "Guides/Spectrogram Track", "Partiels");
                     auto const reference = [](juce::String const& document, juce::String const& section)
                     {
                         return Evaluation::Reference{"partiels", document, section};
                     };
                     // The documents are matched by the URI of the chunk
                     expect(matches(reference("Guides/Spectrogram Track", {}), chunk));
                     expect(matches(reference("Guides/Spectrogram Track", "Window Size"), chunk));
                     expect(matches(reference("Guides/Spectrogram Track", "Parameters > Window Size"), chunk));
                     expect(matches(reference("Guides/Spectrogram Track", "Spectrogram > Parameters > Window Size"), chunk));
                     // The section must match the end of the heading path, as whole headings
                     expect(!matches(reference("Guides/Spectrogram Track", "Size"), chunk));
                     expect(!matches(reference("Guides/Spectrogram Track", "Parameters"), chunk));
                     expect(!matches(reference("Guides/Spectrogram", {}), chunk));
                     expect(!matches(reference("Spectrogram Track", {}), chunk));
                     // The collections are matched by their identifier (two collections can have the same title)
                     expect(!matches(Evaluation::Reference{"partiels-2", "Guides/Spectrogram Track", {}}, chunk));
                 });
    }

    void testDiagnostics()
    {
        namespace Rag = Sake::Rag;
        beginTest("Diagnostics");

        Sake::Tests::WordEmbedder embedder;
        Sake::Tests::WordReranker reranker;
        Rag::Engine engine(embedder, reranker);
        std::vector<Sake::Chunk> chunks;
        for(auto const* content : {"spectrogram window size samples", "spectrogram window size", "spectrogram window", "recipe eggs flour"})
        {
            auto const number = juce::String(chunks.size() + 1_z);
            chunks.push_back(Sake::Tests::createChunk("chunk-" + number, content, "Section", "Document " + number));
        }
        engine.setChunks(chunks);
        static auto const query = juce::String("spectrogram window size samples");
        auto const getStages = [&](Rag::SearchOptions const& options)
        {
            juce::StringArray stages;
            auto const diagnostics = engine.searchWithDiagnostics(query, options, [](Sake::Chunk const&)
                                                                  {
                                                                      return true;
                                                                  });
            for(auto const& diagnostic : diagnostics)
            {
                stages.add(Rag::toString(diagnostic.stage) + (diagnostic.rank > 0_z ? " " + juce::String(diagnostic.rank) : juce::String()));
            }
            return stages.joinIntoString(", ");
        };

        testCase("Accepted And Rejected By Max Chunks", [&]()
                 {
                     // The scores are 1, 0.75, and 0.5 for the first three chunks and 0 for the last one
                     expectEquals(getStages({.maxChunks = 2_z, .minScore = 0.1f, .maxDistance = 2.0f}), juce::String("accepted 1, accepted 2, beyond the maximum number of chunks, below the minimum score"));
                 });
        testCase("Rejected By Num Candidates", [&]()
                 {
                     expectEquals(getStages({.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f, .numCandidates = 1_z}), juce::String("accepted 1, not a candidate of the vector search, not a candidate of the vector search, not a candidate of the vector search"));
                 });
        testCase("Rejected By Max Distance", [&]()
                 {
                     expectEquals(getStages({.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = -1.0f}), juce::String("beyond the maximum distance, beyond the maximum distance, beyond the maximum distance, beyond the maximum distance"));
                 });
        testCase("Scores And Distances", [&]()
                 {
                     // The diagnostics cover the candidates of the vector search, and they are all scored even if
                     // they are rejected before the reranking (the four chunks are candidates)
                     auto const diagnostics = engine.searchWithDiagnostics(query, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = -1.0f}, nullptr);
                     expect(std::none_of(diagnostics.cbegin(), diagnostics.cend(), [](auto const& diagnostic)
                                         {
                                             return diagnostic.stage == Rag::Stage::accepted;
                                         }));
                     expectEquals(diagnostics.size(), 4_z);
                     if(diagnostics.size() != 4_z)
                     {
                         return;
                     }
                     auto const expectedScores = std::array<float, 4_z>{1.0f, 0.75f, 0.5f, 0.0f};
                     for(auto index = 0_z; index < expectedScores.size(); ++index)
                     {
                         expect(diagnostics.at(index).stage == Rag::Stage::rejectedByMaxDistance);
                         expectWithinAbsoluteError(diagnostics.at(index).score, expectedScores.at(index), 1e-6f);
                     }
                     expect(diagnostics.front().distance < diagnostics.back().distance);
                 });
        testCase("Selected Chunks", [&]()
                 {
                     // The selected chunks that are not candidates are also diagnosed and scored
                     auto const diagnostics = engine.searchWithDiagnostics(query, {.maxChunks = 10_z, .minScore = 0.0f, .maxDistance = 2.0f, .numCandidates = 1_z}, [](Sake::Chunk const& chunk)
                                                                           {
                                                                               return chunk.id == "chunk-3";
                                                                           });
                     juce::StringArray ids;
                     for(auto const& diagnostic : diagnostics)
                     {
                         ids.add(diagnostic.chunk.id);
                     }
                     expectEquals(ids.joinIntoString(" "), juce::String("chunk-1 chunk-3"));
                     if(diagnostics.size() == 2_z)
                     {
                         expect(diagnostics.at(0).stage == Rag::Stage::accepted);
                         expect(diagnostics.at(1).stage == Rag::Stage::rejectedByNumCandidates);
                         expectWithinAbsoluteError(diagnostics.at(1).score, 0.5f, 1e-6f);
                     }
                 });
        testCase("Same Results As Search", [&]()
                 {
                     static auto const options = Rag::SearchOptions{.maxChunks = 2_z, .minScore = 0.1f, .maxDistance = 2.0f};
                     auto const diagnostics = engine.searchWithDiagnostics(query, options, nullptr);
                     // The accepted chunks sorted by rank are the chunks returned by search
                     auto accepted = diagnostics;
                     std::erase_if(accepted, [](auto const& diagnostic)
                                   {
                                       return diagnostic.stage != Rag::Stage::accepted;
                                   });
                     std::sort(accepted.begin(), accepted.end(), [](auto const& lhs, auto const& rhs)
                               {
                                   return lhs.rank < rhs.rank;
                               });
                     juce::StringArray ids;
                     for(auto const& diagnostic : accepted)
                     {
                         ids.add(diagnostic.chunk.id);
                     }
                     expect(ids == Sake::Tests::getIds(engine.search(query, options)));
                     expectEquals(ids.joinIntoString(" "), juce::String("chunk-1 chunk-2"));
                 });
    }

    void testEvaluation()
    {
        namespace Evaluation = Sake::Evaluation;
        namespace Rag = Sake::Rag;
        beginTest("Evaluation");

        auto const collections = Sake::Collection::findCollections(Sake::Tests::getResourcesDirectory().getChildFile("repository"), 1200).value;
        Sake::Tests::WordEmbedder embedder;
        Sake::Tests::WordReranker reranker;
        Rag::Engine engine(embedder, reranker);
        engine.setChunks(Sake::Collection::getChunks(collections));
        static auto const options = Rag::SearchOptions{.maxChunks = 10_z, .minScore = 0.01f, .maxDistance = 2.0f, .numCandidates = 100_z};

        // With the test reranker, the score is the proportion of the words of the query found in the chunk
        static auto const query = juce::String("window size samples fourier transform resolution");
        auto const createQuery = [](juce::String const& text, std::vector<Evaluation::Reference> relevant, std::vector<Evaluation::Reference> notRelevant, size_t maxRank)
        {
            return Evaluation::Query{"partiels", text, std::move(relevant), std::move(notRelevant), maxRank};
        };
        // clang-format off
        std::vector<Evaluation::Query> const queries
        {
            // Ranked first
              createQuery(query, {{"partiels", "Spectrogram", "Window Size"}}, {}, 1_z)
            // Not returned: no word of the query is in the section (the score is below the minimum score)
            , createQuery(query, {{"partiels", "Spectrogram", "Color Map"}}, {}, 1_z)
            // Returned in another collection but after a non-relevant section
            , createQuery(query, {{"spectral-analysis", "Fourier Transform", "Time-frequency trade-off"}}, {{"partiels", "Spectrogram", "Window Size"}}, 5_z)
            // Negative query: no word of the query is in the documentation
            , createQuery("zebra giraffe", {}, {}, 5_z)
            // Invalid: the document does not exist
            , createQuery(query, {{"partiels", "Missing", {}}}, {}, 5_z)
        };
        // clang-format on
        auto const report = Evaluation::evaluate(engine, queries, options);

        testCase("Results", [&]()
                 {
                     expectEquals(report.results.size(), queries.size());
                     if(report.results.size() != queries.size())
                     {
                         return;
                     }
                     auto const& first = report.results.at(0);
                     expect(first.isSuccess && first.relevant.has_value() && first.relevant->rank == 1_z);

                     auto const& second = report.results.at(1);
                     expect(!second.isSuccess && second.isValid());
                     expect(second.relevant.has_value() && second.relevant->stage == Rag::Stage::rejectedByMinScore);

                     auto const& third = report.results.at(2);
                     expect(!third.isSuccess);
                     expect(third.relevant.has_value() && third.relevant->stage == Rag::Stage::accepted && third.relevant->rank > 1_z);
                     expect(third.notRelevant.has_value() && third.notRelevant->rank == 1_z);
                     if(third.relevant.has_value())
                     {
                         expectEquals(third.relevant->chunk.collection, juce::String("Spectral analysis"));
                     }

                     auto const& fourth = report.results.at(3);
                     expect(fourth.isNegative() && fourth.isSuccess && fourth.chunks.empty());

                     auto const& fifth = report.results.at(4);
                     expect(!fifth.isValid() && !fifth.isSuccess);
                     expect(fifth.errors.joinIntoString("\n").contains("Missing"), fifth.errors.joinIntoString("\n"));
                 });
        testCase("Metrics", [&]()
                 {
                     expectEquals(report.numPositive, 3_z);
                     expectEquals(report.numNegative, 1_z);
                     expectEquals(report.numInvalid, 1_z);
                     expectEquals(report.numSuccess, 2_z);
                     expectWithinAbsoluteError(report.hitAt1, 1.0f / 3.0f, 1e-6f);
                     expectWithinAbsoluteError(report.falsePositiveRate, 0.0f, 1e-6f);
                     if(report.results.size() == queries.size() && report.results.at(2).relevant.has_value())
                     {
                         auto const thirdRank = static_cast<float>(report.results.at(2).relevant->rank);
                         expectWithinAbsoluteError(report.meanReciprocalRank, (1.0f + 1.0f / thirdRank) / 3.0f, 1e-6f);
                         expectWithinAbsoluteError(report.hitAtMaxRank, thirdRank <= 5.0f ? 2.0f / 3.0f : 1.0f / 3.0f, 1e-6f);
                     }
                 });
        testCase("Other Candidates", [&]()
                 {
                     // A candidate ranked before the relevant section is not a non-relevant section if no reference
                     // designates it (the diagnostics cover all the candidates)
                     auto const other = Evaluation::evaluate(engine, {createQuery(query, {{"spectral-analysis", "Fourier Transform", "Time-frequency trade-off"}}, {}, 5_z)}, options);
                     expectEquals(other.results.size(), 1_z);
                     if(other.results.size() == 1_z)
                     {
                         auto const& result = other.results.front();
                         expect(result.isSuccess && !result.notRelevant.has_value());
                         expect(result.relevant.has_value() && result.relevant->rank > 1_z);
                     }
                 });
        testCase("Mistakes Of The Authors", [&]()
                 {
                     // clang-format off
                     std::vector<std::pair<Evaluation::Query, juce::String>> const invalidQueries
                     {
                           {createQuery(query, {{"partiels", "Spectrogram", "Window Size"}}, {}, 20_z), "exceeds the maximum number of results"}
                         , {createQuery("zebra giraffe", {}, {{"partiels", "Spectrogram", "Window Size"}}, 5_z), "cannot have non-relevant sections"}
                         , {createQuery(query, {{"partiels", "Spectrogram", {}}}, {{"partiels", "Spectrogram", "Window Size"}}, 5_z), "is both relevant and not relevant"}
                     };
                     // clang-format on
                     for(auto const& [invalidQuery, error] : invalidQueries)
                     {
                         auto const invalid = Evaluation::evaluate(engine, {invalidQuery}, options);
                         expect(invalid.results.size() == 1_z && !invalid.results.front().isValid() && !invalid.results.front().isSuccess);
                         expectEquals(invalid.numInvalid, 1_z);
                         if(!invalid.results.empty())
                         {
                             auto const errors = invalid.results.front().errors.joinIntoString("\n");
                             expect(errors.contains(error), errors);
                         }
                     }
                 });
        testCase("Reports", [&]()
                 {
                     auto const json = Evaluation::toJson(report);
                     expectEquals(static_cast<int>(json.at("summary").at("numSuccess").get<size_t>()), 2);
                     expectEquals(static_cast<int>(json.at("queries").size()), static_cast<int>(queries.size()));
                     expect(json.at("queries").at(1).at("relevant").at("stage").get<std::string>() == "below the minimum score");
                     expect(json.at("queries").at(3).at("relevant").is_null());

                     auto const markdown = Evaluation::toMarkdown(report);
                     expect(markdown.contains("| Successful queries | 2 / 4 valid queries |"), markdown);
                     expect(markdown.contains("| Pass | partiels | " + query + " | Spectrogram > Window Size | 1 |"), markdown);
                     // The references of another collection are prefixed with their collection
                     expect(markdown.contains("| spectral-analysis > Fourier Transform > Time-frequency trade-off |"), markdown);
                     expect(markdown.contains("## Failures"), markdown);
                     expect(markdown.contains("### Invalid: "), markdown);

                     expect(markdown.contains("Error: No chunk matches partiels > Missing ("), markdown);
                 });
    }
};

static EvaluationTest evaluationTest;

#endif
