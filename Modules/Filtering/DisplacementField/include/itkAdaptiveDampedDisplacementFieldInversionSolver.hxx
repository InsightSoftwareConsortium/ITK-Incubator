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
#ifndef itkAdaptiveDampedDisplacementFieldInversionSolver_hxx
#define itkAdaptiveDampedDisplacementFieldInversionSolver_hxx

#include "itkComposeDisplacementFieldsImageFilter.h"
#include "itkImageRegionIterator.h"
#include "itkImageRegionIteratorWithIndex.h"
#include "itkProgressTransformer.h"

namespace itk
{

template <typename TInputImage, typename TOutputImage>
void
AdaptiveDampedDisplacementFieldInversionSolver<TInputImage, TOutputImage>::Solve(SolveContext & context)
{
  const DisplacementFieldType *  displacementField = context.displacementField;
  InverseDisplacementFieldType * inverseDisplacementField = context.inverseDisplacementField;

  const RegionType requestedRegion = inverseDisplacementField->GetRequestedRegion();
  const SizeType   fullSize = requestedRegion.GetSize();
  const IndexType  fullStart = requestedRegion.GetIndex();
  const VectorType zeroVector{};

  if (context.enforceBoundaryCondition && context.hasInitialEstimate)
  {
    Superclass::EnforceZeroBoundaryCondition(inverseDisplacementField, requestedRegion);
  }

  const DirectionType & inverseDirection = inverseDisplacementField->GetInverseDirection();
  const SpacingType     spacing = displacementField->GetSpacing();
  VectorType            inverseSpacing;
  for (unsigned int d = 0; d < ImageDimension; ++d)
  {
    inverseSpacing[d] = static_cast<RealType>(1.0) / static_cast<RealType>(spacing[d]);
  }

  auto scaledNormImage = RealImageType::New();
  scaledNormImage->CopyInformation(displacementField);
  scaledNormImage->SetRegions(requestedRegion);
  scaledNormImage->AllocateInitialized();

  auto voxelEpsilonImage = RealImageType::New();
  voxelEpsilonImage->CopyInformation(displacementField);
  voxelEpsilonImage->SetRegions(requestedRegion);
  voxelEpsilonImage->Allocate();
  voxelEpsilonImage->FillBuffer(this->m_InitialDamping);

  auto previousInverseField = InverseDisplacementFieldType::New();
  previousInverseField->CopyInformation(displacementField);
  previousInverseField->SetRegions(requestedRegion);
  previousInverseField->Allocate();

  auto previousResidualField = DisplacementFieldType::New();
  previousResidualField->CopyInformation(displacementField);
  previousResidualField->SetRegions(requestedRegion);
  previousResidualField->Allocate();

  auto previousScaledNormImage = RealImageType::New();
  previousScaledNormImage->CopyInformation(displacementField);
  previousScaledNormImage->SetRegions(requestedRegion);
  previousScaledNormImage->Allocate();

  const SizeValueType numberOfPixelsInRegion = requestedRegion.GetNumberOfPixels();

  RealType     maxErrorNorm = NumericTraits<RealType>::max();
  RealType     meanErrorNorm = NumericTraits<RealType>::max();
  unsigned int iteration = 0;
  unsigned int iterationsUsed = 0;
  bool         hasPreviousIteration = false;
  float        oldProgress = 0.0f;

  using ComposerType = ComposeDisplacementFieldsImageFilter<DisplacementFieldType>;
  auto composer = ComposerType::New();
  composer->ReleaseDataBeforeUpdateFlagOff();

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

  constexpr RealType tinyNormThreshold = static_cast<RealType>(1e-6);
  constexpr RealType growthFactor = static_cast<RealType>(1.01);
  constexpr RealType shrinkFactor = static_cast<RealType>(0.9);
  constexpr RealType recoveryFactor = static_cast<RealType>(1.25);

  while ((iteration++ < context.maximumNumberOfIterations) &&
         (maxErrorNorm > context.maxErrorToleranceThreshold || meanErrorNorm > context.meanErrorToleranceThreshold))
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
        ImageRegionIterator ItEps(voxelEpsilonImage, region);
        ImageRegionIterator ItI(inverseDisplacementField, region);
        ImageRegionIterator ItPrevI(previousInverseField, region);
        ImageRegionIterator ItPrevR(previousResidualField, region);
        ImageRegionIterator ItPrevS(previousScaledNormImage, region);

        RealType localMean{};
        RealType localMax{};

        for (ItE.GoToBegin(),
             ItS.GoToBegin(),
             ItEps.GoToBegin(),
             ItI.GoToBegin(),
             ItPrevI.GoToBegin(),
             ItPrevR.GoToBegin(),
             ItPrevS.GoToBegin();
             !ItE.IsAtEnd();
             ++ItE, ++ItS, ++ItEps, ++ItI, ++ItPrevI, ++ItPrevR, ++ItPrevS)
        {
          VectorType       residual = ItE.Get();
          const VectorType voxelResidual = Superclass::ComputeVoxelVector(residual, inverseDirection, inverseSpacing);
          RealType         scaledNorm = voxelResidual.GetNorm();

          if (hasPreviousIteration)
          {
            const VectorType & prevResidual = ItPrevR.Get();
            const VectorType   prevVoxelResidual =
              Superclass::ComputeVoxelVector(prevResidual, inverseDirection, inverseSpacing);
            const RealType prevNorm = ItPrevS.Get();
            RealType       scaledDot = RealType{};
            for (unsigned int d = 0; d < ImageDimension; ++d)
            {
              scaledDot += voxelResidual[d] * prevVoxelResidual[d];
            }
            const bool overshot = (scaledDot < RealType{}) && (scaledNorm > tinyNormThreshold);
            const bool grew = (scaledNorm > prevNorm * growthFactor) && (prevNorm > tinyNormThreshold);
            if (overshot || grew)
            {
              RealType voxelEps = ItEps.Get() * static_cast<RealType>(0.5);
              if (voxelEps < this->m_MinimumDamping)
              {
                voxelEps = this->m_MinimumDamping;
              }
              ItEps.Set(voxelEps);
            }
            else if (scaledDot > RealType{} && scaledNorm < prevNorm * shrinkFactor)
            {
              RealType voxelEps = ItEps.Get() * recoveryFactor;
              if (voxelEps > this->m_MaximumDamping)
              {
                voxelEps = this->m_MaximumDamping;
              }
              ItEps.Set(voxelEps);
            }
            // Roll back only oscillatory divergence; non-normal shears can grow transiently without sign reversal.
            if (overshot && grew)
            {
              ItI.Set(ItPrevI.Get());
              residual = prevResidual;
              scaledNorm = prevNorm;
            }
          }

          localMean += scaledNorm;
          if (localMax < scaledNorm)
          {
            localMax = scaledNorm;
          }

          ItPrevI.Set(ItI.Get());
          ItPrevR.Set(residual);
          ItPrevS.Set(scaledNorm);
          ItS.Set(scaledNorm);
          ItE.Set(-residual);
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

    if (maxErrorNorm <= context.maxErrorToleranceThreshold && meanErrorNorm <= context.meanErrorToleranceThreshold)
    {
      break;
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
        ImageRegionIterator          ItEps(voxelEpsilonImage, region);

        for (ItI.GoToBegin(), ItE.GoToBegin(), ItS.GoToBegin(), ItEps.GoToBegin(); !ItI.IsAtEnd();
             ++ItI, ++ItE, ++ItS, ++ItEps)
        {
          VectorType     update = ItE.Get();
          const RealType scaledNorm = ItS.Get();
          const RealType voxelEpsilon = ItEps.Get();
          const RealType stepInVoxels = scaledNorm * voxelEpsilon;

          if (stepInVoxels > this->m_MaximumStepInVoxels)
          {
            update *= (this->m_MaximumStepInVoxels / stepInVoxels);
          }
          update = ItI.Get() + update * voxelEpsilon;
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
    hasPreviousIteration = true;
    oldProgress = newProgress;
  }

  context.maxErrorNorm = (iterationsUsed > 0) ? maxErrorNorm : RealType{};
  context.meanErrorNorm = (iterationsUsed > 0) ? meanErrorNorm : RealType{};
  context.iterationsUsed = iterationsUsed;
}

template <typename TInputImage, typename TOutputImage>
void
AdaptiveDampedDisplacementFieldInversionSolver<TInputImage, TOutputImage>::PrintSelf(std::ostream & os,
                                                                                     Indent         indent) const
{
  Superclass::PrintSelf(os, indent);
  os << indent << "InitialDamping: " << this->m_InitialDamping << std::endl;
  os << indent << "MinimumDamping: " << this->m_MinimumDamping << std::endl;
  os << indent << "MaximumDamping: " << this->m_MaximumDamping << std::endl;
  os << indent << "MaximumStepInVoxels: " << this->m_MaximumStepInVoxels << std::endl;
}

} // end namespace itk

#endif
