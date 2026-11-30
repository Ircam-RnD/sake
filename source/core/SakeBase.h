#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

JUCE_BEGIN_IGNORE_WARNINGS_MSVC(4100 4127 4244 4245 4267 4305 4456 4457 4505 4701)
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wunused-parameter", "-Wunused-function", "-Wextra-semi", "-Wshadow", "-Wshadow-field-in-constructor", "-Wsign-conversion", "-Wshorten-64-to-32", "-Wimplicit-int-float-conversion", "-Wimplicit-int-conversion", "-Wfloat-conversion", "-Wconditional-uninitialized", "-Wcast-align", "-Winconsistent-missing-destructor-override", "-Wswitch-enum", "-Wzero-as-null-pointer-constant", "-Wmissing-noreturn")
#include <nlohmann/json.hpp>
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
JUCE_END_IGNORE_WARNINGS_MSVC

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

//! @brief Creates a size_t literal (for instance 2_z)
constexpr std::size_t operator""_z(unsigned long long n)
{
    return static_cast<std::size_t>(n);
}

namespace Sake
{
    //! @brief Gets the version of Sake
    juce::String getVersion();

    //! @brief The exception thrown by the core of Sake when an operation fails
    //! @details The type distinguishes the errors of Sake, whose messages are written for the user, from the other
    //! exceptions (for instance std::bad_alloc), which are internal errors. The message is meant for the user: the core translates it when the error is created (with
    //! juce::translate and uppercase placeholders replaced afterwards, for instance FLNAME), so that it is in the
    //! language of the user interface. The command line does not load translations, so its messages are in English.
    class Error
    : public std::runtime_error
    {
    public:
        //! @brief Creates an error
        //! @details The message is returned by what() in UTF-8 (use juce::String::fromUTF8 to get a juce::String).
        //! @param message The message (already translated)
        explicit Error(juce::String const& message);
    };

    //! @brief The result of an operation that processes several parts and ignores the parts that fail
    //! @details The operations that fail as a whole throw an Error. The operations that process several parts (for
    //! instance the collections of a repository) return the result of the parts that succeed with the messages of the
    //! parts that fail (already translated), so that a part does not prevent the others from being used.
    template <typename T>
    struct Outcome
    {
        T value;                  //!< The result of the parts that succeed
        juce::StringArray errors; //!< The messages of the parts that fail
    };

    //! @brief Gets the directory where Sake stores its data
    //! @details ~/Library/Application Support/Sake on macOS, %APPDATA%\\Sake on Windows, and ~/.config/Sake on Linux.
    juce::File getDataDirectory();
} // namespace Sake

//! @brief Converts a juce::String to and from JSON (as a UTF-8 string)
NLOHMANN_JSON_NAMESPACE_BEGIN
template <>
struct adl_serializer<juce::String>
{
    static void to_json(json& j, juce::String const& value)
    {
        j = value.toStdString();
    }

    static void from_json(json const& j, juce::String& value)
    {
        value = juce::String::fromUTF8(j.get<std::string>().c_str());
    }
};
NLOHMANN_JSON_NAMESPACE_END
