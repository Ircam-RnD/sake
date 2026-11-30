# Publishing a collection

## Choose where to publish

Ask the user. Publishing makes the documents public.
- **Local collection**: the directory stays on the computer of the user, who adds it to Sake with the `+` icon. To share it, send the directory as a zip archive.
- **Shared repository**: [agentic-composition-rag-resources](https://github.com/Ircam-RnD/agentic-composition-rag-resources). Sake installs its releases for all its users. Only for documentation useful to others, whose sources can be redistributed.

## Check the collection before publishing

- `collection.json` has a unique `id`, a `title` that names the subject, and a `description`.
- `sake-cli eval` prints no `Warning:`, and all the queries succeed.
- No private information: no personal paths, names, or credentials.
- Only content that its license allows to redistribute.
- Small cropped images, each with an alternative text.

## Contribute to the shared repository

1. `git clone https://github.com/Ircam-RnD/agentic-composition-rag-resources` (or a fork), then `git switch -c add-my-collection`.
2. Copy the collection directory at the root of the repository, named after its `id`.
3. Add a row for the collection to the table of the `README.md` of the repository. Follow the rules of that README.
4. Run `sake-cli eval path/to/agentic-composition-rag-resources`. All the queries of all the collections must succeed.
5. Ask the user, then commit, push, and open a pull request (`gh pr create`) with the report of the evaluation.

Without Git, the user can send the documents to the maintainers: the README of the repository gives the shared folder.

## Releases of the shared repository

- Sake installs the releases of the repository, not its `main` branch. A merged collection reaches the users at the next release.
- The maintainers publish the releases, tagged `vMAJOR.MINOR.PATCH`: `MINOR` for new collections or documents, `PATCH` for corrections, `MAJOR` for a new format.
- Pre-releases (`v1.3.0-beta.1`) reach only the users who enabled *Include Pre-releases* (gear icon of the collections, *Online Collections*).
- Sake checks the releases at launch and every day, and installs them automatically.

## Update a published collection

1. Edit the collection in a clone of the repository.
2. Add its directory to Sake as a local collection: it replaces the online collection with the same `id`.
3. Test it, then open a pull request, like a new collection.

Keep the `id`, the document names, and the headings: the judged queries and the links refer to them.
