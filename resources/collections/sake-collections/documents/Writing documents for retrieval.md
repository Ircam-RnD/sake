# Writing documents for retrieval

## How Sake searches the documents

- Each section (the text under a heading) is a chunk. A section longer than 1200 characters is split into several chunks.
- Each chunk is searched with its context: `[collection title > document name > headings]`.
- So the headings, the document name, and the collection title are searched like the text. A section is often found by its heading.
- The model loads a chunk, a section, or a document with `load_docs`.

## Structure of a document

- Start with a title (`# How to configure a spectrogram`), then one `##` section per question or task.
- Write the headings like the questions of the users: `## Change the window size`, not `## Parameters 2`.
- Keep each section under 1200 characters, and complete on its own.
- Keep a procedure, a list, or a definition in one section.
- Name the subject in each section, instead of "it".
- One topic per document. Several short documents are better than one long manual.
- Write short sentences in the imperative, one fact per bullet: small local models (9B parameters) follow them better than long explanations.

## Words of the users

- Use the words of the users: synonyms, abbreviations, and the names of the menus and the parameters ("FFT size" and "window size").
- Write in English or in French: the models are multilingual. Keep the names of the menus and the parameters as in the software.
- Write what to do, which values to choose, and why. No marketing, no history.
- Give the version of the software when the behavior depends on it.

## Images and screenshots in the documents

- Put the images in `documents/images/` and link them with a relative path: `![Window size parameter of the spectrogram](images/window-size.png)`.
- Use PNG, JPEG, WebP, or GIF, cropped to what matters. Sake reduces them to 1568 pixels.
- Write an alternative text that says what the image shows: the search reads only the alternative text and the title, not the image.
- Also write in the text what the image shows: many local models cannot see images.
- Sake does not download images from the internet: they stay links.

## Links between documents

- Use relative paths: `[the export](Export.md)`, `[CSV export](Export.md#export-the-results-to-a-csv-file)`, `[the section](#window-size)`, `[listen](sounds/example.wav)`, `[the script](scripts/convert.py)`. Write the spaces of a path as `%20`.
- The anchor of a section is its GitHub anchor: the heading in lowercase, without punctuation, with a dash for each space. `## Export the results to a CSV file` is `#export-the-results-to-a-csv-file`, `## Load & Save` is `#load--save`. A repeated heading gets `-1`, `-2`: the second `## Example` is `#example-1`.
- Sake turns these links into `sake://` URIs that `load_docs` can load. A link to a section loads the section and its subsections.
- Internet links (`https://...`, `mailto:...`) stay as they are.
- A broken link keeps only its text, and `sake-cli eval` prints a `Warning:`. Broken links: a missing file, a path outside `documents/` (the `README.md`, another collection), or an anchor that matches no heading.
