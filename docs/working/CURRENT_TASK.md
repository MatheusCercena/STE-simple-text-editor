# CURRENT_TASK — Active Task

> **Agent Instruction:** Execute strictly the scope below. Do not edit files outside the allowed list and do not read documents outside the `Allowed Reading` section.

## Identification
- **ID:** `M3.1`
- **Title:** Implement `ImagePipeline` (`libwebp` C API, max 1280px downscale, `use_sharp_yuv = 1`, adaptive heuristic, white background on dark transparency) with tests

## Allowed Reading (Strict)
- **Read full (edit / deep logic):** `docs/living/CONVENTIONS.md`, `docs/living/adr/0003-libwebp-sharp-yuv.md`, `src/services/ImagePipeline.h`
- **Header only (API contract — do NOT read `.cpp`):** `src/utils/Types.h`
- **Targeted search only (`rg -n` / `grep` — do NOT read full file):** `docs/living/SPEC.md` (`NFR-10`, `NFR-13`, `NFR-14`), `CMakeLists.txt` (`STE_SERVICE_SOURCES`, `webp`), `tests/CMakeLists.txt`

## Scope and Deliverables
1. Implement `src/services/ImagePipeline.cpp` matching the public API in `src/services/ImagePipeline.h`:
   - **Validation & normalization:** Reject null/empty `QImage`; convert to `QImage::Format_RGBA8888` for deterministic pixel/alpha processing and `libwebp` import.
   - **Downscaling (NFR-10):** When `input.width() > opts.maxWidth` (and `opts.maxWidth > 0`), scale using `QImage::scaledToWidth(opts.maxWidth, Qt::SmoothTransformation)` (preserving aspect ratio, never upscaling smaller images).
   - **Transparency & dark-content heuristic (`needsWhiteBackground`):** Detect whether the image has meaningful transparency (`alpha < 255`); when transparent pixels are present, analyze opaque/semi-opaque foreground pixel luminance and composite onto an opaque white (`#FFFFFF`) background if the visible content is predominantly dark so dark diagrams/icons remain legible on `#000000`.
   - **Adaptive `libwebp` C API encoding (ADR 0003, NFR-10):**
     - Manage `WebPPicture` and `WebPMemoryWriter` with C++ RAII wrappers (zero leaks on error paths).
     - Small images (`width < opts.smallThresholdPx`): lossless / near-lossless encoding (`config.lossless = 1`, `config.near_lossless = opts.nearLosslessLevel`, `config.exact = 0`).
     - Large images (`width >= opts.smallThresholdPx`): lossy encoding with `config.quality = static_cast<float>(opts.lossyQuality)` and `config.use_sharp_yuv = 1`.
   - **SHA-256 hash (NFR-13):** Compute the 32-byte SHA-256 digest of the resulting `webpBlob` (via `QCryptographicHash::Sha256`) and populate `EncodedImage{webpBlob, sha256, width, height}`.
   - **Decoding (`decodeWebP`):** Decode a WebP BLOB using `libwebp` (`WebPGetInfo` + `WebPDecodeRGBAInto` directly into a `QImage(w, h, QImage::Format_RGBA8888)`), returning `Result<QImage>` with descriptive errors on empty/corrupt input.
2. Register `src/services/ImagePipeline.h` and `src/services/ImagePipeline.cpp` under `STE_SERVICE_SOURCES` in `CMakeLists.txt`.
3. Add unit tests in `tests/test_image_pipeline.cpp` (registered in `tests/CMakeLists.txt`) covering:
   - Null/empty image rejection and invalid/corrupt WebP decode errors.
   - Downscaling (`> 1280px` -> `1280px` width, aspect ratio preserved) and no upscaling (`< 1280px` preserved).
   - `needsWhiteBackground()` heuristic: opaque image -> `false`, light transparent image -> `false`, dark transparent image -> `true`, and verification that dark transparent images encode with a white background.
   - Adaptive encoding paths: small image (`< 600px`, near-lossless/lossless) vs. large image (`>= 600px`, lossy + sharp YUV) round-trip through `decodeWebP()` with matching dimensions and non-empty 32-byte SHA-256 hash.
   - Determinism of SHA-256 hash for identical inputs.

## Files Allowed to Create/Edit
- `src/services/ImagePipeline.h` (only if minor doc comments or includes are needed; preserve existing public API)
- `src/services/ImagePipeline.cpp`
- `CMakeLists.txt`
- `tests/test_image_pipeline.cpp`
- `tests/CMakeLists.txt`

## Acceptance Criteria (Definition of Done)
- [ ] `ImagePipeline::processAndEncode`, `decodeWebP`, and `needsWhiteBackground` use `libwebp` C API with RAII wrappers and pass all unit tests.
- [ ] Downscaling caps width at `opts.maxWidth` (1280px default) without upscaling; dark transparent images are composited on `#FFFFFF`; SHA-256 is 32 bytes.
- [ ] Build has 0 errors and 0 warnings; all tests pass.
