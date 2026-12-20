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
#ifndef itkFixedPointDisplacementFieldInversionSolver_hxx
#define itkFixedPointDisplacementFieldInversionSolver_hxx

#include "itkComposeDisplacementFieldsImageFilter.h"
#include "itkImageRegionIterator.h"
#include "itkImageRegionIteratorWithIndex.h"
#include "itkProgressTransformer.h"

namespace itk
{

template <typename TInputImage, typename TOutputImage>
void
FixedPointDisplacementFieldInversionSolver<TInputImage, TOutputImage>::Solve(SolveContext & context)
{
  const DisplacementFieldType *  displacementField = context.displacementField;
  InverseDisplacementFieldType * inverseDisplacementField = context.inverseDisplacementField;

  const RegionType requestedRegion = inverseDisplacementField->GetRequestedRegion();
  const SizeType   fullSize = requestedRegion.GetSize();
  const IndexType  fullStart = requestedRegion.GetIndex();
  const VectorType zeroVector{};

  const SpacingType spacing = displacementField->GetSpacing();
  VectorType        inverseSpacing;
  for (unsigned int d = 0; d < ImageDimension; ++d)
  {
    inverseSpacing[d] = static_cast<RealType>(1.0) / static_cast<RealType>(spacing[d]);
  }

  auto scaledNormImage = RealImageType::New();
  scaledNormImage->CopyInformation(displacementField);
  scaledNormImage->SetRegions(displacementField->GetRequestedRegion());
  scaledNormImage->AllocateInitialized();

  const SizeValueType numberOfPixelsInRegion = requestedRegion.GetNumberOfPixels();

  RealType     maxErrorNorm = NumericTraits<RealType>::max();
  RealType     meanErrorNorm = NumericTraits<RealType>::max();
  unsigned int iteration = 0;
  unsigned int iterationsUsed = 0;
  float        oldProgress = 0.0f;

  using ComposerType = ComposeDisplacementFieldsImageFilter<DisplacementFieldType>;
  auto composer = ComposerType::New();
  composer->ReleaseDataBeforeUpdateFlagOff();

  // Grafts keep the filter's fields buffered when the composer releases its inputs.
  auto       displacementFieldGraft = DisplacementFieldType::New();
  auto       inverseDisplacementFieldGraft = InverseDisplacementFieldType::New();
  const auto graftFields = [&]() {
    displacementFieldGraft->Graft(displacementField);
    inverseDisplacementFieldGraft->Graft(inverseDisplacementField);
  };
  graftFields();
  if (context.interpolator)
  {
    composer->SetInterpolator(context.interpolator);
  }
  composer->SetDisplacementField(displacementFieldGraft);
  composer->SetWarpingField(inverseDisplacementFieldGraft);
  typename DisplacementFieldType::Pointer composedField = composer->GetOutput();

  while ((iteration++ < context.maximumNumberOfIterations) && (maxErrorNorm > context.maxErrorToleranceThreshold) &&
         (meanErrorNorm > context.meanErrorToleranceThreshold))
  {
    ++iterationsUsed;
    itkDebugMacro("Iteration " << iteration << ": mean error norm = " << meanErrorNorm
                               << ", max error norm = " << maxErrorNorm);

    graftFields();
    composer->Modified();
    composer->Update();

    meanErrorNorm = RealType{};
    maxErrorNorm = RealType{};

    float newProgress =
      static_cast<float>(2 * iteration - 1) / static_cast<float>(2 * context.maximumNumberOfIterations);
    ProgressTransformer pt(oldProgress, newProgress, context.processObject);
    context.multiThreader->template ParallelizeImageRegion<ImageDimension>(
      requestedRegion,
      [&](const RegionType & region) {
        ImageRegionIterator ItE(composedField, region);
        ImageRegionIterator ItS(scaledNormImage, region);
        RealType            localMean{};
        RealType            localMax{};

        for (ItE.GoToBegin(), ItS.GoToBegin(); !ItE.IsAtEnd(); ++ItE, ++ItS)
        {
          const VectorType & displacement = ItE.Get();
          RealType           scaledNorm = RealType{};
          for (unsigned int d = 0; d < ImageDimension; ++d)
          {
            scaledNorm += Math::sqr(displacement[d] * inverseSpacing[d]);
          }
          scaledNorm = std::sqrt(scaledNorm);

          localMean += scaledNorm;
          if (localMax < scaledNorm)
          {
            localMax = scaledNorm;
          }

          ItS.Set(scaledNorm);
          ItE.Set(-displacement);
        }
        const std::lock_guard<std::mutex> lockGuard(this->m_Mutex);
        meanErrorNorm += localMean;
        if (maxErrorNorm < localMax)
        {
          maxErrorNorm = localMax;
        }
      },
      pt.GetProcessObject());

    meanErrorNorm /= static_cast<RealType>(numberOfPixelsInRegion);

    RealType epsilon = static_cast<RealType>(0.5);
    if (iteration == 1)
    {
      epsilon = static_cast<RealType>(0.75);
    }

    oldProgress = newProgress;
    newProgress = static_cast<float>(2 * iteration) / static_cast<float>(2 * context.maximumNumberOfIterations);
    ProgressTransformer pt2(oldProgress, newProgress, context.processObject);
    context.multiThreader->template ParallelizeImageRegion<ImageDimension>(
      requestedRegion,
      [&](const RegionType & region) {
        ImageRegionIteratorWithIndex ItI(inverseDisplacementField, region);
        ImageRegionIterator          ItE(composedField, region);
        ImageRegionIterator          ItS(scaledNormImage, region);

        for (ItI.GoToBegin(), ItE.GoToBegin(), ItS.GoToBegin(); !ItI.IsAtEnd(); ++ItI, ++ItE, ++ItS)
        {
          VectorType     update = ItE.Get();
          const RealType scaledNorm = ItS.Get();

          if (scaledNorm > epsilon * maxErrorNorm)
          {
            update *= (epsilon * maxErrorNorm / scaledNorm);
          }
          update = ItI.Get() + update * epsilon;
          ItI.Set(update);
          if (context.enforceBoundaryCondition)
          {
            const IndexType index = ItI.GetIndex();
            for (unsigned int d = 0; d < ImageDimension; ++d)
            {
              if (index[d] == fullStart[d] || index[d] == fullStart[d] + static_cast<IndexValueType>(fullSize[d]) - 1)
              {
                ItI.Set(zeroVector);
                break;
              }
            }
          }
        }
      },
      pt2.GetProcessObject());
    oldProgress = newProgress;
  }

  context.maxErrorNorm = (iterationsUsed > 0) ? maxErrorNorm : RealType{};
  context.meanErrorNorm = (iterationsUsed > 0) ? meanErrorNorm : RealType{};
  context.iterationsUsed = iterationsUsed;
}

} // end namespace itk

#endif
