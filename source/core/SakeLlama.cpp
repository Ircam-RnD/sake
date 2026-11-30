#include "SakeLlama.h"

// llama.cpp is only included by this file, so that the other modules do not depend on it
JUCE_BEGIN_IGNORE_WARNINGS_MSVC(4100 4127 4244 4245 4267 4305 4457 4505 4701)
JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wunused-parameter", "-Wunused-function", "-Wextra-semi", "-Wshadow", "-Wsign-conversion", "-Wshorten-64-to-32", "-Wimplicit-int-float-conversion", "-Wimplicit-int-conversion", "-Wconditional-uninitialized", "-Wcast-align", "-Winconsistent-missing-destructor-override", "-Wzero-as-null-pointer-constant", "-Wfloat-conversion", "-Wswitch-enum", "-Wmissing-field-initializers", "-Wshadow-field-in-constructor", "-Wnon-virtual-dtor", "-Wfloat-equal", "-Wimplicit-float-conversion")
#include <common.h>
#include <llama-cpp.h>
JUCE_END_IGNORE_WARNINGS_GCC_LIKE
JUCE_END_IGNORE_WARNINGS_MSVC

namespace
{
    // A segment of text and whether its special tokens (such as </s>) must be parsed
    using TextSegment = std::pair<std::string, bool>;

    // Tokenizes text segments like a single text with the special tokens added, but only parses the special tokens of
    // the segments that allow it, so that a query or a document containing the text of a special token cannot alter
    // the structure of the sequence
    std::vector<llama_token> tokenize(llama_vocab const* vocab, std::vector<TextSegment> const& segments)
    {
        // The special tokens that the tokenizer adds around a text depend on the vocabulary (BOS/EOS, CLS/SEP...)
        auto const specialTokens = common_tokenize(vocab, "", true, false);
        auto const hasPrefix = !specialTokens.empty() && specialTokens.front() == llama_vocab_bos(vocab);

        std::vector<llama_token> tokens;
        if(hasPrefix)
        {
            tokens.push_back(specialTokens.front());
        }
        for(auto const& [text, parseSpecial] : segments)
        {
            auto const segmentTokens = common_tokenize(vocab, text, false, parseSpecial);
            tokens.insert(tokens.end(), segmentTokens.cbegin(), segmentTokens.cend());
        }
        tokens.insert(tokens.end(), std::next(specialTokens.cbegin(), hasPrefix ? 1 : 0), specialTokens.cend());
        return tokens;
    }

    // The parameters of the contexts of the embedding and reranker models
    llama_context_params getContextParams(enum llama_pooling_type poolingType)
    {
        auto contextParams = llama_context_default_params();
        // Non-causal models (encoders, rerankers) must process all the tokens in a single micro-batch
        contextParams.n_ctx = 2048;
        contextParams.n_batch = contextParams.n_ctx;
        contextParams.n_ubatch = contextParams.n_ctx;
        contextParams.n_seq_max = 1;
        contextParams.embeddings = true;
        contextParams.pooling_type = poolingType;
        contextParams.no_perf = true;
        return contextParams;
    }

    // Loads a model and checks that it has an encoder or a decoder (but not both)
    llama_model_ptr loadModel(juce::File const& file, std::function<bool()> const& shouldAbort)
    {
        // The messages identify the model by its file
        if(!file.existsAsFile())
        {
            throw Sake::Error(juce::translate("The file of the RAG model does not exist: FLNAME").replace("FLNAME", file.getFullPathName()));
        }

        auto modelParams = llama_model_default_params();
        modelParams.load_mode = llama_load_mode::LLAMA_LOAD_MODE_MMAP;
        modelParams.progress_callback_user_data = const_cast<void*>(static_cast<void const*>(&shouldAbort));
        modelParams.progress_callback = [](float, void* data) -> bool
        {
            auto const& function = *static_cast<std::function<bool()> const*>(data);
            return function == nullptr || !function();
        };
        llama_model_ptr model(llama_model_load_from_file(file.getFullPathName().toRawUTF8(), modelParams));
        if(model == nullptr)
        {
            if(shouldAbort != nullptr && shouldAbort())
            {
                throw Sake::Error(juce::translate("The loading of the RAG models has been aborted."));
            }
            throw Sake::Error(juce::translate("The RAG model cannot be loaded: FLNAME").replace("FLNAME", file.getFullPathName()));
        }
        if(llama_model_has_encoder(model.get()) && llama_model_has_decoder(model.get()))
        {
            throw Sake::Error(juce::translate("The RAG models with an encoder and a decoder are not supported: FLNAME").replace("FLNAME", file.getFullPathName()));
        }
        return model;
    }

    // The encoder-only models and the models without context memory (BERT-like models, that llama_decode would
    // forward to the encoder) are encoded, the other models are decoded
    bool usesEncoder(llama_model const* model, llama_context const* context)
    {
        return llama_model_has_encoder(model) || llama_get_memory(context) == nullptr;
    }

    // Records the message of an abort of llama.cpp in a file (the process is about to end)
    void recordAbort(juce::File const& file, char const* message)
    {
        file.getParentDirectory().createDirectory();
        file.replaceWithText(juce::String::fromUTF8(message != nullptr ? message : "Unknown error"));
    }

    // Initializes the llama.cpp backend (once per process, thread-safe): the llama.cpp messages are only logged (in debug)
    // from the warning level, and the message of an abort is recorded so that it can be reported at the next launch
    void initialize()
    {
        static std::once_flag initFlag;
        std::call_once(initFlag, []()
                       {
                           ggml_set_abort_callback([](char const* message)
                                                   {
                                                       recordAbort(Sake::Llama::getAbortFile(), message);
                                                   });
                           llama_log_set([](enum ggml_log_level level, [[maybe_unused]] char const* text, void*)
                                         {
                                             if(level >= GGML_LOG_LEVEL_WARN && level != GGML_LOG_LEVEL_CONT)
                                             {
                                                 DBG(juce::String::fromUTF8(text).trimEnd());
                                             }
                                         },
                                         nullptr);
                           llama_backend_init();
                       });
    }
} // namespace

juce::File Sake::Llama::getAbortFile()
{
    return getDataDirectory().getChildFile("abort.txt");
}

struct Sake::Llama::Embedder::Impl
{
    // The context is declared after the model, so that it is released before the model it references
    llama_model_ptr model;
    llama_context_ptr context;
    bool usesEncoder = false; // Whether the model is processed with the encoder (or the decoder)
};

Sake::Llama::Embedder::Embedder(juce::File const& file, std::function<bool()> shouldAbort)
: mImpl(std::make_unique<Impl>())
{
    initialize();
    mImpl->model = loadModel(file, shouldAbort);
    mImpl->context.reset(llama_init_from_model(mImpl->model.get(), getContextParams(llama_pooling_type::LLAMA_POOLING_TYPE_UNSPECIFIED)));
    if(mImpl->context == nullptr)
    {
        throw Error(juce::translate("The context of the RAG model cannot be created: FLNAME").replace("FLNAME", file.getFullPathName()));
    }
    if(llama_model_n_embd_out(mImpl->model.get()) <= 0)
    {
        throw Error(juce::translate("The embedding size of the RAG model is not valid: FLNAME").replace("FLNAME", file.getFullPathName()));
    }
    mImpl->usesEncoder = usesEncoder(mImpl->model.get(), mImpl->context.get());
}

Sake::Llama::Embedder::~Embedder() = default;

std::vector<float> Sake::Llama::Embedder::computeEmbedding(juce::String const& text)
{
    if(text.isEmpty())
    {
        return {};
    }

    auto* model = mImpl->model.get();
    auto const* utf8Text = text.toRawUTF8();
    auto const utf8Size = text.getNumBytesAsUTF8();
    auto const* vocab = llama_model_get_vocab(model);
    // The special tokens are added around the text but not parsed in the text (a text containing </s> must not end the sequence)
    auto numTokens = llama_tokenize(vocab, utf8Text, static_cast<int32_t>(utf8Size), nullptr, 0, true, false);
    jassert(numTokens != 0 && numTokens != std::numeric_limits<int32_t>::min());
    if(numTokens == 0 || numTokens == std::numeric_limits<int32_t>::min())
    {
        return {};
    }
    if(numTokens < 0)
    {
        numTokens = -numTokens;
    }

    std::vector<llama_token> tokens(static_cast<size_t>(numTokens));
    auto const tokenizedCount = llama_tokenize(vocab, utf8Text, static_cast<int32_t>(utf8Size), tokens.data(), numTokens, true, false);
    jassert(tokenizedCount > 0);
    if(tokenizedCount <= 0)
    {
        return {};
    }
    tokens.resize(static_cast<size_t>(tokenizedCount));

    auto* context = mImpl->context.get();
    if(auto* memory = llama_get_memory(context))
    {
        llama_memory_clear(memory, true);
    }
    // The text is processed in a single micro-batch, because encoding it by chunks would only keep the embedding of the last chunk
    auto const maxNumTokens = static_cast<size_t>(llama_n_ubatch(context));
    if(maxNumTokens == 0_z)
    {
        throw Error(juce::translate("llama.cpp cannot compute the embedding of the text."));
    }
    if(tokens.size() > maxNumTokens)
    {
        // Preserve the last (special) token
        auto const lastToken = tokens.back();
        tokens.resize(maxNumTokens);
        tokens.back() = lastToken;
    }

    // The tokens are positioned from the start of the cleared memory and all of them are outputs (as required to extract the embeddings)
    llama_batch_ext_ptr batch(llama_batch_ext_init(context));
    if(batch == nullptr)
    {
        throw Error(juce::translate("llama.cpp cannot compute the embedding of the text."));
    }
    for(auto tokenIndex = 0_z; tokenIndex < tokens.size(); ++tokenIndex)
    {
        auto const batchIndex = llama_batch_ext_add_token(batch.get(), 0, tokens[tokenIndex]);
        auto const position = static_cast<llama_pos>(tokenIndex);
        if(batchIndex < 0 || !llama_batch_ext_set_pos(batch.get(), batchIndex, &position) || !llama_batch_ext_set_output_embd(batch.get(), batchIndex, true))
        {
            throw Error(juce::translate("llama.cpp cannot compute the embedding of the text."));
        }
    }
    if(llama_process(context, mImpl->usesEncoder ? LLAMA_PROCESS_TYPE_ENCODE : LLAMA_PROCESS_TYPE_DECODE, batch.get()) != 0)
    {
        throw Error(juce::translate("llama.cpp cannot compute the embedding of the text."));
    }
    llama_synchronize(context);

    auto const* embeddingData = [&]()
    {
        auto const* data = llama_get_embeddings_seq(context, 0);
        return data != nullptr ? data : llama_get_embeddings_ith(context, static_cast<int32_t>(tokens.size()) - 1);
    }();
    if(embeddingData == nullptr)
    {
        throw Error(juce::translate("llama.cpp cannot compute the embedding of the text."));
    }

    auto const nEmbd = llama_model_n_embd_out(model);
    std::vector<float> embedding{embeddingData, embeddingData + nEmbd};
    // Normalize the embedding to unit length
    auto const norm = std::sqrt(std::accumulate(embedding.cbegin(), embedding.cend(), 0.0f, [](float sum, float value)
                                                {
                                                    return sum + value * value;
                                                }));
    jassert(norm > std::numeric_limits<float>::epsilon());
    if(norm <= std::numeric_limits<float>::epsilon())
    {
        return {};
    }
    for(auto& value : embedding)
    {
        value /= norm;
    }
    return embedding;
}

struct Sake::Llama::Reranker::Impl
{
    // The context is declared after the model, so that it is released before the model it references
    llama_model_ptr model;
    llama_context_ptr context;
    bool usesEncoder = false; // Whether the model is processed with the encoder (or the decoder)
};

Sake::Llama::Reranker::Reranker(juce::File const& file, std::function<bool()> shouldAbort)
: mImpl(std::make_unique<Impl>())
{
    initialize();
    mImpl->model = loadModel(file, shouldAbort);
    auto contextParams = getContextParams(llama_pooling_type::LLAMA_POOLING_TYPE_RANK);
    contextParams.embeddings = false;
    mImpl->context.reset(llama_init_from_model(mImpl->model.get(), contextParams));
    if(mImpl->context == nullptr)
    {
        throw Error(juce::translate("The context of the RAG model cannot be created: FLNAME").replace("FLNAME", file.getFullPathName()));
    }
    mImpl->usesEncoder = usesEncoder(mImpl->model.get(), mImpl->context.get());
    // The rank pooling requires the classification head of the model (cls.output.weight)
    if(llama_pooling_type(mImpl->context.get()) != LLAMA_POOLING_TYPE_RANK)
    {
        throw Error(juce::translate("The RAG model does not support the rank pooling required by the reranking: FLNAME").replace("FLNAME", file.getFullPathName()));
    }
    llama_set_embeddings(mImpl->context.get(), true);
}

Sake::Llama::Reranker::~Reranker() = default;

float Sake::Llama::Reranker::computeScore(juce::String const& query, juce::String const& document)
{
    auto* context = mImpl->context.get();
    auto* model = mImpl->model.get();
    auto const* vocab = llama_model_get_vocab(model);

    auto tokens = [&]()
    {
        // Matches llama.cpp's embedding CLI (add_special = true), unlike llama.cpp's server which manages special tokens itself.
        // The special tokens are only parsed in the template and the separators, not in the query and the document.
        auto const queryText = query.toStdString();
        auto const documentText = document.toStdString();
        auto const* rerankPrompt = llama_model_chat_template(model, "rerank");
        if(rerankPrompt != nullptr)
        {
            static std::string const queryKey = "{query}";
            static std::string const documentKey = "{document}";
            std::string const prompt = rerankPrompt;
            std::vector<TextSegment> segments;
            auto position = 0_z;
            while(position < prompt.size())
            {
                auto const queryPosition = prompt.find(queryKey, position);
                auto const documentPosition = prompt.find(documentKey, position);
                auto const keyPosition = std::min(queryPosition, documentPosition);
                if(keyPosition == std::string::npos)
                {
                    segments.push_back({prompt.substr(position), true});
                    break;
                }
                auto const isQuery = keyPosition == queryPosition;
                segments.push_back({prompt.substr(position, keyPosition - position), true});
                segments.push_back({isQuery ? queryText : documentText, false});
                position = keyPosition + (isQuery ? queryKey.size() : documentKey.size());
            }
            return tokenize(vocab, segments);
        }
        std::string const addedSepToken = llama_vocab_get_add_sep(vocab) ? llama_vocab_get_text(vocab, llama_vocab_sep(vocab)) : "";
        std::string const addedEosToken = llama_vocab_get_add_eos(vocab) ? llama_vocab_get_text(vocab, llama_vocab_eos(vocab)) : "";
        return tokenize(vocab, {{queryText, false}, {addedEosToken + addedSepToken, true}, {documentText, false}});
    }();
    jassert(!tokens.empty());
    jassert(tokens.empty() || tokens.back() == llama_vocab_sep(vocab) || tokens.back() == llama_vocab_eos(vocab));

    // The reranker is non-causal: all the tokens must fit in a single micro-batch (llama.cpp aborts otherwise)
    auto const maxNumTokens = static_cast<size_t>(llama_n_ubatch(context));
    if(tokens.empty() || maxNumTokens == 0_z)
    {
        throw Error(juce::translate("llama.cpp cannot compute the relevance of the document."));
    }
    if(tokens.size() > maxNumTokens)
    {
        // Preserve the last (special) token
        auto const lastToken = tokens.back();
        tokens.resize(maxNumTokens);
        tokens.back() = lastToken;
    }

    common_batch batch(context);
    for(auto j = 0_z; j < tokens.size(); ++j)
    {
        batch.add(tokens[j], static_cast<llama_pos>(j), 0, true);
    }

    // Clear the memory cache before each new pair (no shared context between pairs)
    llama_memory_clear(llama_get_memory(context), true);

    if(llama_process(context, mImpl->usesEncoder ? LLAMA_PROCESS_TYPE_ENCODE : LLAMA_PROCESS_TYPE_DECODE, batch.get()) != 0)
    {
        throw Error(juce::translate("llama.cpp cannot compute the relevance of the document."));
    }

    float score = -1e6;
    for(auto i = 0_z; i < batch.tokens.size(); ++i)
    {
        if(batch.tokens[i].output)
        {
            auto const* embd = llama_get_embeddings_seq(context, batch.tokens[i].seq_id);
            if(embd == nullptr)
            {
                throw Error(juce::translate("llama.cpp cannot compute the relevance of the document."));
            }
            score = embd[0];
        }
    }
    return 1.0f / (1.0f + std::exp(-score));
}

#if SAKE_UNIT_TESTS

#include <SakeTestUtils.h>

class LlamaAbortTest
: public juce::UnitTest
{
public:
    LlamaAbortTest()
    : juce::UnitTest("Llama Abort", "Llama")
    {
    }

    ~LlamaAbortTest() override = default;

    void runTest() override
    {
        beginTest("Abort");

        testCase("Record", [&]()
                 {
                     // The message is recorded in UTF-8, and the directory is created if necessary
                     juce::TemporaryFile const temporaryDirectory;
                     auto const file = temporaryDirectory.getFile().getChildFile("abort.txt");
                     recordAbort(file, "GGML_ASSERT(n_tokens <= n_batch) failed – é");
                     expectEquals(file.loadFileAsString(), juce::String::fromUTF8("GGML_ASSERT(n_tokens <= n_batch) failed – é"));
                     recordAbort(file, nullptr);
                     expectEquals(file.loadFileAsString(), juce::String("Unknown error"));
                     expect(Sake::Llama::getAbortFile().getParentDirectory() == Sake::getDataDirectory());
                     temporaryDirectory.getFile().deleteRecursively();
                 });
    }
};

static LlamaAbortTest llamaAbortTest;

#endif
