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
#ifndef itkLevenbergMarquardtDisplacementFieldInversionSolver_h
#define itkLevenbergMarquardtDisplacementFieldInversionSolver_h

#include "itkDisplacementFieldInversionSolverBase.h"
#include <mutex>

namespace itk
{

/**
 * \class LevenbergMarquardtDisplacementFieldInversionSolver
 * \brief Per-voxel damped Newton-Raphson / Levenberg-Marquardt displacement-field inversion solver.
 *
 * Solves \f$\mathbf{F}(\mathbf{v}) = \mathbf{v} + \mathbf{u}(\mathbf{y} + \mathbf{v}) = \mathbf{0}\f$
 * independently at each voxel in a single multithreaded pass without allocating extra
 * full-volume scratch images. At each voxel iteration, the local transformation Jacobian
 * \f$J_f = I + J_u(\mathbf{y} + \mathbf{v})\f$ is used to compute a Levenberg-Marquardt step
 * \f$(J_f^T J_f + \lambda I)\,\Delta\mathbf{v} = -J_f^T \mathbf{r}\f$, clamped in image-axis
 * voxel units and accepted only when the residual norm strictly decreases.
 *
 * \par Key properties
 * - Converged voxels exit immediately (warm-started fields finish most voxels in 0–1 steps).
 * - Uses analytic multilinear derivatives when the interpolator is
 *   VectorLinearInterpolateImageFunction, falling back to central finite differences
 *   for arbitrary custom interpolators.
 * - Strictly monotone residual norm at every voxel; singular or folded Jacobians increase
 *   \f$\lambda\f$ smoothly rather than diverging or jumping across fold branches.
 *
 * \par References
 * - Vercauteren, T., De Gersem, W., Olteanu, L. A., Madani, I., Duprez, F., Berwouts, D.,
 *   Speleers, B., & De Neve, W. (2013). Deformation field validation and inversion applied
 *   to adaptive radiation therapy. *Physics in Medicine and Biology*, 58(15), 5269–5286.
 *   doi:10.1088/0031-9155/58/15/5269
 * - Li, M., Wittek, A., & Miller, K. (2014). Efficient inverse isoparametric mapping
 *   algorithm for whole-body computed tomography registration using deformations predicted
 *   by nonlinear finite element modeling. *Journal of Biomechanical Engineering*, 136(8),
 *   084503. doi:10.1115/1.4027667
 *
 * \ingroup ITKDisplacementField
 */
template <typename TInputImage, typename TOutputImage = TInputImage>
class ITK_TEMPLATE_EXPORT LevenbergMarquardtDisplacementFieldInversionSolver
  : public DisplacementFieldInversionSolverBase<TInputImage, TOutputImage>
{
public:
  ITK_DISALLOW_COPY_AND_MOVE(LevenbergMarquardtDisplacementFieldInversionSolver);

  using Self = LevenbergMarquardtDisplacementFieldInversionSolver;
  using Superclass = DisplacementFieldInversionSolverBase<TInputImage, TOutputImage>;
  using Pointer = SmartPointer<Self>;
  using ConstPointer = SmartPointer<const Self>;

  itkNewMacro(Self);
  itkOverrideGetNameOfClassMacro(LevenbergMarquardtDisplacementFieldInversionSolver);

  static constexpr unsigned int ImageDimension = Superclass::ImageDimension;

  using DisplacementFieldType = typename Superclass::DisplacementFieldType;
  using InverseDisplacementFieldType = typename Superclass::InverseDisplacementFieldType;
  using VectorType = typename Superclass::VectorType;
  using RegionType = typename Superclass::RegionType;
  using IndexType = typename Superclass::IndexType;
  using SizeType = typename Superclass::SizeType;
  using PointType = typename Superclass::PointType;
  using SpacingType = typename Superclass::SpacingType;
  using DirectionType = typename Superclass::DirectionType;
  using RealType = typename Superclass::RealType;
  using InterpolatorType = typename Superclass::InterpolatorType;
  using DefaultInterpolatorType = typename Superclass::DefaultInterpolatorType;
  using SolveContext = typename Superclass::SolveContext;

  itkSetMacro(InitialDamping, double);
  itkGetConstMacro(InitialDamping, double);

  itkSetMacro(MinimumDamping, double);
  itkGetConstMacro(MinimumDamping, double);

  itkSetMacro(MaximumDamping, double);
  itkGetConstMacro(MaximumDamping, double);

  itkSetMacro(MaximumStepInVoxels, RealType);
  itkGetConstMacro(MaximumStepInVoxels, RealType);

  itkSetMacro(FiniteDifferenceStepInVoxels, double);
  itkGetConstMacro(FiniteDifferenceStepInVoxels, double);

  void
  Solve(SolveContext & context) override;

protected:
  LevenbergMarquardtDisplacementFieldInversionSolver() = default;
  ~LevenbergMarquardtDisplacementFieldInversionSolver() override = default;

  void
  PrintSelf(std::ostream & os, Indent indent) const override;

private:
  double     m_InitialDamping{ 1e-4 };
  double     m_MinimumDamping{ 1e-8 };
  double     m_MaximumDamping{ 1e4 };
  RealType   m_MaximumStepInVoxels{ static_cast<RealType>(0.5) };
  double     m_FiniteDifferenceStepInVoxels{ 0.5 };
  std::mutex m_Mutex{};
};

} // end namespace itk

#ifndef ITK_MANUAL_INSTANTIATION
#  include "itkLevenbergMarquardtDisplacementFieldInversionSolver.hxx"
#endif

#endif
