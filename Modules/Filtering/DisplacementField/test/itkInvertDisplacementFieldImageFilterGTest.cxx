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

#include "itkAdaptiveDampedDisplacementFieldInversionSolver.h"
#include "itkComposeDisplacementFieldsImageFilter.h"
#include "itkFixedPointDisplacementFieldInversionSolver.h"
#include "itkGTest.h"
#include "itkImageRegionConstIterator.h"
#include "itkImageRegionIterator.h"
#include "itkImageRegionIteratorWithIndex.h"
#include "itkInvertDisplacementFieldImageFilter.h"
#include "itkLevenbergMarquardtDisplacementFieldInversionSolver.h"
#include "itkVectorNearestNeighborInterpolateImageFunction.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace
{
constexpr unsigned int Dimension = 3;
using FieldType = itk::Image<itk::Vector<double, Dimension>, Dimension>;
using FloatFieldType = itk::Image<itk::Vector<float, Dimension>, Dimension>;
using Field2DType = itk::Image<itk::Vector<double, 2>, 2>;

enum class SolverKind
{
  FixedPoint,
  AdaptiveDamped,
  LevenbergMarquardt,
};

template <typename TField>
typename itk::DisplacementFieldInversionSolverBase<TField>::Pointer
CreateSolver(SolverKind kind)
{
  switch (kind)
  {
    case SolverKind::FixedPoint:
      return itk::FixedPointDisplacementFieldInversionSolver<TField>::New();
    case SolverKind::AdaptiveDamped:
      return itk::AdaptiveDampedDisplacementFieldInversionSolver<TField>::New();
    case SolverKind::LevenbergMarquardt:
      return itk::LevenbergMarquardtDisplacementFieldInversionSolver<TField>::New();
  }
  return nullptr;
}

// A smooth field large enough that the inversion runs for several iterations.
template <typename TField = FieldType>
typename TField::Pointer
MakeField()
{
  using ValueType = typename TField::PixelType::ValueType;
  auto field = TField::New();
  field->SetRegions(TField::SizeType::Filled(16));
  field->Allocate();
  for (itk::ImageRegionIteratorWithIndex<TField> it(field, field->GetLargestPossibleRegion()); !it.IsAtEnd(); ++it)
  {
    const typename TField::IndexType & index = it.GetIndex();
    typename TField::PixelType         v;
    v[0] = static_cast<ValueType>(1.5 * std::sin(0.4 * index[0] + 0.2 * index[1]));
    v[1] = static_cast<ValueType>(-1.0 * std::cos(0.3 * index[1]) * std::sin(0.25 * index[2]));
    v[2] = static_cast<ValueType>(0.8 * std::sin(0.35 * index[2] - 0.1 * index[0]));
    it.Set(v);
  }
  return field;
}

template <typename TField>
typename itk::InvertDisplacementFieldImageFilter<TField>::Pointer
MakeInverter(const TField * field, SolverKind kind = SolverKind::FixedPoint)
{
  auto inverter = itk::InvertDisplacementFieldImageFilter<TField>::New();
  inverter->SetInput(field);
  inverter->SetMaximumNumberOfIterations(10);
  inverter->SetMeanErrorToleranceThreshold(0.0);
  inverter->SetMaxErrorToleranceThreshold(0.0);
  inverter->SetSolver(CreateSolver<TField>(kind));
  return inverter;
}

template <typename TField>
void
ExpectSameField(const TField * expected, const TField * actual)
{
  ASSERT_EQ(expected->GetBufferedRegion(), actual->GetBufferedRegion());
  itk::ImageRegionConstIterator<TField> itE(expected, expected->GetBufferedRegion());
  itk::ImageRegionConstIterator<TField> itA(actual, actual->GetBufferedRegion());
  for (; !itE.IsAtEnd(); ++itE, ++itA)
  {
    ASSERT_EQ(itE.Get(), itA.Get()) << "at " << itE.ComputeIndex();
  }
}

// Largest displacement norm away from the border.
template <typename TField>
double
MaximumInteriorNorm(const TField * field)
{
  typename TField::RegionType interior = field->GetLargestPossibleRegion();
  interior.ShrinkByRadius(4);
  double maximum = 0.0;
  for (itk::ImageRegionConstIterator<TField> it(field, interior); !it.IsAtEnd(); ++it)
  {
    maximum = std::max(maximum, static_cast<double>(it.Get().GetNorm()));
  }
  return maximum;
}

// Largest displacement left after applying the inverse and then the field, away from the border.
template <typename TField>
double
MaximumInteriorCompositionError(const TField * field, const TField * inverse)
{
  auto composer = itk::ComposeDisplacementFieldsImageFilter<TField>::New();
  composer->SetDisplacementField(field);
  composer->SetWarpingField(inverse);
  composer->Update();
  return MaximumInteriorNorm(composer->GetOutput());
}

double
MinimumCentralDifferenceJacobianDeterminant(const FieldType * field)
{
  const auto region = field->GetLargestPossibleRegion();
  const auto size = region.GetSize();
  const auto start = region.GetIndex();
  double     minDet = std::numeric_limits<double>::max();
  for (itk::IndexValueType z = start[2] + 1; z < start[2] + static_cast<itk::IndexValueType>(size[2]) - 1; ++z)
  {
    for (itk::IndexValueType y = start[1] + 1; y < start[1] + static_cast<itk::IndexValueType>(size[1]) - 1; ++y)
    {
      for (itk::IndexValueType x = start[0] + 1; x < start[0] + static_cast<itk::IndexValueType>(size[0]) - 1; ++x)
      {
        const auto   dx = (field->GetPixel({ { x + 1, y, z } }) - field->GetPixel({ { x - 1, y, z } })) * 0.5;
        const auto   dy = (field->GetPixel({ { x, y + 1, z } }) - field->GetPixel({ { x, y - 1, z } })) * 0.5;
        const auto   dz = (field->GetPixel({ { x, y, z + 1 } }) - field->GetPixel({ { x, y, z - 1 } })) * 0.5;
        const double j00 = 1.0 + dx[0];
        const double j01 = dy[0];
        const double j02 = dz[0];
        const double j10 = dx[1];
        const double j11 = 1.0 + dy[1];
        const double j12 = dz[1];
        const double j20 = dx[2];
        const double j21 = dy[2];
        const double j22 = 1.0 + dz[2];
        const double det =
          j00 * (j11 * j22 - j12 * j21) - j01 * (j10 * j22 - j12 * j20) + j02 * (j10 * j21 - j11 * j20);
        minDet = std::min(minDet, det);
      }
    }
  }
  return minDet;
}

class GlobalReleaseDataFlagGuard
{
public:
  GlobalReleaseDataFlagGuard()
    : m_Previous(itk::DataObject::GetGlobalReleaseDataFlag())
  {
    itk::DataObject::SetGlobalReleaseDataFlag(true);
  }
  ~GlobalReleaseDataFlagGuard() { itk::DataObject::SetGlobalReleaseDataFlag(m_Previous); }

private:
  bool m_Previous;
};

class InvertDisplacementFieldSolverTest : public ::testing::TestWithParam<SolverKind>
{};

class InvertDisplacementFieldStabilizedSolverTest : public ::testing::TestWithParam<SolverKind>
{};

std::string
SolverKindName(const ::testing::TestParamInfo<SolverKind> & info)
{
  switch (info.param)
  {
    case SolverKind::FixedPoint:
      return "FixedPoint";
    case SolverKind::AdaptiveDamped:
      return "AdaptiveDamped";
    case SolverKind::LevenbergMarquardt:
      return "LevenbergMarquardt";
  }
  return "Unknown";
}
} // namespace

// Default solver matches an explicitly configured FixedPoint solver, and nullptr falls back to default.
TEST(InvertDisplacementFieldImageFilter, DefaultAndNullSolverUseFixedPoint)
{
  const auto field = MakeField();

  auto defaultInverter = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  defaultInverter->SetInput(field);
  defaultInverter->SetMaximumNumberOfIterations(10);
  defaultInverter->SetMeanErrorToleranceThreshold(0.0);
  defaultInverter->SetMaxErrorToleranceThreshold(0.0);
  defaultInverter->Update();

  auto explicitInverter = MakeInverter(field.GetPointer(), SolverKind::FixedPoint);
  explicitInverter->Update();
  ASSERT_NO_FATAL_FAILURE(ExpectSameField(defaultInverter->GetOutput(), explicitInverter->GetOutput()));

  auto nullSolverInverter = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  nullSolverInverter->SetInput(field);
  nullSolverInverter->SetMaximumNumberOfIterations(10);
  nullSolverInverter->SetMeanErrorToleranceThreshold(0.0);
  nullSolverInverter->SetMaxErrorToleranceThreshold(0.0);
  nullSolverInverter->SetSolver(nullptr);
  nullSolverInverter->Update();
  ASSERT_NO_FATAL_FAILURE(ExpectSameField(defaultInverter->GetOutput(), nullSolverInverter->GetOutput()));
}

// Exercise solver setters, getters, RTTI names, and PrintSelf.
TEST(InvertDisplacementFieldImageFilter, SolverObjectMethodsAndPrintSelf)
{
  auto fixedPoint = itk::FixedPointDisplacementFieldInversionSolver<FieldType>::New();
  EXPECT_STREQ(fixedPoint->GetNameOfClass(), "FixedPointDisplacementFieldInversionSolver");
  std::ostringstream ossFp;
  fixedPoint->Print(ossFp);
  EXPECT_FALSE(ossFp.str().empty());

  auto adaptive = itk::AdaptiveDampedDisplacementFieldInversionSolver<FieldType>::New();
  EXPECT_STREQ(adaptive->GetNameOfClass(), "AdaptiveDampedDisplacementFieldInversionSolver");
  adaptive->SetInitialDamping(0.4);
  EXPECT_DOUBLE_EQ(adaptive->GetInitialDamping(), 0.4);
  adaptive->SetMinimumDamping(0.02);
  EXPECT_DOUBLE_EQ(adaptive->GetMinimumDamping(), 0.02);
  adaptive->SetMaximumDamping(0.6);
  EXPECT_DOUBLE_EQ(adaptive->GetMaximumDamping(), 0.6);
  adaptive->SetMaximumStepInVoxels(0.75);
  EXPECT_DOUBLE_EQ(adaptive->GetMaximumStepInVoxels(), 0.75);
  std::ostringstream ossAd;
  adaptive->Print(ossAd);
  EXPECT_NE(ossAd.str().find("MaximumStepInVoxels"), std::string::npos);

  auto lm = itk::LevenbergMarquardtDisplacementFieldInversionSolver<FieldType>::New();
  EXPECT_STREQ(lm->GetNameOfClass(), "LevenbergMarquardtDisplacementFieldInversionSolver");
  lm->SetInitialDamping(1e-3);
  EXPECT_DOUBLE_EQ(lm->GetInitialDamping(), 1e-3);
  lm->SetMinimumDamping(1e-7);
  EXPECT_DOUBLE_EQ(lm->GetMinimumDamping(), 1e-7);
  lm->SetMaximumDamping(1e3);
  EXPECT_DOUBLE_EQ(lm->GetMaximumDamping(), 1e3);
  lm->SetMaximumStepInVoxels(0.75);
  EXPECT_DOUBLE_EQ(lm->GetMaximumStepInVoxels(), 0.75);
  lm->SetFiniteDifferenceStepInVoxels(0.25);
  EXPECT_DOUBLE_EQ(lm->GetFiniteDifferenceStepInVoxels(), 0.25);
  std::ostringstream ossLm;
  lm->Print(ossLm);
  EXPECT_NE(ossLm.str().find("FiniteDifferenceStepInVoxels"), std::string::npos);
}

// Applying the inverse and then the field leaves almost no displacement, away from the border.
TEST_P(InvertDisplacementFieldSolverTest, InverseUndoesTheField)
{
  const auto field = MakeField();
  auto       inverter = MakeInverter(field.GetPointer(), GetParam());
  inverter->Update();

  const double residual = MaximumInteriorCompositionError(field.GetPointer(), inverter->GetOutput());
  EXPECT_LT(residual, 0.05 * MaximumInteriorNorm(field.GetPointer())) << "residual " << residual;
}

// With GlobalReleaseDataFlag on, every solver produces the identical inverse.
TEST_P(InvertDisplacementFieldSolverTest, GlobalReleaseDataFlagGivesTheSameInverse)
{
  const auto field = MakeField();
  auto       reference = MakeInverter(field.GetPointer(), GetParam());
  reference->Update();

  // A separate input, because the flag also releases the input after released->Update().
  const auto                       releasedField = MakeField();
  const GlobalReleaseDataFlagGuard releaseData;
  auto                             released = MakeInverter(releasedField.GetPointer(), GetParam());
  released->Update();

  ASSERT_NO_FATAL_FAILURE(ExpectSameField(reference->GetOutput(), released->GetOutput()));
}

// A second Update() of the same filter, after its input changes, runs the inversion again from the start.
TEST_P(InvertDisplacementFieldSolverTest, RepeatedUpdateGivesTheSameInverse)
{
  const auto field = MakeField();
  auto       inverter = MakeInverter(field.GetPointer(), GetParam());
  inverter->Update();
  for (itk::ImageRegionIteratorWithIndex<FieldType> it(field, field->GetBufferedRegion()); !it.IsAtEnd(); ++it)
  {
    it.Set(it.Get() * 0.5);
  }
  field->Modified();
  inverter->Update();

  auto fresh = MakeInverter(field.GetPointer(), GetParam());
  fresh->Update();

  ASSERT_NO_FATAL_FAILURE(ExpectSameField(fresh->GetOutput(), inverter->GetOutput()));
}

// Initial estimate, float, no boundary condition: estimate left unchanged, inverse correct, release flag agrees.
TEST_P(InvertDisplacementFieldSolverTest, InitialEstimateInFloat)
{
  const SolverKind kind = GetParam();
  const auto       makeEstimate = [](const FloatFieldType * field) {
    auto estimate = FloatFieldType::New();
    estimate->CopyInformation(field);
    estimate->SetRegions(field->GetLargestPossibleRegion());
    estimate->Allocate();
    itk::ImageRegionConstIterator<FloatFieldType> itF(field, field->GetLargestPossibleRegion());
    itk::ImageRegionIterator<FloatFieldType>      itE(estimate, estimate->GetLargestPossibleRegion());
    for (; !itF.IsAtEnd(); ++itF, ++itE)
    {
      itE.Set(itF.Get() * -0.5f);
    }
    return estimate;
  };
  const auto run = [kind](const FloatFieldType * field, FloatFieldType * estimate) {
    auto inverter = MakeInverter(field, kind);
    inverter->SetInverseFieldInitialEstimate(estimate);
    inverter->SetEnforceBoundaryCondition(false);
    inverter->Update();
    return inverter;
  };

  const auto field = MakeField<FloatFieldType>();
  const auto estimate = makeEstimate(field.GetPointer());
  const auto inverter = run(field.GetPointer(), estimate.GetPointer());
  ASSERT_NO_FATAL_FAILURE(ExpectSameField(makeEstimate(field.GetPointer()).GetPointer(), estimate.GetPointer()));
  const double residual = MaximumInteriorCompositionError(field.GetPointer(), inverter->GetOutput());
  EXPECT_LT(residual, 0.05 * MaximumInteriorNorm(field.GetPointer())) << "residual " << residual;

  const auto                       releasedField = MakeField<FloatFieldType>();
  const auto                       releasedEstimate = makeEstimate(releasedField.GetPointer());
  const GlobalReleaseDataFlagGuard releaseData;
  const auto                       released = run(releasedField.GetPointer(), releasedEstimate.GetPointer());
  ASSERT_NO_FATAL_FAILURE(ExpectSameField(inverter->GetOutput(), released->GetOutput()));
}

// Custom interpolators are respected and left bound to the forward displacement field.
TEST_P(InvertDisplacementFieldSolverTest, UsesConfiguredInterpolator)
{
  const SolverKind kind = GetParam();
  const auto       field = MakeField();

  auto linearInverter = MakeInverter(field.GetPointer(), kind);
  linearInverter->Update();

  auto nullInverter = MakeInverter(field.GetPointer(), kind);
  nullInverter->SetInterpolator(nullptr);
  nullInverter->Update();
  ASSERT_NO_FATAL_FAILURE(ExpectSameField(linearInverter->GetOutput(), nullInverter->GetOutput()));

  using NearestInterpolatorType = itk::VectorNearestNeighborInterpolateImageFunction<FieldType, double>;
  auto nnInterpolator = NearestInterpolatorType::New();
  auto nnInverter = MakeInverter(field.GetPointer(), kind);
  nnInverter->SetInterpolator(nnInterpolator);
  nnInverter->Update();

  EXPECT_EQ(nnInverter->GetInterpolator()->GetInputImage(), field.GetPointer());

  double                                   maxDiff = 0.0;
  itk::ImageRegionConstIterator<FieldType> itL(linearInverter->GetOutput(),
                                               linearInverter->GetOutput()->GetBufferedRegion());
  itk::ImageRegionConstIterator<FieldType> itN(nnInverter->GetOutput(), nnInverter->GetOutput()->GetBufferedRegion());
  for (; !itL.IsAtEnd(); ++itL, ++itN)
  {
    maxDiff = std::max(maxDiff, static_cast<double>((itL.Get() - itN.Get()).GetNorm()));
  }
  EXPECT_GT(maxDiff, 1e-2);
}

// Boundary clamping zeroes both lower and upper faces even when the region starts at a non-zero index.
TEST_P(InvertDisplacementFieldSolverTest, EnforcesBoundaryConditionWithNonZeroStartIndex)
{
  FieldType::RegionType region;
  region.SetIndex(FieldType::IndexType{ { 5, 6, 7 } });
  region.SetSize(FieldType::SizeType{ { 12, 12, 12 } });

  auto field = FieldType::New();
  field->SetRegions(region);
  field->Allocate();
  for (itk::ImageRegionIteratorWithIndex<FieldType> it(field, region); !it.IsAtEnd(); ++it)
  {
    FieldType::PixelType v{};
    v[0] = 0.5;
    v[1] = -0.3;
    v[2] = 0.2;
    it.Set(v);
  }

  auto inverter = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  inverter->SetInput(field);
  inverter->SetMaximumNumberOfIterations(10);
  inverter->SetEnforceBoundaryCondition(true);
  inverter->SetSolver(CreateSolver<FieldType>(GetParam()));
  inverter->Update();

  const FieldType * out = inverter->GetOutput();
  const auto        startIndex = region.GetIndex();
  const auto        upperIndex = region.GetUpperIndex();

  for (itk::ImageRegionConstIteratorWithIndex<FieldType> it(out, region); !it.IsAtEnd(); ++it)
  {
    const auto & idx = it.GetIndex();
    bool         onBoundary = false;
    for (unsigned int d = 0; d < Dimension; ++d)
    {
      if (idx[d] == startIndex[d] || idx[d] == upperIndex[d])
      {
        onBoundary = true;
        break;
      }
    }
    if (onBoundary)
    {
      EXPECT_EQ(it.Get(), FieldType::PixelType{}) << "boundary voxel " << idx;
    }
  }

  // Interior voxel adjacent to the lower boundary remains nonzero.
  const FieldType::IndexType interiorIdx{ { 6, 11, 12 } };
  EXPECT_GT(out->GetPixel(interiorIdx).GetNorm(), 0.1);
}

// Stabilized solvers meet BOTH max and mean tolerances rather than exiting early on a localized bump.
TEST_P(InvertDisplacementFieldStabilizedSolverTest, StopsOnlyWhenBothMaxAndMeanBelowTolerance)
{
  auto field = FieldType::New();
  field->SetRegions(FieldType::SizeType::Filled(32));
  field->AllocateInitialized();

  for (itk::ImageRegionIteratorWithIndex<FieldType> it(field, field->GetLargestPossibleRegion()); !it.IsAtEnd(); ++it)
  {
    const auto &         idx = it.GetIndex();
    const double         dx = static_cast<double>(idx[0]) - 16.0;
    const double         dy = static_cast<double>(idx[1]) - 16.0;
    const double         dz = static_cast<double>(idx[2]) - 16.0;
    const double         r2 = dx * dx + dy * dy + dz * dz;
    FieldType::PixelType v{};
    v[0] = 1.8 * std::exp(-r2 / 3.0);
    it.Set(v);
  }

  auto inverter = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  inverter->SetInput(field);
  inverter->SetMaximumNumberOfIterations(20);
  inverter->SetMaxErrorToleranceThreshold(0.1);
  inverter->SetMeanErrorToleranceThreshold(0.001);
  inverter->SetSolver(CreateSolver<FieldType>(GetParam()));
  inverter->Update();

  EXPECT_LE(inverter->GetMaxErrorNorm(), 0.1);
  EXPECT_LE(inverter->GetMeanErrorNorm(), 0.001);
}

// High-stretch diffeomorphism (J_f ~ 10): fixed-point with epsilon=0.5 diverges; stabilized solvers converge cleanly.
TEST_P(InvertDisplacementFieldStabilizedSolverTest, ConvergesOnHighStretchDiffeomorphism)
{
  constexpr itk::SizeValueType N = 32;
  constexpr double             center = 15.5;
  constexpr double             sigma = 0.9;
  constexpr double             amplitude = 9.0 * sigma;

  auto field = FieldType::New();
  field->SetRegions(FieldType::SizeType::Filled(N));
  field->AllocateInitialized();

  auto initialEstimate = FieldType::New();
  initialEstimate->SetRegions(FieldType::SizeType::Filled(N));
  initialEstimate->AllocateInitialized();

  const auto smoothWindow = [&](double coord) {
    const double t = (coord - center) / 10.0;
    return std::exp(-t * t);
  };

  for (itk::ImageRegionIteratorWithIndex<FieldType> it(field, field->GetLargestPossibleRegion()); !it.IsAtEnd(); ++it)
  {
    const auto & idx = it.GetIndex();
    const double x = static_cast<double>(idx[0]);
    const double y = static_cast<double>(idx[1]);
    const double z = static_cast<double>(idx[2]);
    if (idx[0] == 0 || idx[0] == static_cast<itk::IndexValueType>(N - 1) || idx[1] == 0 ||
        idx[1] == static_cast<itk::IndexValueType>(N - 1) || idx[2] == 0 ||
        idx[2] == static_cast<itk::IndexValueType>(N - 1))
    {
      continue;
    }
    const double         wy = smoothWindow(y);
    const double         wz = smoothWindow(z);
    const double         wx = std::exp(-((x - center) * (x - center)) / 80.0);
    const double         ux = amplitude * std::tanh((x - center) / sigma) * wy * wz * wx;
    FieldType::PixelType v{};
    v[0] = ux;
    it.Set(v);

    // Solve y + v_x = x where x + u(x) = y by bisection, then perturb by 0.05 voxels.
    double lo = 1.0;
    double hi = static_cast<double>(N - 2);
    for (int iter = 0; iter < 50; ++iter)
    {
      const double mid = 0.5 * (lo + hi);
      const double fMid = mid + amplitude * std::tanh((mid - center) / sigma) * wy * wz *
                                  std::exp(-((mid - center) * (mid - center)) / 80.0);
      if (fMid < x)
      {
        lo = mid;
      }
      else
      {
        hi = mid;
      }
    }
    FieldType::PixelType inv{};
    inv[0] = (0.5 * (lo + hi) - x) + 0.05;
    initialEstimate->SetPixel(idx, inv);
  }

  ASSERT_GT(MinimumCentralDifferenceJacobianDeterminant(field.GetPointer()), 0.1);

  auto inverter = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  inverter->SetInput(field);
  inverter->SetInverseFieldInitialEstimate(initialEstimate);
  inverter->SetMaximumNumberOfIterations(20);
  inverter->SetMeanErrorToleranceThreshold(0.0);
  inverter->SetMaxErrorToleranceThreshold(0.0);
  inverter->SetSolver(CreateSolver<FieldType>(GetParam()));
  inverter->Update();

  EXPECT_LT(inverter->GetMaxErrorNorm(), 0.05);
  EXPECT_LT(MaximumInteriorCompositionError(field.GetPointer(), inverter->GetOutput()), 0.05);
  EXPECT_GT(MinimumCentralDifferenceJacobianDeterminant(inverter->GetOutput()), 0.05);

  const GlobalReleaseDataFlagGuard releaseData;
  auto                             released = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  released->SetInput(field);
  released->SetInverseFieldInitialEstimate(initialEstimate);
  released->SetMaximumNumberOfIterations(20);
  released->SetMeanErrorToleranceThreshold(0.0);
  released->SetMaxErrorToleranceThreshold(0.0);
  released->SetSolver(CreateSolver<FieldType>(GetParam()));
  released->Update();
  ASSERT_NO_FATAL_FAILURE(ExpectSameField(inverter->GetOutput(), released->GetOutput()));
}

// Boundary-wall fold stays bounded and diffeomorphic in the interior under stabilized solvers.
TEST_P(InvertDisplacementFieldStabilizedSolverTest, StaysBoundedOnBoundaryWallFold)
{
  constexpr itk::SizeValueType N = 32;
  constexpr double             center = 15.5;

  auto field = FieldType::New();
  field->SetRegions(FieldType::SizeType::Filled(N));
  field->AllocateInitialized();

  for (itk::ImageRegionIteratorWithIndex<FieldType> it(field, field->GetLargestPossibleRegion()); !it.IsAtEnd(); ++it)
  {
    const auto & idx = it.GetIndex();
    if (idx[0] > 0 && idx[0] + 1 < static_cast<itk::IndexValueType>(N) && idx[1] > 0 &&
        idx[1] + 1 < static_cast<itk::IndexValueType>(N) && idx[2] > 0 &&
        idx[2] + 1 < static_cast<itk::IndexValueType>(N))
    {
      const double         dy = (static_cast<double>(idx[1]) - center) / 10.0;
      const double         dz = (static_cast<double>(idx[2]) - center) / 10.0;
      FieldType::PixelType v{};
      v[0] = -2.2 * std::exp(-(dy * dy + dz * dz)) * std::exp(-static_cast<double>(idx[0] - 1) / 6.0);
      it.Set(v);
    }
  }

  auto inverter = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  inverter->SetInput(field);
  inverter->SetMaximumNumberOfIterations(20);
  inverter->SetMeanErrorToleranceThreshold(0.0);
  inverter->SetMaxErrorToleranceThreshold(0.0);
  inverter->SetSolver(CreateSolver<FieldType>(GetParam()));
  inverter->Update();

  EXPECT_LT(inverter->GetMaxErrorNorm(), 0.2);
  EXPECT_LT(MaximumInteriorCompositionError(field.GetPointer(), inverter->GetOutput()), 0.25);
  EXPECT_GT(MinimumCentralDifferenceJacobianDeterminant(inverter->GetOutput()), 0.0);
}

// Strong non-normal invertible shear (det J = 1, off-diagonal = 20) converges cleanly.
TEST_P(InvertDisplacementFieldStabilizedSolverTest, ConvergesOnStrongInvertibleShear)
{
  constexpr itk::SizeValueType N = 32;
  constexpr double             center = 15.0;

  auto field = Field2DType::New();
  field->SetRegions(Field2DType::SizeType::Filled(N));
  field->AllocateInitialized();

  for (itk::ImageRegionIteratorWithIndex<Field2DType> it(field, field->GetLargestPossibleRegion()); !it.IsAtEnd(); ++it)
  {
    const auto &           idx = it.GetIndex();
    Field2DType::PixelType v{};
    v[0] = 20.0 * (static_cast<double>(idx[1]) - center);
    v[1] = 0.1;
    it.Set(v);
  }

  auto inverter = itk::InvertDisplacementFieldImageFilter<Field2DType>::New();
  inverter->SetInput(field);
  inverter->SetMaximumNumberOfIterations(40);
  inverter->SetMeanErrorToleranceThreshold(0.0);
  inverter->SetMaxErrorToleranceThreshold(0.0);
  inverter->SetEnforceBoundaryCondition(false);
  inverter->SetSolver(CreateSolver<Field2DType>(GetParam()));
  inverter->Update();

  const Field2DType::IndexType probe{ { 15, 15 } };
  const auto                   inv = inverter->GetOutput()->GetPixel(probe);
  EXPECT_NEAR(inv[0], 2.0, 0.05);
  EXPECT_NEAR(inv[1], -0.1, 0.01);

  auto composer = itk::ComposeDisplacementFieldsImageFilter<Field2DType>::New();
  composer->SetDisplacementField(field);
  composer->SetWarpingField(inverter->GetOutput());
  composer->Update();
  EXPECT_LT(composer->GetOutput()->GetPixel(probe).GetNorm(), 0.05);
}

// Step clamping measures distance in image-axis voxel units even on rotated anisotropic grids.
TEST_P(InvertDisplacementFieldStabilizedSolverTest, ClampsVoxelStepOnRotatedAnisotropicImage)
{
  auto field = Field2DType::New();
  field->SetRegions(Field2DType::SizeType::Filled(16));

  Field2DType::SpacingType spacing;
  spacing[0] = 1.0;
  spacing[1] = 10.0;
  field->SetSpacing(spacing);

  // 90-degree rotation maps image axis 0 (spacing 1) to physical y, and image axis 1 (spacing 10) to physical -x.
  Field2DType::DirectionType direction;
  direction.SetIdentity();
  direction(0, 0) = 0.0;
  direction(0, 1) = -1.0;
  direction(1, 0) = 1.0;
  direction(1, 1) = 0.0;
  field->SetDirection(direction);
  field->Allocate();

  Field2DType::PixelType disp{};
  disp[0] = 0.0;
  disp[1] = 5.0; // 5 voxels along rotated image axis 0
  field->FillBuffer(disp);

  auto inverter = itk::InvertDisplacementFieldImageFilter<Field2DType>::New();
  inverter->SetInput(field);
  inverter->SetMaximumNumberOfIterations(1);
  inverter->SetMeanErrorToleranceThreshold(0.0);
  inverter->SetMaxErrorToleranceThreshold(0.0);
  inverter->SetEnforceBoundaryCondition(false);
  inverter->SetSolver(CreateSolver<Field2DType>(GetParam()));
  inverter->Update();

  const Field2DType::IndexType probe{ { 8, 8 } };
  const auto                   step = inverter->GetOutput()->GetPixel(probe);
  EXPECT_NEAR(step[0], 0.0, 1e-12);
  EXPECT_NEAR(std::abs(step[1]), 0.5, 1e-6);
}

// Non-zero boundary voxels in an already-converged initial estimate are zeroed when boundary clamping is enabled.
TEST_P(InvertDisplacementFieldStabilizedSolverTest, EnforcesBoundaryConditionOnEarlyExit)
{
  auto field = FieldType::New();
  field->SetRegions(FieldType::SizeType::Filled(8));
  field->AllocateInitialized();

  auto initialEstimate = FieldType::New();
  initialEstimate->SetRegions(field->GetLargestPossibleRegion());
  initialEstimate->Allocate();
  FieldType::PixelType tiny{};
  tiny.Fill(1e-4);
  initialEstimate->FillBuffer(tiny);

  auto inverter = itk::InvertDisplacementFieldImageFilter<FieldType>::New();
  inverter->SetInput(field);
  inverter->SetInverseFieldInitialEstimate(initialEstimate);
  inverter->SetEnforceBoundaryCondition(true);
  inverter->SetSolver(CreateSolver<FieldType>(GetParam()));
  inverter->Update();

  const auto * out = inverter->GetOutput();
  const auto   region = out->GetLargestPossibleRegion();
  const auto   start = region.GetIndex();
  const auto   upper = region.GetUpperIndex();
  for (itk::ImageRegionConstIteratorWithIndex<FieldType> it(out, region); !it.IsAtEnd(); ++it)
  {
    const auto & idx = it.GetIndex();
    if (idx[0] == start[0] || idx[0] == upper[0] || idx[1] == start[1] || idx[1] == upper[1] || idx[2] == start[2] ||
        idx[2] == upper[2])
    {
      EXPECT_EQ(it.Get(), FieldType::PixelType{}) << "boundary voxel " << idx;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(AllSolvers,
                         InvertDisplacementFieldSolverTest,
                         ::testing::Values(SolverKind::FixedPoint,
                                           SolverKind::AdaptiveDamped,
                                           SolverKind::LevenbergMarquardt),
                         SolverKindName);

INSTANTIATE_TEST_SUITE_P(StabilizedSolvers,
                         InvertDisplacementFieldStabilizedSolverTest,
                         ::testing::Values(SolverKind::AdaptiveDamped, SolverKind::LevenbergMarquardt),
                         SolverKindName);
