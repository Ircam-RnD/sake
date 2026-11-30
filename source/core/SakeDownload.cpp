#include "SakeDownload.h"

namespace
{
    // The result of an attempt of download: the error (empty on success) and whether a new attempt can succeed
    struct Attempt
    {
        juce::String error;
        bool canRetry = false;
    };

    // Gets the first byte position of the HTTP header "Content-Range: bytes first-last/total" (or -1)
    juce::int64 getContentRangeStart(juce::StringPairArray const& responseHeaders)
    {
        auto const contentRange = responseHeaders.getValue("Content-Range", {}).trim();
        if(!contentRange.startsWithIgnoreCase("bytes"))
        {
            return -1;
        }
        auto const range = contentRange.fromFirstOccurrenceOf("bytes", false, true).trim();
        if(range.isEmpty() || !juce::CharacterFunctions::isDigit(range[0]))
        {
            return -1;
        }
        return range.upToFirstOccurrenceOf("-", false, false).getLargeIntValue();
    }

    juce::String getAbortMessage(juce::URL const& url)
    {
        return juce::translate("The download of URLPATH has been aborted.").replace("URLPATH", url.toString(true));
    }

    juce::String getStatusMessage(juce::URL const& url, int statusCode)
    {
        return juce::translate("The download of URLPATH failed with the HTTP status STATUS.").replace("URLPATH", url.toString(true)).replace("STATUS", juce::String(statusCode));
    }

    juce::String getIncompleteMessage(juce::URL const& url)
    {
        return juce::translate("The download of URLPATH is incomplete.").replace("URLPATH", url.toString(true));
    }

    juce::String getWriteMessage(juce::File const& file)
    {
        return juce::translate("The file FLNAME cannot be written.").replace("FLNAME", file.getFullPathName());
    }

    // Downloads a URL into the temporary file, and resumes the download if the temporary file is not empty (ported
    // from the downloader of Partiels)
    Attempt downloadAttempt(juce::URL const& url, juce::File const& temporaryFile, std::function<bool()> const& shouldAbort, Sake::Download::ProgressCallback const& progress)
    {
        // The timeout is also used as the maximum duration without receiving data on some platforms
        static auto constexpr connectionTimeoutMs = 20000;
        // A large buffer limits the number of reads (and the copies of the internal buffer of the stream on macOS)
        static auto constexpr bufferSize = 4 * 1024 * 1024;

        auto const isAborted = [&]()
        {
            return shouldAbort != nullptr && shouldAbort();
        };
        auto const initialOffset = temporaryFile.existsAsFile() ? temporaryFile.getSize() : juce::int64(0);
        auto statusCode = 0;
        juce::StringPairArray responseHeaders;
        auto const extraHeaders = initialOffset > 0 ? "Range: bytes=" + juce::String(initialOffset) + "-" : juce::String();
        auto const options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                                 .withConnectionTimeoutMs(connectionTimeoutMs)
                                 .withExtraHeaders(extraHeaders)
                                 .withStatusCode(&statusCode)
                                 .withResponseHeaders(&responseHeaders)
                                 .withProgressCallback([&](int, int)
                                                       {
                                                           return !isAborted();
                                                       });
        auto stream = url.createInputStream(options);
        if(isAborted())
        {
            return {getAbortMessage(url), false};
        }
        if(stream == nullptr)
        {
            return {juce::translate("The download of URLPATH cannot be started.").replace("URLPATH", url.toString(true)), true};
        }
        if(statusCode == 416 && initialOffset > 0)
        {
            // The range cannot be satisfied (the remote file has probably changed): the download restarts from scratch
            temporaryFile.deleteFile();
            return {getStatusMessage(url, statusCode), true};
        }
        if(statusCode < 200 || statusCode >= 300)
        {
            auto const canRetry = statusCode == 0 || statusCode == 408 || statusCode == 429 || statusCode >= 500;
            return {getStatusMessage(url, statusCode), canRetry};
        }

        // The download is resumed only if the server returns the expected range, otherwise it restarts from scratch
        auto const isResumed = initialOffset > 0 && statusCode == 206 && getContentRangeStart(responseHeaders) == initialOffset;
        if(statusCode == 206 && !isResumed)
        {
            temporaryFile.deleteFile();
            return {getIncompleteMessage(url), true};
        }
        auto position = isResumed ? initialOffset : juce::int64(0);
        auto const contentLength = stream->getTotalLength();
        auto const totalLength = contentLength >= 0 ? position + contentLength : juce::int64(-1);

        juce::FileOutputStream outputStream(temporaryFile);
        if(!outputStream.openedOk())
        {
            return {getWriteMessage(temporaryFile), false};
        }
        if(!isResumed && (!outputStream.setPosition(0) || outputStream.truncate().failed()))
        {
            return {getWriteMessage(temporaryFile), false};
        }
        if(progress != nullptr)
        {
            progress(position, totalLength);
        }

        std::vector<char> buffer(static_cast<size_t>(bufferSize));
        while(!stream->isExhausted())
        {
            if(isAborted())
            {
                return {getAbortMessage(url), false};
            }
            auto const numBytesRead = stream->read(buffer.data(), bufferSize);
            if(numBytesRead < 0)
            {
                return {getIncompleteMessage(url), true};
            }
            if(numBytesRead == 0)
            {
                break;
            }
            if(!outputStream.write(buffer.data(), static_cast<size_t>(numBytesRead)))
            {
                return {getWriteMessage(temporaryFile), false};
            }
            position += numBytesRead;
            if(progress != nullptr)
            {
                progress(position, totalLength);
            }
        }
        outputStream.flush();
        if(outputStream.getStatus().failed())
        {
            return {getWriteMessage(temporaryFile), false};
        }
        if(isAborted())
        {
            return {getAbortMessage(url), false};
        }
        // A network error during the transfer can end the stream prematurely without any error
        if(totalLength > 0 && position != totalLength)
        {
            return {getIncompleteMessage(url), true};
        }
        return {};
    }

    // Downloads a file with a number of attempts and a delay before the first new attempt (doubled at each new attempt)
    void download(juce::URL const& url, juce::File const& file, std::function<bool()> const& shouldAbort, Sake::Download::ProgressCallback const& progress, int maxNumAttempts, int initialRetryDelayMs)
    {
        if(!url.isWellFormed())
        {
            throw Sake::Error(juce::translate("The URL URLPATH is not valid.").replace("URLPATH", url.toString(true)));
        }
        if(file.existsAsFile())
        {
            return;
        }
        auto const directory = file.getParentDirectory();
        auto const directoryResult = directory.createDirectory();
        if(directoryResult.failed() && !directory.isDirectory())
        {
            throw Sake::Error(juce::translate("The directory DIRNAME cannot be created: ERRSTR").replace("DIRNAME", directory.getFullPathName()).replace("ERRSTR", directoryResult.getErrorMessage()));
        }

        auto const isAborted = [&]()
        {
            return shouldAbort != nullptr && shouldAbort();
        };
        auto const temporaryFile = Sake::Download::getTemporaryFile(file);
        Attempt attempt;
        auto retryDelayMs = initialRetryDelayMs;
        for(auto index = 0; index < maxNumAttempts && !isAborted(); ++index)
        {
            if(index > 0)
            {
                // The network can be temporarily unavailable
                auto const endTime = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(retryDelayMs);
                while(!isAborted() && juce::Time::getMillisecondCounter() < endTime)
                {
                    juce::Thread::sleep(std::min(retryDelayMs, 100));
                }
                retryDelayMs *= 2;
                if(isAborted())
                {
                    break;
                }
            }
            attempt = downloadAttempt(url, temporaryFile, shouldAbort, progress);
            if(attempt.error.isEmpty() || !attempt.canRetry)
            {
                break;
            }
        }
        if(isAborted())
        {
            temporaryFile.deleteFile();
            throw Sake::Error(getAbortMessage(url));
        }
        if(attempt.error.isNotEmpty())
        {
            throw Sake::Error(attempt.error);
        }
        if(!temporaryFile.moveFileTo(file))
        {
            throw Sake::Error(getWriteMessage(file));
        }
    }
} // namespace

juce::File Sake::Download::getTemporaryFile(juce::File const& file)
{
    return file.getSiblingFile(file.getFileName() + ".part");
}

void Sake::Download::downloadFile(juce::URL const& url, juce::File const& file, std::function<bool()> const& shouldAbort, ProgressCallback const& progress)
{
    download(url, file, shouldAbort, progress, 6, 2000);
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>
#include <thread>

JUCE_BEGIN_IGNORE_WARNINGS_MSVC(4100 4127 4244 4245 4267 4305 4456 4457 4505 4701 4996)
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wunused-parameter", "-Wshadow", "-Wshadow-all", "-Wsign-conversion", "-Wshorten-64-to-32", "-Wimplicit-int-conversion", "-Wzero-as-null-pointer-constant", "-Wfloat-conversion", "-Wextra-semi", "-Wfloat-equal", "-Wimplicit-float-conversion", "-Wconditional-uninitialized", "-Wcast-align", "-Wswitch-enum", "-Wmissing-field-initializers", "-Wnon-virtual-dtor", "-Wdeprecated", "-Wundef", "-Wmissing-prototypes", "-Wcomma")
#include <httplib.h>
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
JUCE_END_IGNORE_WARNINGS_MSVC

class DownloadTest
: public juce::UnitTest
{
public:
    DownloadTest()
    : juce::UnitTest("Download", "Download")
    {
    }

    ~DownloadTest() override = default;

    void runTest() override
    {
        beginTest("Setup");
        // A server of a file that supports the range requests, a file whose first requests fail, and a missing file
        std::string content;
        for(auto index = 0; index < 100000; ++index)
        {
            content.push_back(static_cast<char>('a' + index % 26));
        }
        httplib::Server server;
        std::atomic<int> numRequests{0};
        std::atomic<int> numFailures{0};
        std::string lastRange;
        std::mutex mutex;
        server.Get("/file.gguf", [&](httplib::Request const& request, httplib::Response& response)
                   {
                       ++numRequests;
                       {
                           std::lock_guard<std::mutex> lock(mutex);
                           lastRange = request.get_header_value("Range");
                       }
                       response.set_content(content, "application/octet-stream");
                   });
        server.Get("/flaky.gguf", [&](httplib::Request const&, httplib::Response& response)
                   {
                       ++numRequests;
                       if(numFailures.load() > 0)
                       {
                           --numFailures;
                           response.status = 503;
                           return;
                       }
                       response.set_content(content, "application/octet-stream");
                   });
        server.Get("/missing.gguf", [&](httplib::Request const&, httplib::Response& response)
                   {
                       ++numRequests;
                       response.status = 404;
                   });
        auto const port = server.bind_to_any_port("127.0.0.1");
        std::thread thread([&]()
                           {
                               server.listen_after_bind();
                           });
        server.wait_until_ready();
        auto const getUrl = [&](juce::String const& path)
        {
            return juce::URL("http://127.0.0.1:" + juce::String(port) + path);
        };
        juce::TemporaryFile const temporaryDirectory;
        auto const directory = temporaryDirectory.getFile();
        auto const readFile = [](juce::File const& file)
        {
            juce::MemoryBlock block;
            file.loadFileAsData(block);
            return block.toString().toStdString();
        };

        beginTest("Download");

        testCase("Complete", [&]()
                 {
                     auto const file = directory.getChildFile("Models").getChildFile("model.gguf");
                     juce::int64 lastPosition = 0;
                     juce::int64 lastTotal = 0;
                     Sake::Download::downloadFile(getUrl("/file.gguf"), file, nullptr, [&](juce::int64 position, juce::int64 total)
                                                  {
                                                      lastPosition = position;
                                                      lastTotal = total;
                                                  });
                     expect(readFile(file) == content);
                     expect(!Sake::Download::getTemporaryFile(file).exists());
                     expectEquals(lastPosition, static_cast<juce::int64>(content.size()));
                     expectEquals(lastTotal, static_cast<juce::int64>(content.size()));
                     // An existing file is not downloaded again
                     auto const previousNumRequests = numRequests.load();
                     Sake::Download::downloadFile(getUrl("/file.gguf"), file, nullptr, nullptr);
                     expectEquals(numRequests.load(), previousNumRequests);
                 });
        testCase("Resume", [&]()
                 {
                     auto const file = directory.getChildFile("resumed.gguf");
                     expect(Sake::Download::getTemporaryFile(file).replaceWithData(content.data(), 1000_z));
                     Sake::Download::downloadFile(getUrl("/file.gguf"), file, nullptr, nullptr);
                     expect(readFile(file) == content);
                     std::lock_guard<std::mutex> lock(mutex);
                     expectEquals(juce::String(lastRange), juce::String("bytes=1000-"));
                 });
        testCase("Retry", [&]()
                 {
                     auto const file = directory.getChildFile("flaky.gguf");
                     numFailures.store(2);
                     auto const previousNumRequests = numRequests.load();
                     download(getUrl("/flaky.gguf"), file, nullptr, nullptr, 3, 1);
                     expect(readFile(file) == content);
                     expectEquals(numRequests.load() - previousNumRequests, 3);
                 });
        testCase("Errors", [&]()
                 {
                     // A missing file is not requested again
                     auto previousNumRequests = numRequests.load();
                     auto const missing = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           download(getUrl("/missing.gguf"), directory.getChildFile("missing.gguf"), nullptr, nullptr, 3, 1);
                                                                       });
                     expect(missing.contains("failed with the HTTP status 404"), missing);
                     expect(!directory.getChildFile("missing.gguf").exists());
                     expectEquals(numRequests.load() - previousNumRequests, 1);
                     // The failures are retried until the maximum number of attempts
                     previousNumRequests = numRequests.load();
                     numFailures.store(5);
                     auto const failing = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           download(getUrl("/flaky.gguf"), directory.getChildFile("failing.gguf"), nullptr, nullptr, 2, 1);
                                                                       });
                     expect(failing.contains("503"), failing);
                     expectEquals(numRequests.load() - previousNumRequests, 2);
                     numFailures.store(0);
                     // The temporary file of an aborted download is removed
                     auto const file = directory.getChildFile("aborted.gguf");
                     expect(Sake::Download::getTemporaryFile(file).replaceWithData(content.data(), 1000_z));
                     auto const aborted = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           Sake::Download::downloadFile(getUrl("/file.gguf"), file, []()
                                                                                                        {
                                                                                                            return true;
                                                                                                        },
                                                                                                        nullptr);
                                                                       });
                     expect(aborted.contains("has been aborted"), aborted);
                     expect(!file.exists() && !Sake::Download::getTemporaryFile(file).exists());
                 });

        server.stop();
        thread.join();
        directory.deleteRecursively();
    }
};

static DownloadTest downloadTest;

#endif
