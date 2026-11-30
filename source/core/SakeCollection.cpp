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
        juce::StringArray authors;
    };

    void from_json(nlohmann::json const& json, Manifest& manifest)
    {
        manifest.id = json.value("id", manifest.id);
        manifest.title = json.value("title", manifest.title);
        manifest.description = json.value("description", manifest.description);
        // The authors are a list of strings, whose empty entries are ignored
        for(auto const& author : json.value("authors", std::vector<std::string>()))
        {
            auto const name = juce::String::fromUTF8(author.c_str()).trim();
            if(name.isNotEmpty())
            {
                manifest.authors.add(name);
            }
        }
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

    // Gets the type and the MIME type of a media file or of a script from its extension (nothing if its format is not
    // supported)
    std::optional<std::pair<Sake::Resource::Type, juce::String>> getMediaType(juce::File const& file)
    {
        auto const imageType = Sake::Images::getMimeType(file);
        if(imageType.isNotEmpty())
        {
            return std::make_pair(Sake::Resource::Type::image, imageType);
        }
        // clang-format off
        static std::vector<std::tuple<juce::String, Sake::Resource::Type, juce::String>> const types
        {
              {".wav", Sake::Resource::Type::audio, "audio/wav"}
            , {".aif", Sake::Resource::Type::audio, "audio/aiff"}
            , {".aiff", Sake::Resource::Type::audio, "audio/aiff"}
            , {".flac", Sake::Resource::Type::audio, "audio/flac"}
            , {".mp3", Sake::Resource::Type::audio, "audio/mpeg"}
            , {".ogg", Sake::Resource::Type::audio, "audio/ogg"}
            , {".m4a", Sake::Resource::Type::audio, "audio/mp4"}
            , {".py", Sake::Resource::Type::script, "text/x-python"}
            , {".sh", Sake::Resource::Type::script, "text/x-shellscript"}
            , {".bash", Sake::Resource::Type::script, "text/x-shellscript"}
            , {".zsh", Sake::Resource::Type::script, "text/x-shellscript"}
        };
        // clang-format on
        auto const extension = file.getFileExtension().toLowerCase();
        for(auto const& [typeExtension, type, mimeType] : types)
        {
            if(extension == typeExtension)
            {
                return std::make_pair(type, mimeType);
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

    // Creates the anchor of a heading like GitHub (github-slugger), so that the links of the documents designate the same
    // section on GitHub and in Sake: the heading in lowercase without its punctuation and its symbols, whose spaces are
    // replaced by dashes. The characters are classified without the locale (unlike iswalnum): the ASCII letters and
    // digits, the underscores, the dashes, and the other characters are kept, except the controls, the punctuation and
    // the symbols of Latin-1, the general and supplemental punctuation, the currency symbols, the arrows, the
    // mathematical and technical symbols, the shapes and the dingbats, the CJK and full-width punctuation, the variation
    // selectors, and the emojis.
    juce::String createAnchor(juce::String const& heading)
    {
        auto const isKept = [](juce::juce_wchar character)
        {
            if(character < 0x80)
            {
                return (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '_' || character == '-' || character == ' ';
            }
            // clang-format off
            static std::vector<std::pair<juce::juce_wchar, juce::juce_wchar>> const removedRanges
            {
                  {0x80, 0xA9}, {0xAB, 0xB4}, {0xB6, 0xB9}, {0xBB, 0xBF}, {0xD7, 0xD7}, {0xF7, 0xF7}
                , {0x2000, 0x206F}, {0x20A0, 0x20CF}, {0x2190, 0x2BFF}, {0x2E00, 0x2E7F}, {0x3000, 0x3003}, {0x3008, 0x3020}
                , {0xFE00, 0xFE0F}, {0xFE30, 0xFE4F}, {0xFF01, 0xFF0F}, {0xFF1A, 0xFF20}, {0xFF3B, 0xFF3E}, {0xFF40, 0xFF40}, {0xFF5B, 0xFF65}
                , {0x1F000, 0x1FAFF}
            };
            // clang-format on
            return std::none_of(removedRanges.cbegin(), removedRanges.cend(), [&](auto const& range)
                                {
                                    return character >= range.first && character <= range.second;
                                });
        };
        juce::String anchor;
        for(auto const character : heading.toLowerCase())
        {
            if(isKept(character))
            {
                anchor << (character == ' ' ? juce::juce_wchar('-') : character);
            }
        }
        return anchor;
    }

    // Gets the sections of a parsed document. The fragments are copied by the model from search_docs to load_docs, so
    // they must be short and readable: the last heading of the section (the first heading is ignored when it is the title
    // of the document, and the document is used without heading), all the headings when the last heading is not unique
    // in the document, and a numeric suffix as a last resort. The anchors are created like GitHub, which adds an index
    // to the anchors already used (-1, -2...).
    std::vector<Sake::Section> getSections(Sake::Ast::Document const& document)
    {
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
        // The fragment of a chunk is the fragment of its section followed by a dot and an index: the fragments of the
        // sections have no dot (see slugify), so a fragment designates either a chunk or a section, and unique fragments
        // of sections give unique fragments of chunks
        std::vector<Sake::Section> sections;
        std::set<juce::String> usedFragments;
        std::map<juce::String, int> anchorOccurrences;
        for(auto i = 0_z; i < document.sections.size(); ++i)
        {
            auto const& base = std::count(shortBases.cbegin(), shortBases.cend(), shortBases.at(i)) > 1 ? fullBases.at(i) : shortBases.at(i);
            Sake::Section section;
            section.fragment = base;
            for(auto suffix = 2; !usedFragments.insert(section.fragment).second; ++suffix)
            {
                section.fragment = base + "-" + juce::String(suffix);
            }
            section.level = document.sections.at(i).level;
            if(section.level > 0)
            {
                auto const anchor = createAnchor(document.sections.at(i).heading);
                section.anchor = anchor;
                while(anchorOccurrences.count(section.anchor) > 0_z)
                {
                    section.anchor = anchor + "-" + juce::String(++anchorOccurrences[anchor]);
                }
                anchorOccurrences[section.anchor] = 0;
            }
            sections.push_back(std::move(section));
        }
        return sections;
    }

    // Splits the sections of a parsed document into chunks whose identifiers are their fragments (unique in the
    // document), and whose document is the name of the document (the collection is not set)
    std::vector<Sake::Chunk> splitDocument(Sake::Ast::Document const& document, int maxChunkLength)
    {
        auto const sections = getSections(document);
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
                    chunk.id = sections.at(sectionIndex).fragment + "." + juce::String(chunkIndex);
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
        juce::File documentsDirectory;
        juce::String documentName;
        std::vector<Sake::Resource> const& resources;
    };

    // Resolves the destination of a link or an image of a document of a collection: the URLs are kept (only http and
    // https for the images), the anchors designate a section of the document, and the other destinations must be paths
    // relative to the document (that can be percent-encoded) of a resource of the collection (an image for an image),
    // whose URI is the destination. The anchor of a link to a document designates the section whose heading has this
    // anchor (see createAnchor), replaced by the fragment of the section. Throws an error with the reason otherwise.
    juce::String resolveLink(LinkContext const& context, Sake::Link::Type type, juce::String const& destination)
    {
        auto const isImage = type == Sake::Link::Type::image;
        auto const trimmedDestination = destination.trim();
        auto const documentUri = Sake::Collection::getUri(context.collectionId, context.documentName);
        auto const createError = [&](juce::String const& imageMessage, juce::String const& linkMessage)
        {
            return Sake::Error((isImage ? imageMessage : linkMessage).replace("DSTSTR", destination).replace("DOCNAME", context.documentName).replace("IDSTR", context.collectionId));
        };
        // The anchors are percent-decoded and compared in lowercase (an empty anchor designates the document)
        auto const resolveAnchor = [&](Sake::Resource const& document, juce::String const& anchor)
        {
            auto const decodedAnchor = decodeSegment(anchor).toLowerCase();
            if(decodedAnchor.isEmpty())
            {
                return document.id;
            }
            auto const section = std::find_if(document.sections.cbegin(), document.sections.cend(), [&](auto const& candidate)
                                              {
                                                  return candidate.level > 0 && candidate.anchor == decodedAnchor;
                                              });
            if(section == document.sections.cend())
            {
                throw Sake::Error(juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: the document TGTNAME has no heading whose anchor is ANCSTR.").replace("DSTSTR", destination).replace("DOCNAME", context.documentName).replace("IDSTR", context.collectionId).replace("TGTNAME", document.title).replace("ANCSTR", decodedAnchor));
            }
            return document.id + "#" + section->fragment;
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
                auto const document = std::find_if(context.resources.cbegin(), context.resources.cend(), [&](auto const& resource)
                                                   {
                                                       return resource.id == documentUri;
                                                   });
                return document != context.resources.cend() ? resolveAnchor(*document, trimmedDestination.substring(1)) : documentUri;
            }
        }
        auto const fragment = isImage ? juce::String() : trimmedDestination.fromFirstOccurrenceOf("#", true, false);
        auto const path = decodeSegment(isImage ? trimmedDestination : trimmedDestination.upToFirstOccurrenceOf("#", false, false));
        if(path.isEmpty() || path.containsChar(':') || juce::File::isAbsolutePath(path))
        {
            throw createError(juce::translate("The image DSTSTR of the document DOCNAME of the collection IDSTR is ignored: only the relative paths and the URLs are supported."), juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: only the relative paths, the anchors, and the URLs are supported."));
        }
        auto const file = context.documentsDirectory.getChildFile(context.documentName).getParentDirectory().getChildFile(path);
        if(!file.isAChildOf(context.documentsDirectory))
        {
            throw createError(juce::translate("The image DSTSTR of the document DOCNAME of the collection IDSTR is ignored: it is outside the documents directory of the collection."), juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: it is outside the documents directory of the collection."));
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
            throw createError({}, juce::translate("The link DSTSTR of the document DOCNAME of the collection IDSTR is ignored: it is not a resource of the collection (a Markdown document, an image, a sound, or a script)."));
        }
        return resource->type == Sake::Resource::Type::text ? resolveAnchor(*resource, fragment.substring(1)) : resource->id;
    }

    // Gets the resources of a documents directory and its subdirectories (sorted by path): the Markdown documents (.md,
    // except the empty files), whose names are their relative paths without extension, separated by slashes on all the
    // platforms (so that they can be referenced in the judged queries), and the media files and the scripts in a
    // supported format, whose names are their relative paths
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
                if(text.trim().isNotEmpty())
                {
                    auto const name = relativePath.upToLastOccurrenceOf(".", false, false);
                    resources.push_back({Sake::Resource::Type::text, Sake::Collection::getUri(collectionId, name), name, text, "text/markdown", file, {}, {}});
                }
            }
            else if(auto const mediaType = getMediaType(file))
            {
                // The text of a script is kept, so that it is returned as it is
                auto const content = mediaType->first == Sake::Resource::Type::script ? file.loadFileAsString() : juce::String();
                resources.push_back({mediaType->first, Sake::Collection::getUri(collectionId, relativePath), relativePath, content, mediaType->second, file, {}, {}});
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

juce::StringArray const& Sake::Collection::getAuthors() const noexcept
{
    return mAuthors;
}

juce::File const& Sake::Collection::getDirectory() const noexcept
{
    return mDirectory;
}

juce::File Sake::Collection::getDocumentsDirectory() const
{
    return mDirectory.getChildFile(documentsDirectoryName);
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
    // The URI of a chunk, whose fragment is the fragment of its section followed by a dot and an index (the fragments of
    // the sections have no dot)
    auto const fragment = normalizedUri.fromFirstOccurrenceOf("#", false, false).toLowerCase();
    if(fragment.containsChar('.'))
    {
        auto const chunk = std::find_if(resource->chunks.cbegin(), resource->chunks.cend(), [&](auto const& candidate)
                                        {
                                            return candidate.id.fromFirstOccurrenceOf("#", false, false) == fragment;
                                        });
        return chunk != resource->chunks.cend() ? std::vector<Chunk>{*chunk} : std::vector<Chunk>{};
    }
    // The URI of a section: the chunks of the section and of its subsections (the following sections whose headings have
    // a higher level)
    auto const section = std::find_if(resource->sections.cbegin(), resource->sections.cend(), [&](auto const& candidate)
                                      {
                                          return candidate.fragment == fragment;
                                      });
    if(section == resource->sections.cend())
    {
        return {};
    }
    std::set<juce::String> sectionFragments{section->fragment};
    for(auto subsection = std::next(section); subsection != resource->sections.cend() && subsection->level > section->level; ++subsection)
    {
        sectionFragments.insert(subsection->fragment);
    }
    std::vector<Chunk> chunks;
    for(auto const& chunk : resource->chunks)
    {
        if(sectionFragments.count(chunk.id.fromFirstOccurrenceOf("#", false, false).upToLastOccurrenceOf(".", false, false)) > 0_z)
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
            // The documents, the media files, and the scripts are in the documents directory (the collections of the
            // first versions had their documents next to collection.json)
            auto const documentsDirectory = collectionDirectory.getChildFile(documentsDirectoryName);
            if(!documentsDirectory.isDirectory())
            {
                throw Error(juce::translate("The collection DIRNAME is ignored: it has no documents directory (its documents, media files, and scripts must be in DOCSPATH).").replace("DIRNAME", collectionDirectory.getFullPathName()).replace("DOCSPATH", documentsDirectory.getFullPathName()));
            }

            Collection collection;
            collection.mId = manifest.id;
            collection.mTitle = manifest.title;
            collection.mDescription = manifest.description;
            collection.mAuthors = manifest.authors;
            collection.mDirectory = collectionDirectory;
            collection.mResources = loadResources(collection.mId, documentsDirectory);
            // The sections of all the documents are known before their links are resolved, so that the anchors of the
            // links designate them
            for(auto& resource : collection.mResources)
            {
                if(resource.type == Resource::Type::text)
                {
                    resource.sections = getSections(Ast::parseMarkdown(resource.content, resource.title));
                }
            }
            // The documents are split into chunks once all the resources are known, so that their links can be resolved
            for(auto& resource : collection.mResources)
            {
                if(resource.type != Resource::Type::text)
                {
                    continue;
                }
                LinkContext const context{collection.mId, documentsDirectory, resource.title, collection.mResources};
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
        testAnchors();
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

        // Writes a collection.json file and creates the documents directory of the collection
        void writeManifest(juce::String const& path, juce::String const& id, juce::String const& title = "Title") const
        {
            auto const prefix = path.isEmpty() ? juce::String() : path + "/";
            write(prefix + "collection.json", juce::String(R"({"id": "IDSTR", "title": "TITLE"})").replace("IDSTR", id).replace("TITLE", title));
            getFile().getChildFile(prefix + "documents").createDirectory();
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

                     // The description and the authors are optional
                     auto const practice = parseManifest(R"({"id": "orchestration", "title": "Orchestration"})");
                     expect(practice.description.isEmpty());
                     expect(practice.authors.isEmpty());

                     // The authors are trimmed and the empty authors are ignored
                     auto const authors = parseManifest(R"({"id": "bach", "title": "bach", "authors": [" Andrea Agostini - Conservatorio di Torino ", "", "Daniele Ghisi <daniele@example.com>"]})");
                     expectEquals(authors.authors.joinIntoString("|"), juce::String("Andrea Agostini - Conservatorio di Torino|Daniele Ghisi <daniele@example.com>"));
                 });
        testCase("Invalid Manifests", [&]()
                 {
                     // clang-format off
                     std::vector<std::pair<juce::String, juce::String>> const manifests
                     {
                           {"{", "parse_error"}
                         , {"[]", "type_error"}
                         , {R"({"id": "bach", "title": "Bach", "description": 1})", "type_error"}
                         , {R"({"id": "bach", "title": "Bach", "authors": "Andrea Agostini"})", "type_error"}
                         , {R"({"id": "bach", "title": "Bach", "authors": [1]})", "type_error"}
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
                     expect(collections.at(0).getDocumentsDirectory() == collections.at(0).getDirectory().getChildFile("documents"));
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
        testCase("Missing Documents Directory", [&]()
                 {
                     // A collection without documents directory (the format of the first versions, whose documents are
                     // next to collection.json) is ignored and reported
                     TemporaryDirectory const directory;
                     directory.write("old/collection.json", R"({"id": "old", "title": "Old"})");
                     directory.write("old/Guide.md", "# Guide\nMy guide");
                     directory.writeManifest("valid", "valid");
                     auto const old = Sake::Collection::findCollections(directory.getFile(), 1200);
                     expectEquals(getIds(old.value), juce::String("valid"));
                     expect(old.errors.size() == 1 && old.errors[0].contains("has no documents directory"), old.errors.joinIntoString("\n"));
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
        directory.write("README.md", "# Readme\nFor the contributors");
        directory.write("Outside.md", "# Outside\nOutside the documents directory");
        directory.write("tools/outside.py", "print('outside')");
        directory.write("documents/Notes.md", "# Notes\nMy notes");
        directory.write("documents/Empty.md", " \n");
        directory.write("documents/Ignored.txt", "# Ignored\nText");
        directory.write("documents/Folder/Guide (1).md", "# Guide\nMy guide");
        directory.write("documents/images/window size.png", "image");
        directory.write("documents/sounds/note.WAV", "sound");
        directory.write("documents/scripts/analyze.py", "print('analyze')\n");
        directory.write("documents/scripts/run.sh", "#!/bin/sh\necho run\n");
        auto const found = Sake::Collection::findCollections(directory.getFile(), 1200);
        expect(found.errors.isEmpty() && found.value.size() == 1_z, found.errors.joinIntoString("\n"));
        if(found.value.size() != 1_z)
        {
            return;
        }
        auto const& collection = found.value.front();

        testCase("Documents And Media", [&]()
                 {
                     // The resources are the files of the documents directory sorted by path, the names of the documents
                     // use slashes on all the platforms and have no extension, and the empty documents, the other
                     // files, and the files outside the documents directory are ignored
                     juce::StringArray resources;
                     for(auto const& resource : collection.getResources())
                     {
                         resources.add(resource.title + " (" + resource.mimeType + ") " + resource.id);
                     }
                     expectEquals(resources.joinIntoString("\n"), juce::String("Folder/Guide (1) (text/markdown) sake://test/Folder/Guide%20%281%29\n"
                                                                               "images/window size.png (image/png) sake://test/images/window%20size.png\n"
                                                                               "Notes (text/markdown) sake://test/Notes\n"
                                                                               "scripts/analyze.py (text/x-python) sake://test/scripts/analyze.py\n"
                                                                               "scripts/run.sh (text/x-shellscript) sake://test/scripts/run.sh\n"
                                                                               "sounds/note.WAV (audio/wav) sake://test/sounds/note.WAV"));
                     auto const* guide = collection.findResource("sake://test/Folder/Guide%20%281%29");
                     expect(guide != nullptr && guide->type == Sake::Resource::Type::text && guide->content == "# Guide\nMy guide");
                     expect(guide != nullptr && guide->file == directory.getFile().getChildFile("documents/Folder/Guide (1).md"));
                     auto const* sound = collection.findResource("sake://test/sounds/note.WAV");
                     expect(sound != nullptr && sound->type == Sake::Resource::Type::audio && sound->content.isEmpty() && sound->chunks.empty());
                     // The scripts keep their text and have no chunk
                     auto const* script = collection.findResource("sake://test/scripts/run.sh");
                     expect(script != nullptr && script->type == Sake::Resource::Type::script && script->content == "#!/bin/sh\necho run\n" && script->chunks.empty());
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
                     expectEquals(Sake::Tests::getIds(chunks).joinIntoString(" "), juce::String("sake://test/Folder/Guide%20%281%29#guide.1 sake://test/Notes#notes.1"));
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
                         repository.write(juce::String(id) + "/documents/Guide.md", "# Guide\n## Setup\nSetup");
                     }
                     auto const collections = Sake::Collection::findCollections(repository.getFile(), 1200).value;
                     expect(collections.size() == 2_z && collections.at(0).getChunks().size() == 1_z && collections.at(1).getChunks().size() == 1_z);
                     if(collections.size() == 2_z)
                     {
                         expectEquals(collections.at(0).getChunks().front().id, juce::String("sake://first/Guide#setup.1"));
                         expectEquals(collections.at(1).getChunks().front().id, juce::String("sake://second/Guide#setup.1"));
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
                     expectEquals(chunks.front().id, juce::String("section.1"));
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
                     expectEquals(getIds(splitDocument(guide, 1200)).joinIntoString(" "), juce::String("my-guide.1 track-preset.1 group-preset.1 export.1 export-2.1"));

                     // The title is compared without punctuation and only the last heading is used
                     Ast::Document tutorial;
                     tutorial.name = "How to do it";
                     tutorial.sections.push_back(createSection({"How to do it?", "Parameters", "Window Size"}, "Content"));
                     expectEquals(getIds(splitDocument(tutorial, 1200)).joinIntoString(" "), juce::String("window-size.1"));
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
                     expectEquals(getIds(result).joinIntoString(" "), juce::String("manual.1 part.1 appendix.1"));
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
                     LinkContext const context{"partiels", partiels->getDocumentsDirectory(), "Spectrogram", partiels->getResources()};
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
                           {"../misplaced/image.png", "outside the documents directory of the collection"}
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
                     LinkContext const context{"partiels", partiels->getDocumentsDirectory(), "Spectrogram", partiels->getResources()};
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
                           {"../../../practices/spectral-analysis/documents/Fourier%20Transform.md", "outside the documents directory of the collection"}
                         , {"../README.md", "outside the documents directory of the collection"}
                         , {"../queries.json", "outside the documents directory of the collection"}
                         , {"Missing.md", "does not exist"}
                         , {"README.md", "does not exist"}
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
                     directory.write("documents/Guides/images/window size (1).png", "image");
                     directory.write("documents/Guides/Spectrogram.md", "# Spectrogram\nSee ![the window](images/window%20size%20(1).png) and [the other guide](Other%20Guide.md).");
                     directory.write("documents/Guides/Other Guide.md", "# Other Guide\nSee [the spectrogram](Spectrogram.md#spectrogram).");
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
        testCase("Scripts", [&]()
                 {
                     // The links to the scripts are replaced by their URIs, and the scripts cannot be images
                     TemporaryDirectory const directory;
                     directory.writeManifest("", "test");
                     directory.write("documents/scripts/export partials.py", "print('export')");
                     directory.write("documents/Guide.md", "# Guide\nRun [the export script](scripts/export%20partials.py \"Export the partials\") and ![the script](scripts/export%20partials.py).");
                     auto const found = Sake::Collection::findCollections(directory.getFile(), 1200);
                     expect(found.value.size() == 1_z && found.value.front().getChunks().size() == 1_z);
                     if(found.value.size() == 1_z && found.value.front().getChunks().size() == 1_z)
                     {
                         auto const chunk = found.value.front().getChunks().front();
                         expectEquals(chunk.content, juce::String("Run [the export script](sake://test/scripts/export%20partials.py \"Export the partials\") and the script."));
                         expect(chunk.links.size() == 1_z && chunk.links.front().destination == "sake://test/scripts/export%20partials.py");
                     }
                     expect(found.errors.size() == 1 && found.errors[0].contains("format is not supported"), found.errors.joinIntoString("\n"));
                 });
        testCase("Unresolved Links", [&]()
                 {
                     // The links and the images that cannot be resolved only keep their text and are reported
                     TemporaryDirectory const directory;
                     directory.writeManifest("", "test");
                     directory.write("documents/Guide.md", "# Guide\nSee ![the missing image](missing.png) and [the missing guide](Missing.md).");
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
                     auto const chunks = partiels->findChunks("sake://partiels/Spectrogram#window-size.1");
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
                     expect(image != nullptr && image->file == partiels->getDocumentsDirectory().getChildFile("images/window-size.png"));
                 });
    }

    void testAnchors()
    {
        beginTest("Anchors");

        testCase("Create Anchor", [&]()
                 {
                     // Like GitHub: the punctuation and the symbols are removed, and each space is replaced by a dash
                     expectEquals(createAnchor("Load & Save"), juce::String("load--save"));
                     expectEquals(createAnchor("C++ API"), juce::String("c-api"));
                     expectEquals(createAnchor("Step 1: Setup"), juce::String("step-1-setup"));
                     expectEquals(createAnchor("snake_case (v2.0)"), juce::String("snake_case-v20"));
                     expectEquals(createAnchor(juce::CharPointer_UTF8("Caf\xc3\xa9 cr\xc3\xa8me")), juce::String(juce::CharPointer_UTF8("caf\xc3\xa9-cr\xc3\xa8me")));
                     expectEquals(createAnchor(juce::CharPointer_UTF8("A \xe2\x80\x94 B \xc2\xabquoted\xc2\xbb")), juce::String("a--b-quoted"));
                     expectEquals(createAnchor(juce::CharPointer_UTF8("\xe2\x9c\x85 Done \xf0\x9f\x8e\xb5")), juce::String("-done-"));
                 });
        testCase("Duplicate Headings", [&]()
                 {
                     // The anchors already used are followed by an index, and the content before the first heading has
                     // no anchor
                     auto const sections = getSections(Sake::Ast::parseMarkdown("Introduction\n# Guide\n## Window Size\nA\n## Window Size\nB\n## Window Size 1\nC", "Guide"));
                     juce::StringArray anchors;
                     juce::StringArray fragments;
                     for(auto const& section : sections)
                     {
                         anchors.add(section.anchor);
                         fragments.add(section.fragment + ":" + juce::String(section.level));
                     }
                     expectEquals(anchors.joinIntoString(" "), juce::String(" guide window-size window-size-1 window-size-1-1"));
                     expectEquals(fragments.joinIntoString(" "), juce::String("guide:0 guide-2:1 window-size:2 window-size-2:2 window-size-1:2"));
                 });

        TemporaryDirectory const directory;
        directory.writeManifest("", "test");
        directory.write("documents/Guide.md", juce::CharPointer_UTF8("# Guide\nSee [the second window](#window-size-1), [the files](Export.md#Load--Save), [the coffee](#caf%C3%A9), [the export](Export.md#), and [the missing section](#missing).\n## Window Size\nFirst\n## Window Size\nSecond\n## Caf\xc3\xa9\nCoffee"));
        directory.write("documents/Export.md", "# Export\n## Load & Save\nFiles\n## Parent\n### Child\nChild text\n#### Detail\nDetail text\n### Other Child\nOther text\n## Next\nNext text");
        auto const found = Sake::Collection::findCollections(directory.getFile(), 1200);
        expect(found.value.size() == 1_z);
        if(found.value.size() != 1_z)
        {
            return;
        }
        auto const& collection = found.value.front();

        testCase("Link Anchors", [&]()
                 {
                     // The anchors of the links are replaced by the fragments of their sections (percent-decoded and
                     // compared in lowercase), and a link whose anchor designates no heading only keeps its text
                     auto const* guide = collection.findResource("sake://test/Guide");
                     expect(guide != nullptr && guide->sections.size() == 4_z);
                     if(guide == nullptr || guide->sections.size() != 4_z)
                     {
                         return;
                     }
                     auto const coffee = guide->sections.at(3).fragment;
                     auto const chunks = collection.findChunks("sake://test/Guide#guide.1");
                     expect(chunks.size() == 1_z);
                     if(chunks.size() == 1_z)
                     {
                         expectEquals(chunks.front().content, "See [the second window](sake://test/Guide#window-size-2), [the files](sake://test/Export#load-save), [the coffee](sake://test/Guide#" + coffee + "), [the export](sake://test/Export), and the missing section.");
                     }
                     expect(found.errors.size() == 1 && found.errors[0].contains("The link #missing of the document Guide of the collection test is ignored: the document Guide has no heading whose anchor is missing."), found.errors.joinIntoString("\n"));
                 });
        testCase("Subsections", [&]()
                 {
                     // A section designates its chunks and those of its subsections, also when it has no content
                     auto const findChunks = [&](juce::String const& uri)
                     {
                         return Sake::Tests::getIds(collection.findChunks(uri)).joinIntoString(" ");
                     };
                     expectEquals(findChunks("sake://test/Export#parent"), juce::String("sake://test/Export#child.1 sake://test/Export#detail.1 sake://test/Export#other-child.1"));
                     expectEquals(findChunks("sake://test/Export#child"), juce::String("sake://test/Export#child.1 sake://test/Export#detail.1"));
                     expectEquals(findChunks("sake://test/Export#export"), Sake::Tests::getIds(collection.findChunks("sake://test/Export")).joinIntoString(" "));
                     expectEquals(findChunks("sake://test/Export#next"), juce::String("sake://test/Export#next.1"));
                     expectEquals(findChunks("sake://test/Export#child.1"), juce::String("sake://test/Export#child.1"));
                 });
    }

    void testUris()
    {
        beginTest("URIs");

        TemporaryDirectory const directory;
        directory.writeManifest("", "test");
        directory.write("documents/Guide.md", "Introduction\n# Guide\n## Window Size\nFirst\n## Window Size\nSecond\n## Export\nExport\n## Step\nStep\n## Step 1\nFirst step");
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
                     expectEquals(normalizeUri("sake://test/Guides/Window Size (1)#window-size.1"), juce::String("sake://test/Guides/Window%20Size%20%281%29#window-size.1"));
                     expectEquals(normalizeUri("https://example.com/a b"), juce::String("https://example.com/a b"));
                 });
        testCase("Find Chunks", [&]()
                 {
                     expectEquals(Sake::Tests::getIds(collection.getChunks()).joinIntoString(" "), juce::String("sake://test/Guide#guide.1 sake://test/Guide#window-size.1 sake://test/Guide#window-size-2.1 sake://test/Guide#export.1 sake://test/Guide#step.1 sake://test/Guide#step-1.1"));
                     // A chunk, the chunks of a section (with the anchor of a link), or the chunks of a document
                     expectEquals(findChunks("sake://test/Guide#export.1"), juce::String("sake://test/Guide#export.1"));
                     expectEquals(findChunks("sake://test/Guide#Export"), juce::String("sake://test/Guide#export.1"));
                     expectEquals(findChunks("sake://test/Guide#window-size"), juce::String("sake://test/Guide#window-size.1"));
                     // The fragment of a section that ends with a number is not the fragment of a chunk
                     expectEquals(findChunks("sake://test/Guide#step-1"), juce::String("sake://test/Guide#step-1.1"));
                     expectEquals(findChunks("sake://test/Guide#step.1"), juce::String("sake://test/Guide#step.1"));
                     expectEquals(findChunks("sake://test/Guide#window-size-2"), juce::String("sake://test/Guide#window-size-2.1"));
                     expectEquals(findChunks("sake://test/Guide"), Sake::Tests::getIds(collection.getChunks()).joinIntoString(" "));
                     for(auto const* uri : {"sake://test/Guide#unknown", "sake://test/Guide#export.", "sake://test/Missing#export.1", "sake://other/Guide#export.1", "guide-export-1"})
                     {
                         expect(collection.findChunks(uri).empty(), uri);
                     }
                 });
    }
};

static CollectionTest collectionTest;

#endif
