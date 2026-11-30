# Sake

**Sake** (*Server for Artistic Knowledge and Experimentation*) is a menu bar / notification area application that gives language models access to documentation about music software and musical practices. It runs an MCP server exposing the `search_docs` and `load_docs` tools, backed by a local RAG engine (`llama.cpp` embedding and reranker models), so that it works offline with local models as well as with remote services.

Sake is the MCP meta-server of the Agentic AI for Composition project. The first version focuses on resource management (RAG).

- Documentation comes from the [shared resources repository](https://github.com/Ircam-RnD/agentic-composition-rag-resources) (organized by software and practice, installed from its releases and updated like software), from the MCP resources of other applications (Partiels first), and from local directories.
- The user enables the documentation of the software and practices they use; a collection is embedded when it is enabled.
- The server is available to llama.cpp, Claude Desktop (`Sake.mcpb`), Claude Code, VS Code, and the MCP clients for Ollama.
- Judged queries shipped with the documentation are evaluated with `sake-cli eval`, which reports the ranks and scores of the expected chunks.

## Documentation

- [Specification](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/Sake.md) (behavior and interfaces)
- [Resource Management](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/ResourceManagement.md) (RAG and MCP contract)
- [Architecture and technical choices](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/SakeArchitecture.md)
- [Contributing](CONTRIBUTING.md): the organization of the code

## Status

The RAG core (Markdown parsing, chunking, identifiers, embedding, index, reranking, `search_docs`/`load_docs` responses) is ported from Partiels and tested, with the collections (`collection.json`), the evaluation of the judged queries (`queries.json`), the command line (`sake-cli search` and `sake-cli eval`), the MCP server (Streamable HTTP, `sake-cli serve`, and the stdio bridge `sake-cli mcp`) with the images of the documentation, and the download of the models (`sake-cli models --download`). The application runs the server in the background with an icon in the menu bar or the notification area: its panel shows the state of the documentation and of the server, enables or disables the collections (each collection has its own index, and the embeddings are cached), installs the releases of the documentation repository, downloads the models, configures the clients, and synchronizes the MCP sources (whose configuration file is watched); the search tester and the evaluation window complete it. The documentation comes from the releases of the repository, from local directories (watched), and from MCP servers such as Partiels (cached). The installers and the release workflow build packages for macOS, Windows, and Linux. See the [roadmap](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/SakeArchitecture.md#8-roadmap).

## Use a local model with llama.cpp

[llama.cpp](https://github.com/ggml-org/llama.cpp) runs a language model on your computer, with a chat page in your browser. No account; no internet once the models are downloaded. Sake must be running, with its models downloaded and the documentation you need enabled in its panel.

1. **Install llama.cpp**:
   - macOS: `brew install llama.cpp` (with [Homebrew](https://brew.sh))
   - Windows: `winget install llama.cpp`
   - Linux: `brew install llama.cpp` (with [Homebrew on Linux](https://docs.brew.sh/Homebrew-on-Linux)), or an archive of the [llama.cpp releases](https://github.com/ggml-org/llama.cpp/releases) that matches your GPU (Vulkan, CUDA, or CPU only)
2. **Get the argument of Sake**: in the panel of Sake, click the link icon (*Connect a client*), then **LLaMa Server**. Sake writes its entry in `llama-server-mcp.json` (in its data directory), shows the file, and copies the argument to give to llama-server, `--mcp-servers-config "<path of the file>"`:
   - macOS: `~/Library/Application Support/Sake/llama-server-mcp.json`
   - Windows: `%APPDATA%\Sake\llama-server-mcp.json`
   - Linux: `~/.config/Sake/llama-server-mcp.json`
3. **Start it** in a terminal, with the argument of Sake. The first start downloads the model (about 7 GB) and takes a while; later starts are quick.

   macOS and Linux:

   ```sh
   llama-server -hf unsloth/Qwen3.5-9B-GGUF:Q4_K_M \
     -np 1 --fit-target 4096 -ctk q8_0 -ctv q8_0 \
     --reasoning off --temp 0.8 --top-k 40 --top-p 0.95 --min-p 0.05 \
     --mcp-servers-config ~/Library/Application\ Support/Sake/llama-server-mcp.json
   ```

   On Linux, the last line is `--mcp-servers-config ~/.config/Sake/llama-server-mcp.json`.

   Windows (PowerShell):

   ```powershell
   llama-server -hf unsloth/Qwen3.5-9B-GGUF:Q4_K_M `
     -np 1 --fit-target 4096 -ctk q8_0 -ctv q8_0 `
     --reasoning off --temp 0.8 --top-k 40 --top-p 0.95 --min-p 0.05 `
     --mcp-servers-config "$env:APPDATA\Sake\llama-server-mcp.json"
   ```

   It is ready when it prints `server is listening on http://127.0.0.1:8080`. Keep the terminal open; quit with Ctrl+C.
4. **Open <http://127.0.0.1:8080>** in your browser. The tools of Sake are listed as `sake_search_docs` and `sake_load_docs`: ask, for example, *"Search the documentation: how do I display a spectrogram in Partiels?"*

llama-server starts `sake-cli mcp` (the bridge of the application, written in the file), which relays the calls to the server of Sake, finds it even if its port changes, and launches the application if it is not running. The tools are also available to the applications that use the API of llama-server, not only to its chat page.

Without the argument, you can also connect the chat page to Sake directly: **Settings › MCP servers › Add**, URL `http://127.0.0.1:3940/mcp` (the copy icon of the panel of Sake copies it), *Use proxy* off. The browser then connects to the server of Sake, which must be running, and the tools keep their names (`search_docs`, `load_docs`). Change the URL if you change the port of Sake.

Which model:

| Memory | Model (`-hf …`) | Sampling |
|---|---|---|
| 8 GB | `unsloth/Qwen3.5-4B-GGUF:Q4_K_M` | as above |
| 16–24 GB | `unsloth/Qwen3.5-9B-GGUF:Q4_K_M` (the command above) | as above |
| 32 GB or more | `unsloth/Qwen3.8-27B-GGUF:UD-Q4_K_M`: better results, slower | `--temp 1.0 --top-k 20 --top-p 0.95 --min-p 0.0` |

What the options do: `-np 1` gives the whole context to one conversation; `--fit-target 4096` takes the largest context that fits in memory while leaving 4 GB to Sake, the other applications, and the system; `-ctk q8_0 -ctv q8_0` halves the memory of the context (twice as long a conversation); `--reasoning off` answers without a thinking phase (use `--reasoning on` for harder requests: slower, sometimes better); `--mcp-servers-config` gives llama-server the MCP servers it starts itself (here, the bridge of Sake). `-hf` also downloads the model's image encoder (`mmproj`), so you can show images to the model.

## Build

Requirements: CMake 3.25 or later, a C++20 compiler, and Ninja (recommended, or Xcode on macOS and Visual Studio on Windows); on Linux, FreeType, Fontconfig, and X11 (`libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libxi-dev` on Debian and Ubuntu). The dependencies (JUCE, llama.cpp, md4c, hnswlib) are Git submodules, on the same forks and commits as Partiels:

```sh
git clone --recursive <repository URL>   # or, in an existing clone: git submodule update --init --recursive
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests are `juce::UnitTest` classes run by `sake_tests` (the unit tests at the end of the implementation files of the core, the integration tests in `tests`), with one CTest test per category (`Sake.Base`, `Sake.Ast`, `Sake.Resource`, `Sake.Rag`, `Sake.Models`, `Sake.Collection`, `Sake.Evaluation`, `Sake.Images`, `Sake.Mcp`, `Sake.Server`, `Sake.Clients`, `Sake.LoginItem`, `Sake.Settings`, `Sake.Service`, `Sake.Download`, `Sake.Repository`, `Sake.Process`, `Sake.Sources`, `Sake.Applications`, `Sake.Cli`, `Sake.Llama`, and `Sake.Bundle`, the tests of the extension of Claude Desktop with Node.js when it is installed); `sake_tests --category <name>` runs a single category and `sake_tests --list` lists them. The tests of the `Llama` category need the RAG models and are skipped (with a message) when the models are not found. They use the default models of Sake (`bge-m3-Q4_K_M.gguf` and `bge-reranker-v2-m3-Q4_K_M.gguf` in the `Models` directory of the data directory), or the files given by the environment variables `SAKE_EMBEDDING_MODEL` and `SAKE_RERANKER_MODEL`:

```sh
SAKE_EMBEDDING_MODEL=/path/to/bge-m3-Q4_K_M.gguf SAKE_RERANKER_MODEL=/path/to/bge-reranker-v2-m3-Q4_K_M.gguf ctest --test-dir build --output-on-failure
```

The installers are generated with CPack (a package on macOS, an MSI package on Windows with the [WiX Toolset](https://wixtoolset.org) 3, a Debian package and an archive on Linux):

```sh
cpack --config build/CPackConfig.cmake -B build/package
```

## Command line

`sake-cli` searches the documentation of local directories, evaluates the judged queries, and runs the MCP server, with the same engine as the application:

```sh
# Evaluate the judged queries (queries.json) of a repository or of a collection (exit code 1 if a query fails)
sake-cli eval path/to/agentic-composition-rag-resources [--collections partiels] [--format json] [--output report.json]

# Explain the ranking of a query: results and discarded candidates with their scores and distances
sake-cli search "How do I display a spectrogram?" --source path/to/agentic-composition-rag-resources --content

# Show whether the default models are installed, or download them (about 900 MB)
sake-cli models [--download]

# Run the MCP server without the application (http://127.0.0.1:3940/mcp, until Ctrl+C)
sake-cli serve --source path/to/agentic-composition-rag-resources [--port 3940]

# Relay the messages of a stdio MCP client to the running server, launched if needed (for instance in the configuration of the client)
sake-cli mcp [--no-launch]
```

The models are the default models of Sake (in the `Models` directory of the data directory), with the thresholds calibrated for them (see the [specification](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/Sake.md#52-retrieval-parameters)). Run `sake-cli --help <command>` for all the options.

## License

Sake is released under the [GNU Affero General Public License v3.0](LICENSE).

Sake includes the following third-party software:

| Software | License |
|---|---|
| [JUCE](https://juce.com) (`juce_core`, `juce_events`, `juce_data_structures`, `juce_graphics`), including zlib, HarfBuzz, SheenBidi, LunaSVG, PlutoVG, libpng, the JPEG software of the Independent JPEG Group, and libwebp | AGPL-3.0 (used under the AGPL-3.0), Zlib, MIT (HarfBuzz, LunaSVG, PlutoVG), Apache-2.0 (SheenBidi), libpng-2.0, IJG, BSD-3-Clause (libwebp) |
| [llama.cpp](https://github.com/ggml-org/llama.cpp) (including ggml), including cpp-httplib, JSON for Modern C++, and subprocess.h | MIT, public domain (subprocess.h) |
| [md4c](https://github.com/mity/md4c) | MIT |
| [hnswlib](https://github.com/nmslib/hnswlib) | Apache-2.0 |

The build generates `Licenses/LICENSE.txt` and `Licenses/ThirdPartyLicenses.txt` (copyright notices and license terms, read from the submodules) in the build directory, to be distributed with the binaries. The list is maintained in [cmake/SakeThirdPartyLicenses.cmake](cmake/SakeThirdPartyLicenses.cmake).
