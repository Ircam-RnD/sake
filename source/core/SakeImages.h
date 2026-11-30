#pragma once

#include "SakeBase.h"

namespace Sake
{
    namespace Images
    {
        //! @brief Gets the MIME type of an image file from its extension
        //! @details This defines the supported formats of the images of the documentation.
        //! @return The MIME type of the supported formats (PNG, JPEG, WebP, and GIF), or an empty string
        juce::String getMimeType(juce::File const& file);

        //! @brief The limits of the images returned as data
        //! @details The defaults fit the limits of the common APIs.
        struct Limits
        {
            int maxDimension = 1568;                //!< The maximum length of the longest side in pixels (the images are reduced)
            size_t maxSize = 5_z * 1024_z * 1024_z; //!< The maximum size of an encoded image in bytes
            size_t maxImages = 10_z;                //!< The maximum number of images in a response
        };

        //! @brief An encoded image
        struct Data
        {
            juce::MemoryBlock data; //!< The encoded image
            juce::String mimeType;  //!< The MIME type of the encoded image
        };

        //! @brief Encodes an image file so that it fits the limits
        //! @details The PNG, JPEG, and WebP images are kept as they are if they fit the limits, otherwise they are
        //! reduced and encoded again in their format. The GIF images are encoded in PNG (their first frame).
        //! @param file The image file
        //! @param limits The limits (the maximum number of images is ignored)
        //! @return The encoded image
        //! @throws Error if the image cannot be read or decoded, or if it does not fit the limits
        Data encode(juce::File const& file, Limits const& limits);
    } // namespace Images
} // namespace Sake
