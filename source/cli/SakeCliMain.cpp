#include "SakeCli.h"

#if JUCE_WINDOWS
// The macros min and max of windows.h replace std::min and std::max
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// shellapi.h needs the types of windows.h (this comment keeps the order of the includes)
#include <shellapi.h>
#endif

namespace
{
    // Gets the arguments of the command line (without the name of the executable) decoded as Unicode, so that the
    // queries can contain non-ASCII characters (the arguments are UTF-8 on macOS and Linux, and are read as UTF-16 on
    // Windows where the arguments of main use the code page of the system)
    juce::StringArray getArguments([[maybe_unused]] int argc, [[maybe_unused]] char* argv[])
    {
        juce::StringArray arguments;
#if JUCE_WINDOWS
        auto numArguments = 0;
        if(auto* const wideArguments = CommandLineToArgvW(GetCommandLineW(), &numArguments))
        {
            for(auto index = 1; index < numArguments; ++index)
            {
                arguments.add(juce::String(wideArguments[index]));
            }
            LocalFree(wideArguments);
        }
#else
        for(auto index = 1; index < argc; ++index)
        {
            arguments.add(juce::String::fromUTF8(argv[index]));
        }
#endif
        return arguments;
    }
} // namespace

int main(int argc, char* argv[])
{
    return Sake::Cli::run(getArguments(argc, argv));
}
