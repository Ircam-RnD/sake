# Judged queries

## The queries.json file

Judged queries are user questions with the sections that the search must find. Write them in `queries.json`, next to `collection.json`. `sake-cli eval` checks them.

```json
{
  "queries": [
    {
      "query": "How do I change the window size of a spectrogram?",
      "relevant": [{"document": "How to configure a spectrogram", "section": "Window Size"}],
      "notRelevant": [{"document": "Export"}],
      "maxRank": 3
    },
    {
      "query": "What is the weather like in Paris?",
      "relevant": []
    }
  ]
}
```

## Fields of a judged query

- `query` (required): the question, as a user would write it.
- `relevant` (required): the expected sections.
  - `document`: the document name, the path in `documents/` without `.md` (`Guides/Analysis Workflow`).
  - `section` (optional): the last heading of the section, or its last headings joined by ` > `. `Window Size` matches `Parameters > Window Size`, but `Size` does not. Without `section`, any section of the document matches.
  - `collection` (optional): the `id` of another collection, for a section of that collection.
- `notRelevant` (optional): sections that must not come before the relevant ones.
- `maxRank` (optional, 5 by default, 10 at most): a relevant section must be at this rank or before.

## Success and invalid queries

- A query succeeds when a relevant section is at `maxRank` or before, and no `notRelevant` section comes before it.
- A query with `"relevant": []` succeeds when the search returns nothing. It checks that an unrelated question returns nothing. It cannot have `notRelevant`.
- A query is invalid when:
  - a reference matches no section (a wrong document or section name, or a collection that is not evaluated);
  - `maxRank` is above 10;
  - a section is both relevant and not relevant.

## Writing good judged queries

- Write two or three queries per document, with the questions of the user.
- Write them in the languages of the users, for instance in English and in French.
- Use the words of the users, not the words of the headings.
- Add at least one unrelated query with `"relevant": []`.
- Use `"maxRank": 3` when the answer must come first. List several relevant sections when several answers are correct.
