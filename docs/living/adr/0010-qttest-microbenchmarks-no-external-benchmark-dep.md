# ADR 0010: Use `Qt6::Test` for Microbenchmarks Instead of Google Benchmark

* **Status:** Accepted
* **Date:** 2026-12-30
* **Related decisions:** ADR 0001

## Context
The initial draft of `NFR-22` in `docs/living/SPEC.md` listed Google Benchmark for automated microbenchmarks (`libwebp` compression, opening a 10,000+ node tree, and FTS5 search latency).

During `M5.3`, the project implemented the microbenchmark suite in `tests/bench_performance.cpp` using `Qt6::Test`, which is already part of the required Qt 6 dependency set for building and running the test suite. Adding Google Benchmark would introduce an extra external build/test dependency solely for microbenchmarks, increasing packaging, offline build, and maintenance overhead without providing capabilities the project needs beyond `Qt6::Test` plus existing CLI profilers (`perf`, `heaptrack`, `strace`).

## Decision
1. **Standardize on `Qt6::Test` (`tests/bench_performance.cpp`) for automated microbenchmarks** covering `libwebp` encode/decode, 10,000+ node tree loading/navigation, and FTS5 search latency.
2. **Do not add Google Benchmark** (or any other external benchmarking framework) as a dependency, keeping the build and Arch Linux packaging minimal and free of extra external packages.
3. **Update `NFR-22` in `docs/living/SPEC.md`** to reflect `Qt6::Test` (`tests/bench_performance.cpp`) and reference this ADR.

## Consequences
* **Positive:** Zero additional external packages required in `CMakeLists.txt` or `packaging/arch/PKGBUILD`; benchmarks build and run uniformly through CTest and offline environments (`bench_performance_smoke`).
* **Negative:** Lacks Google Benchmark's built-in statistical features (e.g., asymptotic complexity fitting or standardized JSON comparisons) unless implemented manually in `tests/bench_performance.cpp` or paired with external CLI tools.
