# Changelog

## 2.0.0

Clean-slate rewrite of Runtime Vertex Paint as a standalone Unreal Engine runtime plugin.

### Breaking changes

- The plugin replaces the previous example project and its vertex painting library. Move the plugin into the host project's Plugins directory, enable it and add the `RuntimeVertexPaint` module for C++.
- Recreate existing paint calls with `URuntimeVertexPaintLibrary`, `FVertexPaintRequest` and `FVertexPaintSettings`. The default target is LOD 0 and the default upload mode is deferred.
- Paint state belongs to a component in a game world. Existing external overrides require explicit adoption. Mesh assets must provide CPU-readable streams and use supported non-Nanite static mesh components.

### Added

- Sphere, box, cylinder, capsule and nearest-point brushes with world-space dimensions, oriented shapes, normal filtering and four falloff curves.
- Seven linear-space blend modes, independent RGBA write masks and Linear or sRGB encoding with linear alpha.
- Single, resident and all-required LOD selection, paintability diagnostics and structured results.
- Nearest and averaged samples, per-index reads, full color copies and single-channel coverage statistics.
- SaveGame-compatible binary snapshots with per-LOD storage selection, CRC32 validation and geometry fingerprints.
- Per-component delta undo and redo, grouped transactions and a configurable world history budget.
- Server-authoritative Fast Array replication with sequence ordering, per-LOD journal pruning, snapshot compaction and payload checks.
- CPU simulation for dedicated servers and NullRHI.
- Asset-free automation tests under `RuntimeVertexPaint.` and runtime counters under `stat RuntimeVertexPaint`.

### Performance

- Cache immutable local-space geometry and accelerate dense meshes with a BVH.
- Evaluate large candidate sets with `ParallelFor` and merge dirty intervals.
- Batch deferred edits at world tick end and submit partial GPU updates asynchronously with `LockBuffer` and `UnlockBuffer`.
