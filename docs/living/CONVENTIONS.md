# Coding, Git, and Engineering Conventions

## 1. Language Policy (Commercial Standard)

* **English only:** All repository artifacts must be written in clear, idiomatic **English** (American English spelling preferred, e.g., `color`, `initialize`, `optimize`).
* **Applies to:**
  * Source code: namespaces, classes, structs, enums, functions, methods, variables, parameters, constants, macros, and filenames.
  * Comments, docstrings, log messages, error messages, and test names.
  * Build and tooling files: `CMakeLists.txt`, `CMakePresets.json`, `.gitignore`, scripts, and configuration comments.
  * Documentation: `README.md`, `AGENTS.md`, `docs/living/`, `docs/working/`, and ADRs.
  * Git history: branch names, commit messages, and tag annotations.
* **UI strings:** Keep source UI strings in English. Future end-user localization (if ever needed) should be handled externally via Qt Linguist (`.ts` / `.qm`) rather than hardcoding non-English text in code.

---

## 2. C++20 and Qt 6

* **Standard:** C++20 (`-Wall -Wextra -Wpedantic`).
* **Root namespace:** `ste` (*Simple Text Editor*). Avoid `using namespace` in `.h` files.
* **Naming:**
  * Files: `PascalCase.h` / `PascalCase.cpp` mirroring the main class name (e.g., `DatabaseWorker.h`, `DatabaseWorker.cpp`), except `main.cpp`.
    * **Subdomain `.cpp` split exception:** When a boundary or domain class grows, its implementation may be split across multiple `.cpp` files using the `ClassName_Subdomain.cpp` pattern (e.g., `DatabaseRepository_Schema.cpp`, `DatabaseRepository_Nodes.cpp`, `DatabaseRepository_Images.cpp`, `DatabaseRepository_Trash.cpp`, `DatabaseRepository_Search.cpp`) while sharing a single `ClassName.h`.
  * Classes, structs, and enums: `PascalCase`.
  * Methods and local variables: `camelCase`.
  * Private members: `m_camelCase`.
  * `constexpr` constants: `kPascalCase` (e.g., `kDefaultLineHeightPercent`).
* **Memory Management and RAII:**
  * Qt objects tied to the UI lifecycle use the *Parent-Child* ownership tree (`QObject` parent).
  * Non-Qt resources (`sqlite3*`, `sqlite3_stmt*`, `WebPPicture`, sensitive buffers) **must** be wrapped in RAII classes or `std::unique_ptr` with a custom deleter. Zero raw `new`/`delete`.
* **Signals & Slots:** Use exclusively the modern function-pointer syntax (`connect(sender, &Sender::sig, receiver, &Receiver::slot)`), never `SIGNAL()`/`SLOT()`.
* **Error Handling:** Avoid letting exceptions cross Qt boundaries; use `ste::Result<T>` for fallible I/O, database, and image operations.
* **Zero UI Animations:** Cosmetic transition animations are forbidden (ADR 0005). Keep Qt global UI effects disabled at bootstrap, enforce `setAnimated(false)` on views (`QTreeView`, etc.) and `QMainWindow`, and do not add `QPropertyAnimation` or transition effects to UI widgets.
* **Formatting:** Delegated to `.clang-format` at the repository root.

### 2.1 File Modularity, Size Control & Refactoring Criteria

* **Cohesion and target range:** Keep implementation files preferably within **~200–450 lines**, avoiding both monolithic files and over-fragmentation into micro-files (40–80 lines) that inflate indirection and include chains.
* **Interface vs. implementation separation:** Keep `.h` files lean and self-descriptive (clear public contracts plus brief pre/post-condition comments where helpful) so consuming tasks only need to read the `.h` without inspecting the `.cpp`.
* **Pragmatic refactoring criterion:** Line count alone does **not** trigger an automatic split. A stable file (~500 lines) with a single responsibility that is rarely edited does not need to be sliced. Refactor only when a file exceeds **~450–500 lines** **and** either combines multiple responsibilities or receives recurring edits across consecutive tasks. Never mix structural refactoring with a new feature in the same task; schedule a dedicated `refactor` task instead.
* **Aggregator file segmentation (`CMakeLists.txt`):** Organize source lists by architectural layer (`STE_APP_SOURCES`, `STE_UI_SOURCES`, `STE_MODEL_SOURCES`, `STE_SERVICE_SOURCES`, `STE_PERSISTENCE_SOURCES`, `STE_UTIL_SOURCES`) rather than a single monolithic list, keeping build-file edits localized.

---

## 3. Git and Versioning

### 3.1 Branching Strategy (Simple Trunk-Based)
* `main` must **always** compile and pass all tests (`ctest`).
* Small verified tasks may go directly to `main`; higher-risk milestones use short-lived branches (`feat/m1-sqlcipher`, `fix/image-resize`) merged after validation.

### 3.2 Commit Format (*Conventional Commits*)
Format: `<type>(<scope>): <short imperative description in English>`

* **Allowed types:**
  * `feat`: new feature (FR)
  * `fix`: bug fix
  * `refactor`: refactoring without behavior change
  * `perf`: performance / memory / I/O improvement
  * `test`: adding or updating tests
  * `docs`: documentation (`docs/living/`, `README.md`, `AGENTS.md`)
  * `build`: CMake, presets, dependencies, packaging
  * `chore`: general maintenance (`.gitignore`, `.clang-format`)
* **Common scopes:** `app`, `ui`, `models`, `persistence`, `images`, `spell`, `export`, `cmake`, `docs`.
* **Examples:**
  * `build(cmake): add debug-asan and release-lto presets`
  * `feat(persistence): implement RAII SqliteConnection wrapper`
  * `perf(images): enable sharp-yuv and adaptive near-lossless encoding`

### 3.3 Tags (*Semantic Versioning*)
Use annotated tags (`git tag -a vX.Y.Z -m "..."`) at buildable milestones:
* `v0.0.1-setup`: initial layout and *Walking Skeleton* compiling with tests.
* `v0.1.0-alpha.1` onward: incremental milestone markers.
* `v1.0.0`: first stable release (native Arch + portable).

---

## 4. Documentation (Living vs. Working)

* **`docs/living/` (Living Docs):** Canonical source of truth. Update only when a structural decision, requirement, or contract changes.
* **`docs/working/` (Working Docs):** Temporary operational artifacts (`ROADMAP.md`, `CURRENT_TASK.md`, `HANDOFF.md`). `HANDOFF.md` must be overwritten after each task (strict maximum of 25 lines), never used as a cumulative log.
* **ADRs (`docs/living/adr/`):** Immutable once accepted. New decisions create a new sequentially numbered file (`0004-...md`).
