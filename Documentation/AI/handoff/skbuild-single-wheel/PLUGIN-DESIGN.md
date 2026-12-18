# Design: external-module plug-in wheels for the shared-library `itk` wheel

Status: prototype. The `itk-sdk` wheel and a test plug-in build and pass on
macOS arm64 (see [Prototype results](#prototype-results)); the CI workflow
builds them on Linux, macOS and Windows but has not run yet. It builds on the
single `itk` wheel described in [HANDOFF.md](./HANDOFF.md), which ships shared
ITK libraries in `site-packages/itk/` and excludes every development file.

## Decisions

| Topic | Decision |
|---|---|
| Build inputs for a plug-in | A separate `itk-sdk` wheel, used as a PEP 517 build requirement |
| Plug-in install location | `itk/` and `itk/Configuration/`, the same as today; no Python discovery changes |
| Version coupling | Exact: `itk-sdk==X.Y.Z` requires `itk==X.Y.Z`; a plug-in requires `itk==X.Y.Z` |

## Current state

Module wheels such as `itk-elastix` are built by ITKPythonPackage
(`scripts/build_wheels.py`) through the reusable workflow
`ITKRemoteModuleBuildTestPackageAction/.github/workflows/build-test-package-python.yml`:

- **Build input:** the build downloads an ITKPythonBuilds release archive per platform and passes its build tree as `ITK_DIR`. The archive holds ITK source, build tree and packaging scripts, and is several GB.
- **Static linking:** ITK is linked statically (`BUILD_SHARED_LIBS` defaults to OFF).
  - The published `itk_elastix-0.25.4-cp311-abi3` wheel has no `libITK*` dependency; `_ElastixPython.abi3.so` defines the ITK symbols it uses.
  - `itk_core-5.4.8` does the same: 433 files, 277 MB uncompressed, and no shared ITK libraries.
- **Layout:** each module wheel writes into the shared `itk/` directory: `_<Mod>Python.abi3.so`, `<Mod>Python.py`, `Configuration/<Mod>Config.py` and `<Mod>_snake_case.py`. `itk/__init__.py`, owned by `itk-core`, discovers modules by listing `itkConfig.path/Configuration` (`Wrapping/Generators/Python/itk/support/base.py`, `_initialize`).
- **Repair:** `auditwheel` (Linux), `delocate` (macOS) and `delvewheel` (Windows) vendor non-ITK dependencies. For example, `itk_elastix.libs/libtbb-*.so.12` is a copy of TBB per wheel.
- **Pins are ranges** (`itk~=5.4.7`, `itk-core==5.4.*`), although each statically linked copy of ITK exchanges C++ objects with every other copy.

Statically linked copies each carry their own object factories, type
registries and other singletons, which the shared-library wheel removes.

## Enabling upstream change

`ITK_INSTALL_WRAPPING_DEVELOPMENT_FILES=ON` (ITK PR #6891) installs the
wrapping CMake infrastructure, the SWIG typedef indices (`*.i`, `*.idx`,
`*.mdx`), pygccxml and the module `.i.init` templates under
`${ITK_INSTALL_PACKAGE_DIR}/Wrapping`. `ITKModuleExternal.cmake` finds them
there, so an external module can be wrapped against an **install tree**
instead of a build tree. This is the basis of the SDK, subject to the
changes listed under "ITK changes for install-tree plug-ins" below.

## `itk-sdk` wheel

### Contents

The SDK is the complement of the `itk` wheel: the same CMake build,
installed once, split into two wheels.

| Content | Install dir variable | In `itk` wheel today |
|---|---|---|
| Headers | `ITK_INSTALL_INCLUDE_DIR` | excluded (`include/**`) |
| `ITKConfig.cmake`, `ITKTargets*.cmake`, `Modules/*.cmake`, module macros | `ITK_INSTALL_PACKAGE_DIR` | excluded (`lib/**`) |
| Wrapping infrastructure and indices | `${ITK_INSTALL_PACKAGE_DIR}/Wrapping` | not installed (option OFF) |
| Static archives (`libvcl.a`) and Windows import libraries (`*.lib`) | `ITK_INSTALL_ARCHIVE_DIR` | excluded (`itk/*.a`, `lib/**`) |
| `libITKTestKernel*`, `libitktestlib*`, `itkTestDriver` | `ITK_INSTALL_LIBRARY_DIR` / `RUNTIME_DIR` | excluded |
| The real zlib-ng library file (macOS `libitkzlib-6.0.1.3.1.zlib-ng.dylib`) | `ITK_INSTALL_LIBRARY_DIR` | excluded; `itk` ships it under its SONAME |

The prefix layout was verified on macOS by running `cmake --install` on the wheel build tree:

- `ITKTargets.cmake` computes `_IMPORT_PREFIX` relative to its own path. `IMPORTED_LOCATION` values name the versioned shared library that the `itk` wheel ships, for example `${_IMPORT_PREFIX}/itk/libITKCommon-6.0.1.dylib`.
- If the SDK installs into the same `site-packages` as `itk`, `_IMPORT_PREFIX` resolves to `site-packages` and the imported targets bind to the runtime libraries of the installed `itk` wheel.
- `ITKTargets.cmake` fails at `find_package(ITK)` time if any imported file is missing. The excluded `libITKTestKernel` (2.9 MB), `libitktestlib` (84 KB), `itkTestDriver`, `libvcl.a` and the real zlib-ng file are imported targets or locations.
  - So the SDK ships them, which keeps the runtime wheel free of test code.
  - To recheck after a change, compare every `IMPORTED_LOCATION` in the SDK's `ITKTargets-*.cmake` with the union of both wheels' file lists.
- `ITKConfig.cmake` records the `ITK_WRAP_*` type options and `ITK_WRAP_IMAGE_DIMS`. A plug-in's wrapping therefore instantiates only the types that the `itk` wheel wraps.

### Install directories

With the defaults, the SDK would create top-level `include/`, `lib/` and
`share/` directories in `site-packages`. `CMake/ITKPythonWheel.cmake` puts the
development directories in an `itk_sdk/` package instead. These settings
affect only files that the `itk` wheel excludes:

```cmake
set(ITK_INSTALL_ARCHIVE_DIR itk_sdk/lib CACHE STRING "")
set(ITK_INSTALL_INCLUDE_DIR itk_sdk/include/ITK-6.0 CACHE STRING "")
set(ITK_INSTALL_PACKAGE_DIR itk_sdk/lib/cmake/ITK-6.0 CACHE STRING "")
set(ITK_INSTALL_WRAPPING_DEVELOPMENT_FILES ON CACHE BOOL "")
```

`ITK_INSTALL_DATA_DIR` (`share/`, GDCM XML dictionaries) stays excluded from both wheels.

- **Relative paths:** `CMakeLists.txt` derives the install prefix from the depth of `ITK_INSTALL_PACKAGE_DIR`. Generated module files and `ITKTargets.cmake` are prefix-relative, so they still reach the runtime libraries in `site-packages/itk/`. This holds when CMake generates the install with these values; moving already-installed files afterwards does not work.
- **Shared library directory:** the test libraries, `itkTestDriver`, `libvcl.a` and the zlib-ng file stay in `itk/`. They are the only SDK files written into `itk/`.
- **Exclusions:** the `itk` wheel's `wheel.exclude` adds `itk_sdk/**` and keeps excluding those files.

### Producing two wheels from one build

`Utilities/PythonSDK/pyproject.toml` is a second project:

- **Shared tree.** It sets `cmake.source-dir = "../.."` and `build-dir = "../../build-wheel"`. Build the `itk` wheel first; the SDK build then only installs.
- **One configuration.** Both pyprojects load `CMake/ITKPythonWheel.cmake` with `cmake.args = ["-C..."]`, so they cannot drift apart. The darwin override for `CMAKE_OSX_DEPLOYMENT_TARGET` stays in both pyprojects, because scikit-build-core reads the wheel's macOS tag only from `cmake.define`.
- **Install everything, then filter.** Install components were audited and rejected. Runtime files come from about eight differently named components, `Unspecified` mixes runtime files with Eigen's CMake targets, and on macOS `Libraries` and `libraries` collide. The SDK keeps files with a gitignore-style allow-list (`"*"`, then `"!itk_sdk/**"` and the imported files in `itk/`).
- **`itk_sdk/__init__.py` is force-included.** scikit-build-core matches `wheel.packages` files against `wheel.exclude` relative to the package directory, so `"*"` removed it.
- **Same interpreter, no isolation.** Both builds must use one interpreter: `--no-build-isolation` locally, and `CIBW_BUILD_FRONTEND="build; args: --no-isolation"` in CI. A different `Python3_EXECUTABLE` changes the wrapping command lines and regenerates every wrapper.

### CMake discovery

`itk_sdk/__init__.py` provides `get_cmake_dir()` for manual use and registers
the scikit-build-core entry point:

```toml
[project.entry-points."cmake.prefix"]
itk = "itk_sdk"
```

- **How scikit-build-core uses it:** it adds the *package directory* of the entry-point target (`site-packages/itk_sdk`) to `CMAKE_PREFIX_PATH`. It does not call any function.
- **Result:** `find_package(ITK)` locates `itk_sdk/lib/cmake/ITK-6.0` without `ITK_DIR`.
- **Do not target `itk`:** pointing the entry point at `itk` would import the whole runtime package during the build.

### ITK changes for install-tree plug-ins

Install-tree wrapping assumed the consumer owns the ITK tree. Three changes
make an installed SDK usable:

1. **Recorded interpreter.**
   - `ITKModuleExternalSettings.cmake` required the consumer's `Python3_EXECUTABLE` to resolve to the interpreter recorded in `ITKConfig.cmake`. For a wheel build that is a deleted temporary environment.
   - `CMakeLists.txt` now records no interpreter in the install-tree `ITKConfig.cmake` when `ITK_USE_PYTHON_LIMITED_API` is on. The build-tree config keeps it, and the limited-API setting is still compared.
2. **Outputs written into `ITK_DIR`.**
   - For an installed ITK (no `CMakeCache.txt` in `ITK_DIR`), `ITKModuleExternal.cmake` sets `ITK_BINARY_DIR` to `${CMAKE_BINARY_DIR}/ITK`.
   - The wrapping code derives its output roots from `ITK_BINARY_DIR` instead of `ITK_DIR`; the two are equal for ITK itself and for build-tree consumers.
   - The plug-in writes its own indices next to ITK's, so configure copies the SDK's `Wrapping/Typedefs` (78 MB) into that private directory.
   - Building against an installed SDK without isolation then adds no files to it, apart from Python bytecode caches.
3. **Module shared libraries in the wheel.** The `SKBUILD` install hook installed only `PythonWheelRuntimeLibraries`. A plug-in's own shared library installs as `RuntimeLibraries` and was missing from the wheel. The hook now installs both components.

## Plug-in wheel

`Utilities/PythonSDK/test/SDKPluginTest` is a minimal plug-in: a filter
derived from a class the `itk` wheel wraps, plus a small shared library.
Its `pyproject.toml`:

```toml
[build-system]
requires = ["scikit-build-core>=0.12", "itk-sdk==6.0.0"]
build-backend = "scikit_build_core.build"

[project]
dependencies = ["itk==6.0.0"]

[tool.scikit-build]
wheel.packages = []
wheel.py-api = "cp311"
wheel.exclude = ["itk/lib*-6.0.so", "itk/lib*-6.0.dylib"]

[tool.scikit-build.cmake.define]
BUILD_TESTING = "OFF"
WRAP_ITK_INSTALL_COMPONENT_IDENTIFIER = "PythonWheel"
ITK_INSTALL_LIBRARY_DIR = "itk"
ITK_INSTALL_RUNTIME_DIR = "itk"
CMAKE_INSTALL_RPATH = "$ORIGIN"          # @loader_path on macOS
CMAKE_BUILD_WITH_INSTALL_RPATH = "ON"
CMAKE_INSTALL_RPATH_USE_LINK_PATH = "OFF"
```

- **Seeded settings.** `BUILD_SHARED_LIBS` is seeded from the SDK, and `PY_SITE_PACKAGES_PATH` is set by the `SKBUILD` branch of `ITKModuleExternal.cmake`.
- **Module libraries.** A module with a `src/` library must set `<Module>_LIBRARIES` before `include(ITKModuleExternal)`. Otherwise the wrapper does not link the library, and on macOS the missing symbol only fails at import.
- **In-tree discovery.** ITK's configure treats every `itk-module.cmake` in its source tree as a module, so the test module is `EXCLUDE_FROM_DEFAULT`.
- **ITK linkage:** with `BUILD_SHARED_LIBS=ON` the extension links against the `itk` wheel's libraries. The plug-in's own third-party code may stay static; elastix does not support shared builds and already sets this locally in its `CMakeLists.txt`.
- **Location:** the extension lands in `itk/` next to `libITK*`, so `$ORIGIN` (Linux), `@loader_path` (macOS) and the colocated-DLL search (Windows, CPython 3.8+) resolve ITK without a loader shim.
- **castxml and SWIG** are downloaded by the wrapping configure step, as for an in-tree build. To use the PyPI `castxml` and `swig` packages from build requirements instead, also set `ITK_USE_SYSTEM_CASTXML=ON` and `ITK_USE_SYSTEM_SWIG=ON`, and record the tool versions tested with the SDK.
- **Wheel repair must not vendor ITK.**

  | Platform | Command |
  |---|---|
  | Linux | `auditwheel repair --exclude 'libITK*' --exclude 'libitk*'` |
  | macOS | `delocate-wheel --exclude libITK --exclude libitk` |
  | Windows | `delvewheel repair --no-dll 'ITK*.dll;itk*.dll'` (DLL names to confirm), or no repair if nothing else is vendored |

  The ITK library list can be generated from the SDK instead of hard-coded.

  The repair step runs outside the isolated build environment, so the ITK libraries are not on disk there. delocate resolves every dependency before it applies `--exclude`, so a missing excluded library still fails the repair. Before repair, install the matching `itk` wheel into the repair environment and expose its `itk/` directory on `DYLD_LIBRARY_PATH` (macOS) or `LD_LIBRARY_PATH` (Linux). Check how auditwheel and delvewheel handle the same case.
- **Resulting wheel contents:** `itk/_ElastixPython.abi3.so`, `itk/*Python.py`, `itk/Configuration/Elastix*.py` and metadata. Python discovery and the `depends` load order work unchanged.

## Runtime and compatibility

- **One ITK in the process.** Factories, the type registry and other singletons are shared by the `itk` wheel and every plug-in.
- **Exact pin.** The C++ ABI must match the build: compiler, standard library, `ITK_WRAP_*` options and `ITK_FUTURE_LEGACY_REMOVE`-style options.
  - `abi3` describes only the Python ABI.
  - `ITKModuleExternal.cmake` warns, but does not fail, on a compiler mismatch. The SDK build environment (the manylinux image and macOS deployment target) is part of the contract.
- **Optional check.** `itk` could store the ITK version in each `*Config.py` and refuse to load a plug-in built for another version, giving a clear error instead of a crash.
- **Shared directory.** Plug-ins and the SDK's test libraries write distinct files into `itk/`, which pip tracks per distribution. Uninstalling `itk` leaves plug-in files orphaned in `itk/`; this is the same hazard as today.

## CI and migration

- **cibuildwheel recipe.** A plug-in's workflow becomes cibuildwheel. The SDK arrives through build isolation, so no ITKPythonBuilds download is needed. The repair command installs `itk==X.Y.Z` first, as described above.
- **This repository's workflow.**
  - `.github/workflows/wheel.yml` builds `itk-sdk` inside the `itk` cibuildwheel run: the repair command writes it to the output directory. On Linux the build tree exists only inside the container.
  - A second cibuildwheel step builds and tests the plug-in against that wheelhouse, with repair disabled.
- **Release order.** ITK releases `itk` and `itk-sdk` together for each platform. Plug-ins rebuild for each ITK patch release, a consequence of the exact pin.
- **Downstream repositories.**
  - ITKRemoteModuleBuildTestPackageAction gains an SDK-based job.
  - ITKPythonPackage's module path (`--module-itk-dir install`) is the closest existing analogue.

## Prototype results

macOS arm64, CPython 3.11, MinSizeRel, ITKPythonPackage pixel types and dimensions:

| Wheel | Size | Contents |
|---|---|---|
| `itk-6.0.0-cp311-abi3-macosx_11_0_arm64` | 113 MB | runtime only; no headers, CMake files or test libraries |
| `itk_sdk-6.0.0-cp311-abi3-macosx_11_0_arm64` | 16 MB (114 MB unpacked) | 4170 headers, CMake config, wrapping indices, test libraries, `libvcl.a` |
| `itk_sdkplugintest-0.1.0-cp311-abi3-macosx_11_0_arm64` | 148 KB | wrapper, its shared library, Configuration files |

- **Isolated build.** The plug-in builds in an isolated environment that resolves `itk-sdk` and `itk` from a local wheel directory, and `find_package(ITK)` succeeds through the `cmake.prefix` entry point.
- **Runtime.** With `itk` and the plug-in installed, `test_sdk_plugin.py` passes. The plug-in's filter output feeds a filter from the `itk` wheel. `wheel_functional_test.py` passes 19/19.
- **Load paths.** `DYLD_PRINT_LIBRARIES` shows every ITK and plug-in library loading from the venv's `site-packages/itk`.
- **Rebuild cost.** Every scikit-build-core build uses a new temporary `CMAKE_INSTALL_PREFIX`. GDCM writes that prefix into `gdcmConfigure.h`, so each wheel build recompiles GDCM and its dependents: about 540 steps, roughly 2 minutes here. This is not specific to the SDK.

## Open questions

- **Vendored third-party libraries.** TBB and FFTW may be vendored by both `itk` and a plug-in. If `itk` ships TBB in `itk/`, a plug-in must exclude it in repair and link the same copy, or two TBB runtimes load.
- **Windows.** Confirm import-library placement (`ITK_INSTALL_ARCHIVE_DIR`), DLL names for the delvewheel exclusion, and that no extra `os.add_dll_directory` is needed in practice.
- **SDK size.** Headers are 42 MB installed, without the wrapping indices; PR #6891 describes the indices as tens of megabytes. The SDK is a build-time-only download.
- **Plug-in to plug-in dependencies.** Plug-in B depending on plug-in A needs A's headers, CMake config and wrapping indices, so each plug-in may also need an SDK counterpart.
- **Separate package layout.** A layout outside `itk/` with entry-point discovery is deferred. It requires `base.py` to accept more than one Configuration directory and `os.add_dll_directory` on Windows.
