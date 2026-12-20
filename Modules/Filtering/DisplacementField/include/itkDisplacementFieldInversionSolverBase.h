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
#ifndef itkDisplacementFieldInversionSolverBase_h
#define itkDisplacementFieldInversionSolverBase_h

#include "itkImageRegionIteratorWithIndex.h"
#include "itkMultiThreaderBase.h"
#include "itkObject.h"
#include "itkProcessObject.h"
#include "itkVectorInterpolateImageFunction.h"
#include "itkVectorLinearInterpolateImageFunction.h"

namespace itk
{

/**
 * \class DisplacementFieldInversionSolverBase
 * \brief Abstract solver strategy for InvertDisplacementFieldImageFilter.
 *
 * Solves for an inverse displacement field \f$\mathbf{v}(\mathbf{y})\f$ satisfying
 * \f$\mathbf{v}(\mathbf{y}) + \mathbf{u}(\mathbf{y} + \mathbf{v}(\mathbf{y})) \approx \mathbf{0}\f$
 * for a given forward displacement field \f$\mathbf{u}\f$.
 *
 * \par Design
 * InvertDisplacementFieldImageFilter owns the user-facing parameters (maximum
 * iterations, error tolerances, boundary enforcement, interpolator) and output
 * buffer allocation, and delegates the numerical inversion to a single virtual
 * Solve() call per Update(). Each concrete solver owns its iteration strategy,
 * stopping rule, tuning parameters, and any temporary scratch images.
 *
 * \ingroup ITKDisplacementField
 */
template <typename TInputImage, typename TOutputImage = TInputImage>
class ITK_TEMPLATE_EXPORT DisplacementFieldInversionSolverBase : public Object
{
public:
  ITK_DISALLOW_COPY_AND_MOVE(DisplacementFieldInversionSolverBase);

  using Self = DisplacementFieldInversionSolverBase;
  using Superclass = Object;
  using Pointer = SmartPointer<Self>;
  using ConstPointer = SmartPointer<const Self>;

  itkOverrideGetNameOfClassMacro(DisplacementFieldInversionSolverBase);

  static constexpr unsigned int ImageDimension = TInputImage::ImageDimension;

  using InputFieldType = TInputImage;
  using OutputFieldType = TOutputImage;
  using DisplacementFieldType = InputFieldType;
  using InverseDisplacementFieldType = OutputFieldType;

  using PixelType = typename OutputFieldType::PixelType;
  using VectorType = typename OutputFieldType::PixelType;
  using RegionType = typename OutputFieldType::RegionType;
  using IndexType = typename OutputFieldType::IndexType;
  using SizeType = typename OutputFieldType::SizeType;
  using PointType = typename OutputFieldType::PointType;
  using SpacingType = typename OutputFieldType::SpacingType;
  using DirectionType = typename OutputFieldType::DirectionType;

  using RealType = typename VectorType::ComponentType;
  using RealImageType = Image<RealType, ImageDimension>;
  using InterpolatorType = VectorInterpolateImageFunction<InputFieldType, RealType>;
  using DefaultInterpolatorType = VectorLinearInterpolateImageFunction<InputFieldType, RealType>;

  /** Inputs and outputs exchanged between InvertDisplacementFieldImageFilter and a solver. */
  struct SolveContext
  {
    const DisplacementFieldType *  displacementField{ nullptr };
    InverseDisplacementFieldType * inverseDisplacementField{ nullptr };
    InterpolatorType *             interpolator{ nullptr };
    MultiThreaderBase *            multiThreader{ nullptr };
    ProcessObject *                processObject{ nullptr };
    unsigned int                   maximumNumberOfIterations{ 20 };
    RealType                       maxErrorToleranceThreshold{ RealType{} };
    RealType                       meanErrorToleranceThreshold{ RealType{} };
    bool                           enforceBoundaryCondition{ true };
    bool                           hasInitialEstimate{ false };

    // Outputs written by Solve():
    RealType     maxErrorNorm{ RealType{} };
    RealType     meanErrorNorm{ RealType{} };
    unsigned int iterationsUsed{ 0 };
  };

  /** Compute the inverse displacement field in context.inverseDisplacementField. */
  virtual void
  Solve(SolveContext & context) = 0;

protected:
  DisplacementFieldInversionSolverBase() = default;
  ~DisplacementFieldInversionSolverBase() override = default;

  /** Zero all boundary voxels of a displacement field over the given region. */
  static void
  EnforceZeroBoundaryCondition(InverseDisplacementFieldType * field, const RegionType & region)
  {
    const SizeType                                             size = region.GetSize();
    const IndexType                                            startIndex = region.GetIndex();
    const VectorType                                           zeroVector{};
    ImageRegionIteratorWithIndex<InverseDisplacementFieldType> it(field, region);
    for (it.GoToBegin(); !it.IsAtEnd(); ++it)
    {
      const IndexType index = it.GetIndex();
      for (unsigned int d = 0; d < ImageDimension; ++d)
      {
        if (index[d] == startIndex[d] || index[d] == startIndex[d] + static_cast<IndexValueType>(size[d]) - 1)
        {
          it.Set(zeroVector);
          break;
        }
      }
    }
  }

  /** Convert a physical-space displacement/residual vector into image-axis voxel units. */
  static VectorType
  ComputeVoxelVector(const VectorType &    physicalVector,
                     const DirectionType & inverseDirection,
                     const VectorType &    inverseSpacing)
  {
    VectorType voxelVector;
    for (unsigned int d = 0; d < ImageDimension; ++d)
    {
      RealType localComponent{};
      for (unsigned int j = 0; j < ImageDimension; ++j)
      {
        localComponent += static_cast<RealType>(inverseDirection(d, j)) * physicalVector[j];
      }
      voxelVector[d] = localComponent * inverseSpacing[d];
    }
    return voxelVector;
  }
};

} // end namespace itk

#endif
