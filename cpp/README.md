# LayerProCGen C++ library

This directory contains the C++20 port of the engine-independent LayerProCGen core. The port is in progress. The current library provides deterministic coordinate, fixed-point, bounds, rolling-grid, floating-origin, and work-tracking types.

The library has no required third-party runtime dependencies. Tests use Catch2 3. The planned graphical sample will use raylib, but this repository does not implement that sample yet.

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

## CMake options

| Option | Default | Purpose |
| --- | --- | --- |
| `LPCG_BUILD_TESTS` | `OFF` | Build the Catch2 test executable. |
| `LPCG_FETCH_CATCH2` | `OFF` | Download Catch2 when tests cannot find it. |
| `LPCG_ENABLE_SANITIZERS` | `OFF` | Enable AddressSanitizer and UndefinedBehaviorSanitizer on supported non-MSVC compilers. |
| `LPCG_BUILD_RAYLIB_EXAMPLE` | `OFF` | Build a future raylib example. No example source exists yet. |
| `LPCG_FETCH_RAYLIB` | `OFF` | Download raylib when an enabled example cannot find it. |

Dependency downloads are always opt-in. A normal headless configure does not access the network.

## License

The C++ port is available under the Mozilla Public License 2.0. See [`../LICENSE`](../LICENSE).
