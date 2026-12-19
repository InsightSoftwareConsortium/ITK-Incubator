itk_module_test()

if(NOT ITK_USE_SYSTEM_HDF5)
  include_directories(
    "${ITKHDF5_SOURCE_DIR}/src/itkhdf5"
    "${ITKHDF5_SOURCE_DIR}/src/itkhdf5/src"
    "${ITKHDF5_BINARY_DIR}/src/itkhdf5"
  )
endif()

set(
  ITKIOTransformMINCTests
  itkIOTransformMINCTest.cxx
  itkMINCTransformAdapterTest.cxx
)

createtestdriver(ITKIOTransformMINC "${ITKIOTransformMINC-Test_LIBRARIES}" "${ITKIOTransformMINCTests}")
# File-scope names in these sources collide in a unity translation unit.
set_source_files_properties(
  itkMINCTransformAdapterTest.cxx
  PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION
      ON
)
target_link_libraries(ITKIOTransformMINCTestDriver PUBLIC ITKIOTransformBase)

itk_add_test(
  NAME itkIOTransformMINCTest
  COMMAND
    ITKIOTransformMINCTestDriver
    itkIOTransformMINCTest
)

itk_add_test(
  NAME itkMINCTransformAdapterTest
  COMMAND
    ITKIOTransformMINCTestDriver
    itkMINCTransformAdapterTest
)
