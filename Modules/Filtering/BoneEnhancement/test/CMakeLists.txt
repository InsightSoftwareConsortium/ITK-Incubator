itk_module_test()

set(
  BoneEnhancementTests
  itkMaximumAbsoluteValueImageFilterTest.cxx
  itkMultiScaleHessianEnhancementImageFilterStaticMethodsTest.cxx
  itkHessianGaussianImageFilterTest.cxx
)

createtestdriver(BoneEnhancement "${BoneEnhancement-Test_LIBRARIES}" "${BoneEnhancementTests}")

itk_add_test(
  NAME itkMaximumAbsoluteValueImageFilterTest
  COMMAND
    BoneEnhancementTestDriver
    itkMaximumAbsoluteValueImageFilterTest
)

itk_add_test(
  NAME itkMultiScaleHessianEnhancementImageFilterStaticMethodsTest
  COMMAND
    BoneEnhancementTestDriver
    itkMultiScaleHessianEnhancementImageFilterStaticMethodsTest
)

itk_add_test(
  NAME itkHessianGaussianImageFilterTest
  COMMAND
    BoneEnhancementTestDriver
    itkHessianGaussianImageFilterTest
)

set(
  BoneEnhancementUnitTests
  itkDescoteauxEigenToMeasureParameterEstimationFilterUnitTest.cxx
  itkDescoteauxEigenToMeasureImageFilterUnitTest.cxx
  itkKrcahEigenToMeasureParameterEstimationFilterUnitTest.cxx
)

creategoogletestdriver(BoneEnhancementUnitTests "${BoneEnhancement-Test_LIBRARIES}" "${BoneEnhancementUnitTests}")
# File-scope names in these sources collide in a unity translation unit.
set_source_files_properties(
  itkDescoteauxEigenToMeasureImageFilterUnitTest.cxx
  itkDescoteauxEigenToMeasureParameterEstimationFilterUnitTest.cxx
  itkKrcahEigenToMeasureParameterEstimationFilterUnitTest.cxx
  PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION
      ON
)
