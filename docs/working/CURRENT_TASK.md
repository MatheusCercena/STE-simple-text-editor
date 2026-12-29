# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M2.3a`
- **Title:** Implement `HtmlSanitizer` and `NoteEditor` safe plain-text paste + optional sanitized HTML paste hook (FR-15, NFR-18)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`, `tests/test_note_editor.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/FontRegistry.h`, `src/ui/NoteDocument.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-15`, `NFR-18`), `CMakeLists.txt` (`STE_CORE_SOURCES` block), `tests/CMakeLists.txt` (test target registration block)

## Scope and Deliverables
1. Implement `src/utils/HtmlSanitizer.h/.cpp` and register in `CMakeLists.txt`:
   - Strip `<script>`, `<style>`, `<iframe>`, `<object>`, `<embed>`, comments, event-handler attributes (`on*`), and external resource URLs (`http`, `https`, `file`, `ftp`, `data`, etc.), allowing only safe formatting tags supported by the editor (headings, paragraphs, bold/italic/underline, lists, alignment, indent, `db://img/...` image sources) and stripping background/text styles incompatible with the `#000000` pure-black theme.
   - Return clean sanitized HTML without modifying plain text content unexpectedly.
2. Extend `NoteEditor` (`src/ui/NoteEditor.h/.cpp`):
   - Add `setPromptForRichPasteEnabled(bool enabled)` / `promptForRichPasteEnabled() const noexcept` (default `false` per FR-15).
   - Add injectable callback `setRichPasteConfirmCallback(std::function<bool()> callback)` for headless testing and future Settings wiring.
   - Update `insertFromMimeData(const QMimeData* source)` to paste plain text by default; when rich-paste prompting is enabled and `source->hasHtml()`, ask the confirmation callback and, if accepted, insert `HtmlSanitizer::sanitize(source->html())` (otherwise fall back to plain text).
3. Add unit/widget tests in `tests/test_html_sanitizer.cpp` (`QT_QPA_PLATFORM=offscreen`) covering:
   - Stripping `<script>`, `<style>`, `on*` handlers, external CSS/background colors incompatible with `#000000`, and non-`db://img/...` `src` attributes while preserving supported formatting tags.
   - Safe plain-text-only paste by default even when clipboard carries HTML.
   - Optional rich-paste prompt callback accepting sanitized HTML vs. declining to plain text.

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/utils/HtmlSanitizer.h`
- `src/utils/HtmlSanitizer.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `tests/CMakeLists.txt`
- `tests/test_html_sanitizer.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `HtmlSanitizer` removes scripts, external CSS/URLs, event handlers, and dark-mode-breaking background styles while preserving allowed rich formatting.
- [ ] `NoteEditor::insertFromMimeData()` pastes plain text by default and only inserts sanitized HTML when prompting is enabled and confirmed.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
