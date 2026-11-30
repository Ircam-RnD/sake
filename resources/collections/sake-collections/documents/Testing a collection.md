# Testing a collection

## Find the command line of Sake

`sake-cli` is installed with Sake:
- macOS: `/Applications/Sake.app/Contents/Helpers/sake-cli`
- Windows: `C:\Program Files\Sake\sake-cli.exe`
- Linux: `/opt/Sake/sake-cli`, or `sake-cli`

`sake-cli --help eval` lists the options of a command.

## Install the models

- `sake-cli eval` and `sake-cli search` need the models of Sake (900 MB).
- `sake-cli models` tells whether they are installed.
- If they are missing, ask the user before you run `sake-cli models --download`. The user can also download them from the panel of Sake.

## Evaluate the collection from the terminal with sake-cli eval

Run `sake-cli eval` on the directory of the collection:

```sh
sake-cli eval path/to/my-collection
sake-cli eval path/to/repository --collections my-collection,other-collection
```

- Fix every `Warning:` line first: a broken link, an ignored image, or an ignored collection.
- The report gives `Successful queries | 7 / 8 valid queries`, then one row per query: `Pass` or `Fail`, rank, score, distance, and stage.
- For each failed query, the report lists the sections returned instead.
- The exit code is 1 while a query fails or is invalid.

## Explain the ranking of a query with sake-cli search

```sh
sake-cli search "How do I change the window size?" --source path/to/my-collection --content
```

- It runs the query like `search_docs`.
- It lists the results, then the discarded sections with their score, their distance, and why they are discarded.
- `--content` prints the text of each chunk.

## Fix a failed query

Read the stage of the expected section in the report:

| Stage | Fix |
|---|---|
| not a candidate of the vector search, beyond the maximum distance | The section is too far from the query. Put the words of the user in its heading and its text. Name the subject. Split a section that mixes topics. |
| below the minimum score | The section does not answer clearly. Write the answer explicitly, or check that the query expects this section. |
| beyond the maximum number of chunks, or rank above `maxRank` | Other sections come first. Merge duplicates, make the headings more specific, or add them as relevant. |
| negative query that returns sections | The sections are too generic, or the query is too close to the subject. |

After each fix, run `sake-cli eval` again and check that the other queries still succeed.

## Test the collection in Sake

Ask the user to:
1. Click the icon of Sake in the menu bar (or the notification area).
2. Click the `+` icon of the collections, and select the directory that contains `collection.json`.

The collection is then enabled, and indexed again at each saved file. It replaces an online collection with the same `id`. In the panel:
- **Test Queries…** shows the scores of a query, like `sake-cli search`.
- **Evaluate Collections…** evaluates the judged queries, like `sake-cli eval`.
- A row *Not found* or *No collection* means that the directory gives no collection: the warnings of the panel say why (for instance no `documents/`).
- *Dereference the Local Collection* (right click on the row) removes it from Sake and keeps its files.

## Try the collection in a conversation

- Once the collection is enabled in Sake, ask a model the questions of `queries.json`. Check that it calls `search_docs`, loads the right sections with `load_docs`, and answers correctly.
- Without the application: `sake-cli serve --source path/to/my-collection` serves the collection at `http://127.0.0.1:3940/mcp` until Ctrl+C. Never run it while the application runs: both use port 3940.
