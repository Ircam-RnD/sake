# How to create, test, and publish a collection

A Sake collection is a directory of Markdown documents about one subject: a software, a musical practice, or a workflow. Sake indexes it and gives it to the models with `search_docs` and `load_docs`. Follow these steps when the user asks to create, test, or publish a collection, or to turn notes or a manual into documentation for Sake.

## Steps to create and test a collection

1. Ask the user: the subject, the sources (files, URLs), the questions that users ask, and where to publish (on the computer of the user, or in the shared repository).
2. Create the directory `<id>/` with `<id>/collection.json` and `<id>/documents/` ([Collection format](Collection%20format.md)).
3. Write the documents in `<id>/documents/`: one topic per file, one `##` section per task ([Writing documents for retrieval](Writing%20documents%20for%20retrieval.md)).
4. Write `<id>/queries.json`: two or three user questions per document, and one unrelated question ([Judged queries](Judged%20queries.md)).
5. Run `sake-cli eval <id>`. Fix every `Warning:` line and every failed query. Run it again until all the queries succeed ([Testing a collection](Testing%20a%20collection.md)).
6. Ask the user to add the directory to Sake and to try it in a conversation.
7. Publish only if the user agrees ([Publishing a collection](Publishing%20a%20collection.md)).

## Rules for an agent

- Sake cannot write files. Create and edit the files with your own file tools.
- Run `sake-cli` yourself and read its output. Never guess the scores.
- Ask the user before you download the models (900 MB), push to Git, or open a pull request.
- Write only what the sources say. Ask the user when information is missing.
- Check that no collection already covers the subject. If one does, improve it instead.
