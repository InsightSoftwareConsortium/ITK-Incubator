# Initial cache for the itk and itk-sdk Python wheels. Both wheels install
# from one build tree, so they must configure it identically.
include("${CMAKE_CURRENT_LIST_DIR}/itkVersion.cmake")
set(_itk_series "ITK-${ITK_VERSION_MAJOR}.${ITK_VERSION_MINOR}")

set(ITK_WRAP_PYTHON ON CACHE BOOL "")
set(ITK_WRAP_unsigned_short ON CACHE BOOL "")
set(ITK_WRAP_double ON CACHE BOOL "")
set(ITK_WRAP_complex_double ON CACHE BOOL "")
set(ITK_WRAP_IMAGE_DIMS "2;3;4" CACHE STRING "")
set(BUILD_SHARED_LIBS ON CACHE BOOL "")
set(BUILD_TESTING OFF CACHE BOOL "")
set(BUILD_EXAMPLES OFF CACHE BOOL "")

# Runtime files go to the itk package; development files go to the itk_sdk
# package, which the itk-sdk wheel ships.
set(PY_SITE_PACKAGES_PATH "." CACHE PATH "")
set(ITK_INSTALL_LIBRARY_DIR itk CACHE STRING "")
set(ITK_INSTALL_RUNTIME_DIR itk CACHE STRING "")
set(ITK_INSTALL_ARCHIVE_DIR itk_sdk/lib CACHE STRING "")
set(ITK_INSTALL_INCLUDE_DIR itk_sdk/include/${_itk_series} CACHE STRING "")
set(ITK_INSTALL_PACKAGE_DIR itk_sdk/lib/cmake/${_itk_series} CACHE STRING "")
set(ITK_INSTALL_WRAPPING_DEVELOPMENT_FILES ON CACHE BOOL "")

# Installing a library's unversioned symlink re-copies the real file from the
# build tree, which discards the RPATH rewrite. Linking with the install RPATH avoids it.
set(CMAKE_BUILD_WITH_INSTALL_RPATH ON CACHE BOOL "")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH OFF CACHE BOOL "")

if(CMAKE_HOST_APPLE)
  set(CMAKE_INSTALL_RPATH "@loader_path" CACHE STRING "")
  set(
    CMAKE_MODULE_LINKER_FLAGS
    "-Wl,-dead_strip -Wl,-exported_symbol,_PyInit_*"
    CACHE STRING
    ""
  )
elseif(CMAKE_HOST_UNIX)
  set(CMAKE_INSTALL_RPATH "$ORIGIN" CACHE STRING "")
  # Dead stripping: each function gets its own section and the Python modules
  # export only PyInit_*, so the linker can drop unreferenced code.
  set(CMAKE_C_FLAGS "-ffunction-sections -fdata-sections" CACHE STRING "")
  set(CMAKE_CXX_FLAGS "-ffunction-sections -fdata-sections" CACHE STRING "")
  set(CMAKE_SHARED_LINKER_FLAGS "-Wl,--gc-sections" CACHE STRING "")
  set(
    CMAKE_MODULE_LINKER_FLAGS
    "-Wl,--gc-sections -Wl,--version-script=${CMAKE_CURRENT_LIST_DIR}/../Wrapping/Generators/Python/python_module_exports.map"
    CACHE STRING
    ""
  )
endif()
