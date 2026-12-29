# ADR 0003: Native Image Pipeline with libwebp (Adaptive + Sharp YUV)

* **Status:** Accepted
* **Date:** 2026-12-29
* **Related requirements:** FR-21, FR-22, NFR-10, NFR-11, NFR-12, NFR-13, NFR-14

## Context
Notes frequently receive high-resolution screenshots (1080p/4K), photos, and small transparent diagrams. Storing raw PNGs or separate originals would bloat the encrypted database, degrade RAM usage, and break portability/encryption.

## Decision
Integrate **`libwebp`'s native C API** running in the background (`QThreadPool`), applying prior downscaling (max 1280px width, no upscaling), a white-background heuristic for predominantly dark transparent images, and adaptive compression:
* **Photos and large screenshots (`width >= 600px`):** Lossy quality `78–82` with `config.use_sharp_yuv = 1`.
* **Small images (`width < 600px`) or simple diagrams:** Near-Lossless (level `60`) or Lossless.

Store **exclusively** the resulting WebP BLOB in `node_images` (without duplicating the original image), reusing it in the zoom window.

## Alternatives Considered and Rejected
* **`QImage::save(..., "WEBP")`:** does not expose fine-grained control over `use_sharp_yuv`, `near_lossless` mode, or `libwebp` presets, which can blur text in screenshots.
* **PNG / JPEG:** PNG produces overly large files for screenshots/photos; JPEG lacks alpha channel support and lossless mode for small diagrams.
* **Keeping originals via external hyperlinks:** breaks SQLCipher encryption and portable-mode self-containment.

## Consequences
* **Positive:** typical >90% size reduction for screenshots while keeping text sharp; lower disk I/O and faster encryption/backups in SQLCipher; transparency handled without vanishing against the `#000000` theme.
* **Negative:** requires manual lifecycle management of `WebPConfig`/`WebPPicture`/`WebPMemoryWriter` via C++ RAII wrappers to prevent memory leaks.
