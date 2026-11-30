#pragma once

#include "SakeCollection.h"
#include "SakeRag.h"

namespace Sake
{
    namespace Evaluation
    {
        //! @brief A reference to the chunks of a section (or of a whole document) in a judged query
        struct Reference
        {
            juce::String collection; //!< The identifier of the collection (the collection of the queries.json file by default)
            juce::String document;   //!< The name of the document
            juce::String section;    //!< The end of the heading path of the section (empty for the whole document)

            //! @brief Converts a reference to JSON
            friend void to_json(nlohmann::json& json, Reference const& reference);
            //! @brief Converts JSON to a reference (the fields that are not defined keep the values of the reference)
            friend void from_json(nlohmann::json const& json, Reference& reference);
        };

        //! @brief A judged query of a queries.json file
        struct Query
        {
            juce::String collection;            //!< The identifier of the collection of the queries.json file
            juce::String query;                 //!< The query, phrased as a user would
            std::vector<Reference> relevant;    //!< The sections that should be returned (empty for a negative query)
            std::vector<Reference> notRelevant; //!< The sections that should not be ranked before the relevant ones
            size_t maxRank = 5_z;               //!< The rank before which a relevant section must be returned

            //! @brief Converts a query to JSON (an item of a queries.json file, without the collection of the file)
            friend void to_json(nlohmann::json& json, Query const& query);
            //! @brief Converts an item of a queries.json file to a query (the fields that are not defined keep the
            //! values of the query)
            friend void from_json(nlohmann::json const& json, Query& query);
        };

        //! @brief Loads the judged queries of collections
        //! @details The collections without queries.json file are ignored.
        //! @param collections The collections
        //! @return The queries in the order of the collections, and the errors of the files that cannot be parsed
        Outcome<std::vector<Query>> loadQueries(std::vector<Collection> const& collections);

        //! @brief The result of a judged query
        struct QueryResult
        {
            Query query;                                //!< The query
            juce::StringArray errors;                   //!< The errors that make the query invalid (for instance a reference that matches no chunk), in English like the reports
            std::vector<Rag::Result> chunks;            //!< The chunks returned by the search
            std::optional<Rag::Diagnostic> relevant;    //!< The best relevant chunk (the best ranked, or the closest to be returned)
            std::optional<Rag::Diagnostic> notRelevant; //!< The best ranked non-relevant chunk returned by the search
            bool isSuccess = false;                     //!< Whether the query succeeds

            //! @brief Whether the query is valid (it has no error)
            bool isValid() const;
            //! @brief Whether the query is negative (no section is relevant)
            bool isNegative() const;
        };

        //! @brief The report of an evaluation
        struct Report
        {
            juce::String name;                //!< The name of the evaluated documentation (for instance the title of a collection), set by the caller
            Rag::SearchOptions options;       //!< The options of the searches
            std::vector<QueryResult> results; //!< The results of the queries
            size_t numPositive = 0_z;         //!< The number of valid queries with relevant sections
            size_t numNegative = 0_z;         //!< The number of valid queries without relevant section
            size_t numInvalid = 0_z;          //!< The number of invalid queries (ignored by the metrics)
            size_t numSuccess = 0_z;          //!< The number of successful queries (the invalid queries never succeed)
            float hitAt1 = 0.0f;              //!< The proportion of positive queries whose first result is relevant (Hit@1)
            float hitAt3 = 0.0f;              //!< The proportion of positive queries with a relevant section in the first 3 results (Hit@3)
            float hitAtMaxRank = 0.0f;        //!< The proportion of positive queries with a relevant section ranked at or before their maximum rank
            float meanReciprocalRank = 0.0f;  //!< The mean of the inverse of the rank of the first relevant section (0 if not returned)
            float falsePositiveRate = 0.0f;   //!< The proportion of negative queries that return at least one chunk

            //! @brief Gets the number of valid queries
            size_t getNumValid() const;
        };

        //! @brief Evaluates judged queries
        //! @details The engine must index the chunks of the collections of the queries (see Collection::getChunks):
        //! the references match the chunks by their URI (the collection and the document) and their section. A query
        //! is invalid (and ignored by the metrics) if a reference matches no chunk, if its maximum rank exceeds the
        //! maximum number of chunks of the search, if a chunk is both relevant and not relevant, or if a negative query
        //! has non-relevant sections.
        //! @param engine The engine
        //! @param queries The queries
        //! @param options The options of the searches (the default parameters of the retrieval, see Rag)
        //! @return The report
        //! @throws Error if a backend of the engine fails
        Report evaluate(Rag::Engine& engine, std::vector<Query> const& queries, Rag::SearchOptions const& options);

        //! @brief Converts a report to JSON
        nlohmann::json toJson(Report const& report);

        //! @brief Converts a report to Markdown (a summary, a table of the queries, and the details of the failures)
        juce::String toMarkdown(Report const& report);

    } // namespace Evaluation
} // namespace Sake
