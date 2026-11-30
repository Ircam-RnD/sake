# Contributing to Sake

This document describes the organization of the code. The behavior and the interfaces are specified in [Sake](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/Sake.md) and [Resource Management](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/ResourceManagement.md), and the technical choices, the decisions, and the roadmap in [Sake — Architecture and technical choices](https://github.com/Ircam-RnD/agentic-composition-docs/blob/main/specifications/SakeArchitecture.md). The commands to build and test, and the code conventions, are in [AGENTS.md](AGENTS.md).

Update this document in the same change as the code that it describes.

## Code layout

| Path | Content |
|---|---|
| `source/core/SakeBase` | Common includes, `Sake::Error`, `Sake::Outcome`, data directory |
| `source/core/SakeAst` | Markdown parsing into sections (`md4c`), ported from Partiels: the content of a section is a list of spans (texts, and links and images with their resolved destination, their text, and their title), only used by `Collection` |
| `source/core/SakeResource` | `Resource` (a document or a media file of a collection: type, URI, title, content, MIME type, file, chunks), `Chunk` (URI, content, embedded text, links, section, document, collection), and `Link` (type, destination, text, title), shared by the AST, the collections, the engine, and the dispatcher |
| `source/core/SakeRag` | `Embedder`/`Reranker` interfaces, parameters of the retrieval (constants) and search options, `EmbeddingCache` (the embeddings of the chunks in a file, keyed by the SHA-256 of their text), `Engine` (constructed with its embedder, its reranker, and a cache: an index per collection, search and diagnostics with the options of each search, calls to the models serialized; the hnswlib indexes are a private implementation, so that the header does not include hnswlib) |
| `source/core/SakeModels` | Default models (URLs and files) and `Backends` (the default models run in-process with `llama.cpp`, or models given by the tests) |
| `source/core/SakeLlama` | In-process `llama.cpp` embedder and reranker (private implementations: the header does not include llama.cpp) |
| `source/core/SakeCollection` | `Collection`: `collection.json` (identifier, title, description, authors), discovery of the collections of a directory at any depth (`findCollections`), resources of the `documents` directory (documents, images, sounds, scripts) and their `sake://` URIs, chunking of the documents (parsing with the resolution of their links and images into URIs, fragments of the chunks), and search of the resources and chunks of a URI |
| `source/core/SakeEvaluation` | `queries.json`, evaluation of the judged queries (with the search diagnostics of the engine), metrics, Markdown and JSON reports, comparison of two reports |
| `source/core/SakeMcp` | MCP dispatcher (JSON-RPC, independent of the transport): initialization and instructions, `search_docs` (with the engine and the search options) and `load_docs` (with the chunks of the collections and the scripts) with the validation of their arguments, the images and the scripts linked by the chunks, documents and scripts of the enabled collections as resources (and their media files as readable resources), status |
| `source/core/SakeServer` | Streamable HTTP server (`/mcp`, `/status`, `Origin` and CORS) with cpp-httplib, discovery file (`server.json`), and stdio bridge |
| `source/core/SakeClients` | Configuration of the MCP clients: the entry `sake` of the configuration files (VS Code `mcp.json`, the user scope of the `~/.claude.json` of Claude Code, the `llama-server-mcp.json` file of the data directory for `llama-server --mcp-servers-config`), which keeps the other entries in their order and the permissions of the file, the update of the HTTP entry written for a previous URL and of the stdio entry of Claude Code whose bridge has moved, and the argument of llama-server to copy |
| `source/core/SakeLoginItem` | The item that launches the application at login: a launch agent on macOS (`~/Library/LaunchAgents/fr.ircam.sake.plist`), a value of the `Run` key of the registry of the user on Windows, a desktop entry of the XDG autostart directory on Linux |
| `source/core/SakeSettings` | Settings of the application (`settings.json`: directories, enabled collections, port, launch at login, repository, update mode, pre-releases), their validation, and the addition of a directory (whose collections are enabled) |
| `source/core/SakeService` | Orchestration of the application: the dispatcher, the HTTP server, and the discovery file, and the loading of the documentation (local directories, repository, collections shipped with the application, caches of the MCP sources, the first collection of an identifier being kept) on a persistent worker (aborted and restarted when the directories, the enabled collections, or the length of the chunks change; the models are loaded once; only the collections whose chunks change are indexed; the other options of the searches apply immediately), the watching of the local directories, the MCP sources, and the evaluation of a collection, with the status of the documentation and of each collection |
| `source/core/SakeRepository` | Releases of the documentation repository: semantic versions, GitHub releases, newest supported release, installation of the source archive in `Resources/<version>` |
| `source/core/SakeProcess` | A child process with pipes on its standard input and output, exchanging lines (stdio transport of the MCP sources) |
| `source/core/SakeSources` | MCP sources: `mcp-sources.json`, MCP client (stdio and Streamable HTTP), synchronization of the resources into a cache directory (a collection directory: the files of the collection that the server exposes, under the root of its `collection.json` resource, or else its text resources as documents named after their titles), and the manager that synchronizes the sources in the background |
| `source/core/SakeApplications` | The applications whose documentation is a collection (Partiels): their installation directories, their collections (enabled at the first launch), and their MCP sources |
| `source/app` | The application: `Application::Instance` (settings, first launch, updater, service, report of the previous abort of llama.cpp, windows shown when the application is launched again), `Application::TrayIcon` (the icon, its panel, the download of the models, the configuration of the clients, the windows), `Application::Panel` and `Application::PanelWindow` (the panel of the icon, a borderless window, just below the menu bar, over the native blur of the desktop on macOS (`Application::NativeWindow`, an `NSVisualEffectView` in Objective-C++, which also places the panel at the level of the floating windows, below the menus: JUCE places the panel and the menus at the level of the menus of the system, but lowers the menu that becomes modal again when its submenu closes to the level of the modal panels, which would put it behind the panel) or semi-transparent elsewhere, that stays open while the collections are enabled or disabled), `Application::Updater` (the checks and the installations of the releases of the repository), `Application::LookAndFeel` (light and dark modes of the system, callout boxes with a thin margin, menus of the combo boxes aligned with the right side of their field, menus with rounded corners over the native blur of the desktop on macOS with the tint of the panel, whose items are drawn like the rows of the panel by `LookAndFeel::drawMenuItem`: same font, height, margins, highlight, and detail on the right, which shows the shortcut, the arrow of a submenu, or the tick, switches whose knob slides to their new state, rounded controls drawn inside a margin where their focus ring is drawn outside their border, only when the focus is moved with the tab key (a click, or a control that gets the focus back when a menu or a tooltip closes, does not show it, like the buttons of macOS), switches aligned with the right side of their button when they have no text, tooltips in the colours of the mode of the system, editors of the labels aligned with their text), `Application::IconButton` (the buttons drawn with an icon of Partiels), `Application::MenuItem` (the items of the menus of the panel with a tooltip, which explains the action or why the item is disabled, shown by a tooltip window of the menus, since JUCE has no tooltip for the items of its menus), `Application::TooltipWindow` (the tooltip window of the panel, of the search tester, and of the evaluation window: a window on the desktop, so that a tooltip is not clipped by its window (a tooltip window with a parent component is its child), which only shows the tooltips of the components of its own window, so that a tooltip is not shown by the tooltip windows of the other windows), `Application::MenuRow` (the rows of the panel that look like the items of a menu, with a detail on the right: the search tester and the evaluation window, which open their windows; the launch at login, with a switch; and Quit Sake with its shortcut ⌘Q), `Application::NumberField` (the fields of the numbers of the settings, like the NumberField of Partiels: only the characters of a number, values rounded to an interval and clipped to a range), `Application::About` (the window "About Sake": version, authors, license, dependencies, and models, from `resources/About.txt`), no settings window: every setting is in the panel (the collections and the local directories, the panel adding a local collection, a directory with a `collection.json` file whose subdirectories are not searched, and dereferencing it from the menu of its row, the tooltip of a collection showing its description, its authors, and its state, and the local directories that give no collection (`Service::Status::directoriesWithoutCollection`: moved, deleted, or whose collections cannot be loaded) staying in the list with a button that dereferences them; the gear icon of the collections, whose menu has two submenus: the MCP servers, which gives their states, synchronizes them, and opens their configuration file (the menu of the row of an MCP collection removes its server from the file), and the online collections, the releases of the repository, which checks the releases or installs the available release, and chooses the update mode (in a submenu) and the pre-releases, the item and a badge of the icon signalling an available release or an error; the port, edited in a callout box of the panel opened by a pencil icon; and the launch at login), `Application::SearchTester` (the search tester: results and discarded candidates with their scores, distances, and stages, sorted by `Rag::sortDiagnostics` like `sake-cli search` or by score, distance, or stage, with the URI of the selected chunk (decoded to be readable, its percent-encoded identifier in its tooltip) and its content rendered by `Application::MarkdownView`, a read-only text editor styled with md4c like the chat of Neuralyzer, with the options of the searches of the service), `Application::Table` (the tables of the search tester and of the evaluator, whose columns fit the width without the vertical scroll bar), `Application::Evaluator` (the evaluation of the judged queries of a collection with `Service::evaluate`: queries with their results, details of the selected query, copy of the Markdown report), and `Application::Window` (a window hidden when it is closed) |
| `source/core/SakeImages` | Supported formats (MIME types) and encoding of the images returned as data (reduction with `juce_graphics`) |
| `source/core/SakeDownload` | Download of a file (the models) with resumption (`.part` file and HTTP range requests) and new attempts, ported from the downloader of Partiels |
| `source/mcpb` | The extension of Claude Desktop (`Sake.mcpb`): the manifest (configured with the version of the project) and the Node.js relay `server/index.js` |
| `source/cli` | `sake-cli` commands (`search`, `eval`, `serve`, `models`, `mcp`) in the `sake_cli` library (tested by `sake_tests`), and the `main` of `sake-cli` |
| `tests` | Integration tests (command line, RAG models), utilities of the tests, and the runner (`sake_tests`); the `Llama` category needs the GGUF models and is skipped otherwise. The unit tests are at the end of the implementation files of the core. |
| `resources/collections` | The collections shipped with the application (`sake-collections`: how to create, test, and publish a collection, for the agents), copied into `Contents/Resources/Collections` of the bundle (next to the executable on Windows and Linux) by the target `sake_collections`, and evaluated by the `Llama` tests |
| `tests/resources/repository` | Test repository of collections and judged queries (also an example of the layout, with links between documents and sections, links and images with titles, and media files in the `documents` directories, and a `README.md` outside it), evaluated with the test doubles and with the real models |
| `dependencies` | Git submodules: JUCE, `llama.cpp`, `md4c`, `hnswlib` |
| `cmake` | Dependencies, Xcode warnings, third-party licenses, and the installers (`SakePackaging.cmake`, CPack: productbuild on macOS, WiX on Windows, Debian package and archive on Linux, named without the version; `packaging`: the desktop entry and the scripts of the Debian package, the notarization script, and the template of the release notes) |
| `.github` | CI workflow, release workflow (installers, signatures, notarization, draft release whose notes give the links of its files, from `cmake/packaging/SakeRelease.md.in`), website workflow (build and deployment to GitHub Pages), and Dependabot |
| `docs` | The user manual (`Sake-Manual.md`), also published on the website |
| `website` | The website (Astro and Starlight, like Partiels): home, download, manual (imported from `docs` by `scripts/sync.mjs`), collections, support, and about pages; the links of the downloads come from the GitHub releases when it is built (`src/lib/github.ts`) |

## Intentional differences with Partiels

The RAG core is ported from the Neuralyzer module of Partiels, which remains the behavioral reference. Intentional differences with the implementation of Partiels, in addition to those of the specification (collection in the embedded text, `load_docs` order and unknown identifiers):
- The models are accessed through the `Embedder` and `Reranker` interfaces, so that other backends (for instance the test doubles) can be used.
- The search options (`maxChunks`, `minScore`, `maxDistance`, `numCandidates`) are grouped in `SearchOptions` and given to each search; their default values are constants of `Rag` (10 chunks, like the tool), and the retrieval profiles of Partiels are not configurable for now.
- Chunks with the same reranker score keep their vector-search order (stable sort).
- The engine always has an embedder and a reranker (references given to its constructor), whereas Partiels searched without reranking when the reranker was missing.
- `searchWithDiagnostics` diagnoses the candidates of the vector search and the selected chunks, all scored by the reranker (even when they are rejected before the reranking), for the evaluation and `sake-cli search`; the regular search (`search`, `search_docs`) does not compute these additional scores. The scores are not part of the chunks (`Rag::Result` and `Rag::Diagnostic` hold them).
- The identifiers of the chunks are URIs (`sake://<collection>/<document>#<fragment>`), whose fragment is the slug of the section (without the title of the document) and an index after a dot (`#window-size.1`), instead of a slug of the document and the section made unique over all the documents with a suffix, and an index after a dash: the URI is unique since the documents and the collections are, so the identifiers of a document do not depend on the others, and the dot distinguishes the fragment of a chunk from the fragment of a section (`#step-1` is the section of `## Step 1`, `#step.1` the first chunk of `## Step`).
- Document names use slashes on all platforms, and only the files of the `documents` directory of a collection are resources (its `README.md`, next to `collection.json`, is not indexed).
- A collection can share Python and shell scripts (`Resource::Type::script`): they are not indexed, `load_docs` lists the scripts linked by the chunks with their local files and returns a script whose URI it is given, and the MCP resources include them.
- The parser resolves the destinations of the links and the images with a function (`Ast::LinkResolver`) instead of a boolean: the collections replace the relative paths and the anchors with the URIs of their resources (`sake://<collection>/<path>`, with the fragment of the section designated by the anchor for a document, the anchors being those of GitHub), and the chunking never splits a link or an image.
- The parser produces the content of a section as spans (`Ast::Span`): texts, and links and images (an image in a link is in the span of the link), each with its Markdown, its text, and its links. The chunking assembles the spans, so that each chunk has its content (the Markdown, returned to the model, with the URIs), its text (embedded and reranked: the links and the images are replaced by their text and their title between parentheses, without their destination), and its links. Partiels only replaced the images with their alternative text in the embedded text, and kept the links and their destinations. Only `Collection` uses the AST: the engine embeds `Chunk::text` and the dispatcher reads `Chunk::links`.

## Workflow

The core is used by an orchestrator, which owns the objects: `sake-cli` (`getCollections`, `loadBackends`, `indexCollections`, `runServe` in `source/cli/SakeCli.cpp`), and `Sake::Service` for the application, which applies the settings in the background and reports the status shown by the menu.

### Modules

The dependencies go in one direction. `Resource` (resources, chunks, links) is the vocabulary shared by the modules: the collections create the chunks, the engine indexes them, and the dispatcher returns them, without depending on each other. Only `Collection` uses the AST.

```mermaid
flowchart BT
    RES["Resource<br/>Resource, Chunk, Link"]
    AST["Ast<br/>Markdown into spans"]
    COL["Collection<br/>resources, chunks, URIs"]
    RAG["Rag<br/>Engine"]
    MOD["Models<br/>Backends"]
    EVA["Evaluation"]
    MCP["Mcp<br/>Dispatcher"]
    SRV["Server<br/>HTTP, discovery, bridge"]
    SVC["Service<br/>Settings"]
    APP["Application<br/>tray icon"]

    AST --> RES
    COL --> AST
    COL --> RES
    RAG --> RES
    MOD --> RAG
    EVA --> COL
    EVA --> RAG
    MCP --> COL
    MCP --> RAG
    SRV --> MCP
    SVC --> SRV
    SVC --> MOD
    APP --> SVC
```

### Loading a collection

`Collection::findCollections` does all the work that does not need the models: it loads the resources of each collection, parses its documents with the function that resolves their links and images into URIs (injected into the parser, so that the AST does not depend on the collection), and splits them into chunks.

```mermaid
flowchart LR
    DIR[("Collection directory<br/>collection.json, documents/:<br/>*.md, images, sounds, scripts")]
    subgraph Collection["Collection::findCollections"]
        direction LR
        RES["Resources<br/>documents, media files, scripts"]
        PAR["Ast::parseMarkdown<br/>sections of spans"]
        SPL["splitDocument<br/>chunks"]
        RES --> PAR --> SPL
        PAR -. "resolveLink<br/>path or anchor to URI" .-> RES
    end
    DIR --> RES
    SPL --> OUT["Chunk<br/>URI, content (Markdown),<br/>text (embedded), links"]
```

### Engine

The engine owns the index and uses the embedder and the reranker that it receives (by reference) when it is created: the orchestrator loads the default models (`Models::Backends`). The search options are given to each search.

```mermaid
flowchart LR
    GGUF[("GGUF files<br/>sake-cli models --download")] --> BK["Models::Backends<br/>Llama (default models)"]

    subgraph Engine["Rag::Engine"]
        direction TB
        EMB["Embedder"]
        IDX[("HNSW index<br/>hnswlib")]
        RER["Reranker"]
    end
    BK -. "references" .-> EMB
    BK -. "references" .-> RER

    CH["Chunks"] -- "setChunks: embed the texts" --> EMB --> IDX
    PROF["Rag constants"] -- "thresholds" --> Q["Query + SearchOptions"]
    Q -- "search: embed the query" --> EMB
    IDX -- "candidates and adjacent chunks" --> RER
    RER -- "scores, thresholds" --> R["Results<br/>chunks and scores"]
```

### Requests

The transports only carry JSON-RPC messages. The dispatcher searches with the engine (`search_docs`), and reads the chunks and the resources of the collections from their URIs (`load_docs`, `resources/read`), so that loading does not need the models.

```mermaid
flowchart LR
    HC["HTTP clients<br/>VS Code,<br/>llama.cpp Web UI"] --> HS
    SC["stdio clients<br/>Claude Desktop, Claude Code,<br/>llama-server"] -- "sake-cli mcp<br/>Bridge" --> HS
    HS["Server::HttpServer<br/>POST /mcp, GET /status"] --> DISP["Mcp::Dispatcher"]
    DISP -- "search_docs" --> ENG["Rag::Engine"]
    DISP -- "load_docs, resources<br/>findChunks, findResource" --> COL["Collections"]
    DISP -- "images: data" --> IMG["Images::encode"]
```

### Commands of `sake-cli`

```mermaid
flowchart LR
    SEARCH["search"] --> PREP["getCollections<br/>loadBackends<br/>indexCollections"]
    EVAL["eval"] --> PREP
    SERVE["serve"] --> PREP
    SEARCH --> DIAG["Engine::searchWithDiagnostics"]
    EVAL --> EV["Evaluation<br/>loadQueries, evaluate, reports"] --> DIAG
    SERVE --> SRV["Mcp::Dispatcher<br/>Server::HttpServer<br/>Server::DiscoveryFile"]
    MCP["mcp"] --> BRG["Server::Bridge"]
    MODELS["models"] --> DLD["Download::downloadFile"]
```
