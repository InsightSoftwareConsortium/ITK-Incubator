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
#ifndef itkLevenbergMarquardtDisplacementFieldInversionSolver_hxx
#define itkLevenbergMarquardtDisplacementFieldInversionSolver_hxx

#include "itkContinuousIndex.h"
#include "itkImageRegionIteratorWithIndex.h"
#include "itkProgressTransformer.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace itk
{

template <typename TInputImage, typename TOutputImage>
void
LevenbergMarquardtDisplacementFieldInversionSolver<TInputImage, TOutputImage>::Solve(SolveContext & context)
{
  const DisplacementFieldType *  displacementField = context.displacementField;
  InverseDisplacementFieldType * inverseDisplacementField = context.inverseDisplacementField;

  const RegionType requestedRegion = inverseDisplacementField->GetRequestedRegion();
  const SizeType   reqSize = requestedRegion.GetSize();
  const IndexType  reqStart = requestedRegion.GetIndex();

  const RegionType bufferedRegion = displacementField->GetBufferedRegion();
  const SizeType   bufSize = bufferedRegion.GetSize();
  const IndexType  bufStart = bufferedRegion.GetIndex();
  const IndexType  bufUpper = bufferedRegion.GetUpperIndex();
  const VectorType zeroVector{};

  const DirectionType & invDir = inverseDisplacementField->GetInverseDirection();
  const DirectionType & outDir = inverseDisplacementField->GetDirection();
  const SpacingType     outSpacing = inverseDisplacementField->GetSpacing();
  VectorType            invSpacing;
  double                outPhysToVoxel[ImageDimension][ImageDimension];
  double                outVoxelToPhys[ImageDimension][ImageDimension];
  for (unsigned int d = 0; d < ImageDimension; ++d)
  {
    invSpacing[d] = static_cast<RealType>(1.0) / static_cast<RealType>(outSpacing[d]);
    const double invS = 1.0 / static_cast<double>(outSpacing[d]);
    const double s = static_cast<double>(outSpacing[d]);
    for (unsigned int j = 0; j < ImageDimension; ++j)
    {
      outPhysToVoxel[d][j] = static_cast<double>(invDir(d, j)) * invS;
      outVoxelToPhys[j][d] = static_cast<double>(outDir(j, d)) * s;
    }
  }

  // Physical-to-continuous-index derivative matrix M = diag(1 / s_fwd) * D_fwd^{-1}.
  const DirectionType & fwdInvDir = displacementField->GetInverseDirection();
  const SpacingType     fwdSpacing = displacementField->GetSpacing();
  double                physToIndex[ImageDimension][ImageDimension];
  for (unsigned int k = 0; k < ImageDimension; ++k)
  {
    const double invS = 1.0 / static_cast<double>(fwdSpacing[k]);
    for (unsigned int j = 0; j < ImageDimension; ++j)
    {
      physToIndex[k][j] = static_cast<double>(fwdInvDir(k, j)) * invS;
    }
  }

  const bool sameGrid = (displacementField->GetOrigin() == inverseDisplacementField->GetOrigin()) &&
                        (displacementField->GetSpacing() == inverseDisplacementField->GetSpacing()) &&
                        (displacementField->GetDirection() == inverseDisplacementField->GetDirection()) &&
                        bufferedRegion.IsInside(requestedRegion);

  const bool useLinearFastPath = (context.interpolator == nullptr) ||
                                 (dynamic_cast<const DefaultInterpolatorType *>(context.interpolator) != nullptr);
  if (context.interpolator != nullptr)
  {
    context.interpolator->SetInputImage(displacementField);
  }

  const auto *            fieldBuffer = displacementField->GetBufferPointer();
  const OffsetValueType * offsetTable = displacementField->GetOffsetTable();

  const RealType epsFloor =
    std::max(static_cast<RealType>(1e-12), static_cast<RealType>(16.0) * NumericTraits<RealType>::epsilon());
  RealType voxelTolerance = epsFloor;
  if (context.maxErrorToleranceThreshold > RealType{} && context.meanErrorToleranceThreshold > RealType{})
  {
    voxelTolerance = std::min(context.maxErrorToleranceThreshold, context.meanErrorToleranceThreshold);
  }

  constexpr unsigned int numCorners = 1u << ImageDimension;

  const auto toContinuousIndex = [&](const IndexType & index, const PointType & y, const VectorType & v) {
    ContinuousIndex<double, ImageDimension> cidx;
    if (sameGrid)
    {
      for (unsigned int d = 0; d < ImageDimension; ++d)
      {
        double dv = 0.0;
        for (unsigned int j = 0; j < ImageDimension; ++j)
        {
          dv += outPhysToVoxel[d][j] * static_cast<double>(v[j]);
        }
        cidx[d] = static_cast<double>(index[d]) + dv;
      }
    }
    else
    {
      PointType p;
      for (unsigned int d = 0; d < ImageDimension; ++d)
      {
        p[d] = y[d] + static_cast<typename PointType::ValueType>(v[d]);
      }
      cidx = displacementField->template TransformPhysicalPointToContinuousIndex<double>(p);
    }
    return cidx;
  };

  const auto evaluateLinearAtCIndex = [&](const ContinuousIndex<double, ImageDimension> & cidx,
                                          VectorType &                                    outValue) -> bool {
    IndexType       baseIndex;
    double          frac[ImageDimension];
    OffsetValueType axisStride[ImageDimension];

    for (unsigned int d = 0; d < ImageDimension; ++d)
    {
      const double lo = static_cast<double>(bufStart[d]);
      const double hi = static_cast<double>(bufUpper[d]);
      if (!(cidx[d] >= lo - 0.5 && cidx[d] < hi + 0.5))
      {
        outValue = zeroVector;
        return false;
      }
      const double clamped = std::clamp(cidx[d], lo, hi);
      if (bufSize[d] <= 1)
      {
        baseIndex[d] = bufStart[d];
        frac[d] = 0.0;
        axisStride[d] = 0;
      }
      else
      {
        auto b = static_cast<IndexValueType>(std::floor(clamped));
        if (b >= bufUpper[d])
        {
          b = bufUpper[d] - 1;
        }
        baseIndex[d] = b;
        frac[d] = clamped - static_cast<double>(b);
        axisStride[d] = offsetTable[d];
      }
    }

    const OffsetValueType baseOffset = displacementField->ComputeOffset(baseIndex);
    double                acc[ImageDimension]{};
    for (unsigned int m = 0; m < numCorners; ++m)
    {
      OffsetValueType offset = baseOffset;
      double          weight = 1.0;
      for (unsigned int d = 0; d < ImageDimension; ++d)
      {
        if ((m & (1u << d)) != 0u)
        {
          offset += axisStride[d];
          weight *= frac[d];
        }
        else
        {
          weight *= (1.0 - frac[d]);
        }
      }
      const VectorType & corner = fieldBuffer[offset];
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        acc[i] += weight * static_cast<double>(corner[i]);
      }
    }
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      outValue[i] = static_cast<RealType>(acc[i]);
    }
    return true;
  };

  const auto evaluateLinearWithJacobianAtCIndex = [&](const ContinuousIndex<double, ImageDimension> & cidx,
                                                      VectorType &                                    outValue,
                                                      double outJTilde[ImageDimension][ImageDimension]) -> bool {
    IndexType       baseIndex;
    double          frac[ImageDimension];
    OffsetValueType axisStride[ImageDimension];
    bool            hasExtent[ImageDimension];

    for (unsigned int d = 0; d < ImageDimension; ++d)
    {
      const double lo = static_cast<double>(bufStart[d]);
      const double hi = static_cast<double>(bufUpper[d]);
      if (!(cidx[d] >= lo - 0.5 && cidx[d] < hi + 0.5))
      {
        outValue = zeroVector;
        for (unsigned int i = 0; i < ImageDimension; ++i)
        {
          for (unsigned int j = 0; j < ImageDimension; ++j)
          {
            outJTilde[i][j] = (i == j) ? 1.0 : 0.0;
          }
        }
        return false;
      }
      const double clamped = std::clamp(cidx[d], lo, hi);
      if (bufSize[d] <= 1)
      {
        baseIndex[d] = bufStart[d];
        frac[d] = 0.0;
        axisStride[d] = 0;
        hasExtent[d] = false;
      }
      else
      {
        auto b = static_cast<IndexValueType>(std::floor(clamped));
        if (b >= bufUpper[d])
        {
          b = bufUpper[d] - 1;
        }
        baseIndex[d] = b;
        frac[d] = clamped - static_cast<double>(b);
        axisStride[d] = offsetTable[d];
        // VectorLinearInterpolateImageFunction clamps outside [lo, hi], so derivative along d is zero there.
        hasExtent[d] = (cidx[d] >= lo && cidx[d] <= hi);
      }
    }

    const OffsetValueType              baseOffset = displacementField->ComputeOffset(baseIndex);
    std::array<VectorType, numCorners> corners;
    double                             acc[ImageDimension]{};
    for (unsigned int m = 0; m < numCorners; ++m)
    {
      OffsetValueType offset = baseOffset;
      double          weight = 1.0;
      for (unsigned int d = 0; d < ImageDimension; ++d)
      {
        if ((m & (1u << d)) != 0u)
        {
          offset += axisStride[d];
          weight *= frac[d];
        }
        else
        {
          weight *= (1.0 - frac[d]);
        }
      }
      corners[m] = fieldBuffer[offset];
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        acc[i] += weight * static_cast<double>(corners[m][i]);
      }
    }
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      outValue[i] = static_cast<RealType>(acc[i]);
    }

    double juIdx[ImageDimension][ImageDimension]{};
    for (unsigned int k = 0; k < ImageDimension; ++k)
    {
      if (!hasExtent[k])
      {
        continue;
      }
      for (unsigned int m = 0; m < numCorners; ++m)
      {
        double weight = ((m & (1u << k)) != 0u) ? 1.0 : -1.0;
        for (unsigned int d = 0; d < ImageDimension; ++d)
        {
          if (d == k)
          {
            continue;
          }
          weight *= ((m & (1u << d)) != 0u) ? frac[d] : (1.0 - frac[d]);
        }
        for (unsigned int i = 0; i < ImageDimension; ++i)
        {
          juIdx[i][k] += weight * static_cast<double>(corners[m][i]);
        }
      }
    }

    if (sameGrid)
    {
      // J_tilde = W * (I + juIdx * W) * W^{-1} = I + W * juIdx.
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        for (unsigned int j = 0; j < ImageDimension; ++j)
        {
          double sum = (i == j) ? 1.0 : 0.0;
          for (unsigned int r = 0; r < ImageDimension; ++r)
          {
            sum += outPhysToVoxel[i][r] * juIdx[r][j];
          }
          outJTilde[i][j] = sum;
        }
      }
    }
    else
    {
      double jf[ImageDimension][ImageDimension];
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        for (unsigned int j = 0; j < ImageDimension; ++j)
        {
          double sum = (i == j) ? 1.0 : 0.0;
          for (unsigned int k = 0; k < ImageDimension; ++k)
          {
            sum += juIdx[i][k] * physToIndex[k][j];
          }
          jf[i][j] = sum;
        }
      }
      double wJf[ImageDimension][ImageDimension];
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        for (unsigned int j = 0; j < ImageDimension; ++j)
        {
          double sum = 0.0;
          for (unsigned int r = 0; r < ImageDimension; ++r)
          {
            sum += outPhysToVoxel[i][r] * jf[r][j];
          }
          wJf[i][j] = sum;
        }
      }
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        for (unsigned int j = 0; j < ImageDimension; ++j)
        {
          double sum = 0.0;
          for (unsigned int c = 0; c < ImageDimension; ++c)
          {
            sum += wJf[i][c] * outVoxelToPhys[c][j];
          }
          outJTilde[i][j] = sum;
        }
      }
    }
    return true;
  };

  const auto evaluateGeneral = [&](const PointType & point, VectorType & outValue) -> bool {
    if (!context.interpolator->IsInsideBuffer(point))
    {
      outValue = zeroVector;
      return false;
    }
    const auto evaluated = context.interpolator->Evaluate(point);
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      outValue[i] = static_cast<RealType>(evaluated[i]);
    }
    return true;
  };

  const auto evaluateGeneralWithJacobian =
    [&](const PointType & point, VectorType & outValue, double outJTilde[ImageDimension][ImageDimension]) -> bool {
    using ContIndexType = typename InterpolatorType::ContinuousIndexType;
    const ContIndexType cidx =
      displacementField->template TransformPhysicalPointToContinuousIndex<typename ContIndexType::ValueType>(point);
    if (!context.interpolator->IsInsideBuffer(cidx))
    {
      outValue = zeroVector;
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        for (unsigned int j = 0; j < ImageDimension; ++j)
        {
          outJTilde[i][j] = (i == j) ? 1.0 : 0.0;
        }
      }
      return false;
    }
    const auto centerEval = context.interpolator->EvaluateAtContinuousIndex(cidx);
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      outValue[i] = static_cast<RealType>(centerEval[i]);
    }

    double       juIdx[ImageDimension][ImageDimension]{};
    const double h = this->m_FiniteDifferenceStepInVoxels;
    for (unsigned int k = 0; k < ImageDimension; ++k)
    {
      const double lo = static_cast<double>(bufStart[k]);
      const double hi = static_cast<double>(bufUpper[k]);
      const double cp = std::min(static_cast<double>(cidx[k]) + h, hi);
      const double cm = std::max(static_cast<double>(cidx[k]) - h, lo);
      const double span = cp - cm;
      if (span <= 1e-12)
      {
        continue;
      }
      ContIndexType idxPlus = cidx;
      ContIndexType idxMinus = cidx;
      idxPlus[k] = static_cast<typename ContIndexType::ValueType>(cp);
      idxMinus[k] = static_cast<typename ContIndexType::ValueType>(cm);
      const auto valPlus = context.interpolator->EvaluateAtContinuousIndex(idxPlus);
      const auto valMinus = context.interpolator->EvaluateAtContinuousIndex(idxMinus);
      for (unsigned int i = 0; i < ImageDimension; ++i)
      {
        juIdx[i][k] = (static_cast<double>(valPlus[i]) - static_cast<double>(valMinus[i])) / span;
      }
    }

    double jf[ImageDimension][ImageDimension];
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      for (unsigned int j = 0; j < ImageDimension; ++j)
      {
        double sum = (i == j) ? 1.0 : 0.0;
        for (unsigned int k = 0; k < ImageDimension; ++k)
        {
          sum += juIdx[i][k] * physToIndex[k][j];
        }
        jf[i][j] = sum;
      }
    }
    double wJf[ImageDimension][ImageDimension];
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      for (unsigned int j = 0; j < ImageDimension; ++j)
      {
        double sum = 0.0;
        for (unsigned int r = 0; r < ImageDimension; ++r)
        {
          sum += outPhysToVoxel[i][r] * jf[r][j];
        }
        wJf[i][j] = sum;
      }
    }
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      for (unsigned int j = 0; j < ImageDimension; ++j)
      {
        double sum = 0.0;
        for (unsigned int c = 0; c < ImageDimension; ++c)
        {
          sum += wJf[i][c] * outVoxelToPhys[c][j];
        }
        outJTilde[i][j] = sum;
      }
    }
    return true;
  };

  // Solve symmetric positive-definite D x D system H * x = b via Cholesky factorization.
  const auto solveSPD = [](const double H[ImageDimension][ImageDimension],
                           const double b[ImageDimension],
                           double       x[ImageDimension]) -> bool {
    double L[ImageDimension][ImageDimension]{};
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      for (unsigned int j = 0; j <= i; ++j)
      {
        double sum = H[i][j];
        for (unsigned int k = 0; k < j; ++k)
        {
          sum -= L[i][k] * L[j][k];
        }
        if (i == j)
        {
          if (!(sum > 1e-30) || !std::isfinite(sum))
          {
            return false;
          }
          L[i][j] = std::sqrt(sum);
        }
        else
        {
          L[i][j] = sum / L[j][j];
        }
      }
    }
    double y[ImageDimension]{};
    for (unsigned int i = 0; i < ImageDimension; ++i)
    {
      double sum = b[i];
      for (unsigned int k = 0; k < i; ++k)
      {
        sum -= L[i][k] * y[k];
      }
      y[i] = sum / L[i][i];
    }
    for (int i = static_cast<int>(ImageDimension) - 1; i >= 0; --i)
    {
      double sum = y[i];
      for (unsigned int k = static_cast<unsigned int>(i) + 1; k < ImageDimension; ++k)
      {
        sum -= L[k][i] * x[k];
      }
      x[i] = sum / L[i][i];
      if (!std::isfinite(x[i]))
      {
        return false;
      }
    }
    return true;
  };

  double       totalSum = 0.0;
  RealType     globalMax = RealType{};
  unsigned int globalMaxIters = 0;

  ProgressTransformer pt(0.0f, 1.0f, context.processObject);
  context.multiThreader->template ParallelizeImageRegion<ImageDimension>(
    requestedRegion,
    [&](const RegionType & region) {
      ImageRegionIteratorWithIndex ItI(inverseDisplacementField, region);
      double                       localSum = 0.0;
      RealType                     localMax = RealType{};
      unsigned int                 localMaxIters = 0;

      for (ItI.GoToBegin(); !ItI.IsAtEnd(); ++ItI)
      {
        const IndexType index = ItI.GetIndex();
        if (context.enforceBoundaryCondition)
        {
          bool onBoundary = false;
          for (unsigned int d = 0; d < ImageDimension; ++d)
          {
            if (index[d] == reqStart[d] || index[d] == reqStart[d] + static_cast<IndexValueType>(reqSize[d]) - 1)
            {
              onBoundary = true;
              break;
            }
          }
          if (onBoundary)
          {
            ItI.Set(zeroVector);
            VectorType boundaryU;
            if (sameGrid && useLinearFastPath)
            {
              boundaryU = displacementField->GetPixel(index);
            }
            else
            {
              PointType yBnd;
              inverseDisplacementField->TransformIndexToPhysicalPoint(index, yBnd);
              if (useLinearFastPath)
              {
                evaluateLinearAtCIndex(toContinuousIndex(index, yBnd, zeroVector), boundaryU);
              }
              else
              {
                evaluateGeneral(yBnd, boundaryU);
              }
            }
            const RealType boundaryErr = Superclass::ComputeVoxelVector(boundaryU, invDir, invSpacing).GetNorm();
            localSum += static_cast<double>(boundaryErr);
            if (localMax < boundaryErr)
            {
              localMax = boundaryErr;
            }
            continue;
          }
        }

        VectorType v = ItI.Get();
        PointType  y{};
        if (!sameGrid || !useLinearFastPath)
        {
          inverseDisplacementField->TransformIndexToPhysicalPoint(index, y);
        }

        VectorType uVal;
        if (useLinearFastPath)
        {
          if (sameGrid && v == zeroVector)
          {
            uVal = displacementField->GetPixel(index);
          }
          else
          {
            evaluateLinearAtCIndex(toContinuousIndex(index, y, v), uVal);
          }
        }
        else
        {
          PointType p;
          for (unsigned int d = 0; d < ImageDimension; ++d)
          {
            p[d] = y[d] + static_cast<typename PointType::ValueType>(v[d]);
          }
          evaluateGeneral(p, uVal);
        }
        VectorType residual = v + uVal;
        VectorType rVoxel = Superclass::ComputeVoxelVector(residual, invDir, invSpacing);
        RealType   residualNorm = rVoxel.GetNorm();

        double       lambda = this->m_InitialDamping;
        double       jTilde[ImageDimension][ImageDimension]{};
        bool         needJacobian = true;
        unsigned int iter = 0;

        while (iter < context.maximumNumberOfIterations && residualNorm > voxelTolerance)
        {
          ++iter;
          if (needJacobian)
          {
            if (useLinearFastPath)
            {
              evaluateLinearWithJacobianAtCIndex(toContinuousIndex(index, y, v), uVal, jTilde);
            }
            else
            {
              PointType p;
              for (unsigned int d = 0; d < ImageDimension; ++d)
              {
                p[d] = y[d] + static_cast<typename PointType::ValueType>(v[d]);
              }
              evaluateGeneralWithJacobian(p, uVal, jTilde);
            }
            residual = v + uVal;
            rVoxel = Superclass::ComputeVoxelVector(residual, invDir, invSpacing);
            needJacobian = false;
          }

          double H[ImageDimension][ImageDimension]{};
          double rhs[ImageDimension]{};
          for (unsigned int i = 0; i < ImageDimension; ++i)
          {
            for (unsigned int j = 0; j < ImageDimension; ++j)
            {
              double sum = (i == j) ? lambda : 0.0;
              for (unsigned int r = 0; r < ImageDimension; ++r)
              {
                sum += jTilde[r][i] * jTilde[r][j];
              }
              H[i][j] = sum;
            }
            double gSum = 0.0;
            for (unsigned int r = 0; r < ImageDimension; ++r)
            {
              gSum -= jTilde[r][i] * static_cast<double>(rVoxel[r]);
            }
            rhs[i] = gSum;
          }

          double deltaVoxel[ImageDimension]{};
          if (!solveSPD(H, rhs, deltaVoxel))
          {
            lambda *= 8.0;
            if (lambda > this->m_MaximumDamping)
            {
              break;
            }
            continue;
          }

          double stepSq = 0.0;
          for (unsigned int d = 0; d < ImageDimension; ++d)
          {
            stepSq += deltaVoxel[d] * deltaVoxel[d];
          }
          const double stepInVoxels = std::sqrt(stepSq);
          const double maxStep = static_cast<double>(this->m_MaximumStepInVoxels);
          if (stepInVoxels > maxStep && stepInVoxels > 0.0)
          {
            const double scale = maxStep / stepInVoxels;
            for (unsigned int d = 0; d < ImageDimension; ++d)
            {
              deltaVoxel[d] *= scale;
            }
          }

          VectorType delta;
          for (unsigned int d = 0; d < ImageDimension; ++d)
          {
            double physComp = 0.0;
            for (unsigned int j = 0; j < ImageDimension; ++j)
            {
              physComp += outVoxelToPhys[d][j] * deltaVoxel[j];
            }
            delta[d] = static_cast<RealType>(physComp);
          }

          const VectorType vTrial = v + delta;
          VectorType       uTrial;
          if (useLinearFastPath)
          {
            evaluateLinearAtCIndex(toContinuousIndex(index, y, vTrial), uTrial);
          }
          else
          {
            PointType pTrial;
            for (unsigned int d = 0; d < ImageDimension; ++d)
            {
              pTrial[d] = y[d] + static_cast<typename PointType::ValueType>(vTrial[d]);
            }
            evaluateGeneral(pTrial, uTrial);
          }
          const VectorType rTrial = vTrial + uTrial;
          const VectorType rTrialVoxel = Superclass::ComputeVoxelVector(rTrial, invDir, invSpacing);
          const RealType   rTrialNorm = rTrialVoxel.GetNorm();

          if (rTrialNorm < residualNorm)
          {
            v = vTrial;
            residual = rTrial;
            rVoxel = rTrialVoxel;
            residualNorm = rTrialNorm;
            lambda = std::max(this->m_MinimumDamping, lambda * 0.25);
            needJacobian = true;
          }
          else
          {
            lambda *= 8.0;
            if (lambda > this->m_MaximumDamping)
            {
              break;
            }
          }
        }

        ItI.Set(v);
        localSum += static_cast<double>(residualNorm);
        if (localMax < residualNorm)
        {
          localMax = residualNorm;
        }
        if (localMaxIters < iter)
        {
          localMaxIters = iter;
        }
      }

      const std::lock_guard<std::mutex> lockGuard(this->m_Mutex);
      totalSum += localSum;
      if (globalMax < localMax)
      {
        globalMax = localMax;
      }
      if (globalMaxIters < localMaxIters)
      {
        globalMaxIters = localMaxIters;
      }
    },
    pt.GetProcessObject());

  const SizeValueType numberOfPixelsInRegion = requestedRegion.GetNumberOfPixels();
  context.maxErrorNorm = globalMax;
  context.meanErrorNorm = (numberOfPixelsInRegion > 0)
                            ? static_cast<RealType>(totalSum / static_cast<double>(numberOfPixelsInRegion))
                            : RealType{};
  context.iterationsUsed = globalMaxIters;
}

template <typename TInputImage, typename TOutputImage>
void
LevenbergMarquardtDisplacementFieldInversionSolver<TInputImage, TOutputImage>::PrintSelf(std::ostream & os,
                                                                                         Indent         indent) const
{
  Superclass::PrintSelf(os, indent);
  os << indent << "InitialDamping: " << this->m_InitialDamping << std::endl;
  os << indent << "MinimumDamping: " << this->m_MinimumDamping << std::endl;
  os << indent << "MaximumDamping: " << this->m_MaximumDamping << std::endl;
  os << indent << "MaximumStepInVoxels: " << this->m_MaximumStepInVoxels << std::endl;
  os << indent << "FiniteDifferenceStepInVoxels: " << this->m_FiniteDifferenceStepInVoxels << std::endl;
}

} // end namespace itk

#endif
