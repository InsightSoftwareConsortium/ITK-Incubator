itk_module_test()
set(
  ITKCurvatureFlowTests
  itkBinaryMinMaxCurvatureFlowImageFilterTest.cxx
  itkCurvatureFlowTest.cxx
)

createtestdriver(ITKCurvatureFlow "${ITKCurvatureFlow-Test_LIBRARIES}" "${ITKCurvatureFlowTests}")
# File-scope names in these sources collide in a unity translation unit.
set_source_files_properties(
  itkCurvatureFlowTest.cxx
  PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION
      ON
)

set(
  ITKCurvatureFlowGTests
  itkCurvatureFlowFunctionGTest.cxx
  itkMinMaxCurvatureFlowFunctionGTest.cxx
)

creategoogletestdriver(ITKCurvatureFlow "${ITKCurvatureFlow-Test_LIBRARIES}" "${ITKCurvatureFlowGTests}")
# File-scope names in these sources collide in a unity translation unit.
set_source_files_properties(
  itkMinMaxCurvatureFlowFunctionGTest.cxx
  PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION
      ON
)

itk_add_test(
  NAME itkBinaryMinMaxCurvatureFlowImageFilterTest
  COMMAND
    ITKCurvatureFlowTestDriver
    itkBinaryMinMaxCurvatureFlowImageFilterTest
)
itk_add_test(
  NAME itkCurvatureFlowTesti
  COMMAND
    ITKCurvatureFlowTestDriver
    itkCurvatureFlowTest
    ${ITK_TEST_OUTPUT_DIR}/itkCurvatureFlowTest.vtk
  ITK_REMOVE_TEMPORARY_TEST_FILES
    ${ITK_TEST_OUTPUT_DIR}/itkCurvatureFlowTest.vtk
)
