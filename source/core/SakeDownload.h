#pragma once

#include "SakeBase.h"

namespace Sake
{
    namespace Download
    {
        //! @brief The function called with the number of bytes downloaded and the total number of bytes (-1 if unknown)
        using ProgressCallback = std::function<void(juce::int64 position, juce::int64 total)>;

        //! @brief Gets the temporary file of the download of a file (the file with the .part extension added)
        //! @details The data are downloaded into the temporary file, which is moved to the file only once the download
        //! is complete, so that an interrupted download never leaves an incomplete file. The temporary file is kept
        //! when the download fails, so that the next download resumes where the previous one stopped.
        juce::File getTemporaryFile(juce::File const& file);

        //! @brief Downloads a file (for instance a model), unless the file already exists
        //! @details An interrupted download is resumed (with an HTTP range request) and retried several times with an
        //! increasing delay, since the network can be temporarily unavailable. The parent directory is created if
        //! necessary.
        //! @param url The URL of the file
        //! @param file The file to create
        //! @param shouldAbort The function that returns whether the download must be aborted (can be null)
        //! @param progress The function called with the progress of the download (can be null)
        //! @throws Error if the download fails or is aborted (the temporary file is removed if it is aborted)
        void downloadFile(juce::URL const& url, juce::File const& file, std::function<bool()> const& shouldAbort, ProgressCallback const& progress);
    } // namespace Download
} // namespace Sake
