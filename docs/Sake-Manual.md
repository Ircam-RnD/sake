# Sake Manual

**Sake** (*Server for Artistic Knowledge and Experimentation*) gives AI assistants access to the documentation of music software and musical practices.

## 1. Introduction

Sake runs in the background, with an icon in the menu bar (macOS) or the notification area (Windows, Linux). It indexes documentation on your computer and gives it to the AI assistants that you use (Claude Desktop, Claude Code, VS Code, llama.cpp, Ollama clients...) through the [Model Context Protocol](https://modelcontextprotocol.io) (MCP). When you ask a question about a software or a practice, the assistant searches the documentation with Sake and answers from the passages that it finds, instead of guessing.

- **Local**: the search runs on your computer, with its own models. It works offline, with local models as well as with online services.
- **Collections**: the documentation is organized in collections, one per software or practice (for instance Partiels, or the transcription workflows). You enable the collections that you need.
- **Up to date**: the online collections are installed from the releases of a shared repository and updated like software. Sake also reads the documentation that applications expose (Partiels first), and your own local collections.
- **Shared**: a single instance of Sake serves all the assistants at the same time.

### 1.1. How it works

Sake gives two tools to the assistants:

- `search_docs` searches the enabled collections and returns the most relevant passages (the *chunks*) with their identifiers.
- `load_docs` loads the content of these passages, of whole documents or sections, and optionally of their images and scripts.

The search has two stages, run by two models that Sake downloads once (about 900 MB): an embedding model finds the passages whose meaning is close to the question, then a reranker model scores how well each passage answers it. The passages below the thresholds are discarded, so that the assistant receives only relevant documentation, or nothing.

The assistant decides when to call the tools: Sake tells it which collections are available when it connects. If it does not use them, ask it explicitly, for instance *"Search the documentation: how do I display a spectrogram in Partiels?"*.

## 2. Installation

Download the installer of your system from the [download page](https://ircam-rnd.github.io/sake/download/) or the [releases](https://github.com/Ircam-RnD/sake/releases).

### 2.1. macOS

Sake requires macOS 14 or later on a Mac with Apple Silicon. Open `Sake-macOS.pkg` and follow the instructions: Sake is installed in `/Applications`.

### 2.2. Windows

Sake requires Windows 10 or 11 (64-bit). Open `Sake-Windows.msi` and follow the instructions: Sake is installed in `C:\Program Files\Sake`, with a shortcut in the Start menu. The installer is not signed yet: if Windows SmartScreen shows a warning, click *More info*, then *Run anyway*.

### 2.3. Linux

Sake requires a 64-bit x86 system (Debian 12, Ubuntu 22.04 or later). Install the Debian package:

```sh
sudo apt install ./Sake-Linux.deb
```

Sake is installed in `/opt/Sake`, with an entry in the menus of the desktop and the `sake-cli` command. The archive `Sake-Linux.tar.gz` contains the same files for the other distributions: `sudo tar -xzf Sake-Linux.tar.gz -C /` installs them in `/opt/Sake` (without the entry of the menus and the command).

The icon of Sake is shown in the notification area of the desktop. Some desktops (for instance GNOME) only show these icons with an extension: without it, use the command line to run the server (see [Command Line](#8-command-line)).

### 2.4. First launch

1. Launch Sake. Its icon appears in the menu bar or the notification area: click it to show the panel.
2. Click *Download the RAG models (900 MB)...*, then *Download*. The models are installed in the data directory of Sake (see [Files and Directories](#9-files-and-directories)). An interrupted download resumes at the next attempt.
3. Connect your assistant (see [Connecting an Assistant](#4-connecting-an-assistant)).

At the first launch, Sake enables the collections of the applications that it finds (for instance the collection of Partiels when Partiels is installed), or the online collections if it finds none, and the collection *Creating Sake Collections*, which explains to the assistants how to create a collection (see [Creating a Collection](#6-creating-a-collection)).

Launching Sake again while it runs shows its panel. Enable *Launch at Login* in the panel so that the documentation is always available to the assistants. The assistants that use the command line bridge (Claude Desktop, Claude Code, llama-server) also launch Sake when it is not running.

### 2.5. Uninstallation

- macOS: quit Sake and move `/Applications/Sake.app` to the Trash.
- Windows: *Settings › Apps › Installed apps › Sake › Uninstall*.
- Linux: `sudo apt remove sake`.

The data of Sake (settings, models, collections, and cache) remain in its data directory (see [Files and Directories](#9-files-and-directories)): delete it to remove them.

## 3. The Panel

A click on the icon of Sake shows its panel. It closes when it loses the focus, or with Escape. The interface is in English or in French, according to the preferred language of your system.

<p align="center"><img src="images/panel-v0.1.0.png" width="360" alt="The panel of Sake: the version and the state of the documentation, the URL of the server with its icons, the collections with their switches, and the rows of the tools and the settings"></p>

### 3.1. Header and status

- **About Sake** (the icon next to the title): the version, the authors, the license, the dependencies, and the models.
- **The URL of the server** (`http://127.0.0.1:3940/mcp` by default), with three icons:
  - the pencil changes the port of the server (see [Port of the server](#46-port-of-the-server));
  - the copy icon copies the URL;
  - the link icon shows the menu of the assistants that Sake configures (see [Connecting an Assistant](#4-connecting-an-assistant)).
- **The state** of the documentation: *Ready* with the number of indexed chunks, *Indexing the documentation...*, *The RAG models are not installed* (with the button that downloads them), or the error of the server (for instance when its port is used by another application).
- **Warnings**: the problems of the documentation (a collection, a link, an image, or a source that is ignored), shown in the tooltip of the warnings.

### 3.2. Collections

The list of the collections, each with a switch that enables or disables it. The label after the title gives its origin: *Folder* for a local collection, *MCP* for the collection of an application (an MCP server), none for an online collection or the collection shipped with Sake. The tooltip of a collection gives its description, its authors, and its state (*Disabled*, *Indexing...*, *Ready* with its number of chunks, *Waiting for the RAG models*, or its error).

- When you enable a collection, Sake indexes it in the background (*Indexing...*): the other collections can be searched in the meantime. The first indexation of a large collection takes a few minutes; the next ones only compute the chunks that have changed.
- When you disable a collection, it is no longer searched. Its index is kept in the cache, so enabling it again is fast.
- Only the enabled collections are searched and loaded. The tools of Sake do not change: an assistant already connected searches the collections enabled when it calls `search_docs`.

A right click on a collection shows a menu: *Show the Directory* reveals its files, *Dereference the Local Collection* removes a local collection from Sake (its files are kept), and *Remove the MCP Server* removes an application from the sources of Sake and deletes the cache of its documents. The online collections and the collection shipped with Sake cannot be removed, only disabled.

The icons of the header of the collections:

- **+** adds a local collection (see [Local collections](#53-local-collections)).
- **The gear** shows the settings of the online collections and of the MCP servers (see [Documentation Sources](#5-documentation-sources)). A badge on the gear signals an available release or an error.

### 3.3. Tools and settings

- **Test Queries...**: searches a query like an assistant and explains the ranking (see [Testing and Evaluating](#7-testing-and-evaluating)).
- **Evaluate Collections...**: evaluates the judged queries of a collection (see [Testing and Evaluating](#7-testing-and-evaluating)).
- **Launch at Login**: launches Sake when you log in.
- **Quit Sake** (⌘Q on macOS, Ctrl+Q elsewhere). The assistants can no longer search the documentation, unless they launch Sake again.

## 4. Connecting an Assistant

The server of Sake is available in two ways:

| Transport | Address | Used by |
|---|---|---|
| HTTP | `http://127.0.0.1:3940/mcp` | VS Code, the llama.cpp Web UI, Open WebUI, ollmcp |
| Command line bridge | `sake-cli mcp` | Claude Desktop (with its extension), Claude Code, llama-server, any stdio client |

The server only accepts the connections of your computer. The bridge finds the server even when its port changes, and launches Sake if it is not running.

The link icon of the panel (*Connect a client*) configures the assistants: Sake only changes its own entry in their configuration files. The tooltip of each entry describes the action, or why it is not available.

### 4.1. Claude Desktop

Choose **Claude Desktop** in the menu of the assistants. Claude Desktop opens the extension of Sake (`Sake.mcpb`) and shows a window to install it. The extension is also available on the [download page](https://ircam-rnd.github.io/sake/download/): open it with Claude Desktop.

### 4.2. Claude Code

Choose **Claude Code** in the menu of the assistants (Claude Code must be installed). Sake adds itself to the MCP servers of your user (`~/.claude.json`), used by the command line, the extensions of the IDEs, and the new sessions. Choose the entry again to remove Sake. This is the same as:

```sh
claude mcp add --scope user sake -- <path of sake-cli> mcp
```

### 4.3. VS Code

Choose **VS Code** in the menu of the assistants (VS Code must be installed). Sake adds its URL to the MCP servers of your user (`mcp.json`): the chats of GitHub Copilot can then use its tools. Choose the entry again to remove Sake.

### 4.4. llama.cpp

[llama.cpp](https://github.com/ggml-org/llama.cpp) runs a language model on your computer, with a chat page in your browser. No account; no internet once the models are downloaded. Sake must be running, with its models downloaded and the documentation you need enabled in its panel.

1. **Install llama.cpp**:
   - macOS: `brew install llama.cpp` (with [Homebrew](https://brew.sh))
   - Windows: `winget install llama.cpp`
   - Linux: `brew install llama.cpp` (with [Homebrew on Linux](https://docs.brew.sh/Homebrew-on-Linux)), or an archive of the [llama.cpp releases](https://github.com/ggml-org/llama.cpp/releases) that matches your GPU (Vulkan, CUDA, or CPU only)
2. **Get the argument of Sake**: in the menu of the assistants, choose **LLaMa Server**. Sake writes its entry in `llama-server-mcp.json` (in its data directory), shows the file, and copies the argument to give to llama-server, `--mcp-servers-config "<path of the file>"`:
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

### 4.5. Ollama and other clients

Ollama is not an MCP client: use an MCP client that drives the models of Ollama, such as [ollmcp](https://github.com/jonigl/mcp-client-for-ollama) or [Open WebUI](https://openwebui.com), with the URL of the server (the copy icon of the panel copies it).

Any other MCP client can use the URL (Streamable HTTP transport) or the bridge (stdio transport): the command is `sake-cli mcp`, with the path of the `sake-cli` of the application (see [Command Line](#8-command-line)).

### 4.6. Port of the server

The default port is `3940`. If another application uses it, the panel shows the error: click the pencil next to the URL and type another port. Sake then updates the configurations that it has written (VS Code, Claude Code). Update the URL in the assistants that you have configured by hand (the llama.cpp Web UI, the Ollama clients). Claude Desktop, Claude Code, and llama-server use the bridge, which finds the new port by itself.

## 5. Documentation Sources

The collections come from three sources. A collection is identified by its identifier (for instance `analysis-transcription`): a local collection replaces the online collection with the same identifier, so that you can test a new version of it.

### 5.1. Online collections

The online collections are the collections of the shared repository [agentic-composition-rag-resources](https://github.com/Ircam-RnD/agentic-composition-rag-resources). Sake installs its releases, like software updates, and keeps them for offline use.

The menu **Online Collections** of the gear icon gives:

- the state of the updates (*Status: up to date*, *Status: error*...), with the release in use and the time of the last check in its tooltip;
- *Install Release ...* when a new release is available;
- *Check for Updates*;
- *Updates*: *Install Updates Automatically* (default), *Ask Before Installing*, or *Never Check for Updates*;
- *Include Pre-releases*: also installs the pre-releases, to test new documents before their release.

Sake checks the releases at launch and then once a day. A new release is installed aside, and replaces the previous one once its enabled collections are indexed, so that a failed or interrupted update never changes the documentation in use. A release that requires a newer version of Sake is not installed: the menu says so.

### 5.2. Applications (MCP servers)

Sake also reads the documentation that applications expose as MCP resources, so that it does not need to be copied. Each application gives a collection of its own, labeled *MCP*. When Partiels is installed, Sake configures it at the first launch: its collection is *Partiels* (`partiels-app`).

An application only exposes its documentation while it runs: Sake starts it in the background to read its documentation, then stops it, and keeps a copy that remains searchable when the application is closed. It reads the documentation again when the application is updated.

An application can expose its documentation as a complete collection, like Partiels: its documents with their images, and its judged queries, which you can evaluate like those of the other collections (see [Evaluate Collections](#72-evaluate-collections)). The other servers give their text resources, named after their titles. To expose a collection from your own MCP server, see [Creating a Collection](#6-creating-a-collection).

The menu **MCP Servers** of the gear icon gives the state of each server (synchronized with its date, cached when the last attempt failed, or not available), *Synchronize Now*, and *Open the Configuration...*, which opens the configuration file of the servers, `mcp-sources.json`, in the format of Cursor with a `collection` field:

```json
{
  "mcpServers": {
    "partiels": {
      "command": "/Applications/Partiels.app/Contents/MacOS/Partiels",
      "args": ["--mcp-host"],
      "collection": "partiels-app"
    }
  }
}
```

A server is either a command (`command`, `args`, `env`) or a URL (`url`, `headers`). The changes are applied when the file is saved.

### 5.3. Local collections

A local collection is a directory of your computer that contains a `collection.json` file and a `documents` directory (see [Creating a Collection](#6-creating-a-collection)). Click **+** in the header of the collections and select the directory: the collection is added, labeled *Folder*, and enabled. Sake watches the directory and indexes it again when you save a file.

A local directory that no longer gives a collection (moved, deleted, or not valid) stays in the list with the label *Not found* or *No collection*, the reason in its tooltip, and a cross that removes it from Sake.

## 6. Creating a Collection

A collection is a directory of Markdown documents about one subject: a software, a musical practice, or a workflow. Create one to give your own notes, manuals, or workflows to your assistant, then add it to Sake as a local collection (see [Local collections](#53-local-collections)) and test it (see [Testing and Evaluating](#7-testing-and-evaluating)).

**Ask an assistant.** Sake ships the collection *Creating Sake Collections*, enabled at the first launch, which explains to the assistants how to gather the sources with you, write the documents and the judged queries, test them, and publish them. With an assistant that can write files and run commands (for instance Claude Code), ask *"Create a Sake collection from these notes and test it"*. It asks you before downloading the models or publishing anything.

### 6.1. Format

```text
my-collection/
  collection.json       # required: identifies the collection
  queries.json          # optional: judged queries to evaluate the search (see Judged queries)
  README.md             # optional: notes for the authors (not indexed)
  documents/            # required: what Sake indexes and serves
    *.md                # documents (subdirectories are allowed)
    images/, sounds/... # optional: media files of the documents
    scripts/            # optional: Python and shell scripts for the assistants
```

`collection.json`:

```json
{
  "id": "my-collection",
  "title": "My Collection",
  "description": "One sentence displayed in the tooltip of the collection.",
  "authors": ["Name - Organization <name@example.com>"]
}
```

- `id` is a unique identifier: lowercase letters and digits separated by single dashes (for instance `spectral-analysis`). Name the directory after it.
- `title` is the name shown to you and to the assistants. `description` and `authors` (a list of strings, one per author) are optional and shown in the tooltip of the collection.
- Only the files of the `documents` directory are indexed and served: the other files of the collection (`README.md`, license, tools of the authors) are ignored.
- Every `.md` file of `documents` is a document, named after its path in `documents` without extension: name the files descriptively (for instance `Analysis Workflows.md`).
- A collection whose `collection.json` is not valid, whose identifier is already used, or that has no `documents` directory is ignored, and the warnings of the panel say why. A collection inside another collection is also ignored.
- Do not use the identifier of another collection, for instance `partiels-app` (the collection of Partiels) or `sake-collections` (the collection shipped with Sake), unless you mean to replace it.

### 6.2. Writing the documents

The quality of the documents determines what the assistants find. The search finds sections, compared with the question through their heading path and their text. Write the documents in Markdown and:

- Focus on the information that the assistants need for their tasks.
- Use descriptive headings: one topic per file, one `##` section per task or question.
- Keep the sections short and complete on their own: Sake cuts the documents into chunks of 1200 characters at most.
- Write short, direct sentences (imperative, one fact per bullet), with commands and examples to copy: small local models (for instance Qwen 3.5 9B) follow them better than long explanations.
- Use the terms that users employ in their requests, including synonyms and keywords, and name the software or the practice.
- Do not split definitions, procedures, or lists across sections.

### 6.3. Images

Documents can include images (diagrams, screenshots, scores) with the usual Markdown syntax: `![Window size parameter of the spectrogram](images/window-size.png)`.

- Put the images in the `documents` directory (for instance in `documents/images`) and reference them with a path relative to the document. A path that leaves the `documents` directory (`../`) is ignored.
- Use PNG, JPEG, WebP, or GIF files, and keep them small (screenshots cropped to what matters): Sake reduces the images that it sends to the assistants to 1568 pixels on their longest side.
- The search only uses the alternative text of an image and its optional title (`![alternative text](images/window-size.png "title")`), not the image itself. Write an alternative text that says what the image shows, and describe in the text what the assistant must know: assistants receive the images only when they ask for them, and many local models cannot read images.
- Images from the internet (`https://...`) are not downloaded, since Sake works offline: they remain simple links.
- An image that cannot be used (missing file, unsupported format, path outside the `documents` directory) is replaced by its alternative text and reported as a warning.

### 6.4. Links

Documents can link to the other documents of the collection, to their sections, and to the media files and the scripts of the collection with a path relative to the document: `[the export](Export.md)`, `[CSV export](Export.md#export-the-results-to-a-csv-file)`, `[the section](#window-size)`, `[listen](sounds/example.wav)`, or `[the conversion script](scripts/convert.py)`.

- The assistant can load the destination of a link (a document, or a section with its subsections), so link the documents rather than repeating them. The search only uses the text of a link and its optional title, not its destination.
- The anchor of a section is the anchor that GitHub gives to its heading: the heading in lowercase, without its punctuation, with a dash in place of each space (`## Load & Save` becomes `#load--save`), followed by `-1`, `-2`... when an earlier heading of the document has the same anchor. A link thus works on GitHub and in Sake.
- The media files are the images (PNG, JPEG, WebP, GIF) and the sounds (WAV, AIFF, FLAC, MP3, Ogg, M4A). Links to the internet (`https://...`, `mailto:...`) are kept as they are.
- A link that cannot be resolved (missing file, path outside the `documents` directory, document of another collection, anchor that matches no heading) only keeps its text and is reported as a warning.

### 6.5. Scripts

A collection can share Python (`.py`) and shell (`.sh`, `.bash`, `.zsh`) scripts that the assistants read or run, for instance a script that converts the results of an analysis.

- Put the scripts in the `documents` directory (for instance in `documents/scripts`) and link to them from the document that explains them: what they do, their arguments, and what they need (Python packages, commands). The scripts themselves are not searched: the assistant finds them through these documents.
- An assistant reads a script with `load_docs`, or runs its local file when it can run commands, with the permissions of its client, which usually asks you first. Sake never runs a script.
- Read the scripts of a collection before you add it: they must not access the network or delete files without explaining it, and must read their arguments from the command line.

### 6.6. Judged queries

The `queries.json` file of a collection lists questions that users would ask, with the sections that must be found. Sake evaluates them (see [Testing and Evaluating](#7-testing-and-evaluating)), so that you can check that your documents are found, and that a change does not degrade the search.

```json
{
  "queries": [
    {
      "query": "How do I change the window size of a spectrogram?",
      "relevant": [
        {"document": "How to configure a Fourier transform spectrogram", "section": "Window Size"}
      ],
      "notRelevant": [
        {"document": "Graphical Workflows"}
      ],
      "maxRank": 3
    },
    {
      "query": "What is the weather like in Paris?",
      "relevant": []
    }
  ]
}
```

- `document` is the name of a document (its path without extension, with `/` between directories). `section` is optional and matches the last headings of a section, as whole headings (`Window Size` matches `Parameters > Window Size`, but `Size` does not).
- A reference belongs to the collection of the `queries.json` file, unless it has a `collection` field with the identifier of another collection, for instance `{"collection": "spectral-analysis", "document": "Fourier Transform"}`.
- A query succeeds when a relevant section is ranked at or before `maxRank` (default `5`) and no `notRelevant` section is ranked before it.
- A query with an empty `relevant` list checks that nothing is returned for an unrelated question (it cannot have `notRelevant` sections).
- A query is invalid when a reference matches no section (for instance a misspelled document), when `maxRank` exceeds 10 (the maximum number of results of the search), or when a section is both relevant and not relevant.
- Write the queries the way users would phrase them, in the languages that they use, with two or three queries per document and one unrelated question.

### 6.7. Sharing a collection

- **From an MCP server**: an application that already exposes MCP resources can expose its documentation as a collection, which Sake reads as it is (see [Applications](#52-applications-mcp-servers)). Its resources are the files of the collection, whose URIs share a root: `<root>collection.json`, `<root>queries.json` (optional), and `<root>documents/<path>` for the documents, the images, and the scripts (for instance `partiels://collection/documents/Partiels%20User%20Manual.md` and `partiels://collection/documents/images/overview.png`), with the segments of the paths percent-encoded. The documents and the JSON files are text contents, and the images binary contents (`blob`). The identifier of the `collection.json` is replaced by the `collection` of the server in `mcp-sources.json`, and the other resources of the server are ignored.
- **On your computer**: the collection stays a local collection. To share it with someone, send the directory as a zip archive: they add it as a local collection.
- **For all the users of Sake**: publish it in the shared repository [agentic-composition-rag-resources](https://github.com/Ircam-RnD/agentic-composition-rag-resources), whose online collections Sake installs. Its README explains how to contribute (with a pull request, or with a shared folder if you are not familiar with Git) and how its releases reach the users. Publish only documents whose license allows their redistribution, without private information.

## 7. Testing and Evaluating

Two windows of the panel show what the assistants receive from the documentation, to check that a collection answers the questions of the users before you rely on it or publish it: *Test Queries...* explains the result of a single query, and *Evaluate Collections...* checks all the judged queries of a collection. The command line gives the same results (see [Command Line](#8-command-line)).

### 7.1. Test Queries

*Test Queries...* opens the search tester: type a query as a user would, and press *Search*. The table lists the chunks that `search_docs` returns and the candidates that it discards, with their distance (the embedding model: lower is closer), their score (the reranker model: higher is more relevant), and the stage where they are discarded:

| Stage | Meaning |
|---|---|
| Returned | The chunk is returned to the assistant. |
| Beyond the maximum chunks | The chunk passes the thresholds, but others come first. |
| Below the minimum score | The reranker judges that the chunk does not answer the query. |
| Beyond the maximum distance | The chunk is too far from the query. |
| Not a candidate | The chunk is not among the closest candidates. |

Select a chunk to read its content and its identifier.

<p align="center"><img src="images/search-tester-v0.1.0.png" width="640" alt="The search tester: the query, the summary of the search, the table of the returned chunks and of the discarded candidates with their rank, score, distance, and stage, and the identifier and the content of the selected chunk"></p>

### 7.2. Evaluate Collections

*Evaluate Collections...* evaluates the judged queries of a collection (see [Judged queries](#66-judged-queries)): select a collection (enabled or not) and click *Evaluate*. The summary gives the number of queries that succeed, the share of the queries whose expected section comes first (Hit@1), the mean reciprocal rank (MRR), and the share of the queries with an empty `relevant` list that return a chunk (false positives). The table gives, for each query, its result, the rank of the expected section, the maximum rank of the query, and the score of the reranker. Select a query to see the expected sections, the best relevant chunk with its rank, score, and distance (or the stage where it was lost), and the returned chunks. *Copy the Report* copies the report in Markdown. A query that fails points to a section to rewrite: put the words of the users in its heading and its text, and keep one topic per section.

<p align="center"><img src="images/evaluation-v0.1.0.png" width="640" alt="The evaluation window: the collection, the summary of the evaluation, the table of the judged queries with their result, rank, maximum rank, and score, and the details of the selected query"></p>

## 8. Command Line

`sake-cli` searches the documentation of local directories, evaluates the judged queries, and runs the MCP server, with the same engine as the application. It is installed with Sake:

- macOS: `/Applications/Sake.app/Contents/Helpers/sake-cli`
- Windows: `C:\Program Files\Sake\sake-cli.exe`
- Linux: `/opt/Sake/sake-cli`, or `sake-cli`

```sh
# Evaluate the judged queries (queries.json) of a repository or of a collection (exit code 1 if a query fails)
sake-cli eval path/to/agentic-composition-rag-resources [--collections analysis-transcription] [--format json] [--output report.json]

# Explain the ranking of a query: results and discarded candidates with their scores and distances
sake-cli search "How do I display a spectrogram?" --source path/to/agentic-composition-rag-resources --content

# Show whether the models are installed, or download them (about 900 MB)
sake-cli models [--download]

# Run the MCP server without the application (http://127.0.0.1:3940/mcp, until Ctrl+C)
sake-cli serve --source path/to/agentic-composition-rag-resources [--port 3940]

# Relay the messages of a stdio MCP client to the running server, launched if needed (in the configuration of a client)
sake-cli mcp [--no-launch]
```

`sake-cli serve` serves local directories (a collection, or a directory that contains collections) without the application: use it on the desktops that do not show the icon of Sake, or to try your documents in a conversation. Do not run it while the application runs on the same port. Run `sake-cli --help <command>` for all the options.

## 9. Files and Directories

The data directory of Sake is:

- macOS: `~/Library/Application Support/Sake`
- Windows: `%APPDATA%\Sake`
- Linux: `~/.config/Sake`

| File or directory | Content |
|---|---|
| `settings.json` | The settings: local directories, enabled collections, port, updates, launch at login. |
| `Models` | The models of the search (`bge-m3-Q4_K_M.gguf`, `bge-reranker-v2-m3-Q4_K_M.gguf`). |
| `Resources` | The installed release of the online collections. |
| `mcp-sources.json` | The configuration of the MCP servers whose documentation Sake reads. |
| `Sources` | The copy of the documentation of the MCP servers. |
| `Cache` | The embeddings of the chunks, so that a collection is indexed again quickly. |
| `llama-server-mcp.json` | The configuration given to llama-server (see [llama.cpp](#44-llamacpp)). |
| `server.json` | The address of the running server, read by the bridge (removed when Sake quits). |

## 10. Troubleshooting

- **The assistant does not use Sake**: check that the collection is enabled and *Ready*, that the assistant lists the tools of Sake, and ask it explicitly to search the documentation. Sake tells an assistant which collections are enabled when it connects: after enabling a collection, start a new session, or name the subject in your request.
- **The RAG models are not installed**: click *Download the RAG models (900 MB)...* in the panel, or run `sake-cli models --download`.
- **The port is unavailable**: another application, or `sake-cli serve`, uses it. Change the port with the pencil next to the URL.
- **A collection is ignored**: the warnings of the panel give the reason (for instance an identifier already used, or a collection without `documents` directory).
- **The answer is wrong or incomplete**: try the question in *Test Queries...* to see what the assistant received. If the documentation is missing or unclear, improve the collection or [report it](https://github.com/Ircam-RnD/agentic-composition-rag-resources/issues).
- **A problem with Sake**: report it in the [issues](https://github.com/Ircam-RnD/sake/issues) of the repository, with the version of Sake (*About Sake*) and of your system.
