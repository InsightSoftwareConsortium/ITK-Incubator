itk_module_test()
set(
  ITKImageAdaptorsTests
  itkComplexConjugateImageAdaptorTest.cxx
  itkImageAdaptorTest.cxx
  itkRGBToVectorImageAdaptorTest.cxx
  itkVectorImageTest.cxx
  itkVectorImageToImageAdaptorTest.cxx
)

createtestdriver(ITKImageAdaptors "${ITKImageAdaptors-Test_LIBRARIES}" "${ITKImageAdaptorsTests}")
# File-scope names in these sources collide in a unity translation unit.
set_source_files_properties(
  itkComplexConjugateImageAdaptorTest.cxx
  PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION
      ON
)

itk_add_test(
  NAME itkImageAdaptorTest
  COMMAND
    ITKImageAdaptorsTestDriver
    itkImageAdaptorTest
)
itk_add_test(
  NAME itkRGBToVectorImageAdaptorTest
  COMMAND
    ITKImageAdaptorsTestDriver
    itkRGBToVectorImageAdaptorTest
)
itk_add_test(
  NAME itkVectorImageTest
  COMMAND
    ITKImageAdaptorsTestDriver
    itkVectorImageTest
    ${ITK_TEST_OUTPUT_DIR}/VectorImage.nrrd
    ${ITK_TEST_OUTPUT_DIR}/VectorImage.mhd
  ITK_REMOVE_TEMPORARY_TEST_FILES
    ${ITK_TEST_OUTPUT_DIR}/VectorImage.nrrd
    ${ITK_TEST_OUTPUT_DIR}/VectorImage.{mhd,raw}
)
itk_add_test(
  NAME itkComplexConjugateImageAdaptorTest
  COMMAND
    ITKImageAdaptorsTestDriver
    itkComplexConjugateImageAdaptorTest
)
itk_add_test(
  NAME itkVectorImageToImageAdaptorTest
  COMMAND
    ITKImageAdaptorsTestDriver
    itkVectorImageToImageAdaptorTest
)

set(
  ITKImageAdaptorsGTests
  itkImageAdaptorGTest.cxx
  itkNthElementPixelAccessorGTest.cxx
)

creategoogletestdriver(ITKImageAdaptors "${ITKImageAdaptors-Test_LIBRARIES}" "${ITKImageAdaptorsGTests}")
