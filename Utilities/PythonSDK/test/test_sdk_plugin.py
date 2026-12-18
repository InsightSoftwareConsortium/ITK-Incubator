"""Check a plug-in wheel built against itk-sdk loads into the itk wheel."""

import itk
import numpy as np

image = itk.image_from_array(np.full((4, 5), 3.0, dtype=np.float32))
scaled = itk.sdk_plugin_test_image_filter(image)
assert np.all(itk.array_view_from_image(scaled) == 6.0)

# The plug-in output feeds a filter from the itk wheel.
stats = itk.StatisticsImageFilter[type(scaled)].New(Input=scaled)
stats.Update()
assert stats.GetMean() == 6.0
print("OK")
