This collection is shipped with Sake (in `Sake.app/Contents/Resources/Collections` on macOS, in the `Collections` directory next to the executable on Windows and Linux) and enabled at the first launch: it explains to the models how to create, test, and publish a collection. Update it in the same change as the behavior that it describes (format, commands of `sake-cli`, panel of the application, releases of the repository).

Write it for small local models (for instance Qwen 3.5 9B): short sentences in the imperative, one fact per bullet, commands and templates to copy, and sections under 1200 characters that are complete on their own (one chunk each).

Its judged queries must all succeed with the default models: `sake-cli eval resources/collections` (also evaluated by the `Llama` tests).
