# Handoff: single-wheel ITK Python package (scikit-build-core)

Written for an agent evaluating this work on macOS. Everything below was
verified on Linux x86_64 (GCC, CMake 4.4, Python 3.13) and is **untested on
macOS**. Branch: `skbuild-core-single-wheel`.

## Goal

A top-level `pyproject.toml` that builds one `itk` wheel from the ITK source
tree with scikit-build-core. It is a minimal working example, not a
replacement for ITKPythonPackage, which splits ITK into several wheels to stay
under PyPI's 100 MB file limit.

## What the branch changes

| File | Change |
|---|---|
| `pyproject.toml` | Adds `[build-system]`, `[project]`, `[tool.scikit-build]`. The existing `[tool.pixi.*]` tables are untouched. |
| `CMake/ITKPythonWheel.cmake` | Initial cache (`cmake.args = ["-C..."]`) with the CMake settings shared by the `itk` and `itk-sdk` wheels. |
| `Utilities/PythonSDK/` | The `itk-sdk` wheel project and a test plug-in; see [PLUGIN-DESIGN.md](./PLUGIN-DESIGN.md). |
| `CMakeLists.txt`, `CMake/ITKModuleExternal.cmake`, `Wrapping/` | Let an external module build and package against an installed ITK (PLUGIN-DESIGN.md, "ITK changes for install-tree plug-ins"). |
| `Wrapping/Generators/Python/python_module_exports.map` | Linux version script: Python modules export only `PyInit_*`. |
| `Documentation/docs/contributing/python_packaging.md` | Short "Single Wheel from the ITK Source Tree" section. |
| this directory | Handoff notes and `wheel_functional_test.py`. |

## Build and test

```bash
uv build --wheel --python 3.13 --out-dir /tmp/itk-wheel      # hours the first time
uv venv --python 3.13 /tmp/v && uv pip install --python /tmp/v/bin/python /tmp/itk-wheel/itk-*.whl
/tmp/v/bin/python -I Documentation/AI/handoff/skbuild-single-wheel/wheel_functional_test.py
```

- `build-dir = "build-wheel"` persists, so later builds are incremental. Run a
  second variant with `-Cbuild-dir=build-wheel-other` to keep both.
- Pass CMake options with `-Ccmake.define.NAME=VALUE`.
- `CMake/ITKPythonWheel.cmake` is an initial cache, which never overrides an
  existing cache entry. After editing it, delete `build-wheel/`.
- Build with `--no-build-isolation` from one environment that has
  scikit-build-core installed. A new interpreter path changes the wrapping
  command lines and regenerates every wrapper.
- Build the SDK after the `itk` wheel, from the same environment:
  `uv build --wheel --no-build-isolation --out-dir /tmp/itk-wheel Utilities/PythonSDK`.
- Run the test with `-I` from a directory that is not the repo, so `import itk`
  cannot pick up the source tree.

## Design decisions and why

- **`cmake.version = ">=3.26.6"` is required.** scikit-build-core otherwise
  parses `cmake_minimum_required(VERSION ${ITK_OLDEST_VALIDATED_POLICIES_VERSION}...)`
  and fails on the unexpanded variable.
- **`wheel.py-api = "cp311"`** gives a `cp311-abi3` wheel. ITK already switches
  to the limited API when scikit-build-core sets `SKBUILD_SABI_COMPONENT`
  (`CMake/ITKSetPython3Vars.cmake`).
- **Install everything, then `wheel.exclude`.** A component allow-list does not
  work: HDF5, GDCM, MINC, double-conversion and zlib install their shared
  libraries under components other than `RuntimeLibraries`, and zlib's shares
  `Unspecified` with its headers.
- **`wheel.exclude` drops** `itk_sdk/`, `include/`, `lib/`, `share/`, `bin/`,
  `itk/*.a`, `itk/cmake`, `itk/pkgconfig`, the unversioned `itk/lib*-6.0.so`
  symlinks (a wheel stores each symlink as a full copy, about 57 MB), and
  `ITKTestKernel` plus `itkTestDriver`. `Module_ITKTestKernel=OFF` did not
  stop TestKernel from being built; `ITKTargets.cmake` imports it, so it ships
  in `itk-sdk`.
- **`CMAKE_BUILD_WITH_INSTALL_RPATH=ON`.** Without it, the install rewrites a
  library's RUNPATH to `$ORIGIN`, then installing that library's unversioned
  symlink re-copies the real file from the build tree and restores the build
  RUNPATH. 78 libraries then kept a build-tree RUNPATH, so an import test
  can pass by loading them from the build directory.
- **`CMAKE_BUILD_TYPE=MinSizeRel`** plus dead stripping (Linux below).
- **Wrapping options match ITKPythonPackage's pixel types and dimensions**:
  ITK defaults plus `unsigned_short`, `double`, `complex_double` and
  dimensions `2;3;4`. ITKPythonPackage also sets `ITK_WRAP_DOC`,
  `ITK_LEGACY_SILENT`, `ITK_DEFAULT_THREADER=Pool` and TBB, which this wheel
  does not.
- **SWIG and CastXML are downloaded prebuilt binaries**, not built
  (`ITK_USE_SYSTEM_SWIG=OFF`, `ITK_USE_SYSTEM_CASTXML=OFF`; CastXML 0.8.0 from
  the CastXMLSuperbuild releases, SWIG 4.4.1 via `FetchContent`). Configure
  needs network access. Confirm that macOS gets the prebuilt archives.

## Linux results

| Configuration | Wheel size |
|---|---|
| Release, no dead strip, TestKernel included, shared libraries | 124 MB |
| MinSizeRel, dead strip, TestKernel excluded, shared libraries | 97 MB |
| Same, static libraries (`-Ccmake.define.BUILD_SHARED_LIBS=OFF`) | 104 MB |
| MinSizeRel, dead strip, shared, ITKPythonPackage types and dimensions (**current**) | **168 MB** |

The first three rows use ITK-default wrapping (dimensions `2;3`). The gain from
the first row to the second combines three changes; I did not measure them
separately. The shared and static wheels pass all 18 functional tests with no
library loaded from the build tree (`LD_DEBUG=libs`). Static is about 7% larger,
so shared stays the default.

The current wheel passes all 19 tests; the added one covers `double`, `uint16`,
4D and `complex double`. The extra types double the wrapper modules (446 MB to
909 MB uncompressed), and the wheel is well over PyPI's limit.

ITKPythonPackage builds static libraries only because ITK's default is
`BUILD_SHARED_LIBS=OFF`: ITK stopped forcing shared libraries for wrapping in
2016 (`3acf323ed9`) and the wheel project never set it. Static linking is why
ITK carries per-module singleton workarounds (`GlobalTimeStamp`, factories,
`ThreadPool`; the `NOT BUILD_SHARED_LIBS` block in
`Wrapping/macro_files/itk_end_wrap_module.cmake`). The reason static suits its
split wheels (self-contained modules, no cross-wheel libraries) is my
inference, not documented in a commit.

## Linux-specific settings that need a macOS equivalent

1. **Dead strip.** The Linux override passes `-ffunction-sections
   -fdata-sections`, `-Wl,--gc-sections` and the version script. The darwin
   override passes `-Wl,-dead_strip -Wl,-exported_symbol,_PyInit_*` to
   `CMAKE_MODULE_LINKER_FLAGS`. **Untested.** ITKPythonPackage's notes
   (`scripts/dead_strip.py` there) say `-dead_strip` alone changed macOS wheels
   by under 0.1%, so it may not be worth keeping.
2. **Unversioned symlink exclude.** `itk/lib*-6.0.so` is Linux-only. macOS names
   are `libX-6.0.1.dylib` with an unversioned `libX-6.0.dylib` symlink, so add
   an `itk/lib*-6.0.dylib` exclude and check which copy remains.
3. **RPATH.** The darwin override sets `CMAKE_INSTALL_RPATH=@loader_path`. Check
   with `otool -l` / `otool -L` that every dylib and module uses `@rpath` or
   `@loader_path` names and none point into the build tree.
4. **Version script path.** `CMake/ITKPythonWheel.cmake` passes the version
   script by absolute path.
5. **Deployment target** is `11.0`; the **architecture** is not set. ITKPythonPackage sets
   `CMAKE_OSX_DEPLOYMENT_TARGET` and `CMAKE_OSX_ARCHITECTURES`, and passes
   `ar`/`ranlib` paths for LTO because the conda toolchain lacks `llvm-ar`.
   Wrapper modules are built with IPO when `ITK_WRAP_IPO_SUPPORTED` is true, so
   watch for an LTO link failure.
6. **No `delocate` step.** ITKPythonPackage repairs wheels with it. Check that
   `otool -L` shows only system libraries and files inside the wheel.

## Known gaps

- `libitkminc2-6.0.so.1` keeps an absolute install RPATH (a temporary
  directory). It is harmless and not fixed; the test script ignores it.
- No sdist support. The working tree holds many untracked files; add
  `sdist.inclusion-mode = "explicit"` if one is needed.
- `pixi` was not available, so `pixi task list` and `pixi lock --check` were not
  run. `pixi.lock` is tracked and may be stale.
- The version is read from `CMake/itkVersion.cmake` (`6.0.0`), not from
  `git describe` as ITKPythonPackage does.
- The wheel is a local-platform wheel, not manylinux-repaired.

## Rules for this repository

- Use `uv` for Python; never the system python or pip.
- Commit subjects are at most 78 characters with a prefix (`ENH:`, `BUG:`,
  `COMP:`, `DOC:`). Bodies are short (`Documentation/AI/prose-budget.md`).
  Set `ITK_AI_AGENT=1` on `git commit`. No `Co-Authored-By` for AI tools
  (`Documentation/AI/attribution.md`).
- Never commit or push to `main`. Push only to the `github` remote (the user's
  fork). Open pull requests as drafts with no reviewers.
- This directory is a handoff aid for the fork. Remove it before any pull
  request to InsightSoftwareConsortium/ITK.
