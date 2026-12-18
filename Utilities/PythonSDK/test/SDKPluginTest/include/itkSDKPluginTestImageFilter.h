/*=========================================================================
 *
 *  Copyright NumFOCUS
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *         https://www.apache.org/licenses/LICENSE-2.0.txt
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 *=========================================================================*/
#ifndef itkSDKPluginTestImageFilter_h
#define itkSDKPluginTestImageFilter_h

#include "itkShiftScaleImageFilter.h"
#include "itkSDKPluginTestScale.h"

namespace itk
{
/** \class SDKPluginTestImageFilter
 * \brief Scales an image by the factor from the module's shared library.
 * \ingroup SDKPluginTest
 */
template <typename TInputImage, typename TOutputImage = TInputImage>
class SDKPluginTestImageFilter : public ShiftScaleImageFilter<TInputImage, TOutputImage>
{
public:
  ITK_DISALLOW_COPY_AND_MOVE(SDKPluginTestImageFilter);

  using Self = SDKPluginTestImageFilter;
  using Superclass = ShiftScaleImageFilter<TInputImage, TOutputImage>;
  using Pointer = SmartPointer<Self>;
  using ConstPointer = SmartPointer<const Self>;

  itkNewMacro(Self);
  itkOverrideGetNameOfClassMacro(SDKPluginTestImageFilter);

protected:
  SDKPluginTestImageFilter() { this->SetScale(SDKPluginTestScale()); }
  ~SDKPluginTestImageFilter() override = default;
};
} // namespace itk

#endif
