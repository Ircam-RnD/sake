#pragma once

#include "SakeBase.h"

namespace Sake
{
    //! @brief A child process whose standard input and output are pipes, exchanging lines (for instance the messages of
    //! the stdio transport of MCP)
    //! @details The standard error of the process is discarded. The lines of the standard output are read on a
    //! background thread, so that a process never blocks on a full pipe. The process is stopped when the object is
    //! deleted (its standard input is closed, then it is terminated if it does not stop). The methods are thread-safe.
    class Process final
    {
    public:
        //! @brief Starts a process
        //! @param command The executable (a path, or a name found in the PATH)
        //! @param arguments The arguments
        //! @param environment The variables of the environment added to the environment of the application
        //! @throws Error if the process cannot be started
        Process(juce::String const& command, juce::StringArray const& arguments, std::map<juce::String, juce::String> const& environment);
        //! @brief Stops the process
        //! @details The destructor is defined in the implementation file, where the private implementation is
        //! complete, since std::unique_ptr cannot delete an incomplete type.
        ~Process();

        //! @brief Whether the process is running
        bool isRunning() const;
        //! @brief Writes a line (a newline is added) on the standard input of the process
        //! @throws Error if the line cannot be written (for instance if the process has stopped)
        void writeLine(std::string const& line);
        //! @brief Reads a line of the standard output of the process (without the newline)
        //! @param timeoutMs The maximum duration to wait for a line
        //! @return The line, or nothing if no line is received before the timeout or if the output is closed
        std::optional<std::string> readLine(int timeoutMs);
        //! @brief Whether the standard output is closed and all its lines have been read
        bool isOutputClosed() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;

        JUCE_DECLARE_NON_COPYABLE(Process)
    };
} // namespace Sake
