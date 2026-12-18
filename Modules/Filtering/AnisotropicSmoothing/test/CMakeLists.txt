itk_module_test()
set(
  ITKAnisotropicSmoothingTests
  itkCurvatureAnisotropicDiffusionImageFilterTest.cxx
  itkGradientAnisotropicDiffusionImageFilterTest.cxx
  itkGradientAnisotropicDiffusionImageFilterTest2.cxx
  itkMinMaxCurvatureFlowImageFilterTest.cxx
  itkVectorAnisotropicDiffusionImageFilterTest.cxx
)

createtestdriver(ITKAnisotropicSmoothing "${ITKAnisotropicSmoothing-Test_LIBRARIES}" "${ITKAnisotropicSmoothingTests}")
# File-scope names in these sources collide in a unity translation unit.
set_source_files_properties(
  itkGradientAnisotropicDiffusionImageFilterTest2.cxx
  PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION
      ON
)

itk_add_test(
  NAME itkGradientAnisotropicDiffusionImageFilterTest
  COMMAND
    ITKAnisotropicSmoothingTestDriver
    itkGradientAnisotropicDiffusionImageFilterTest
)
itk_add_test(
  NAME itkCurvatureAnisotropicDiffusionImageFilterTest
  COMMAND
    ITKAnisotropicSmoothingTestDriver
    itkCurvatureAnisotropicDiffusionImageFilterTest
)
itk_add_test(
  NAME itkMinMaxCurvatureFlowImageFilterTest
  COMMAND
    ITKAnisotropicSmoothingTestDriver
    itkMinMaxCurvatureFlowImageFilterTest
)
itk_add_test(
  NAME itkVectorAnisotropicDiffusionImageFilterTest
  COMMAND
    ITKAnisotropicSmoothingTestDriver
    itkVectorAnisotropicDiffusionImageFilterTest
)
itk_add_test(
  NAME itkGradientAnisotropicDiffusionImageFilterTest2
  COMMAND
    ITKAnisotropicSmoothingTestDriver
    --compare
    DATA{${ITK_DATA_ROOT}/Baseline/BasicFilters/GradientAnisotropicDiffusionImageFilterTest2.png}
    ${ITK_TEST_OUTPUT_DIR}/GradientAnisotropicDiffusionImageFilterTest2.png
    itkGradientAnisotropicDiffusionImageFilterTest2
    DATA{${ITK_DATA_ROOT}/Input/cake_easy.png}
    ${ITK_TEST_OUTPUT_DIR}/GradientAnisotropicDiffusionImageFilterTest2.png
  ITK_REMOVE_TEMPORARY_TEST_FILES
    ${ITK_TEST_OUTPUT_DIR}/GradientAnisotropicDiffusionImageFilterTest2.png
)

set(
  ITKAnisotropicSmoothingGTests
  itkScalarAnisotropicDiffusionFunctionGTest.cxx
)
creategoogletestdriver(ITKAnisotropicSmoothing "${ITKAnisotropicSmoothing-Test_LIBRARIES}" "${ITKAnisotropicSmoothingGTests}")
