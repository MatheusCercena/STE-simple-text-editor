# ADR 0001: C++20 with Qt 6 Widgets (CPU-first Raster)

* **Status:** Accepted
* **Date:** 2026-12-29
* **Related requirements:** NFR-01, NFR-02, NFR-03, NFR-04

## Context
The software is a hierarchical rich text note editor targeting limited hardware running Arch Linux (KDE Plasma), requiring minimal RAM usage, near-zero idle CPU (~0%), negligible VRAM, and solid support for formatted text plus inline images.

## Decision
Develop in **C++20** using exclusively **Qt 6 Widgets** (`QMainWindow`, `QTreeView` + `QAbstractItemModel`, `QTextEdit`/`QTextDocument`), built with **CMake + Ninja** (`-O2/-O3` and LTO in release).

## Alternatives Considered and Rejected
* **Qt Quick / QML:** requires initializing a 3D scene graph (OpenGL/Vulkan), increasing VRAM usage, startup time, and base RAM footprint with no benefit for a static minimalist UI.
* **Qt WebEngine / Electron:** impractical due to the extreme RAM/CPU cost of an embedded Chromium engine.
* **C + GTK 4:** GPU-first rendering (Vulkan/OpenGL via GSK), loads parallel libraries on KDE Plasma, lacks native lists and built-in serialization in `GtkTextView`, and carries high maintenance overhead via GObject/manual memory management.
* **CherryTree fork/trimming (GTKmm):** high internal coupling, risk of silent regressions, and negligible real RAM savings.

## Consequences
* **Positive:** shares Qt 6 libraries already resident in KDE Plasma RAM; CPU-first raster engine with near-zero residual VRAM; native list support, built-in Undo/Redo, and HTML serialization with `QTextDocument::loadResource()`.
* **Negative:** visual image resize handles inside `QTextEdit` and the modal crop editor must be implemented manually via mouse events and `QPainter`.
