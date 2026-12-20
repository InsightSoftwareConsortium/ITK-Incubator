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
#ifndef itkFixedPointDisplacementFieldInversionSolver_h
#define itkFixedPointDisplacementFieldInversionSolver_h

#include "itkDisplacementFieldInversionSolverBase.h"
#include <mutex>

namespace itk
{

/**
 * \class FixedPointDisplacementFieldInversionSolver
 * \brief Default fixed-point displacement-field inversion solver.
 *
 * Preserves the legacy InvertDisplacementFieldImageFilter update rule:
 * fixed relaxation (0.75 on iteration 1, 0.5 thereafter), step clamping
 * scaled by the global maximum residual norm, and stopping when either
 * mean or max error norm falls below its tolerance.
 *
 * \par References
 * - Christensen, G. E., & Johnson, H. J. (2001).
 *   Consistent image registration.
 *   *IEEE Transactions on Medical Imaging*, 20(7), 568–582.\cite christensen2001
 *
 * \ingroup ITKDisplacementField
 */
template <typename TInputImage, typename TOutputImage = TInputImage>
class ITK_TEMPLATE_EXPORT FixedPointDisplacementFieldInversionSolver
  : public DisplacementFieldInversionSolverBase<TInputImage, TOutputImage>
{
public:
  ITK_DISALLOW_COPY_AND_MOVE(FixedPointDisplacementFieldInversionSolver);

  using Self = FixedPointDisplacementFieldInversionSolver;
  using Superclass = DisplacementFieldInversionSolverBase<TInputImage, TOutputImage>;
  using Pointer = SmartPointer<Self>;
  using ConstPointer = SmartPointer<const Self>;

  itkNewMacro(Self);
  itkOverrideGetNameOfClassMacro(FixedPointDisplacementFieldInversionSolver);

  static constexpr unsigned int ImageDimension = Superclass::ImageDimension;

  using DisplacementFieldType = typename Superclass::DisplacementFieldType;
  using InverseDisplacementFieldType = typename Superclass::InverseDisplacementFieldType;
  using VectorType = typename Superclass::VectorType;
  using RegionType = typename Superclass::RegionType;
  using IndexType = typename Superclass::IndexType;
  using SizeType = typename Superclass::SizeType;
  using SpacingType = typename Superclass::SpacingType;
  using RealType = typename Superclass::RealType;
  using RealImageType = typename Superclass::RealImageType;
  using SolveContext = typename Superclass::SolveContext;

  void
  Solve(SolveContext & context) override;

protected:
  FixedPointDisplacementFieldInversionSolver() = default;
  ~FixedPointDisplacementFieldInversionSolver() override = default;

private:
  std::mutex m_Mutex{};
};

} // end namespace itk

#ifndef ITK_MANUAL_INSTANTIATION
#  include "itkFixedPointDisplacementFieldInversionSolver.hxx"
#endif

#endif
