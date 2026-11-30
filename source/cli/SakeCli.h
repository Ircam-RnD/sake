#pragma once

#include <SakeModels.h>

namespace Sake
{
    namespace Cli
    {
        //! @brief The function that loads the models of the search, eval, and serve commands
        using BackendsFactory = std::function<std::unique_ptr<Models::Backends>()>;

        //! @brief The options of the commands that the arguments do not define (the tests give their own)
        struct RunOptions
        {
            BackendsFactory createBackends = nullptr; //!< The function that loads the models (the default models of Sake if null)
            Rag::SearchOptions searchOptions;         //!< The options of the searches and of the evaluations (the default parameters of the retrieval)
        };

        //! @brief Runs the command line of Sake (sake-cli)
        //! @details The commands are:
        //! - search: searches the documentation of local directories and explains the ranking of the candidates.
        //! - eval: evaluates the judged queries (queries.json) of a repository or of a collection.
        //! - serve: runs the MCP server with the documentation of local directories, until it is interrupted.
        //! - models: shows the state of the default RAG models, or downloads them.
        //! - mcp: relays the MCP messages of a stdio client to the running server (stdio bridge).
        //! The results are written to the standard output (or to a file), the progress and the errors to the standard
        //! error output.
        //! @param arguments The arguments (without the name of the executable)
        //! @param runOptions The options of the commands that the arguments do not define (the tests give their test
        //! doubles of the models and permissive thresholds)
        //! @return The exit code: 0 on success, 1 if a command fails or if a judged query fails
        int run(juce::StringArray const& arguments, RunOptions const& runOptions = {});
    } // namespace Cli
} // namespace Sake
