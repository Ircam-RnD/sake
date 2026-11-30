# Sake

<p align="center">
    <a href="https://github.com/Ircam-RnD/sake/actions/workflows/ci.yml"><img src="https://github.com/Ircam-RnD/sake/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
    <a href="https://github.com/Ircam-RnD/sake/releases"><img src="https://img.shields.io/github/v/release/Ircam-RnD/sake?include_prereleases" alt="Release"></a>
    <a href="https://github.com/Ircam-RnD/sake/releases"><img src="https://img.shields.io/github/downloads/Ircam-RnD/sake/total.svg?colorB=007ec6" alt="Downloads"></a>
    <a href="https://github.com/Ircam-RnD/sake?tab=AGPL-3.0-1-ov-file"><img src="https://img.shields.io/badge/license-AGPL--v3-blue.svg" alt="License"></a>
    <a href="https://ircam-rnd.github.io/sake/"><img src="https://img.shields.io/badge/website-Ircam--RnD%2Fsake-blue.svg" alt="Website"></a>
</p>

**Sake** (*Server for Artistic Knowledge and Experimentation*) is a menu bar / notification area application that gives language models access to documentation about music software and musical practices. It runs an MCP server exposing the `search_docs` and `load_docs` tools, backed by a local RAG engine (`llama.cpp` embedding and reranker models), so that it works offline with local models as well as with remote services.

Sake is the MCP meta-server of the Agentic AI for Composition project. The first version focuses on resource management (RAG): the documentation comes from the [shared resources repository](https://github.com/Ircam-RnD/agentic-composition-rag-resources), from the MCP resources of other applications (Partiels first), and from local directories, organized in collections that the user enables.

## Download

Sake is available for macOS 14 or later (Apple Silicon), Windows 10 and 11, and Linux, on the [website](https://ircam-rnd.github.io/sake/download/) and in the [releases](https://github.com/Ircam-RnD/sake/releases). The [manual](docs/Sake-Manual.md) explains how to install it, connect the assistants (Claude Desktop, Claude Code, VS Code, llama.cpp, Ollama clients), manage the documentation, and create collections.

## Documentation

- [Manual](docs/Sake-Manual.md) (also on the [website](https://ircam-rnd.github.io/sake/manual/)): the user documentation
- [Specification](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/Sake.md) (behavior and interfaces)
- [Resource Management](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/ResourceManagement.md) (RAG and MCP contract)
- [Architecture and technical choices](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/SakeArchitecture.md) (with the roadmap and the state of the implementation)
- [Contributing](CONTRIBUTING.md): the organization of the code

## Build

Requirements: macOS 14 or later on macOS (the Metal backend of llama.cpp aborts on macOS 12 and 13), CMake 3.25 or later, a C++20 compiler, and Ninja (recommended, or Xcode on macOS and Visual Studio on Windows); on Linux, FreeType, Fontconfig, and X11 (`libfreetype-dev libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev libxi-dev` on Debian and Ubuntu). The dependencies (JUCE, llama.cpp, md4c, hnswlib) are Git submodules, on the `master` branch of their official repositories:

```sh
git clone --recursive <repository URL>   # or, in an existing clone: git submodule update --init --recursive
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests are run by `sake_tests`, with one CTest test per category (`sake_tests --list` lists them, `sake_tests --category <name>` runs one; see [CONTRIBUTING.md](CONTRIBUTING.md) for their organization). The tests of the `Llama` category need the RAG models and are skipped (with a message) when the models are not found. They use the default models of Sake (in the `Models` directory of the data directory), or the files given by the environment variables `SAKE_EMBEDDING_MODEL` and `SAKE_RERANKER_MODEL`:

```sh
SAKE_EMBEDDING_MODEL=/path/to/bge-m3-Q4_K_M.gguf SAKE_RERANKER_MODEL=/path/to/bge-reranker-v2-m3-Q4_K_M.gguf ctest --test-dir build --output-on-failure
```

The installers are generated with CPack (a package on macOS, an MSI package on Windows with the [WiX Toolset](https://wixtoolset.org) 3, a Debian package and an archive on Linux):

```sh
cpack --config build/CPackConfig.cmake -B build/package
```

## Command line

`sake-cli` searches the documentation of local directories (`sake-cli search`), evaluates the judged queries (`sake-cli eval`), downloads the models (`sake-cli models`), runs the MCP server without the application (`sake-cli serve`), and relays a stdio client to the server (`sake-cli mcp`), with the same engine as the application: see the [manual](docs/Sake-Manual.md#8-command-line), and `sake-cli --help <command>` for all the options. The models are the default models of Sake (in the `Models` directory of the data directory), with the thresholds calibrated for them (see the [specification](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/Sake.md#52-retrieval-parameters)).

## Website

The website ([ircam-rnd.github.io/sake](https://ircam-rnd.github.io/sake/)) is built with [Astro](https://astro.build) and [Starlight](https://starlight.astro.build) from the [website](website) directory, which imports the manual ([docs/Sake-Manual.md](docs/Sake-Manual.md)) and the icon, and deployed to GitHub Pages by the [Website workflow](.github/workflows/website.yml) (Node.js 22 or later):

```sh
cd website
npm ci
npm run dev     # http://localhost:4321/sake/, reloaded when a page changes (run it again after a change of the manual)
npm run build   # website/dist
```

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
