#include "SakeCollection.h"
#include "SakeAst.h"
#include "SakeImages.h"

namespace
{
    // The fields of a collection.json file
    struct Manifest
    {
        juce::String id;
        juce::String title;
        juce::String description;
    };

    void from_json(nlohmann::json const& json, Manifest& manifest)
    {
        manifest.id = json.value("id", manifest.id);
        manifest.title = json.value("title", manifest.title);
        manifest.description = json.value("description", manifest.description);
    }

    // Checks whether an identifier is a valid slug (lowercase letters and digits separated by single dashes)
    bool isValidIdentifier(juce::String const& id)
    {
        if(id.isEmpty() || id.startsWithChar('-') || id.endsWithChar('-') || id.contains("--"))
        {
            return false;
        }
        return id.containsOnly("abcdefghijklmnopqrstuvwxyz0123456789-");
    }

    // Parses the content of a collection.json file (throws an error if the content is not valid)
    Manifest parseManifest(juce::String const& text)
    {
        Manifest manifest;
        try
        {
            nlohmann::json::parse(text.toStdString()).get_to(manifest);
        }
        catch(nlohmann::json::exception const& exception)
        {
            throw Sake::Error(juce::String::fromUTF8(exception.what()));
        }
        if(manifest.id.isEmpty() || manifest.title.trim().isEmpty())
        {
            throw Sake::Error(juce::translate("The collection.json file must define an id and a title."));
        }
        if(!isValidIdentifier(manifest.id))
        {
            throw Sake::Error(juce::translate("The identifier IDSTR of the collection is not valid: it must only contain lowercase letters and digits separated by single dashes (for instance spectral-analysis).").replace("IDSTR", manifest.id));
        }
        return manifest;
    }

    // Gets the type and the MIME type of a media file from its extension (nothing if its format is not supported)
    std::optional<std::pair<Sake::Resource::Type, juce::String>> getMediaType(juce::File const& file)
    {
        auto const imageType = Sake::Images::getMimeType(file);
        if(imageType.isNotEmpty())
        {
            return std::make_pair(Sake::Resource::Type::image, imageType);
        }
        // clang-format off
        static std::vector<std::pair<juce::String, juce::String>> const audioTypes
        {
              {".wav", "audio/wav"}
            , {".aif", "audio/aiff"}
            , {".aiff", "audio/aiff"}
            , {".flac", "audio/flac"}
            , {".mp3", "audio/mpeg"}
            , {".ogg", "audio/ogg"}
            , {".m4a", "audio/mp4"}
        };
        // clang-format on
        auto const extension = file.getFileExtension().toLowerCase();
        for(auto const& [audioExtension, mimeType] : audioTypes)
        {
            if(extension == audioExtension)
            {
                return std::make_pair(Sake::Resource::Type::audio, mimeType);
            }
        }
        return {};
    }

    // Decodes a percent-encoded segment of a path (the plus signs are not spaces)
    juce::String decodeSegment(juce::String const& segment)
    {
        return juce::URL::removeEscapeChars(segment.replace("+", "%2B"));
    }

    // Encodes the segments of a path (the parentheses are escaped so that the URI can be written as the destination of a
    // Markdown link or image)
    juce::String encodePath(juce::String const& path)
    {
        auto segments = juce::StringArray::fromTokens(path, "/", "");
        for(auto& segment : segments)
        {
            segment = juce::URL::addEscapeChars(segment, false, false);
        }
        return segments.joinIntoString("/");
    }

    // Normalizes a URI of a collection so that its segments are percent-encoded like the URIs of the resources (the
    // URIs written by the clients or the models can be decoded)
    juce::String normalizeUri(juce::String const& uri)
    {
        static auto const scheme = juce::String(Sake::Collection::scheme);
        auto const trimmed = uri.trim();
        if(!trimmed.startsWith(scheme) || !trimmed.substring(scheme.length()).containsChar('/'))
        {
            return trimmed;
        }
        auto const rest = trimmed.substring(scheme.length());
        auto const id = rest.upToFirstOccurrenceOf("/", false, false);
        auto const location = rest.fromFirstOccurrenceOf("/", false, false);
        auto const path = location.upToFirstOccurrenceOf("#", false, false);
        auto const fragment = location.fromFirstOccurrenceOf("#", true, false);
        auto segments = juce::StringArray::fromTokens(path, "/", "");
        for(auto& segment : segments)
        {
            segment = decodeSegment(segment);
        }
        return scheme + id + "/" + encodePath(segments.joinIntoString("/")) + fragment;
    }

    // A part of a chunk: its Markdown, its text, and its links (see Ast::Span)
    struct Part
    {
        juce::String markdown;
        juce::String text;
        std::vector<Sake::Link> links;

        // The length of a part is the length of its Markdown (the content returned to the model)
        int length() const
        {
            return markdown.length();
        }

        void append(Sake::Ast::Span const& span)
        {
            markdown << span.markdown;
            text << span.text;
            links.insert(links.end(), span.links.cbegin(), span.links.cend());
        }

        void append(Part const& part)
        {
            markdown << part.markdown;
            text << part.text;
            links.insert(links.end(), part.links.cbegin(), part.links.cend());
        }

        // Appends a text whose Markdown is the text
        void append(juce::String const& value)
        {
            markdown << value;
            text << value;
        }
    };

    // Splits the spans of a section into lines (the links and the images never contain a new line)
    std::vector<std::vector<Sake::Ast::Span>> getLines(std::vector<Sake::Ast::Span> const& spans)
    {
        std::vector<std::vector<Sake::Ast::Span>> lines(1_z);
        for(auto const& span : spans)
        {
            if(!span.links.empty())
            {
                lines.back().push_back(span);
                continue;
            }
            auto const text = span.markdown.removeCharacters("\r");
            auto start = 0;
            for(auto position = text.indexOfChar('\n'); position >= 0; position = text.indexOfChar(start, '\n'))
            {
                lines.back().push_back({text.substring(start, position), text.substring(start, position), {}});
                lines.emplace_back();
                start = position + 1;
            }
            lines.back().push_back({text.substring(start), text.substring(start), {}});
        }
        return lines;
    }

    // Splits a line into words at each space of its texts, so that a link or an image is never split between two chunks
    std::vector<Part> getWords(std::vector<Sake::Ast::Span> const& line)
    {
        std::vector<Part> words(1_z);
        for(auto const& span : line)
        {
            if(!span.links.empty())
            {
                words.back().append(span);
                continue;
            }
            auto start = 0;
            for(auto position = span.markdown.indexOfChar(' '); position >= 0; position = span.markdown.indexOfChar(start, ' '))
            {
                words.back().append(span.markdown.substring(start, position));
                words.emplace_back();
                start = position + 1;
            }
            words.back().append(span.markdown.substring(start));
        }
        return words;
    }

    // Joins the spans of a line
    Part join(std::vector<Sake::Ast::Span> const& spans)
    {
        Part part;
        for(auto const& span : spans)
        {
            part.append(span);
        }
        return part;
    }

    juce::String slugify(juce::String const& value)
    {
        juce::String out;
        auto lastWasDash = false;
        for(auto const character : value.toLowerCase().trim())
        {
            if(juce::CharacterFunctions::isLetterOrDigit(character))
            {
                out << character;
                lastWasDash = false;
            }
            else if(!std::exchange(lastWasDash, true))
            {
                out << "-";
            }
        }
        return out.trimCharactersAtStart("-").trimCharactersAtEnd("-");
    }

    // Splits the sections of a parsed document into chunks whose identifiers are their fragments (unique in the
    // document), and whose document is the name of the document (the collection is not set)
    std::vector<Sake::Chunk> splitDocument(Sake::Ast::Document const& document, int maxChunkLength)
    {
        // The identifiers are copied by the model from search_docs to load_docs, so their fragments must be short and
        // readable: the last heading of the section (the first heading is ignored when it is the title of the
        // document, and the document is used without heading), all the headings when the last heading is not unique in
        // the document, and a numeric suffix as a last resort
        auto const documentSlug = slugify(document.name.fromLastOccurrenceOf("/", false, false));
        auto const joinSlugs = [&](juce::StringArray slugs)
        {
            slugs.removeEmptyStrings();
            return slugs.isEmpty() ? documentSlug : slugs.joinIntoString("-");
        };
        std::vector<juce::String> shortBases;
        std::vector<juce::String> fullBases;
        for(auto const& section : document.sections)
        {
            juce::StringArray headings;
            for(auto const& heading : section.hierarchy)
            {
                headings.add(slugify(heading));
            }
            if(!headings.isEmpty() && headings[0] == documentSlug)
            {
                headings.remove(0);
            }
            headings.removeEmptyStrings();
            shortBases.push_back(joinSlugs({headings.isEmpty() ? juce::String() : headings[headings.size() - 1]}));
            fullBases.push_back(joinSlugs(headings));
        }
        // A fragment is a base and an index without dash, so unique bases give unique fragments
        std::vector<juce::String> bases;
        std::set<juce::String> usedBases;
        for(auto i = 0_z; i < document.sections.size(); ++i)
        {
            auto const& base = std::count(shortBases.cbegin(), shortBases.cend(), shortBases.at(i)) > 1 ? fullBases.at(i) : shortBases.at(i);
            auto uniqueBase = base;
            for(auto suffix = 2; !usedBases.insert(uniqueBase).second; ++suffix)
            {
                uniqueBase = base + "-" + juce::String(suffix);
            }
            bases.push_back(uniqueBase);
        }

        std::vector<Sake::Chunk> chunks;
        chunks.reserve(document.sections.size());
        for(auto sectionIndex = 0_z; sectionIndex < document.sections.size(); ++sectionIndex)
        {
            auto const& section = document.sections.at(sectionIndex);
            juce::StringArray ancestors;
            for(auto const& ancestor : section.hierarchy)
            {
                ancestors.add(ancestor);
            }
            Part part;
            int chunkIndex = 1;
            auto const addChunk = [&]()
            {
                // The trailing separator (new line or space) is removed so the content does not exceed the maximum length,
                // and the content is trimmed before checking that it is not empty (a section can contain only empty lines)
                auto const content = part.markdown.trimCharactersAtEnd("\n ").trimCharactersAtStart("\n");
                if(content.isNotEmpty())
                {
                    Sake::Chunk chunk;
                    chunk.id = bases.at(sectionIndex) + "-" + juce::String(chunkIndex);
                    chunk.content = content;
                    chunk.text = part.text.trimCharactersAtEnd("\n ").trimCharactersAtStart("\n");
                    chunk.links = std::move(part.links);
                    chunk.section = ancestors.joinIntoString(" > ");
                    chunk.document = document.name;
                    chunks.push_back(std::move(chunk));
                    ++chunkIndex;
                }
                part = {};
            };

            for(auto const& line : getLines(section.spans))
            {
                auto const linePart = join(line);
                if(part.length() + linePart.length() > maxChunkLength)
                {
                    addChunk();
                }
                if(linePart.length() > maxChunkLength)
                {
                    addChunk();
                    for(auto const& word : getWords(line))
                    {
                        if(part.length() + word.length() > maxChunkLength)
                        {
                            addChunk();
                        }
                        if(word.length() > maxChunkLength)
                        {
                            addChunk();
                            part = word;
                            addChunk();
                        }
                        else
                        {
                            part.append(word);
                            part.append(" ");
                        }
                    }
                }
                else
                {
                    part.append(linePart);
                    part.append("\n");
                }
            }
            addChunk();
        }
        return chunks;
    }

    // The document whose links are resolved, with the resources of its collection
    struct LinkContext
    {
        juce::String collectionId;
        juce::File directory;
        juce::String documentName;
        std::vector<Sake::Resource> const& resources;
    };

    // Resolves the destination of a link or an image of a document of a collection: the URLs are kept (only http and
    // https for the images), the anchors designate a section of the document, and the other destinations must be paths
    // relative to the document (that can be percent-encoded) of a resource of the collection (an image for an image),
    // whose URI is the destination (with the anchor of the section for a document). Throws an error with the reason
    // otherwise.
    juce::String resolveLink(LinkContext const& context, Sake::Link::Type type, juce::String const& destination)
    {
        auto const isImage = type == Sake::Link::Type::image;
        auto const trimmedDestination = destination.trim();
        auto const documentUri = Sake::Collection::getUri(context.collectionId, context.documentName);
        auto const createError = [&](juce::String const& imageMessage, juce::String const& linkMessage)
        {
            return Sake::Error((isImage ? imageMessage : linkMessage).replace("DSTSTR", destination).replace("DOCNAME", context.documentName).replace("IDSTR", context.collectionId));
        };
        if(trimmedDestination.startsWithIgnoreCase("http://") || trimmedDestination.startsWithIgnoreCase("https://"))
        {
            return trimmedDestination;
        }
        if(!isImage)
        {
            // The other URLs (for instance mailto:) are kept, and the anchors designate a section of the document
            auto const scheme = trimmedDestination.upToFirstOccurrenceOf(":", false, false);
            if(trimmedDestination.containsChar(':') && scheme.isNotEmpty() && scheme.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+.-"))
            {
                return trimmedDestination;
            }
            if(trimmedDestination.startsWithChar('#'))
            {
                return trimmedDestination.length() > 1 ? documentUri + trimmedDestination : documentUri;
            }
        }
        auto const fragment = isImage ? juce::String() : trimmedDestination.fromFirstOccurrenceOf("#", true, false);
        auto const path = decodeSegment(isImage ? trimmedDestination : trimmedDestination.upToFirstOccurrenceOf("#", false, false));
        if(path.isEmpty() || path.containsChar(':') || juce::File::isAbsolutePath(path))
        {
            throw createError(juce::translate("The image DSTSTR of the document DOCNAME of the collection IDSTR is ignored: only the relative paths and the URLs are supported."), juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: only the relative paths, the anchors, and the URLs are supported."));
        }
        auto const file = context.directory.getChildFile(context.documentName).getParentDirectory().getChildFile(path);
        if(!file.isAChildOf(context.directory))
        {
            throw createError(juce::translate("The image DSTSTR of the document DOCNAME of the collection IDSTR is ignored: it is outside the directory of the collection."), juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: it is outside the directory of the collection."));
        }
        if(isImage && Sake::Images::getMimeType(file).isEmpty())
        {
            throw createError(juce::translate("The image DSTSTR of the document DOCNAME of the collection IDSTR is ignored: its format is not supported (PNG, JPEG, WebP, or GIF)."), {});
        }
        if(!file.existsAsFile())
        {
            throw createError(juce::translate("The image DSTSTR of the document DOCNAME of the collection IDSTR is ignored: the file does not exist."), juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: the file does not exist."));
        }
        auto const resource = std::find_if(context.resources.cbegin(), context.resources.cend(), [&](auto const& candidate)
                                           {
                                               return candidate.file == file;
                                           });
        if(resource == context.resources.cend())
        {
            throw createError({}, juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: it is not a resource of the collection (a Markdown document, an image, or a sound)."));
        }
        return resource->type == Sake::Resource::Type::text ? resource->id + fragment : resource->id;
    }

    // Gets the resources of a directory and its subdirectories (sorted by path): the Markdown documents (.md, except the
    // README.md files meant for the contributors and the empty files), whose names are their relative paths without
    // extension, separated by slashes on all the platforms (so that they can be referenced in the judged queries), and
    // the media files in a supported format, whose names are their relative paths
    std::vector<Sake::Resource> loadResources(juce::String const& collectionId, juce::File const& directory)
    {
        // The files are sorted by relative path in the same order on all the platforms
        auto files = directory.findChildFiles(juce::File::TypesOfFileToFind::findFiles, true);
        std::sort(files.begin(), files.end(), [&](juce::File const& lhs, juce::File const& rhs)
                  {
                      return lhs.getRelativePathFrom(directory).replaceCharacter('\\', '/').compareNatural(rhs.getRelativePathFrom(directory).replaceCharacter('\\', '/')) < 0;
                  });
        std::vector<Sake::Resource> resources;
        for(auto const& file : files)
        {
            auto const relativePath = file.getRelativePathFrom(directory).replaceCharacter('\\', '/');
            if(file.hasFileExtension("md"))
            {
                auto const text = file.loadFileAsString();
                if(!file.getFileName().equalsIgnoreCase("README.md") && text.trim().isNotEmpty())
                {
                    auto const name = relativePath.upToLastOccurrenceOf(".", false, false);
                    resources.push_back({Sake::Resource::Type::text, Sake::Collection::getUri(collectionId, name), name, text, "text/markdown", file, {}});
                }
            }
            else if(auto const mediaType = getMediaType(file))
            {
                resources.push_back({mediaType->first, Sake::Collection::getUri(collectionId, relativePath), relativePath, {}, mediaType->second, file, {}});
            }
        }
        return resources;
    }
} // namespace

juce::String const& Sake::Collection::getId() const noexcept
{
    return mId;
}

juce::String const& Sake::Collection::getTitle() const noexcept
{
    return mTitle;
}

juce::String const& Sake::Collection::getDescription() const noexcept
{
    return mDescription;
}

juce::File const& Sake::Collection::getDirectory() const noexcept
{
    return mDirectory;
}

juce::File Sake::Collection::getQueriesFile() const
{
    return mDirectory.getChildFile(queriesFileName);
}

std::vector<Sake::Resource> const& Sake::Collection::getResources() const noexcept
{
    return mResources;
}

std::vector<Sake::Chunk> Sake::Collection::getChunks() const
{
    std::vector<Chunk> chunks;
    for(auto const& resource : mResources)
    {
        chunks.insert(chunks.end(), resource.chunks.cbegin(), resource.chunks.cend());
    }
    return chunks;
}

std::vector<Sake::Chunk> Sake::Collection::getChunks(std::vector<Collection> const& collections)
{
    std::vector<Chunk> chunks;
    for(auto const& collection : collections)
    {
        auto const collectionChunks = collection.getChunks();
        chunks.insert(chunks.end(), collectionChunks.cbegin(), collectionChunks.cend());
    }
    return chunks;
}

Sake::Resource const* Sake::Collection::findResource(juce::String const& uri) const
{
    auto const normalizedUri = normalizeUri(uri);
    auto const it = std::find_if(mResources.cbegin(), mResources.cend(), [&](auto const& resource)
                                 {
                                     return resource.id == normalizedUri;
                                 });
    return it != mResources.cend() ? &*it : nullptr;
}

std::vector<Sake::Chunk> Sake::Collection::findChunks(juce::String const& uri) const
{
    auto const normalizedUri = normalizeUri(uri);
    auto const* resource = findResource(normalizedUri.upToFirstOccurrenceOf("#", false, false));
    if(resource == nullptr || resource->type != Resource::Type::text)
    {
        return {};
    }
    if(!normalizedUri.containsChar('#'))
    {
        return resource->chunks;
    }
    // The URI of a chunk, or of a section whose chunks have the fragment of the section and an index
    auto const fragment = normalizedUri.fromFirstOccurrenceOf("#", false, false).toLowerCase();
    std::vector<Chunk> chunks;
    for(auto const& chunk : resource->chunks)
    {
        auto const chunkFragment = chunk.id.fromFirstOccurrenceOf("#", false, false);
        if(chunkFragment == fragment)
        {
            return {chunk};
        }
        auto const index = chunkFragment.fromLastOccurrenceOf("-", false, false);
        if(chunkFragment.upToLastOccurrenceOf("-", false, false) == fragment && index.isNotEmpty() && index.containsOnly("0123456789"))
        {
            chunks.push_back(chunk);
        }
    }
    return chunks;
}

juce::String Sake::Collection::getUri(juce::String const& collectionId, juce::String const& path)
{
    return scheme + collectionId + "/" + encodePath(path);
}

Sake::Outcome<std::vector<Sake::Collection>> Sake::Collection::findCollections(juce::File const& directory, int maxChunkLength)
{
    Outcome<std::vector<Collection>> outcome;
    // The directories of the collections are the directories of the collection.json files (the directory itself or its
    // subdirectories), sorted so that a collection is found before the collections nested in it
    juce::Array<juce::File> collectionDirectories;
    if(directory.getChildFile(manifestFileName).existsAsFile())
    {
        collectionDirectories.add(directory);
    }
    else
    {
        for(auto const& file : directory.findChildFiles(juce::File::TypesOfFileToFind::findFiles, true, manifestFileName))
        {
            collectionDirectories.add(file.getParentDirectory());
        }
        collectionDirectories.sort();
    }

    std::vector<juce::File> loadedDirectories;
    for(auto const& collectionDirectory : collectionDirectories)
    {
        try
        {
            // The subdirectories of a collection are part of it
            auto const parent = std::find_if(loadedDirectories.cbegin(), loadedDirectories.cend(), [&](auto const& loadedDirectory)
                                             {
                                                 return collectionDirectory.isAChildOf(loadedDirectory);
                                             });
            if(parent != loadedDirectories.cend())
            {
                throw Error(juce::translate("The collection DIRNAME is ignored: it is in the collection PARENTNAME.").replace("DIRNAME", collectionDirectory.getFullPathName()).replace("PARENTNAME", parent->getFullPathName()));
            }
            auto const manifestFile = collectionDirectory.getChildFile(manifestFileName);
            auto const manifest = [&]()
            {
                try
                {
                    return parseManifest(manifestFile.loadFileAsString());
                }
                catch(Error const& error)
                {
                    throw Error(juce::translate("The collection FLNAME is not valid: MESSAGE").replace("FLNAME", manifestFile.getFullPathName()).replace("MESSAGE", juce::String::fromUTF8(error.what())));
                }
            }();
            loadedDirectories.push_back(collectionDirectory);
            auto const isDuplicate = std::any_of(outcome.value.cbegin(), outcome.value.cend(), [&](auto const& other)
                                                 {
                                                     return other.mId == manifest.id;
                                                 });
            if(isDuplicate)
            {
                throw Error(juce::translate("The collection DIRNAME is ignored: its identifier IDSTR is already used.").replace("DIRNAME", collectionDirectory.getFullPathName()).replace("IDSTR", manifest.id));
            }

            Collection collection;
            collection.mId = manifest.id;
            collection.mTitle = manifest.title;
            collection.mDescription = manifest.description;
            collection.mDirectory = collectionDirectory;
            collection.mResources = loadResources(collection.mId, collectionDirectory);
            // The documents are split into chunks once all the resources are known, so that their links can be resolved
            for(auto& resource : collection.mResources)
            {
                if(resource.type != Resource::Type::text)
                {
                    continue;
                }
                LinkContext const context{collection.mId, collectionDirectory, resource.title, collection.mResources};
                // The links and the images that cannot be resolved only keep their text and are reported
                auto const resolver = [&](Link::Type type, juce::String const& destination)
                {
                    try
                    {
                        return resolveLink(context, type, destination);
                    }
                    catch(Error const& error)
                    {
                        outcome.errors.add(juce::String::fromUTF8(error.what()));
                        return juce::String();
                    }
                };
                auto chunks = splitDocument(Ast::parseMarkdown(resource.content, resource.title, resolver), maxChunkLength);
                for(auto& chunk : chunks)
                {
                    chunk.id = resource.id + "#" + chunk.id;
                    chunk.collection = collection.mTitle;
                }
                resource.chunks = std::move(chunks);
            }
            outcome.value.push_back(std::move(collection));
        }
        catch(Error const& error)
        {
            outcome.errors.add(juce::String::fromUTF8(error.what()));
        }
    }
    std::sort(outcome.value.begin(), outcome.value.end(), [](auto const& lhs, auto const& rhs)
              {
                  return lhs.mId < rhs.mId;
              });
    return outcome;
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class CollectionTest
: public juce::UnitTest
{
public:
    CollectionTest()
    : juce::UnitTest("Collection", "Collection")
    {
    }

    ~CollectionTest() override = default;

    void runTest() override
    {
        testManifest();
        testRepository();
        testResources();
        testChunks();
        testLinks();
        testUris();
    }

private:
    //! @brief A temporary directory removed at the end of the test
    class TemporaryDirectory
    {
    public:
        TemporaryDirectory()
        {
            mFile.getFile().createDirectory();
        }

        ~TemporaryDirectory()
        {
            mFile.getFile().deleteRecursively();
        }

        juce::File getFile() const
        {
            return mFile.getFile();
        }

        // Writes a file of the directory (and its parent directories)
        void write(juce::String const& path, juce::String const& content) const
        {
            auto const file = getFile().getChildFile(path);
            file.getParentDirectory().createDirectory();
            file.replaceWithText(content, false, false, "\n");
        }

        // Writes a collection.json file
        void writeManifest(juce::String const& path, juce::String const& id, juce::String const& title = "Title") const
        {
            write(path.isEmpty() ? juce::String("collection.json") : path + "/collection.json", juce::String(R"({"id": "IDSTR", "title": "TITLE"})").replace("IDSTR", id).replace("TITLE", title));
        }

    private:
        juce::TemporaryFile const mFile;
    };

    static juce::String getIds(std::vector<Sake::Collection> const& collections)
    {
        juce::StringArray ids;
        for(auto const& collection : collections)
        {
            ids.add(collection.getId());
        }
        return ids.joinIntoString(", ");
    }

    void testManifest()
    {
        beginTest("Manifest");

        testCase("Identifiers", [&]()
                 {
                     expect(isValidIdentifier("partiels"));
                     expect(isValidIdentifier("spectral-analysis-2"));
                     for(auto const* id : {"", "Partiels", "spectral analysis", "-partiels", "partiels-", "spectral--analysis", "bach.roll"})
                     {
                         expect(!isValidIdentifier(id), id);
                     }
                 });
        testCase("Valid Manifest", [&]()
                 {
                     // The other fields (for instance the kind of the first versions) are ignored
                     auto const manifest = parseManifest(R"({"id": "bach", "title": "bach", "kind": "software", "description": "The bach library."})");
                     expectEquals(manifest.id, juce::String("bach"));
                     expectEquals(manifest.title, juce::String("bach"));
                     expectEquals(manifest.description, juce::String("The bach library."));

                     // The description is optional
                     auto const practice = parseManifest(R"({"id": "orchestration", "title": "Orchestration"})");
                     expect(practice.description.isEmpty());
                 });
        testCase("Invalid Manifests", [&]()
                 {
                     // clang-format off
                     std::vector<std::pair<juce::String, juce::String>> const manifests
                     {
                           {"{", "parse_error"}
                         , {"[]", "type_error"}
                         , {R"({"id": "bach", "title": "Bach", "description": 1})", "type_error"}
                         , {R"({"title": "Bach"})", "must define an id and a title"}
                         , {R"({"id": "bach", "title": " "})", "must define an id and a title"}
                         , {R"({"id": "Bach", "title": "Bach"})", "identifier Bach of the collection is not valid"}
                     };
                     // clang-format on
                     for(auto const& entry : manifests)
                     {
                         auto const& manifest = entry.first;
                         auto const& error = entry.second;
                         auto const message = Sake::Tests::getErrorMessage([&]()
                                                                           {
                                                                               parseManifest(manifest);
                                                                           });
                         expect(message.contains(error), manifest + " -> " + message);
                     }
                 });
    }

    void testRepository()
    {
        beginTest("Repository");

        auto const repository = Sake::Tests::getResourcesDirectory().getChildFile("repository");
        auto const found = Sake::Collection::findCollections(repository, 1200);
        auto const& collections = found.value;

        testCase("Collections", [&]()
                 {
                     // The collections are sorted by identifier, and the directories without collection.json are ignored
                     expectEquals(getIds(collections), juce::String("partiels, spectral-analysis"));
                     if(collections.size() != 2_z)
                     {
                         return;
                     }
                     expect(collections.at(0).getDirectory() == repository.getChildFile("software").getChildFile("partiels"), collections.at(0).getDirectory().getFullPathName());
                     expectEquals(collections.at(1).getTitle(), juce::String("Spectral analysis"));
                     expect(collections.at(0).getQueriesFile().existsAsFile());
                 });
        testCase("Errors", [&]()
                 {
                     // The directories without collection.json (practices/notes-without-manifest) are not collections,
                     // and all the links and images are resolved
                     expect(found.errors.isEmpty(), found.errors.joinIntoString("\n"));
                 });
        testCase("Single Collection", [&]()
                 {
                     // A directory that contains a collection.json file is a collection
                     auto const single = Sake::Collection::findCollections(repository.getChildFile("practices").getChildFile("spectral-analysis"), 1200);
                     expect(single.errors.isEmpty(), single.errors.joinIntoString("\n"));
                     expectEquals(getIds(single.value), juce::String("spectral-analysis"));
                 });
        testCase("Any Depth And Nested Collections", [&]()
                 {
                     TemporaryDirectory const directory;
                     // The collections are found at any depth, and a collection in a collection is ignored and reported
                     directory.writeManifest("a/b/deep", "deep");
                     directory.writeManifest("parent", "parent");
                     directory.writeManifest("parent/nested", "nested");
                     auto const nested = Sake::Collection::findCollections(directory.getFile(), 1200);
                     expectEquals(getIds(nested.value), juce::String("deep, parent"));
                     expectEquals(nested.errors.size(), 1);
                     expect(nested.errors.joinIntoString("\n").contains("is in the collection"), nested.errors.joinIntoString("\n"));
                 });
        testCase("Duplicated Identifiers", [&]()
                 {
                     TemporaryDirectory const directory;
                     directory.writeManifest("software/a", "same");
                     directory.writeManifest("software/b", "same");
                     auto const duplicates = Sake::Collection::findCollections(directory.getFile(), 1200);
                     expectEquals(duplicates.value.size(), 1_z);
                     expectEquals(duplicates.errors.size(), 1);
                     expect(duplicates.errors.joinIntoString("\n").contains("already used"), duplicates.errors.joinIntoString("\n"));
                 });
        testCase("Invalid Manifest", [&]()
                 {
                     TemporaryDirectory const directory;
                     directory.write("invalid/collection.json", "{");
                     directory.writeManifest("valid", "valid");
                     auto const invalid = Sake::Collection::findCollections(directory.getFile(), 1200);
                     expectEquals(getIds(invalid.value), juce::String("valid"));
                     expect(invalid.errors.size() == 1 && invalid.errors[0].contains("is not valid"), invalid.errors.joinIntoString("\n"));
                 });
        testCase("Missing Directory", [&]()
                 {
                     auto const missing = Sake::Collection::findCollections(repository.getChildFile("missing"), 1200);
                     expect(missing.value.empty() && missing.errors.isEmpty());
                 });
    }

    void testResources()
    {
        beginTest("Resources");

        TemporaryDirectory const directory;
        directory.writeManifest("", "test", "Test");
        directory.write("Notes.md", "# Notes\nMy notes");
        directory.write("Empty.md", " \n");
        directory.write("Ignored.txt", "# Ignored\nText");
        directory.write("README.md", "# Readme\nFor the contributors");
        directory.write("Folder/Guide (1).md", "# Guide\nMy guide");
        directory.write("Folder/readme.md", "# Readme\nFor the contributors");
        directory.write("images/window size.png", "image");
        directory.write("sounds/note.WAV", "sound");
        auto const found = Sake::Collection::findCollections(directory.getFile(), 1200);
        expect(found.errors.isEmpty() && found.value.size() == 1_z, found.errors.joinIntoString("\n"));
        if(found.value.size() != 1_z)
        {
            return;
        }
        auto const& collection = found.value.front();

        testCase("Documents And Media", [&]()
                 {
                     // The resources are sorted by path, the names of the documents use slashes on all the platforms and
                     // have no extension, and the README.md files, the empty documents, and the other files are ignored
                     juce::StringArray resources;
                     for(auto const& resource : collection.getResources())
                     {
                         resources.add(resource.title + " (" + resource.mimeType + ") " + resource.id);
                     }
                     expectEquals(resources.joinIntoString("\n"), juce::String("Folder/Guide (1) (text/markdown) sake://test/Folder/Guide%20%281%29\n"
                                                                               "images/window size.png (image/png) sake://test/images/window%20size.png\n"
                                                                               "Notes (text/markdown) sake://test/Notes\n"
                                                                               "sounds/note.WAV (audio/wav) sake://test/sounds/note.WAV"));
                     auto const* guide = collection.findResource("sake://test/Folder/Guide%20%281%29");
                     expect(guide != nullptr && guide->type == Sake::Resource::Type::text && guide->content == "# Guide\nMy guide");
                     expect(guide != nullptr && guide->file == directory.getFile().getChildFile("Folder/Guide (1).md"));
                     auto const* sound = collection.findResource("sake://test/sounds/note.WAV");
                     expect(sound != nullptr && sound->type == Sake::Resource::Type::audio && sound->content.isEmpty() && sound->chunks.empty());
                 });
        testCase("Find Resources", [&]()
                 {
                     // The URIs can be decoded
                     auto const* image = collection.findResource("sake://test/images/window size.png");
                     expect(image != nullptr && image->type == Sake::Resource::Type::image);
                     expect(collection.findResource(" sake://test/Folder/Guide (1) ") != nullptr);
                     for(auto const* uri : {"sake://test/Missing", "sake://other/Notes", "sake://test/../Notes", "sake://test", "https://example.com/Notes", ""})
                     {
                         expect(collection.findResource(uri) == nullptr, uri);
                     }
                 });
        testCase("Chunks", [&]()
                 {
                     auto const chunks = collection.getChunks();
                     expectEquals(Sake::Tests::getIds(chunks).joinIntoString(" "), juce::String("sake://test/Folder/Guide%20%281%29#guide-1 sake://test/Notes#notes-1"));
                     if(chunks.size() == 2_z)
                     {
                         expectEquals(chunks.at(0).collection, juce::String("Test"));
                         expectEquals(chunks.at(0).document, juce::String("Folder/Guide (1)"));
                         expectEquals(chunks.at(0).section, juce::String("Guide"));
                         expectEquals(chunks.at(0).content, juce::String("My guide"));
                     }
                 });
        testCase("Same Names In Two Collections", [&]()
                 {
                     // The URIs of the chunks contain their collection, so two documents can have the same name
                     TemporaryDirectory const repository;
                     for(auto const* id : {"first", "second"})
                     {
                         repository.writeManifest(id, id);
                         repository.write(juce::String(id) + "/Guide.md", "# Guide\n## Setup\nSetup");
                     }
                     auto const collections = Sake::Collection::findCollections(repository.getFile(), 1200).value;
                     expect(collections.size() == 2_z && collections.at(0).getChunks().size() == 1_z && collections.at(1).getChunks().size() == 1_z);
                     if(collections.size() == 2_z)
                     {
                         expectEquals(collections.at(0).getChunks().front().id, juce::String("sake://first/Guide#setup-1"));
                         expectEquals(collections.at(1).getChunks().front().id, juce::String("sake://second/Guide#setup-1"));
                     }
                 });
    }

    void testChunks()
    {
        namespace Ast = Sake::Ast;
        using Sake::Tests::createSection;
        using Sake::Tests::getIds;
        beginTest("Chunks");

        juce::StringArray words;
        for(auto i = 0; i < 100; ++i)
        {
            words.add("word" + juce::String(i));
        }
        auto const createDocument = [&](juce::String const& documentName)
        {
            Ast::Document document;
            document.name = documentName;
            document.sections.push_back(createSection({"Title", "Section"}, "First line\n" + words.joinIntoString(" ") + "\nLast line"));
            return document;
        };
        static auto constexpr maxChunkLength = 64;
        auto const chunks = splitDocument(createDocument("Document"), maxChunkLength);

        testCase("Split Long Lines", [&]()
                 {
                     expect(chunks.size() > 1_z);
                     for(auto const& chunk : chunks)
                     {
                         expect(chunk.content.isNotEmpty());
                         expect(chunk.content.length() <= maxChunkLength, chunk.content);
                         expectEquals(chunk.document, juce::String("Document"));
                         expectEquals(chunk.section, juce::String("Title > Section"));
                     }
                 });
        testCase("Keep All Content", [&]()
                 {
                     juce::StringArray contents;
                     for(auto const& chunk : chunks)
                     {
                         contents.add(chunk.content);
                     }
                     auto const expected = juce::StringArray::fromTokens("First line " + words.joinIntoString(" ") + " Last line", " ", "");
                     auto const result = juce::StringArray::fromTokens(contents.joinIntoString("\n"), " \n", "");
                     expect(result == expected, result.joinIntoString(" "));
                 });
        testCase("Unique Fragments", [&]()
                 {
                     expectEquals(chunks.front().id, juce::String("section-1"));
                     std::set<juce::String> ids;
                     for(auto const& chunk : chunks)
                     {
                         ids.insert(chunk.id);
                     }
                     expectEquals(ids.size(), chunks.size());
                 });
        testCase("Short Fragments", [&]()
                 {
                     Ast::Document guide;
                     guide.name = "Guides/My Guide";
                     // The title of the document is ignored (the document is used for the content before the headings)
                     guide.sections.push_back(createSection({"My Guide"}, "Introduction"));
                     // The last heading is not unique: all the headings are used
                     guide.sections.push_back(createSection({"My Guide", "Track", "Preset"}, "Track preset"));
                     guide.sections.push_back(createSection({"My Guide", "Group", "Preset"}, "Group preset"));
                     // All the headings are not unique: a suffix is added
                     guide.sections.push_back(createSection({"My Guide", "Export"}, "First export"));
                     guide.sections.push_back(createSection({"My Guide", "Export"}, "Second export"));
                     expectEquals(getIds(splitDocument(guide, 1200)).joinIntoString(" "), juce::String("my-guide-1 track-preset-1 group-preset-1 export-1 export-2-1"));

                     // The title is compared without punctuation and only the last heading is used
                     Ast::Document tutorial;
                     tutorial.name = "How to do it";
                     tutorial.sections.push_back(createSection({"How to do it?", "Parameters", "Window Size"}, "Content"));
                     expectEquals(getIds(splitDocument(tutorial, 1200)).joinIntoString(" "), juce::String("window-size-1"));
                 });
        testCase("Oversized Words", [&]()
                 {
                     // A word that exceeds the maximum length is kept whole in its own chunk
                     auto const longWord = juce::String::repeatedString("a", maxChunkLength * 2);
                     Ast::Document document;
                     document.name = "Document";
                     document.sections.push_back(createSection({"Section"}, "before " + longWord + " after"));
                     auto const result = splitDocument(document, maxChunkLength);
                     expectEquals(result.size(), 3_z);
                     if(result.size() == 3_z)
                     {
                         expectEquals(result.at(0).content, juce::String("before"));
                         expectEquals(result.at(1).content, longWord);
                         expectEquals(result.at(2).content, juce::String("after"));
                     }
                 });
        testCase("Links And Images", [&]()
                 {
                     // A long line is split at the spaces, but not at the spaces of a link or an image
                     auto const resolver = []([[maybe_unused]] Sake::Link::Type type, juce::String const& destination)
                     {
                         return "sake://partiels/" + destination;
                     };
                     auto const document = Ast::parseMarkdown("# Section\nSome words before the image ![The window size parameter of the spectrogram](images/window%20size.png \"Window size\") and some words after the image, then [the export of the results](Export.md) at the end.", "Document", resolver);
                     auto const result = splitDocument(document, 64);
                     juce::StringArray contents;
                     for(auto const& chunk : result)
                     {
                         contents.add(chunk.content);
                     }
                     auto const image = juce::String("![The window size parameter of the spectrogram](sake://partiels/images/window%20size.png \"Window size\")");
                     auto const link = juce::String("[the export of the results](sake://partiels/Export.md)");
                     expect(contents.contains(image) && contents.joinIntoString("\n").contains(link), contents.joinIntoString("\n"));

                     // The chunks of the link and of the image have their text and their link
                     auto const imageChunk = std::find_if(result.cbegin(), result.cend(), [&](auto const& chunk)
                                                          {
                                                              return chunk.content == image;
                                                          });
                     expect(imageChunk != result.cend());
                     if(imageChunk != result.cend())
                     {
                         expectEquals(imageChunk->text, juce::String("The window size parameter of the spectrogram (Window size)"));
                         expect(imageChunk->links.size() == 1_z && imageChunk->links.front().type == Sake::Link::Type::image && imageChunk->links.front().title == "Window size");
                     }
                     juce::StringArray texts;
                     for(auto const& chunk : result)
                     {
                         texts.add(chunk.text);
                         for(auto const& chunkLink : chunk.links)
                         {
                             expect(chunk.content.contains("](" + chunkLink.destination), chunk.content);
                         }
                     }
                     expect(!texts.joinIntoString(" ").contains("sake://"), texts.joinIntoString("\n"));
                     expect(texts.joinIntoString(" ").contains("the export of the results"), texts.joinIntoString("\n"));
                 });
        testCase("Sections", [&]()
                 {
                     Ast::Document document;
                     document.name = "Manual";
                     document.sections.push_back(createSection({}, "Introduction"));
                     document.sections.push_back(createSection({"Chapter"}, "\n\n"));
                     document.sections.push_back(createSection({"Chapter", "Part"}, "First line\r\nSecond line\r\n"));
                     document.sections.push_back(createSection({"Appendix"}, "Notes"));
                     auto const result = splitDocument(document, 1200);
                     expectEquals(getIds(result).joinIntoString(" "), juce::String("manual-1 part-1 appendix-1"));
                     if(result.size() == 3_z)
                     {
                         // The content before the first heading has no section
                         expectEquals(result.at(0).section, juce::String());
                         // The sections without content are ignored and the carriage returns are removed
                         expectEquals(result.at(1).section, juce::String("Chapter > Part"));
                         expectEquals(result.at(1).content, juce::String("First line\nSecond line"));
                     }
                 });
    }

    void testLinks()
    {
        beginTest("Links");

        auto const collections = Sake::Collection::findCollections(Sake::Tests::getResourcesDirectory().getChildFile("repository"), 1200).value;
        auto const partiels = std::find_if(collections.cbegin(), collections.cend(), [](auto const& collection)
                                           {
                                               return collection.getId() == "partiels";
                                           });
        expect(partiels != collections.cend());
        if(partiels == collections.cend())
        {
            return;
        }

        testCase("Image Resolution", [&]()
                 {
                     LinkContext const context{"partiels", partiels->getDirectory(), "Spectrogram", partiels->getResources()};
                     auto const resolveImage = [&](juce::String const& destination)
                     {
                         return resolveLink(context, Sake::Link::Type::image, destination);
                     };
                     expectEquals(resolveImage("images/window-size.png"), juce::String("sake://partiels/images/window-size.png"));
                     // The images on the internet keep their URL
                     expectEquals(resolveImage("https://partiels.ircam.fr/logo.png"), juce::String("https://partiels.ircam.fr/logo.png"));

                     // clang-format off
                     std::vector<std::pair<juce::String, juce::String>> const invalidDestinations
                     {
                           {"../misplaced/image.png", "outside the directory of the collection"}
                         , {"missing.png", "does not exist"}
                         , {"Export.md", "format is not supported"}
                         , {"/images/window-size.png", "relative paths"}
                         , {"data:image/png;base64,AAAA", "relative paths"}
                     };
                     // clang-format on
                     for(auto const& entry : invalidDestinations)
                     {
                         auto const& destination = entry.first;
                         auto const& reason = entry.second;
                         auto const error = Sake::Tests::getErrorMessage([&]()
                                                                         {
                                                                             resolveImage(destination);
                                                                         });
                         expect(error.contains(reason) && error.contains("The image " + destination + " of the document Spectrogram of the collection partiels"), destination + " -> " + error);
                     }
                 });
        testCase("Link Resolution", [&]()
                 {
                     LinkContext const context{"partiels", partiels->getDirectory(), "Spectrogram", partiels->getResources()};
                     auto const resolve = [&](juce::String const& destination)
                     {
                         return resolveLink(context, Sake::Link::Type::link, destination);
                     };
                     // The links to the resources are replaced by their URIs (with the anchor for a document)
                     expectEquals(resolve("Export.md"), juce::String("sake://partiels/Export"));
                     expectEquals(resolve("Export.md#export-an-image"), juce::String("sake://partiels/Export#export-an-image"));
                     expectEquals(resolve("#window-size"), juce::String("sake://partiels/Spectrogram#window-size"));
                     expectEquals(resolve("images/window-size.png"), juce::String("sake://partiels/images/window-size.png"));
                     // The URLs are kept
                     expectEquals(resolve("https://partiels.ircam.fr"), juce::String("https://partiels.ircam.fr"));
                     expectEquals(resolve("mailto:partiels@ircam.fr"), juce::String("mailto:partiels@ircam.fr"));

                     // clang-format off
                     std::vector<std::pair<juce::String, juce::String>> const invalidDestinations
                     {
                           {"../../practices/spectral-analysis/Fourier%20Transform.md", "outside the directory of the collection"}
                         , {"Missing.md", "does not exist"}
                         , {"README.md", "not a resource of the collection"}
                         , {"queries.json", "not a resource of the collection"}
                         , {"/Export.md", "relative paths"}
                     };
                     // clang-format on
                     for(auto const& entry : invalidDestinations)
                     {
                         auto const& destination = entry.first;
                         auto const& reason = entry.second;
                         auto const error = Sake::Tests::getErrorMessage([&]()
                                                                         {
                                                                             resolve(destination);
                                                                         });
                         expect(error.contains(reason) && error.contains("The link " + destination + " of the document Spectrogram"), destination + " -> " + error);
                     }
                 });
        testCase("Encoded Paths", [&]()
                 {
                     TemporaryDirectory const directory;
                     directory.writeManifest("", "test");
                     directory.write("Guides/images/window size (1).png", "image");
                     directory.write("Guides/Spectrogram.md", "# Spectrogram\nSee ![the window](images/window%20size%20(1).png) and [the other guide](Other%20Guide.md).");
                     directory.write("Guides/Other Guide.md", "# Other Guide\nSee [the spectrogram](Spectrogram.md#spectrogram).");
                     auto const found = Sake::Collection::findCollections(directory.getFile(), 1200);
                     expect(found.errors.isEmpty() && found.value.size() == 1_z, found.errors.joinIntoString("\n"));
                     if(found.value.size() != 1_z)
                     {
                         return;
                     }
                     // The paths are resolved from the directory of the document and the URIs are percent-encoded
                     auto const chunks = found.value.front().findChunks("sake://test/Guides/Spectrogram");
                     expect(chunks.size() == 1_z && chunks.front().content == "See ![the window](sake://test/Guides/images/window%20size%20%281%29.png) and [the other guide](sake://test/Guides/Other%20Guide).", chunks.empty() ? juce::String() : chunks.front().content);
                 });
        testCase("Unresolved Links", [&]()
                 {
                     // The links and the images that cannot be resolved only keep their text and are reported
                     TemporaryDirectory const directory;
                     directory.writeManifest("", "test");
                     directory.write("Guide.md", "# Guide\nSee ![the missing image](missing.png) and [the missing guide](Missing.md).");
                     auto const found = Sake::Collection::findCollections(directory.getFile(), 1200);
                     expect(found.value.size() == 1_z && found.value.front().getChunks().size() == 1_z);
                     if(found.value.size() == 1_z && found.value.front().getChunks().size() == 1_z)
                     {
                         expectEquals(found.value.front().getChunks().front().content, juce::String("See the missing image and the missing guide."));
                     }
                     expectEquals(found.errors.size(), 2);
                     expect(found.errors.joinIntoString("\n").contains("missing.png") && found.errors.joinIntoString("\n").contains("Missing.md"), found.errors.joinIntoString("\n"));
                 });
        testCase("Repository", [&]()
                 {
                     auto const chunks = partiels->findChunks("sake://partiels/Spectrogram#window-size-1");
                     expect(chunks.size() == 1_z);
                     if(chunks.size() == 1_z)
                     {
                         expect(chunks.front().content.contains("![Window size parameter in the properties of the spectrogram track](sake://partiels/images/window-size.png)"), chunks.front().content);
                         // The text that is embedded only keeps the alternative text, and the image is a link of the chunk
                         expect(chunks.front().text.endsWith("reduces the time resolution.\nWindow size parameter in the properties of the spectrogram track"), chunks.front().text);
                         expect(chunks.front().links.size() == 1_z && chunks.front().links.front().destination == "sake://partiels/images/window-size.png");
                     }
                     // The links of the guide designate a section of another document, an image, a sound, a section of
                     // the guide, and a website, and the text that is embedded replaces them with their text and title
                     auto const markers = partiels->findChunks("sake://partiels/Guides/Analysis Workflow#markers");
                     expect(markers.size() == 1_z);
                     if(markers.size() == 1_z)
                     {
                         juce::StringArray links;
                         for(auto const& link : markers.front().links)
                         {
                             links.add(link.destination + " [" + link.text + "] [" + link.title + "]");
                         }
                         expectEquals(links.joinIntoString("\n"), juce::String("sake://partiels/images/markers.png [Markers of a track] [Onsets detected by the plugin on the waveform]\n"
                                                                               "sake://partiels/sounds/click.wav [reference click] [Metronome click]"));
                         expectEquals(markers.front().text, juce::String("The markers of a track are displayed over the waveform: Markers of a track (Onsets detected by the plugin on the waveform)\n"
                                                                         "To check the timing of the markers, compare them with a reference click (Metronome click)."));
                     }
                     auto const workflow = partiels->findChunks("sake://partiels/Guides/Analysis%20Workflow");
                     juce::StringArray destinations;
                     for(auto const& chunk : workflow)
                     {
                         expect(!chunk.text.contains("sake://") && !chunk.text.contains("https://"), chunk.text);
                         for(auto const& link : chunk.links)
                         {
                             destinations.add(link.destination);
                         }
                     }
                     expectEquals(destinations.joinIntoString(" "), juce::String("sake://partiels/Spectrogram#display-a-spectrogram https://www.vamp-plugins.org sake://partiels/images/markers.png sake://partiels/sounds/click.wav sake://partiels/Export#export-the-results-to-a-csv-file sake://partiels/Guides/Analysis%20Workflow#prepare-the-analysis"));
                     auto const* sound = partiels->findResource("sake://partiels/sounds/click.wav");
                     expect(sound != nullptr && sound->type == Sake::Resource::Type::audio && sound->mimeType == "audio/wav");

                     // The URI of the image of the chunk designates its resource
                     auto const* image = partiels->findResource("sake://partiels/images/window-size.png");
                     expect(image != nullptr && image->file == partiels->getDirectory().getChildFile("images/window-size.png"));
                 });
    }

    void testUris()
    {
        beginTest("URIs");

        TemporaryDirectory const directory;
        directory.writeManifest("", "test");
        directory.write("Guide.md", "Introduction\n# Guide\n## Window Size\nFirst\n## Window Size\nSecond\n## Export\nExport");
        auto const found = Sake::Collection::findCollections(directory.getFile(), 1200);
        expect(found.value.size() == 1_z);
        if(found.value.size() != 1_z)
        {
            return;
        }
        auto const& collection = found.value.front();
        auto const findChunks = [&](juce::String const& uri)
        {
            return Sake::Tests::getIds(collection.findChunks(uri)).joinIntoString(" ");
        };

        testCase("Get URI", [&]()
                 {
                     expectEquals(Sake::Collection::getUri("test", "Guides/Window Size (1)"), juce::String("sake://test/Guides/Window%20Size%20%281%29"));
                     expectEquals(normalizeUri("sake://test/Guides/Window Size (1)#window-size-1"), juce::String("sake://test/Guides/Window%20Size%20%281%29#window-size-1"));
                     expectEquals(normalizeUri("https://example.com/a b"), juce::String("https://example.com/a b"));
                 });
        testCase("Find Chunks", [&]()
                 {
                     expectEquals(Sake::Tests::getIds(collection.getChunks()).joinIntoString(" "), juce::String("sake://test/Guide#guide-1 sake://test/Guide#window-size-1 sake://test/Guide#window-size-2-1 sake://test/Guide#export-1"));
                     // A chunk, the chunks of a section (with the anchor of a link), or the chunks of a document
                     expectEquals(findChunks("sake://test/Guide#export-1"), juce::String("sake://test/Guide#export-1"));
                     expectEquals(findChunks("sake://test/Guide#Export"), juce::String("sake://test/Guide#export-1"));
                     expectEquals(findChunks("sake://test/Guide#window-size"), juce::String("sake://test/Guide#window-size-1"));
                     expectEquals(findChunks("sake://test/Guide"), Sake::Tests::getIds(collection.getChunks()).joinIntoString(" "));
                     for(auto const* uri : {"sake://test/Guide#unknown", "sake://test/Guide#export-", "sake://test/Missing#export-1", "sake://other/Guide#export-1", "guide-export-1"})
                     {
                         expect(collection.findChunks(uri).empty(), uri);
                     }
                 });
    }
};

static CollectionTest collectionTest;

#endif
