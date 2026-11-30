#include "SakeImages.h"
#include <juce_graphics/juce_graphics.h>

juce::String Sake::Images::getMimeType(juce::File const& file)
{
    auto const extension = file.getFileExtension().toLowerCase();
    if(extension == ".png")
    {
        return "image/png";
    }
    if(extension == ".jpg" || extension == ".jpeg")
    {
        return "image/jpeg";
    }
    if(extension == ".webp")
    {
        return "image/webp";
    }
    if(extension == ".gif")
    {
        return "image/gif";
    }
    return {};
}

Sake::Images::Data Sake::Images::encode(juce::File const& file, Limits const& limits)
{
    auto const mimeType = getMimeType(file);
    if(mimeType.isEmpty())
    {
        throw Error(juce::translate("The format of the image FLNAME is not supported.").replace("FLNAME", file.getFullPathName()));
    }
    juce::MemoryBlock block;
    if(!file.loadFileAsData(block))
    {
        throw Error(juce::translate("The image FLNAME cannot be read.").replace("FLNAME", file.getFullPathName()));
    }
    auto const checkSize = [&](size_t size)
    {
        if(size > limits.maxSize)
        {
            throw Error(juce::translate("The image FLNAME is too large (SIZE bytes, the maximum is MAXSIZE bytes).").replace("FLNAME", file.getFullPathName()).replace("MAXSIZE", juce::String(limits.maxSize)).replace("SIZE", juce::String(size)));
        }
    };

    auto const image = juce::ImageFileFormat::loadFrom(block.getData(), block.getSize());
    if(!image.isValid())
    {
        throw Error(juce::translate("The image FLNAME cannot be decoded.").replace("FLNAME", file.getFullPathName()));
    }
    auto const width = image.getWidth();
    auto const height = image.getHeight();
    auto const longestSide = std::max(width, height);
    auto const isGif = mimeType == "image/gif";
    if(!isGif && longestSide <= limits.maxDimension && block.getSize() <= limits.maxSize)
    {
        return {block, mimeType};
    }

    // The image is reduced (with the software renderer, which can be used on any thread) and encoded again
    auto const scale = longestSide > limits.maxDimension ? static_cast<double>(std::max(limits.maxDimension, 1)) / static_cast<double>(longestSide) : 1.0;
    auto const reducedWidth = std::max(1, juce::roundToInt(static_cast<double>(width) * scale));
    auto const reducedHeight = std::max(1, juce::roundToInt(static_cast<double>(height) * scale));
    juce::Image reduced(image.hasAlphaChannel() ? juce::Image::ARGB : juce::Image::RGB, reducedWidth, reducedHeight, true, juce::SoftwareImageType());
    {
        juce::Graphics graphics(reduced);
        graphics.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        graphics.drawImage(image, 0, 0, reducedWidth, reducedHeight, 0, 0, width, height);
    }
    // The JPEG and WebP images are encoded again in their (lossy) format, the PNG and GIF images in PNG
    auto const isJpeg = mimeType == "image/jpeg";
    auto const isWebp = mimeType == "image/webp";
    juce::MemoryOutputStream stream;
    auto const isWritten = [&]()
    {
        if(isJpeg)
        {
            juce::JPEGImageFormat format;
            format.setQuality(0.85f);
            return format.writeImageToStream(reduced, stream);
        }
        if(isWebp)
        {
            juce::WebPImageFormat format;
            format.setQuality(0.85f);
            return format.writeImageToStream(reduced, stream);
        }
        juce::PNGImageFormat format;
        return format.writeImageToStream(reduced, stream);
    }();
    if(!isWritten)
    {
        throw Error(juce::translate("The image FLNAME cannot be encoded.").replace("FLNAME", file.getFullPathName()));
    }
    checkSize(stream.getDataSize());
    return {stream.getMemoryBlock(), isJpeg || isWebp ? mimeType : juce::String("image/png")};
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class ImagesTest
: public juce::UnitTest
{
public:
    ImagesTest()
    : juce::UnitTest("Images", "Images")
    {
    }

    ~ImagesTest() override = default;

    void runTest() override
    {
        beginTest("Formats");

        testCase("MIME Types", [&]()
                 {
                     auto const getMimeType = [](juce::String const& fileName)
                     {
                         return Sake::Images::getMimeType(juce::File::getCurrentWorkingDirectory().getChildFile(fileName));
                     };
                     expectEquals(getMimeType("a.png"), juce::String("image/png"));
                     expectEquals(getMimeType("a.JPG"), juce::String("image/jpeg"));
                     expectEquals(getMimeType("a.webp"), juce::String("image/webp"));
                     expectEquals(getMimeType("a.gif"), juce::String("image/gif"));
                     expect(getMimeType("a.svg").isEmpty());
                 });

        beginTest("Encode");

        juce::TemporaryFile const temporaryDirectory;
        auto const directory = temporaryDirectory.getFile();
        expect(directory.createDirectory().wasOk());
        auto const writeImage = [&](juce::String const& fileName, juce::ImageFileFormat& format, int width, int height)
        {
            juce::Image image(juce::Image::RGB, width, height, true, juce::SoftwareImageType());
            image.clear(image.getBounds(), juce::Colours::red);
            auto const file = directory.getChildFile(fileName);
            juce::FileOutputStream stream(file);
            expect(stream.openedOk() && format.writeImageToStream(image, stream));
            return file;
        };
        auto const decode = [](Sake::Images::Data const& data)
        {
            return juce::ImageFileFormat::loadFrom(data.data.getData(), data.data.getSize());
        };
        juce::PNGImageFormat pngFormat;
        juce::JPEGImageFormat jpegFormat;
        auto const png = writeImage("image.png", pngFormat, 100, 50);
        auto const jpeg = writeImage("image.jpg", jpegFormat, 40, 80);
        juce::WebPImageFormat webpFormat;
        auto const webp = writeImage("image.webp", webpFormat, 60, 60);

        testCase("Kept", [&]()
                 {
                     // The images that fit the limits are kept as they are
                     auto const data = Sake::Images::encode(png, {});
                     expectEquals(data.mimeType, juce::String("image/png"));
                     juce::MemoryBlock original;
                     expect(png.loadFileAsData(original));
                     expect(data.data == original);
                 });
        testCase("Reduced", [&]()
                 {
                     auto const reducedPng = decode(Sake::Images::encode(png, {.maxDimension = 20}));
                     expectEquals(reducedPng.getWidth(), 20);
                     expectEquals(reducedPng.getHeight(), 10);
                     auto const data = Sake::Images::encode(jpeg, {.maxDimension = 20});
                     expectEquals(data.mimeType, juce::String("image/jpeg"));
                     auto const reducedJpeg = decode(data);
                     expectEquals(reducedJpeg.getWidth(), 10);
                     expectEquals(reducedJpeg.getHeight(), 20);
                     // The WebP images are reduced and encoded again in WebP
                     auto const webpData = Sake::Images::encode(webp, {.maxDimension = 30});
                     expectEquals(webpData.mimeType, juce::String("image/webp"));
                     expectEquals(decode(webpData).getWidth(), 30);
                     // The GIF images are encoded in PNG (JUCE cannot write GIF images: the decoders recognize the
                     // format of the content, so a PNG content is used with the extension of a GIF image)
                     auto const gif = directory.getChildFile("image.gif");
                     expect(png.copyFileTo(gif));
                     auto const gifData = Sake::Images::encode(gif, {});
                     expectEquals(gifData.mimeType, juce::String("image/png"));
                     expectEquals(decode(gifData).getWidth(), 100);
                 });
        testCase("Errors", [&]()
                 {
                     auto const tooLarge = Sake::Tests::getErrorMessage([&]()
                                                                        {
                                                                            Sake::Images::encode(png, {.maxSize = 10_z});
                                                                        });
                     expect(tooLarge.contains("is too large"), tooLarge);
                     auto const invalid = directory.getChildFile("invalid.png");
                     expect(invalid.replaceWithText("not an image"));
                     auto const notDecoded = Sake::Tests::getErrorMessage([&]()
                                                                          {
                                                                              Sake::Images::encode(invalid, {});
                                                                          });
                     expect(notDecoded.contains("cannot be decoded"), notDecoded);
                     auto const missing = Sake::Tests::getErrorMessage([&]()
                                                                       {
                                                                           Sake::Images::encode(directory.getChildFile("missing.png"), {});
                                                                       });
                     expect(missing.contains("cannot be read"), missing);
                     auto const unsupported = Sake::Tests::getErrorMessage([&]()
                                                                           {
                                                                               Sake::Images::encode(directory.getChildFile("image.svg"), {});
                                                                           });
                     expect(unsupported.contains("is not supported"), unsupported);
                     auto const invalidWebp = directory.getChildFile("invalid.webp");
                     expect(invalidWebp.replaceWithText("RIFF....WEBP"));
                     expect(Sake::Tests::getErrorMessage([&]()
                                                         {
                                                             Sake::Images::encode(invalidWebp, {});
                                                         })
                                .contains("cannot be decoded"));
                 });
        directory.deleteRecursively();
    }
};

static ImagesTest imagesTest;

#endif
