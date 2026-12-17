# Design: external-module plug-in wheels for the shared-library `itk` wheel

Status: proposal. Nothing here is implemented. It builds on the single
`itk` wheel described in [HANDOFF.md](./HANDOFF.md), which ships shared ITK
libraries in `site-packages/itk/` and excludes every development file.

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
prerequisite changes listed under "Prerequisite ITK changes" below.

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

The prefix layout was verified on macOS by running `cmake --install` on the wheel build tree:

- `ITKTargets.cmake` computes `_IMPORT_PREFIX` relative to its own path. `IMPORTED_LOCATION` values name the versioned shared library that the `itk` wheel ships, for example `${_IMPORT_PREFIX}/itk/libITKCommon-6.0.1.dylib`.
- If the SDK installs into the same `site-packages` as `itk`, `_IMPORT_PREFIX` resolves to `site-packages` and the imported targets bind to the runtime libraries of the installed `itk` wheel.
- `ITKTargets.cmake` fails at `find_package(ITK)` time if any imported file is missing. The excluded `libITKTestKernel` (2.9 MB) and `libitktestlib` (84 KB) are exported targets, as is `libvcl.a`.
  - So the SDK must ship them, or the `itk` wheel must keep them.
  - Shipping them in the SDK keeps the runtime wheel free of test code.
- `ITKConfig.cmake` records the `ITK_WRAP_*` type options and `ITK_WRAP_IMAGE_DIMS`. A plug-in's wrapping therefore instantiates only the types that the `itk` wheel wraps.

### Required install-directory changes

With the defaults, the SDK would create top-level `include/`, `lib/` and
`share/` directories in `site-packages`. Instead, put the development
directories in an `itk_sdk/` package. These settings affect only files that
the `itk` wheel excludes:

```toml
ITK_INSTALL_INCLUDE_DIR = "itk_sdk/include/ITK-6.0"
ITK_INSTALL_PACKAGE_DIR = "itk_sdk/lib/cmake/ITK-6.0"
ITK_INSTALL_ARCHIVE_DIR = "itk_sdk/lib"
ITK_INSTALL_DATA_DIR    = "itk_sdk/share/ITK-6.0"
ITK_INSTALL_WRAPPING_DEVELOPMENT_FILES = "ON"
```

- **Relative paths:** `CMakeLists.txt` derives the install prefix from the depth of `ITK_INSTALL_PACKAGE_DIR`. Generated module files and `ITKTargets.cmake` are prefix-relative, so they still reach the runtime libraries in `site-packages/itk/`. This holds when CMake generates the install with these values; moving already-installed files afterwards does not work.
- **Shared library directory:** the test libraries stay in `ITK_INSTALL_LIBRARY_DIR` (`itk/`). They are the only SDK files written into `itk/`.
- **Exclusions:** the `itk` wheel's `wheel.exclude` becomes `itk_sdk/**` plus the test libraries.

### Producing two wheels from one build

There are two options:

1. **Install components.**
   - The `itk` wheel uses scikit-build-core `install.components` for runtime and Python components only.
   - The SDK `pyproject.toml` (for example `Utilities/PythonSDK/pyproject.toml`) points `cmake.source-dir` at the ITK root, reuses `build-dir`, and installs the development and `*WrappingDevelopment` components.
   - This needs a component audit, because some install rules use the default component.
2. **Exclude and include patterns.** Both wheels install everything; `itk` keeps `wheel.exclude`, and `itk-sdk` excludes the runtime files.
   - This is simpler, but the second wheel rebuilds unless both share a persistent `build-dir`.

Option 1 is preferred for the published pair. Option 2 is sufficient for a prototype.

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

### Prerequisite ITK changes

Install-tree wrapping currently assumes the consumer owns the ITK tree, and
the SDK breaks that assumption in two ways. Both must change before an SDK
wheel is usable:

1. **Recorded interpreter.**
   - `ITKModuleExternalSettings.cmake` requires the consumer's `Python3_EXECUTABLE` to resolve to the interpreter recorded in `ITKConfig.cmake` (`ITK_WRAP_PYTHON_EXECUTABLE`). For a wheel build that is a deleted temporary build environment.
   - For install-tree consumers, check Python version and limited-API compatibility instead of the path. `ITK_USE_PYTHON_LIMITED_API` is already compared separately.
2. **Outputs written into `ITK_DIR`.**
   - `ITKModuleExternal.cmake` defaults `ITK_BINARY_DIR` to `ITK_DIR`.
   - `WrappingConfigCommon.cmake` and `Wrapping/CMakeLists.txt` derive the generated Python package, Configuration, index, stub and pickle directories from it.
   - Against an SDK in `site-packages`, this writes build products into an installed distribution, or fails if that is read-only.
   - Install-tree consumers need outputs under their own binary directory, and the SDK must be read only as input.

## Plug-in wheel (example: ITKElastix)

```toml
[build-system]
requires = ["scikit-build-core", "itk-sdk==6.0.1"]
build-backend = "scikit_build_core.build"

[project]
dependencies = ["itk==6.0.1"]

[tool.scikit-build]
wheel.py-api = "cp311"
wheel.packages = []

[tool.scikit-build.cmake.define]
BUILD_SHARED_LIBS = "ON"
BUILD_TESTING = "OFF"
PY_SITE_PACKAGES_PATH = "."
WRAP_ITK_INSTALL_COMPONENT_IDENTIFIER = "PythonWheel"
CMAKE_INSTALL_RPATH = "$ORIGIN"          # @loader_path on macOS
CMAKE_INSTALL_RPATH_USE_LINK_PATH = "OFF"
```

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
- **Release order.** ITK releases `itk` and `itk-sdk` together for each platform. Plug-ins rebuild for each ITK patch release, a consequence of the exact pin.
- **Downstream repositories.**
  - ITKRemoteModuleBuildTestPackageAction gains an SDK-based job.
  - ITKPythonPackage's module path (`--module-itk-dir install`) is the closest existing analogue.

## Open questions

- **Vendored third-party libraries.** TBB and FFTW may be vendored by both `itk` and a plug-in. If `itk` ships TBB in `itk/`, a plug-in must exclude it in repair and link the same copy, or two TBB runtimes load.
- **Windows.** Confirm import-library placement (`ITK_INSTALL_ARCHIVE_DIR`), DLL names for the delvewheel exclusion, and that no extra `os.add_dll_directory` is needed in practice.
- **SDK size.** Headers are 42 MB installed, without the wrapping indices; PR #6891 describes the indices as tens of megabytes. The SDK is a build-time-only download.
- **Plug-in to plug-in dependencies.** Plug-in B depending on plug-in A needs A's headers, CMake config and wrapping indices, so each plug-in may also need an SDK counterpart.
- **Separate package layout.** A layout outside `itk/` with entry-point discovery is deferred. It requires `base.py` to accept more than one Configuration directory and `os.add_dll_directory` on Windows.
