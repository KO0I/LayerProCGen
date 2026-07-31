# LayerProCGen C++ library

This directory contains the C++20 port of the engine-independent LayerProCGen core. The current library provides deterministic coordinate, fixed-point, bounds, rolling-grid, floating-origin, work-tracking, retained chunk-request, save-state, and representative headless sample types.

The library has no required third-party runtime dependencies. Tests use Catch2 3. The deterministic headless sample is optional and does not use raylib or any other rendering library.

## Requirements

- CMake 3.24 or later
- A C++20 compiler
- Catch2 3 only when you build tests
- Ninja or another CMake-supported build tool

## Build and install the library

The default configuration is offline-safe. It builds only the headless library and does not download dependencies.

```sh
cmake -S cpp -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix "$PWD/stage"
```

For multi-configuration generators, add `--config Release` to the build and install commands.

## Use the installed package

Add the installation prefix to `CMAKE_PREFIX_PATH`, then link the exported target:

```cmake
cmake_minimum_required(VERSION 3.24)
project(consumer LANGUAGES CXX)

find_package(LayerProCGen 0.1 CONFIG REQUIRED)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE LayerProCGen::layerprocgen)
```

Configure the consumer with:

```sh
cmake -S consumer -B consumer-build \
  -DCMAKE_PREFIX_PATH="$PWD/stage"
cmake --build consumer-build
```

## Run tests

Use an installed Catch2 3 package for a fully offline test build:

```sh
cmake -S cpp -B build-tests -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLPCG_BUILD_TESTS=ON
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

If Catch2 is not installed, explicitly allow CMake to download it:

```sh
cmake -S cpp -B build-tests -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DLPCG_BUILD_TESTS=ON \
  -DLPCG_FETCH_CATCH2=ON
```

## Headless simple sample

`layerprocgen_headless_simple` ports the smallest representative chain from
`Samples/SimpleSamples`: deterministic `PointsLayer` data (256-unit chunks,
three `RandomHash(1234)` points per chunk) and the dependent 300-unit
`PointsSpawningLayer`. Its in-memory `IScene` replacement exercises retained
requests, negative chunk coordinates, overlapping and moving one-level
lifecycles, dependency release, delayed FIFO main-thread actions, and shutdown.

```sh
cmake -S cpp -B build-headless -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DLPCG_BUILD_HEADLESS_EXAMPLE=ON
cmake --build build-headless
./build-headless/layerprocgen_headless_simple
```

The executable validates built-in source-derived position vectors and exits
nonzero on a vector or lifecycle failure. The vectors were calculated from the
C# source; they have not been confirmed by running the original C# sample
because a .NET/Unity runtime was unavailable. When tests and the sample are
both enabled, CTest also runs it as `headless_simple_source_vectors`.

### Ported versus deferred

Ported from `PointsLayer.cs` and `PointsSpawningLayer.cs`:

- original chunk sizes, seed, three-point generation, and half-open point query;
- the spawning layer's single level;
- dependency-first spawning and pooled chunk reuse;
- regular-queue FIFO scene creation followed by destruction, represented by
  renderer-neutral object IDs.

Deferred intentionally:

- Unity `GameObject`, `Transform`, `DebugDrawer`, and per-frame event hooks;
- `SimpleMove` and interactive camera/input behavior;
- raylib rendering and the larger `TerrainSample` milestone.

`IScene` and `MainThreadActionQueue` must outlive all queued actions. Call
`shutdown()` on spawning layers while those services are alive, then process
the queue to drain accepted creation/destruction actions. `SpawnGroup` data is
accessed only by the queue's serialized consumer; producers retain groups and
enqueue destruction without reading or mutating consumer-owned object lists.
Concrete sample layers
also own the runtime shutdown guard, so normal stack destruction invokes chunk
callbacks before their derived state is destroyed.

## CMake options

| Option | Default | Purpose |
| --- | --- | --- |
| `LPCG_BUILD_TESTS` | `OFF` | Build the Catch2 test executable. |
| `LPCG_BUILD_HEADLESS_EXAMPLE` | `OFF` | Build and install the deterministic no-raylib sample executable. |
| `LPCG_FETCH_CATCH2` | `OFF` | Download Catch2 when tests cannot find it. |
| `LPCG_ENABLE_SANITIZERS` | `OFF` | Enable AddressSanitizer and UndefinedBehaviorSanitizer on supported non-MSVC compilers. |

Dependency downloads are always opt-in. A normal headless configure does not access the network.

## License

The C++ port is available under the Mozilla Public License 2.0. See [`../LICENSE`](../LICENSE). Required third-party attributions, including the RandomHash attribution, are in [`../Third Party Notices.md`](../Third%20Party%20Notices.md). Both files are installed under `share/LayerProCGen`.
