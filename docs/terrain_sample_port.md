# TerrainSample C++ port disposition

## Status

**Disposition: deferred and planned.** Keep the Unity TerrainSample as the behavioral reference. Do not copy or replace it with a partial raylib sample until the engine-independent runtime can support the full layer lifecycle.

This milestone adds no raylib or TerrainSample implementation. The CMake options reserve the integration point, but `LPCG_BUILD_RAYLIB_EXAMPLE` remains off by default.

## Target

Port the TerrainSample to a C++20 desktop application that uses LayerProCGen for generation and raylib 6 for input, rendering, camera control, and asset loading. Preserve deterministic generation and the visible relationships between locations, paths, terrain elevations, and terrain detail.

The port does not need to reproduce Unity-specific serialized assets or editor tooling. Convert source assets to documented runtime formats or replace them with license-compatible equivalents.

## Dependencies

### Required before sample work starts

- C++ equivalents for the complete layer and chunk lifecycle, including dependencies, requests, unloading, and main-thread actions.
- Stable coordinate, bounds, fixed-point, floating-origin, rolling-grid, and work-tracking APIs.
- A deterministic task scheduler with a documented thread ownership model.
- Save-state decisions for generated and mutable world data.
- Tests that define deterministic output for fixed seeds and coordinates.

### Sample runtime

- C++20 compiler and CMake 3.24 or later.
- raylib 6 for the window, camera, input, textures, terrain mesh rendering, and debug overlay.
- Standard C++ containers, threads, and synchronization where practical.
- A selected deterministic noise implementation. Record its version and license before integration.
- Asset conversion tools for Unity textures, materials, and scene values that cannot load directly.

### Unity concepts that need replacements

| Unity dependency | C++ disposition |
| --- | --- |
| `UnityEngine.Terrain` and terrain data | Generate tiled meshes, normals, material weights, and collision data. |
| Burst, `NativeArray`, and Unity Mathematics | Use tested C++ value types and contiguous buffers. Optimize only after profiling. |
| Input System and character behaviors | Map actions to raylib input and implement a small camera/controller layer. |
| `MonoBehaviour`, coroutines, and profiler calls | Use an explicit update loop, task completion events, and optional profiling scopes. |
| ScriptableObjects, prefabs, and scenes | Use checked configuration files and documented asset paths. |
| Unity physics raycasts | Select a terrain-height query first. Add a physics library only if acceptance tests require it. |

## Main risks

1. **Incomplete runtime parity.** The current C++ core does not implement the layer graph used by the sample.
2. **Behavior drift.** Different noise, floating-point, container, or scheduling behavior can change generated terrain and paths.
3. **Threading errors.** Terrain generation spans worker tasks and rendering resources with different ownership rules.
4. **Frame-time spikes.** Mesh upload, collision updates, and chunk retirement can block the render loop.
5. **Asset mismatch.** Unity material, terrain, and scene data do not map directly to raylib.
6. **Scope growth.** Recreating Unity terrain, physics, and editor features can hide the core porting work.
7. **Licensing gaps.** New noise code, assets, and conversion tools need compatible licenses and notices.

Mitigate these risks with deterministic fixtures, bounded queues, explicit ownership, recorded performance budgets, and small vertical slices.

## Milestones

### 1. Behavioral inventory

- Record the Unity layer graph, chunk sizes, dependency radii, seeds, and generation order.
- Capture reference outputs for representative coordinates.
- List required assets and their licenses.

### 2. Headless generation slice

- Port location, path, cultivation, and landscape data without rendering.
- Compare deterministic hashes and geometric invariants with reference fixtures.
- Test load, unload, cancellation, and floating-origin transitions.

### 3. Minimal raylib viewer

- Render one generated terrain tile with a free camera.
- Add a debug overlay for coordinates, work counts, and chunk state.
- Keep rendering code outside the core library.

### 4. Streaming world

- Stream terrain tiles around the camera.
- Upload and retire render resources on the main thread.
- Apply a floating origin without visible seams or stale resources.

### 5. TerrainSample feature parity

- Add locations, paths, terrain deformation, material blending, and details.
- Add first-person controls and terrain-height grounding.
- Document intentional differences from the Unity sample.

### 6. Hardening

- Add deterministic integration tests and sanitizer coverage.
- Measure generation latency, frame time, memory, and shutdown behavior.
- Verify a clean build on supported GCC and Clang versions.

## Acceptance criteria

The port is complete when all of these statements are true:

- A clean checkout configures and builds the sample through CMake with an installed raylib 6 package.
- Network downloads remain opt-in.
- The sample uses `LayerProCGen::layerprocgen`; it does not duplicate core runtime code.
- A fixed seed and coordinate set produce repeatable generation hashes across repeated runs on one toolchain.
- Automated fixtures cover locations, paths, terrain heights, material weights, and chunk-boundary continuity.
- The camera can cross chunk boundaries and floating-origin shifts without visible terrain seams.
- Worker threads never create, update, or destroy raylib resources.
- Chunk cancellation and shutdown complete without leaks, use-after-free errors, or deadlocks under ASan and UBSan.
- The debug overlay shows the seed, logical coordinates, loaded chunks, queued work, and frame time.
- The repository documents required assets, controls, build steps, known behavioral differences, and all third-party licenses.
- CI builds the headless library and tests with GCC and Clang. A sanitizer job also passes.

## Explicit non-goals for the first viewer

- Unity editor compatibility.
- Importing Unity scenes or prefabs at runtime.
- Exact pixel matching with Unity rendering.
- A general-purpose physics engine.
- Performance optimizations that do not address a measured bottleneck.
