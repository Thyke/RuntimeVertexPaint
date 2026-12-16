# Runtime Vertex Paint 2.0

High-performance runtime static mesh vertex painting, blending, spatial queries, binary snapshots, undo/redo, and multiplayer replication for **Unreal Engine 5** (verified on **UE 5.6 – 5.9**, Win64 Editor / Game / Shipping, non-unity builds).

Each component keeps its own authoritative colors, so multiple actors can share a static mesh asset and display independent paint. Gameplay queries observe strokes immediately on the CPU, even before deferred asynchronous GPU submission runs at frame end.

[Installation](#installation) · [Blueprint](#blueprint-quick-start) · [C++](#c-examples) · [Multiplayer](#multiplayer) · [Tests](#profiling-and-tests) · [Türkçe](#türkçe) · [Changelog](CHANGELOG.md)

## Installation

1. Copy the plugin into `YourProject/Plugins/RuntimeVertexPaint/`. The directory should contain `RuntimeVertexPaint.uplugin` and `Source/`.
2. Enable **Runtime Vertex Paint** in **Edit → Plugins**, rebuild the project for your engine version and restart the editor.
3. For C++, add the module to your game module's `Build.cs`. Use a public dependency if your public headers expose plugin types.

```csharp
PrivateDependencyModuleNames.Add("RuntimeVertexPaint");
```

Version 2.0 is a clean-slate rewrite. Replace calls to the old project library with the nodes or functions below.

## Mesh and material setup

- Use a regular, **non-Nanite** `UStaticMeshComponent` with vertex color mesh painting enabled. Instanced, hierarchical instanced, spline and skeletal meshes are unsupported.
- Enable **Allow CPU Access** on the static mesh asset before cooking. Selected LODs need readable vertex positions, tangents and any existing colors. Dedicated server cooks also need to retain these streams. Use `GetPaintability(Component, 0)` to diagnose a target.
- In the material, connect **Vertex Color → R** to the alpha of a **LinearInterpolate** node. Connect a clean surface to A and a painted surface to B, then send the result to Base Color. A mesh without vertex colors starts opaque white. For this example, initialize R to zero with a masked fill or author a black starting mask.
- Use **Linear** for masks and thresholds. **SRGB** encodes RGB bytes for color data. Decode them consistently when sampling or shading. Alpha is always linear. The write mask preserves all unselected bytes.
- Paint is interpolated across triangles. A small brush can miss every vertex on a large triangle. Increase the radius or vertex density if you get `NoVerticesFound`.

## Blueprint quick start

Run the nodes in a game world or PIE. Use the mesh component from a hit result as **Component**.

| Task | Blueprint flow |
| --- | --- |
| Initialize a mask | **Make Vertex Paint Settings** with black, Replace and only R selected → **Fill Vertex Colors**. Do this once on a fresh target. |
| Paint | **Make Sphere Brush** with the hit's Impact Point and radius 75 → **Make Vertex Paint Request** with red, Lerp, strength 1 and R selected → **Paint Vertex Colors**. Break the report to read Result and Changed Vertices. |
| Read | **Sample Vertex Color** at the hit point with a search radius of 75, or **Get Channel Coverage** with LOD 0, R and threshold 0.5. Read Fraction for the share of matching vertices. |
| Save and load | **Capture Vertex Paint Snapshot** → store Out Snapshot in your SaveGame object → save the slot. After loading and resolving the same mesh, call **Apply Vertex Paint Snapshot**. |
| Group a drag | **Begin Paint Transaction** on press → paint while moving → **End Paint Transaction** on release. Use **Undo Paint** and **Redo Paint** on that component. |
| Replicate | Add **Runtime Vertex Paint Replication Component** to the replicated owner. On authority use **Paint Vertex Colors Replicated**, **Fill Vertex Colors Replicated** or **Clear Vertex Colors Replicated** for shared edits. |

## C++ examples

Call the API on the game thread. The snippets use `UStaticMeshComponent* Mesh` and a world-space `FVector HitPoint`. Reuse the same request across strokes by updating its center.

```cpp
#include "RuntimeVertexPaintLibrary.h"
#include "RuntimeVertexPaintReplicationComponent.h"

using FPaint = URuntimeVertexPaintLibrary;
```

### Paint a red-channel mask

```cpp
FVertexPaintRequest Request;
Request.Brush = FPaint::MakeSphereBrush(HitPoint, 75.f);
Request.Brush.Falloff = EVertexPaintFalloff::SmoothStep;
Request.Settings.Color = FLinearColor::Red;
Request.Settings.WriteMask = int32(EVertexPaintChannels::R);
Request.Settings.BlendMode = EVertexPaintBlendMode::Lerp;
Request.Settings.Strength = 0.8f;
Request.LODSelection.Mode = EVertexPaintLODMode::AllResidentLODs;

const FVertexPaintReport Report = FPaint::PaintVertexColors(Mesh, Request);
```

The default selection is `SingleLOD` at index 0. `AllResidentLODs` paints the currently available levels. Use `AllLODsRequired` to reject a partial edit. A later streamed-in LOD does not inherit strokes automatically. `FillVertexColors(Mesh, Request.Settings, Request.LODSelection)` affects entire levels. `ClearVertexColors(Mesh, Request.LODSelection)` removes owned overrides and reveals the underlying asset.

| Control | Behavior |
| --- | --- |
| Shape | Sphere, oriented Box, Cylinder, Capsule or Point. Sizes are world centimeters. Cylinder and Capsule use brush Z. Capsule half-height includes the caps. Point chooses the closest eligible vertex within range, breaking ties by lowest index. |
| Falloff | Hard, Linear, SmoothStep or Exponential. `InnerRadiusRatio` controls the full-weight core. At 1 the entire volume gets full weight. |
| Normal filter | Set `bUseNormalFilter`, `ReferenceNormalWorld` and `MaxNormalAngleDegrees` to restrict the angle between the transformed vertex normal and a direction such as the hit normal. |
| Blend | Lerp, Replace, Add, Subtract, Multiply, Min or Max. Replace writes the target at any positive effective weight. Use Lerp for gradual buildup. |
| Channels | Combine R, G, B and A bits in `WriteMask`. The default is 15 (all four). |
| Existing overrides | Foreign overrides produce `OverrideConflict` by default. Set `bAdoptExistingOverride` only when you intend to take ownership of readable colors. |

### Query gameplay state

```cpp
const FVertexPaintSample Sample = FPaint::SampleVertexColor(
    Mesh, HitPoint, 75.f, 0, EVertexPaintSampleMode::DistanceWeightedAverage);
const FVertexPaintCoverage Coverage = FPaint::GetChannelCoverage(
    Mesh, 0, EVertexPaintChannels::R, 0.5f);
```

Check each `Result` before using the values. `NearestVertex` returns a single vertex. `UniformAverage` includes every vertex in range. `DistanceWeightedAverage` uses a linear weight of 1 at the center and 0 at the boundary, falling back to the nearest vertex if all weights vanish. Coverage takes one channel and reports the count at or above the threshold, total count, fraction and mean across all vertices. These statistics measure vertices, not surface area.

### Persist paint

```cpp
FVertexPaintSnapshot Saved;
if (FPaint::CaptureVertexPaintSnapshot(Mesh, Saved) == EVertexPaintResult::Success)
{
    // Store Saved in a UPROPERTY(SaveGame) on your save object.
}

// After loading a valid Saved value and preparing the same mesh
const EVertexPaintResult Restored = FPaint::ApplyVertexPaintSnapshot(Mesh, Saved);
```

Snapshots store the mesh path and a versioned binary image of all LODs. Each LOD uses an empty marker, uniform color, raw bytes, run-length encoding or sparse changes against the asset. Capture and restore require all LODs resident and CPU-readable. Restore checks CRC32, version, mesh identity, counts and position fingerprints before applying changes. Keep the original mesh colors consistent for sparse snapshots.

### Undo and redo

```cpp
if (FPaint::BeginPaintTransaction(Mesh))
{
    for (const FVector& Point : StrokePoints) // TArray<FVector> in world space
    {
        Request.Brush.Center = Point;
        FPaint::PaintVertexColors(Mesh, Request);
    }
    FPaint::EndPaintTransaction(Mesh);
}

// In separate input handlers
if (FPaint::CanUndoPaint(Mesh)) { FPaint::UndoPaint(Mesh); }
if (FPaint::CanRedoPaint(Mesh)) { FPaint::RedoPaint(Mesh); }
```

Single edits record vertex deltas. Transactions merge repeated changes to each vertex. A new edit discards that component's redo chain. The world subsystem defaults to a shared 16 MiB history budget, configurable via `SetUndoMemoryBudgetBytes`. Undo and redo are local operations.

## Multiplayer

Attach `URuntimeVertexPaintReplicationComponent` to a replicated actor. Use the same component names, mesh assets and vertex ordering on every peer. Route shared edits through the replication API from the start. With `NetPaint` pointing to the replication component on the target's owner, call these on authority as needed.

```cpp
const FVertexPaintReport Edit = NetPaint->PaintReplicated(Mesh, Request);

// To publish an existing local state, for example after a server-side undo
const EVertexPaintResult Published = NetPaint->CompactReplicatedState(Mesh);

// To restore a saved state and replicate it in one call
const EVertexPaintResult Loaded = NetPaint->ApplySnapshotReplicated(Mesh, Saved);
```

Two `FFastArraySerializer` lists carry ordered operations and snapshot baselines. Clear and full replacement fills prune superseded entries per target and LOD. Automatic compaction runs when a target exceeds `MaxOpsBeforeCompaction` (default 64, zero disables it). The default snapshot limit is 256 KiB. The shared engine bunch budget and Fast Array limits can impose a lower ceiling. Failed compaction preserves the journal. Handle `ReplicationLimitExceeded` if a new operation cannot fit.

Client requests are disabled by default. Enable `bAllowClientPaintRequests` only for trusted owning clients. An accepted client request returns `NoChange` while waiting for authoritative state. There is no local prediction.

## Performance and rendering

- **Zero-flush asynchronous uploads.** The first submission attaches a component override. Subsequent edits enqueue a dirty span through `LockBuffer` and `UnlockBuffer` without a game-thread render flush.
- **Frame-end batching.** Deferred mode coalesces changes until world tick end. Immediate mode and `FlushPendingPaint` attempt submission without waiting for GPU completion. Busy buffers remain queued.
- **Spatial acceleration.** An immutable local-space BVH accelerates meshes with at least 4,096 vertices. At 16,384 candidates the brush evaluator uses `ParallelFor`. Call `InvalidateMeshCache` after changing vertex streams in place.
- **Headless simulation.** Dedicated servers and NullRHI use CPU colors for gameplay, snapshots and replication without GPU uploads.

## Profiling and tests

Use `stat RuntimeVertexPaint` to inspect geometry construction, painting, submission, changed vertices and cache memory. The per-world cache defaults to 128 MiB and 60 seconds of idle time. Tune `rvp.CacheMiB` and `rvp.CacheIdleSeconds` as needed.

In a development editor, filter Automation tests by `RuntimeVertexPaint.` or run from a command prompt with the plugin enabled in a host project.

```bat
UnrealEditor-Cmd.exe "C:\Games\YourProject\YourProject.uproject" -unattended -NullRHI -nosound -ExecCmds="Automation RunTests RuntimeVertexPaint." -TestExit="Automation Test Queue Empty" -log
```

The suite uses synthetic geometry and transient worlds. It covers blending, brushes, spatial acceleration, queries, snapshots, history and replication state. GPU presentation and live network transport require separate integration checks.

## Türkçe

Runtime Vertex Paint 2.0, oyun sırasında her statik mesh bileşeninin köşe renklerini ayrı ayrı değiştirir. Eklentiyi `YourProject/Plugins/RuntimeVertexPaint/` altına kopyalayıp etkinleştirin. Nanite kapalı olmalı. Paketlemeden önce mesh üzerinde **Allow CPU Access** seçeneğini açın.

Malzemede **Vertex Color** düğümünün R çıkışını **LinearInterpolate** düğümünün Alpha girişine bağlayın. Maske için Linear kodlamayı seçin. Başlangıç rengi beyazsa önce **Fill Vertex Colors** ile yalnızca R kanalını sıfırlayın. Ardından **Make Sphere Brush** ve **Paint Vertex Colors** ile boyayın. **Get Channel Coverage** boyanan köşelerin oranını verir.

**Capture Vertex Paint Snapshot** çıktısını SaveGame içinde saklayıp **Apply Vertex Paint Snapshot** ile geri yükleyebilirsiniz. Bir sürükleme hareketini tek adımda geri almak için **Begin Paint Transaction** ve **End Paint Transaction** kullanın. Çok oyunculu oyunda aktöre replikasyon bileşenini ekleyin ve sunucuda **Paint Vertex Colors Replicated** çağırın.

## License

[MIT](LICENSE) · Faruk Yıldırım (Thyke)
