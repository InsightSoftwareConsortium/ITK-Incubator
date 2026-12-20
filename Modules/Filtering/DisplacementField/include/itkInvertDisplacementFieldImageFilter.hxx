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
#ifndef itkInvertDisplacementFieldImageFilter_hxx
#define itkInvertDisplacementFieldImageFilter_hxx

#include "itkImageDuplicator.h"

namespace itk
{

/*
 * InvertDisplacementFieldImageFilter class definitions
 */
template <typename TInputImage, typename TOutputImage>
InvertDisplacementFieldImageFilter<TInputImage, TOutputImage>::InvertDisplacementFieldImageFilter()
  : m_Interpolator(DefaultInterpolatorType::New())
  , m_Solver(DefaultSolverType::New())
  , m_MaxErrorToleranceThreshold(0.1)
  , m_MeanErrorToleranceThreshold(0.001)
  , m_MaxErrorNorm(0.0)
  , m_MeanErrorNorm(0.0)
{
  this->Self::SetPrimaryInputName("DisplacementField");
  this->Self::AddOptionalInputName("InverseFieldInitialEstimate");

  this->DynamicMultiThreadingOn();
}

template <typename TInputImage, typename TOutputImage>
void
InvertDisplacementFieldImageFilter<TInputImage, TOutputImage>::SetInterpolator(InterpolatorType * interpolator)
{
  itkDebugMacro("setting Interpolator to " << interpolator);
  if (this->m_Interpolator != interpolator)
  {
    this->m_Interpolator = interpolator;
    this->Modified();
    if (this->m_Interpolator && this->GetDisplacementField())
    {
      this->m_Interpolator->SetInputImage(this->GetInput(0));
    }
  }
}

template <typename TInputImage, typename TOutputImage>
void
InvertDisplacementFieldImageFilter<TInputImage, TOutputImage>::GenerateData()
{
  this->UpdateProgress(0.0f);
  this->AllocateOutputs();

  constexpr VectorType zeroVector{};

  const typename DisplacementFieldType::ConstPointer displacementField = this->GetInput();

  typename InverseDisplacementFieldType::Pointer inverseDisplacementField;
  const bool hasInitialEstimate = (this->GetInverseFieldInitialEstimate() != nullptr);

  if (hasInitialEstimate)
  {
    using DuplicatorType = ImageDuplicator<InverseDisplacementFieldType>;
    auto duplicator = DuplicatorType::New();
    duplicator->SetInputImage(this->GetInverseFieldInitialEstimate());
    duplicator->Update();

    inverseDisplacementField = duplicator->GetOutput();

    this->SetNthOutput(0, inverseDisplacementField);
  }
  else
  {
    inverseDisplacementField = this->GetOutput();
    inverseDisplacementField->FillBuffer(zeroVector);
  }

  typename SolverType::Pointer solver = this->m_Solver;
  if (solver.IsNull())
  {
    solver = DefaultSolverType::New();
  }

  typename SolverType::SolveContext context;
  context.displacementField = displacementField.GetPointer();
  context.inverseDisplacementField = inverseDisplacementField.GetPointer();
  context.interpolator = this->m_Interpolator.GetPointer();
  context.multiThreader = this->GetMultiThreader();
  context.processObject = this;
  context.maximumNumberOfIterations = this->m_MaximumNumberOfIterations;
  context.maxErrorToleranceThreshold = this->m_MaxErrorToleranceThreshold;
  context.meanErrorToleranceThreshold = this->m_MeanErrorToleranceThreshold;
  context.enforceBoundaryCondition = this->m_EnforceBoundaryCondition;
  context.hasInitialEstimate = hasInitialEstimate;

  solver->Solve(context);

  this->m_MaxErrorNorm = context.maxErrorNorm;
  this->m_MeanErrorNorm = context.meanErrorNorm;

  if (this->m_Interpolator)
  {
    this->m_Interpolator->SetInputImage(displacementField);
  }
  this->UpdateProgress(1.0f);
}

template <typename TInputImage, typename TOutputImage>
void
InvertDisplacementFieldImageFilter<TInputImage, TOutputImage>::PrintSelf(std::ostream & os, Indent indent) const
{
  Superclass::PrintSelf(os, indent);

  os << indent << "Interpolator:" << std::endl;
  if (this->m_Interpolator)
  {
    this->m_Interpolator->Print(os, indent.GetNextIndent());
  }
  else
  {
    os << indent.GetNextIndent() << "(null)" << std::endl;
  }

  os << indent << "Solver:" << std::endl;
  if (this->m_Solver)
  {
    this->m_Solver->Print(os, indent.GetNextIndent());
  }
  else
  {
    os << indent.GetNextIndent() << "(null)" << std::endl;
  }

  os << indent << "Maximum number of iterations: " << this->m_MaximumNumberOfIterations << std::endl;
  os << indent << "Max error tolerance threshold: " << this->m_MaxErrorToleranceThreshold << std::endl;
  os << indent << "Mean error tolerance threshold: " << this->m_MeanErrorToleranceThreshold << std::endl;
  os << indent << "Max error norm: " << this->m_MaxErrorNorm << std::endl;
  os << indent << "Mean error norm: " << this->m_MeanErrorNorm << std::endl;
  os << indent << "Enforce boundary condition: " << this->m_EnforceBoundaryCondition << std::endl;
}

} // end namespace itk

#endif
