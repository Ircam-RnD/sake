#include "SakeProcess.h"

#if JUCE_WINDOWS
// The macros min and max of windows.h replace std::min and std::max
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

// The pipes of the process, the thread that reads its standard output, and the lines received
struct Sake::Process::Impl
{
#if JUCE_WINDOWS
    HANDLE process = nullptr;
    HANDLE input = nullptr;
    HANDLE output = nullptr;
#else
    pid_t pid = -1;
    int input = -1;
    int output = -1;
    // The pipe that stops the reader: closing the output does not interrupt a read on Linux
    int wake[2] = {-1, -1};
    mutable std::mutex waitMutex;
    mutable bool hasExited = false;

    ~Impl()
    {
        for(auto const descriptor : wake)
        {
            if(descriptor >= 0)
            {
                close(descriptor);
            }
        }
    }
#endif
    std::thread reader;
    std::mutex writeMutex;
    mutable std::mutex mutex;
    std::condition_variable condition;
    std::deque<std::string> lines;
    bool isClosed = false;

    // Reads the standard output and splits it into lines (on the thread of the reader)
    void read()
    {
        std::string buffer;
        char data[4096];
        while(true)
        {
#if JUCE_WINDOWS
            DWORD numBytes = 0;
            if(!ReadFile(output, data, static_cast<DWORD>(sizeof(data)), &numBytes, nullptr) || numBytes == 0)
            {
                break;
            }
#else
            // The reader stops when the pipe of the wake-up is written, even if the output stays open (a child of the
            // process that inherited it)
            std::array<pollfd, 2> descriptors{{{output, POLLIN, 0}, {wake[0], POLLIN, 0}}};
            if(poll(descriptors.data(), static_cast<nfds_t>(descriptors.size()), -1) < 0)
            {
                if(errno == EINTR)
                {
                    continue;
                }
                break;
            }
            if(descriptors[1].revents != 0)
            {
                break;
            }
            auto const numBytes = ::read(output, data, sizeof(data));
            if(numBytes < 0 && errno == EINTR)
            {
                continue;
            }
            if(numBytes <= 0)
            {
                break;
            }
#endif
            buffer.append(data, static_cast<size_t>(numBytes));
            std::vector<std::string> received;
            size_t position = 0;
            while(true)
            {
                auto const end = buffer.find('\n', position);
                if(end == std::string::npos)
                {
                    break;
                }
                auto line = buffer.substr(position, end - position);
                if(!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                received.push_back(std::move(line));
                position = end + 1;
            }
            buffer.erase(0, position);
            if(!received.empty())
            {
                std::lock_guard<std::mutex> lock(mutex);
                lines.insert(lines.end(), std::make_move_iterator(received.begin()), std::make_move_iterator(received.end()));
                condition.notify_all();
            }
        }
        std::lock_guard<std::mutex> lock(mutex);
        if(!buffer.empty())
        {
            lines.push_back(buffer);
        }
        isClosed = true;
        condition.notify_all();
    }

#if !JUCE_WINDOWS
    // Whether the process has exited (the process is reaped once)
    bool checkExited(bool shouldWait) const
    {
        std::lock_guard<std::mutex> lock(waitMutex);
        if(hasExited || pid <= 0)
        {
            return true;
        }
        int status = 0;
        auto const result = waitpid(pid, &status, shouldWait ? 0 : WNOHANG);
        hasExited = result == pid || (result < 0 && errno != EINTR);
        return hasExited;
    }
#endif
};

namespace
{
#if JUCE_WINDOWS
    // Quotes an argument of a command line (the rules of CommandLineToArgvW)
    std::wstring quoteArgument(std::wstring const& argument)
    {
        if(!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
        {
            return argument;
        }
        std::wstring quoted = L"\"";
        for(auto it = argument.begin();; ++it)
        {
            auto numBackslashes = 0u;
            while(it != argument.end() && *it == L'\\')
            {
                ++it;
                ++numBackslashes;
            }
            if(it == argument.end())
            {
                quoted.append(numBackslashes * 2u, L'\\');
                break;
            }
            if(*it == L'"')
            {
                quoted.append(numBackslashes * 2u + 1u, L'\\');
                quoted.push_back(*it);
            }
            else
            {
                quoted.append(numBackslashes, L'\\');
                quoted.push_back(*it);
            }
        }
        quoted.push_back(L'"');
        return quoted;
    }
#endif
} // namespace

Sake::Process::Process(juce::String const& command, juce::StringArray const& arguments, std::map<juce::String, juce::String> const& environment)
: mImpl(std::make_unique<Impl>())
{
    auto const error = [&](juce::String const& reason)
    {
        return Error(juce::translate("The process CMD cannot be started: MESSAGE").replace("CMD", command).replace("MESSAGE", reason));
    };
#if JUCE_WINDOWS
    SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE childInput = nullptr;
    HANDLE childOutput = nullptr;
    if(!CreatePipe(&childInput, &mImpl->input, &attributes, 0))
    {
        throw error(juce::translate("the pipes cannot be created."));
    }
    if(!CreatePipe(&mImpl->output, &childOutput, &attributes, 0))
    {
        CloseHandle(childInput);
        CloseHandle(mImpl->input);
        throw error(juce::translate("the pipes cannot be created."));
    }
    // The ends of the pipes of the application are not inherited by the process
    SetHandleInformation(mImpl->input, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(mImpl->output, HANDLE_FLAG_INHERIT, 0);
    auto const nullDevice = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &attributes, OPEN_EXISTING, 0, nullptr);

    std::wstring commandLine = quoteArgument(command.toWideCharPointer());
    for(auto const& argument : arguments)
    {
        commandLine += L" " + quoteArgument(argument.toWideCharPointer());
    }

    // The environment of the application with the variables of the process
    std::map<std::wstring, std::wstring> variables;
    if(auto* strings = GetEnvironmentStringsW())
    {
        for(auto* entry = strings; *entry != L'\0'; entry += wcslen(entry) + 1)
        {
            std::wstring const text(entry);
            auto const separator = text.find(L'=', 1);
            if(separator != std::wstring::npos)
            {
                variables[text.substr(0, separator)] = text.substr(separator + 1);
            }
        }
        FreeEnvironmentStringsW(strings);
    }
    for(auto const& [name, value] : environment)
    {
        variables[name.toWideCharPointer()] = value.toWideCharPointer();
    }
    std::wstring block;
    for(auto const& [name, value] : variables)
    {
        block += name + L"=" + value;
        block.push_back(L'\0');
    }
    block.push_back(L'\0');

    // Only the pipes and the null device are inherited, not the other inheritable handles of the application (for
    // instance its standard output, which a child of the process that outlives it would keep open)
    std::vector<HANDLE> inheritedHandles{childInput, childOutput};
    if(nullDevice != INVALID_HANDLE_VALUE)
    {
        inheritedHandles.push_back(nullDevice);
    }
    SIZE_T attributeListSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeListSize);
    std::vector<char> attributeListData(attributeListSize);
    auto* const attributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeListData.data());
    auto const hasAttributeList = InitializeProcThreadAttributeList(attributeList, 1, 0, &attributeListSize) != FALSE;
    auto const hasHandleList = hasAttributeList && UpdateProcThreadAttribute(attributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inheritedHandles.data(), inheritedHandles.size() * sizeof(HANDLE), nullptr, nullptr) != FALSE;

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = childInput;
    startup.StartupInfo.hStdOutput = childOutput;
    startup.StartupInfo.hStdError = nullDevice;
    startup.lpAttributeList = attributeList;
    PROCESS_INFORMATION information{};
    auto const isStarted = hasHandleList && CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, block.data(), nullptr, &startup.StartupInfo, &information);
    if(hasAttributeList)
    {
        DeleteProcThreadAttributeList(attributeList);
    }
    CloseHandle(childInput);
    CloseHandle(childOutput);
    if(nullDevice != INVALID_HANDLE_VALUE)
    {
        CloseHandle(nullDevice);
    }
    if(!isStarted)
    {
        CloseHandle(mImpl->input);
        CloseHandle(mImpl->output);
        throw error(juce::translate("the executable cannot be found or launched."));
    }
    CloseHandle(information.hThread);
    mImpl->process = information.hProcess;
#else
    // Writing to a process that has stopped must fail rather than terminate the application
    static std::once_flag ignorePipeSignal;
    std::call_once(ignorePipeSignal, []()
                   {
                       std::signal(SIGPIPE, SIG_IGN);
                   });
    if(pipe(mImpl->wake) != 0)
    {
        throw error(juce::translate("the pipes cannot be created."));
    }
    fcntl(mImpl->wake[0], F_SETFD, FD_CLOEXEC);
    fcntl(mImpl->wake[1], F_SETFD, FD_CLOEXEC);
    int inputPipe[2];
    int outputPipe[2];
    if(pipe(inputPipe) != 0)
    {
        throw error(juce::translate("the pipes cannot be created."));
    }
    if(pipe(outputPipe) != 0)
    {
        close(inputPipe[0]);
        close(inputPipe[1]);
        throw error(juce::translate("the pipes cannot be created."));
    }
    // The ends of the pipes of the application are not inherited by the process
    fcntl(inputPipe[1], F_SETFD, FD_CLOEXEC);
    fcntl(outputPipe[0], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, inputPipe[0], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, outputPipe[1], STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&actions, inputPipe[0]);
    posix_spawn_file_actions_addclose(&actions, outputPipe[1]);

    std::vector<std::string> argumentStrings{command.toStdString()};
    for(auto const& argument : arguments)
    {
        argumentStrings.push_back(argument.toStdString());
    }
    std::vector<char*> argumentPointers;
    for(auto& argument : argumentStrings)
    {
        argumentPointers.push_back(argument.data());
    }
    argumentPointers.push_back(nullptr);

    // The environment of the application with the variables of the process
    std::map<std::string, std::string> variables;
    for(auto** entry = environ; entry != nullptr && *entry != nullptr; ++entry)
    {
        std::string const text(*entry);
        auto const separator = text.find('=');
        if(separator != std::string::npos)
        {
            variables[text.substr(0, separator)] = text.substr(separator + 1);
        }
    }
    for(auto const& [name, value] : environment)
    {
        variables[name.toStdString()] = value.toStdString();
    }
    std::vector<std::string> environmentStrings;
    for(auto const& [name, value] : variables)
    {
        environmentStrings.push_back(name + "=" + value);
    }
    std::vector<char*> environmentPointers;
    for(auto& variable : environmentStrings)
    {
        environmentPointers.push_back(variable.data());
    }
    environmentPointers.push_back(nullptr);

    auto const isPath = command.containsChar('/');
    auto const result = isPath ? posix_spawn(&mImpl->pid, argumentStrings.front().c_str(), &actions, nullptr, argumentPointers.data(), environmentPointers.data()) : posix_spawnp(&mImpl->pid, argumentStrings.front().c_str(), &actions, nullptr, argumentPointers.data(), environmentPointers.data());
    posix_spawn_file_actions_destroy(&actions);
    close(inputPipe[0]);
    close(outputPipe[1]);
    if(result != 0)
    {
        close(inputPipe[1]);
        close(outputPipe[0]);
        mImpl->pid = -1;
        throw error(juce::String::fromUTF8(std::strerror(result)));
    }
    mImpl->input = inputPipe[1];
    mImpl->output = outputPipe[0];
#endif
    mImpl->reader = std::thread([impl = mImpl.get()]()
                                {
                                    impl->read();
                                });
}

// Defined here, where Impl is complete
Sake::Process::~Process()
{
    // The standard input is closed so that the process can stop by itself, then it is terminated
#if JUCE_WINDOWS
    {
        std::lock_guard<std::mutex> lock(mImpl->writeMutex);
        CloseHandle(mImpl->input);
        mImpl->input = nullptr;
    }
    if(WaitForSingleObject(mImpl->process, 1000) != WAIT_OBJECT_0)
    {
        TerminateProcess(mImpl->process, 1);
        WaitForSingleObject(mImpl->process, 5000);
    }
    CloseHandle(mImpl->process);
    // The output is closed by the end of the process (and its children that inherited it)
    CancelSynchronousIo(mImpl->reader.native_handle());
    mImpl->reader.join();
    CloseHandle(mImpl->output);
#else
    {
        std::lock_guard<std::mutex> lock(mImpl->writeMutex);
        close(mImpl->input);
        mImpl->input = -1;
    }
    for(auto i = 0; i < 20 && !mImpl->checkExited(false); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if(!mImpl->checkExited(false))
    {
        kill(mImpl->pid, SIGTERM);
        for(auto i = 0; i < 40 && !mImpl->checkExited(false); ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if(!mImpl->checkExited(false))
        {
            kill(mImpl->pid, SIGKILL);
            mImpl->checkExited(true);
        }
    }
    // The output is closed by the end of the process, unless one of its children inherited it: the reader is then woken
    // up, so that it stops
    {
        std::unique_lock<std::mutex> lock(mImpl->mutex);
        if(!mImpl->condition.wait_for(lock, std::chrono::milliseconds(500), [this]()
                                      {
                                          return mImpl->isClosed;
                                      }))
        {
            lock.unlock();
            char const signal = 0;
            while(::write(mImpl->wake[1], &signal, 1) < 0 && errno == EINTR)
            {
            }
        }
    }
    mImpl->reader.join();
    close(mImpl->output);
#endif
}

bool Sake::Process::isRunning() const
{
#if JUCE_WINDOWS
    return WaitForSingleObject(mImpl->process, 0) == WAIT_TIMEOUT;
#else
    return !mImpl->checkExited(false);
#endif
}

void Sake::Process::writeLine(std::string const& line)
{
    auto const data = line + "\n";
    std::lock_guard<std::mutex> lock(mImpl->writeMutex);
    size_t position = 0;
    while(position < data.size())
    {
#if JUCE_WINDOWS
        DWORD numBytes = 0;
        if(mImpl->input == nullptr || !WriteFile(mImpl->input, data.data() + position, static_cast<DWORD>(data.size() - position), &numBytes, nullptr))
        {
            throw Error(juce::translate("The message cannot be sent to the process: it has stopped."));
        }
#else
        auto const numBytes = mImpl->input < 0 ? -1 : ::write(mImpl->input, data.data() + position, data.size() - position);
        if(numBytes < 0 && errno == EINTR)
        {
            continue;
        }
        if(numBytes <= 0)
        {
            throw Error(juce::translate("The message cannot be sent to the process: it has stopped."));
        }
#endif
        position += static_cast<size_t>(numBytes);
    }
}

std::optional<std::string> Sake::Process::readLine(int timeoutMs)
{
    std::unique_lock<std::mutex> lock(mImpl->mutex);
    mImpl->condition.wait_for(lock, std::chrono::milliseconds(std::max(timeoutMs, 0)), [this]()
                              {
                                  return !mImpl->lines.empty() || mImpl->isClosed;
                              });
    if(mImpl->lines.empty())
    {
        return std::nullopt;
    }
    auto line = std::move(mImpl->lines.front());
    mImpl->lines.pop_front();
    return line;
}

bool Sake::Process::isOutputClosed() const
{
    std::lock_guard<std::mutex> lock(mImpl->mutex);
    return mImpl->isClosed && mImpl->lines.empty();
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class ProcessTest
: public juce::UnitTest
{
public:
    ProcessTest()
    : juce::UnitTest("Process", "Process")
    {
    }

    ~ProcessTest() override = default;

    void runTest() override
    {
        beginTest("Process");

        testCase("Lines", [&]()
                 {
#if JUCE_WINDOWS
                     Sake::Process process("cmd.exe", {"/c", "echo first&echo second&echo %SAKE_TEST_VARIABLE%"}, {{"SAKE_TEST_VARIABLE", "variable"}});
#else
                     Sake::Process process("/bin/sh", {"-c", "echo first; echo second; echo \"$SAKE_TEST_VARIABLE\""}, {{"SAKE_TEST_VARIABLE", "variable"}});
#endif
                     expectEquals(juce::String(process.readLine(5000).value_or("")).trim(), juce::String("first"));
                     expectEquals(juce::String(process.readLine(5000).value_or("")).trim(), juce::String("second"));
                     expectEquals(juce::String(process.readLine(5000).value_or("")).trim(), juce::String("variable"));
                     expect(!process.readLine(5000).has_value());
                     expect(process.isOutputClosed());
                 });
#if !JUCE_WINDOWS
        testCase("Exchange", [&]()
                 {
                     // A shell that echoes its lines (and writes on its standard error, which is discarded)
                     Sake::Process process("/bin/sh", {"-c", "while IFS= read -r line; do echo \"$line\"; echo \"$SAKE_TEST_VARIABLE\" >&2; done"}, {{"SAKE_TEST_VARIABLE", "error output"}});
                     expect(process.isRunning());
                     for(auto const* text : {"{\"jsonrpc\": \"2.0\", \"id\": 1}", "second line", ""})
                     {
                         process.writeLine(text);
                         expectEquals(juce::String(process.readLine(5000).value_or("<none>")), juce::String(text));
                     }
                     // No line is received before the timeout
                     expect(!process.readLine(100).has_value());
                 });
#endif
        testCase("Stopped Process", [&]()
                 {
#if JUCE_WINDOWS
                     Sake::Process process("cmd.exe", {"/c", "exit 0"}, {});
#else
                     Sake::Process process("/bin/sh", {"-c", "exit 0"}, {});
#endif
                     expect(!process.readLine(5000).has_value());
                     for(auto i = 0; i < 100 && process.isRunning(); ++i)
                     {
                         std::this_thread::sleep_for(std::chrono::milliseconds(20));
                     }
                     expect(!process.isRunning());
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           // The pipe can accept a first line before it reports that it is broken
                                                                           for(auto i = 0; i < 10; ++i)
                                                                           {
                                                                               process.writeLine("line");
                                                                           }
                                                                       });
                     expect(message.contains("has stopped"), message);
                 });
        testCase("Missing Executable", [&]()
                 {
                     auto const message = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           Sake::Process process("/missing/executable", {}, {});
                                                                       });
                     expect(message.contains("cannot be started"), message);
                 });
        testCase("Process That Does Not Stop", [&]()
                 {
                     // The process is terminated when it does not stop once its standard input is closed
                     auto const start = juce::Time::getMillisecondCounter();
                     {
#if JUCE_WINDOWS
                         Sake::Process process("cmd.exe", {"/c", "ping -n 30 127.0.0.1 > NUL"}, {});
#else
                         Sake::Process process("/bin/sh", {"-c", "trap '' HUP; sleep 30"}, {});
#endif
                         expect(process.isRunning());
                     }
                     expect(juce::Time::getMillisecondCounter() - start < 10000u);
                 });
    }
};

static ProcessTest processTest;

#endif
