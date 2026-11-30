# Collection format

## Directory layout of a collection

```text
spectral-analysis/        # named after the id
  collection.json         # required
  queries.json            # optional: judged queries
  README.md               # optional: notes for the contributors, not indexed
  documents/              # required: all that Sake indexes
    *.md                  # the documents, in subdirectories if needed
    images/  sounds/      # media files linked by the documents
    scripts/              # Python or shell scripts for the agents
```

- Sake indexes only the `.md` files of `documents/`. It ignores the files outside `documents/`.
- Sake ignores a collection without `documents/`. Move the files of an old collection into `documents/`.
- Never put a collection inside another collection.
- A repository can hold several collections: Sake finds them at any depth.

## The collection.json file

```json
{
  "id": "spectral-analysis",
  "title": "Spectral Analysis",
  "description": "Concepts and settings of the spectral analysis of sounds.",
  "authors": ["Jane Doe - IRCAM <jane.doe@example.com>"]
}
```

- `id` (required): lowercase letters and digits, separated by single dashes. No uppercase, spaces, or underscores.
- `title` (required): shown to the user and to the model, and searched. Name the software or the practice in it.
- `description` (optional): one sentence.
- `authors` (optional): one string per author, for instance `"Name - Organization <email>"`.
- Sake ignores the other fields. It ignores the collection if the JSON is invalid or if `id` or `title` is missing.

## Unique identifiers of the collections

- Each `id` must be unique among all the collections of Sake: the local collections, the shared repository, `sake-collections` (shipped with Sake), and the MCP servers (for instance `partiels-app`).
- With two equal identifiers, Sake keeps one and ignores the other, in this order: local, shared repository, shipped with Sake, MCP servers.
- Reuse the `id` of a collection only to test a new version of it: the local collection replaces it.

## Document names and resources

- The document name is the path in `documents/` without `.md`: `documents/Guides/Analysis Workflow.md` is `Guides/Analysis Workflow`.
- Name each file after its topic in plain words (`How to configure a spectrogram.md`): the name is searched.
- Media files: images (PNG, JPEG, WebP, GIF) and sounds (WAV, AIFF, FLAC, MP3, Ogg, M4A).
- URIs, with the path in `documents/`:
  - document: `sake://spectral-analysis/Fourier%20Transform`
  - section: `sake://spectral-analysis/Fourier%20Transform#window-size`
  - chunk (returned by `search_docs`): `sake://spectral-analysis/Fourier%20Transform#window-size.1`
  - media file or script: `sake://spectral-analysis/scripts/plot.py`

## Scripts for the agents

- Put Python (`.py`) and shell (`.sh`, `.bash`, `.zsh`) scripts in `documents/scripts/`.
- Link each script from the document that explains it: `[the conversion script](scripts/convert.py)`.
- Scripts are not searched: the document must say what the script does, its arguments, and what it needs (Python packages, commands).
- `load_docs` lists the scripts of a document with their URIs and local files. To read a script, call `load_docs` with its URI. To run it, use its local file (`python3 <file>`).
- No network access or deletion that the document does not explain. Read the arguments from the command line.
