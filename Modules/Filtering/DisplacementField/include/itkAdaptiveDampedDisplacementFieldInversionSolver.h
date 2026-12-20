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
#ifndef itkAdaptiveDampedDisplacementFieldInversionSolver_h
#define itkAdaptiveDampedDisplacementFieldInversionSolver_h

#include "itkDisplacementFieldInversionSolverBase.h"
#include <mutex>

namespace itk
{

/**
 * \class AdaptiveDampedDisplacementFieldInversionSolver
 * \brief Fixed-point displacement-field inversion solver with per-voxel adaptive damping.
 *
 * Stabilizes fixed-point displacement-field inversion against spectral oscillation
 * and fold amplification:
 * - Maintains a per-voxel relaxation factor starting at InitialDamping, halving on
 *   sign-flip overshoot or residual growth (clamped to MinimumDamping), and recovering
 *   gently on monotone decay (clamped to MaximumDamping).
 * - Rolls back individual voxels only on oscillatory divergence (sign flip and growth),
 *   allowing transient growth on non-normal invertible shears.
 * - Caps per-iteration updates to MaximumStepInVoxels measured in image-axis coordinates
 *   using the inverse image direction and spacing.
 * - Stops only when both max and mean error norms meet their tolerances.
 *
 * \ingroup ITKDisplacementField
 */
template <typename TInputImage, typename TOutputImage = TInputImage>
class ITK_TEMPLATE_EXPORT AdaptiveDampedDisplacementFieldInversionSolver
  : public DisplacementFieldInversionSolverBase<TInputImage, TOutputImage>
{
public:
  ITK_DISALLOW_COPY_AND_MOVE(AdaptiveDampedDisplacementFieldInversionSolver);

  using Self = AdaptiveDampedDisplacementFieldInversionSolver;
  using Superclass = DisplacementFieldInversionSolverBase<TInputImage, TOutputImage>;
  using Pointer = SmartPointer<Self>;
  using ConstPointer = SmartPointer<const Self>;

  itkNewMacro(Self);
  itkOverrideGetNameOfClassMacro(AdaptiveDampedDisplacementFieldInversionSolver);

  static constexpr unsigned int ImageDimension = Superclass::ImageDimension;

  using DisplacementFieldType = typename Superclass::DisplacementFieldType;
  using InverseDisplacementFieldType = typename Superclass::InverseDisplacementFieldType;
  using VectorType = typename Superclass::VectorType;
  using RegionType = typename Superclass::RegionType;
  using IndexType = typename Superclass::IndexType;
  using SizeType = typename Superclass::SizeType;
  using SpacingType = typename Superclass::SpacingType;
  using DirectionType = typename Superclass::DirectionType;
  using RealType = typename Superclass::RealType;
  using RealImageType = typename Superclass::RealImageType;
  using SolveContext = typename Superclass::SolveContext;

  itkSetMacro(InitialDamping, RealType);
  itkGetConstMacro(InitialDamping, RealType);

  itkSetMacro(MinimumDamping, RealType);
  itkGetConstMacro(MinimumDamping, RealType);

  itkSetMacro(MaximumDamping, RealType);
  itkGetConstMacro(MaximumDamping, RealType);

  itkSetMacro(MaximumStepInVoxels, RealType);
  itkGetConstMacro(MaximumStepInVoxels, RealType);

  void
  Solve(SolveContext & context) override;

protected:
  AdaptiveDampedDisplacementFieldInversionSolver() = default;
  ~AdaptiveDampedDisplacementFieldInversionSolver() override = default;

  void
  PrintSelf(std::ostream & os, Indent indent) const override;

private:
  RealType   m_InitialDamping{ static_cast<RealType>(0.5) };
  RealType   m_MinimumDamping{ static_cast<RealType>(1.0 / 64.0) };
  RealType   m_MaximumDamping{ static_cast<RealType>(0.5) };
  RealType   m_MaximumStepInVoxels{ static_cast<RealType>(0.5) };
  std::mutex m_Mutex{};
};

} // end namespace itk

#ifndef ITK_MANUAL_INSTANTIATION
#  include "itkAdaptiveDampedDisplacementFieldInversionSolver.hxx"
#endif

#endif
