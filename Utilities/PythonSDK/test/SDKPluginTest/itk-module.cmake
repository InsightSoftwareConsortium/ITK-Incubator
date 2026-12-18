# ITK's configure finds every itk-module.cmake in its source tree.
itk_module(
  SDKPluginTest
  ENABLE_SHARED
  DEPENDS
    ITKImageIntensity
  EXCLUDE_FROM_DEFAULT
  DESCRIPTION
    "Minimal external module that tests building a plug-in wheel against itk-sdk."
)
