# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M4.2`
- **Title:** Implement `SpellChecker` (`libhunspell` via on-demand `QSyntaxHighlighter` + toolbar toggle button, FR-19)

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `src/services/SpellChecker.h`, `src/ui/MainToolbar.h`, `src/ui/MainToolbar_Sections.cpp`, `src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`
- **Header only (API contract — do NOT read `.cpp`):** `src/ui/NoteDocument.h`, `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`FR-19`, `NFR-20`), `docs/living/ARCHITECTURE.md` (`SpellChecker` contract), `CMakeLists.txt` (`STE_SERVICE_SOURCES` and `hunspell` link targets), `tests/CMakeLists.txt` (test registration pattern)

## Scope and Deliverables
1. **`SpellChecker` Service (`src/services/SpellChecker.h`, `src/services/SpellChecker.cpp`, `CMakeLists.txt`):**
   - Implement `ste::SpellChecker` inheriting `QSyntaxHighlighter` backed by `libhunspell` (`std::unique_ptr<Hunspell>` RAII ownership, zero raw `new`/`delete`).
   - Support `loadDictionary(const QString& affPath, const QString& dicPath)`, `isDictionaryLoaded() const`, `setEnabled(bool enabled)`, `isEnabled() const`, `isWordMisspelled(const QString& word) const`, `suggestions(const QString& word) const`, and `addWord(const QString& word)` (session-local ignore/add).
   - Provide a lightweight dictionary discovery helper (`discoverSystemDictionaries()` / `loadDefaultDictionary()`) searching standard local/system paths (e.g. `<appDir>/dictionaries`, `/usr/share/hunspell`) without throwing or blocking when no dictionary is installed.
   - In `highlightBlock(const QString& text)`: return immediately when disabled or no dictionary is loaded (zero CPU overhead when off); otherwise tokenize alphabetic words (skipping URLs/numbers) and apply a discreet red wavy underline (`QTextCharFormat::SpellCheckUnderline`) to misspelled words without mutating `QTextDocument` HTML or Undo/Redo history.
   - Register `src/services/SpellChecker.cpp` under `STE_SERVICE_SOURCES` in `CMakeLists.txt`.
2. **Editor Integration & Context Menu Suggestions (`src/ui/NoteEditor.h`, `src/ui/NoteEditor.cpp`):**
   - Attach an on-demand `SpellChecker` to `NoteEditor` that follows `setActiveNoteDocument(NoteDocument* doc)` (`setDocument(...)`) while preserving its enabled state and loaded dictionary across note switches.
   - Expose `setSpellCheckEnabled(bool enabled)`, `isSpellCheckEnabled() const`, and `spellChecker() const`.
   - When spell checking is enabled and the user opens the editor context menu (`createEditorContextMenu(pos)`) on a misspelled word, prepend up to 5 spelling suggestions (clicking a suggestion replaces that word via a single undoable edit block) plus an `"Ignore Word"` action.
3. **Toolbar Toggle & MainWindow Wiring (`src/ui/MainToolbar.h`, `src/ui/MainToolbar_Sections.cpp`, `src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`):**
   - Add a compact checkable spell-check toggle button (`spellCheckButton`, e.g. `"ABC"` with tooltip `"Toggle spell check"`) on `MainToolbar` emitting `spellCheckToggled(bool enabled)` and exposing `setSpellCheckChecked(bool checked)`.
   - Wire `MainToolbar::spellCheckToggled` to `NoteEditor::setSpellCheckEnabled` in `MainWindow::wireToolbarToEditor()` (disabled by default on startup for zero idle overhead, NFR-20).
4. **Headless Tests (`tests/test_spell_checker.cpp`, `tests/CMakeLists.txt`):**
   - Register `test_spell_checker` with `QT_QPA_PLATFORM=offscreen`.
   - Create a minimal synthetic Hunspell `.aff`/`.dic` dictionary inside `QTemporaryDir` so tests are 100% deterministic and do not depend on host system dictionaries.
   - Test `SpellChecker::loadDictionary()`, `isWordMisspelled()`, `suggestions()`, `addWord()`, and `highlightBlock()` enabled vs. disabled behavior.
   - Test `NoteEditor` spell-check toggle, document switching persistence, zero mutation of `toLogicalHtml()` / undo stack from highlighting, and context-menu suggestion replacement.
   - Test `MainWindow` / `MainToolbar` toggle button wiring.

## Files Allowed to Create/Edit
- `CMakeLists.txt`
- `src/services/SpellChecker.h`
- `src/services/SpellChecker.cpp`
- `src/ui/MainToolbar.h`
- `src/ui/MainToolbar_Sections.cpp`
- `src/ui/NoteEditor.h`
- `src/ui/NoteEditor.cpp`
- `src/ui/MainWindow.h`
- `src/ui/MainWindow.cpp`
- `tests/CMakeLists.txt`
- `tests/test_spell_checker.cpp`

## Acceptance Criteria (Definition of Done)
- [ ] `SpellChecker` uses `libhunspell` via RAII (`std::unique_ptr`), highlights misspelled words via `QSyntaxHighlighter` only when enabled, and never mutates `toLogicalHtml()` or Undo/Redo history (FR-19, NFR-20).
- [ ] `NoteEditor` preserves spell-check state across note switches and offers context-menu suggestions + ignore action for misspelled words.
- [ ] `MainToolbar` provides a quick checkable spell-check toggle button wired to `NoteEditor` in `MainWindow` (FR-19).
- [ ] `tests/test_spell_checker.cpp` passes headless (`QT_QPA_PLATFORM=offscreen`) using a self-contained temp dictionary; build has 0 errors and 0 warnings; all tests pass.
