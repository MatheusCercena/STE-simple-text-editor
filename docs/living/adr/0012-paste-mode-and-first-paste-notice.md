# ADR 0012: Optional Per-Paste Confirmation Mode and One-Time First-Paste Notice

* **Status:** Accepted
* **Date:** 2027-01-01
* **Related decisions:** ADR 0001, ADR 0003, `FR-15`, `FR-21`, `NFR-18` (and commit `7c8e691`)

## Context
`FR-15` originally defined safe plain-text paste as the default behavior alongside a boolean option (`editor/pasteRichPrompt`) to prompt the user on every rich-text paste. In commit `7c8e691`, the Settings dialog was reorganized with a vertical navigation rail (`Security`, `Editor`, `Spell Check`, `Storage & Backups`) and introduced a 3-mode `PasteMode` (`PlainText`, `RichText`, `Prompt`) persisted under `editor/defaultPasteMode`.

However, users pasting external content for the first time had no in-app indication that paste behavior can be switched in Settings between always plain text, always rich text (sanitized), and asking on every paste.

## Decision
1. **Confirm the shift from a mandatory/standalone confirmation prompt to an optional 3-mode setting** (`editor/defaultPasteMode`, implemented in `7c8e691`):
   * `PasteMode::PlainText` (`"plain"`, **default**) — Always paste external text as plain text (`FR-15` safe default preserved).
   * `PasteMode::RichText` (`"rich"`) — Always paste sanitized rich HTML and offline embedded/local images.
   * `PasteMode::Prompt` (`"prompt"`) — Show a confirmation dialog on every external rich-text paste (the original per-paste prompt option, now explicitly opt-in under *Settings → Editor*).
2. **Add a one-time informational notice on the first external rich paste** (`editor/pasteNoticeShown` in `AppConfig`, default `false`):
   * Triggered strictly when pasted MIME data contains HTML with visible text (ignoring browser image-only wrappers like `<meta><img ...>`).
   * Informs the user that *Settings → Editor* lets them choose between *Always plain text*, *Always rich text (sanitized)*, and *Ask every time*.
   * Persisted immediately and never shown again automatically after dismissal.
   * Decoupled from `SettingsDialog` UI widgets.
3. **Single-pass sanitized HTML & offline image ingestion (`NFR-18`):**
   * Embedded `data:image/...;base64,...` (excluding SVG, capped at `16 MiB` base64) and local `file://` image references inside pasted HTML are rewritten to `db://img/pending_<token>` and routed through the existing asynchronous `ImagePipeline` (max `960x540`, white-background heuristic, lossy WebP q80, SHA-256 deduplication, SQLCipher BLOB storage).
   * `http://`, `https://`, and other remote schemes remain strictly blocked with zero network calls.
   * Pasted HTML blocks normalize `topMargin`/`bottomMargin` to `0 px`, align `H1`–`H3` and zoom scaling to editor conventions, and execute inside a single atomic Undo step.

## Consequences
* **Positive:** Preserves the safe plain-text default (`FR-15`) and offline guarantees (`NFR-18`); makes the 3 paste modes discoverable without forcing per-paste popups on every paste; keeps `SettingsDialog` clean and decoupled from the one-time notice; ensures pasted embedded/local images are always optimized as WebP.
* **Negative:** Adds one `QMessageBox` interruption the very first time a user pastes external rich HTML.
