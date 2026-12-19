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
/*=========================================================================
 *
 *  Portions of this file are subject to the VTK Toolkit Version 3 copyright.
 *
 *  Copyright (c) Ken Martin, Will Schroeder, Bill Lorensen
 *
 *  For complete copyright, license and disclaimer of warranty information
 *  please refer to the NOTICE file at the top of the ITK source tree.
 *
 *=========================================================================*/
#include "itkPoolMultiThreader.h"
#include "itkProcessObject.h"
#include "itkImageSourceCommon.h"
#include <algorithm>
#include <atomic>
#include <exception>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <numeric>
#include <vector>

namespace itk
{
namespace
{
std::chrono::milliseconds threadCompletionPollingInterval = std::chrono::milliseconds(10);

class ExceptionHandler
{
public:
  // This class follows the rule of zero

  template <typename TFunction>
  void
  TryAndCatch(const TFunction & function)
  {
    try
    {
      function();
    }
    catch (...)
    {
      if (m_FirstCaughtException == nullptr)
      {
        m_FirstCaughtException = std::current_exception();
      }
    }
  }

  void
  RethrowFirstCaughtException() const
  {
    if (m_FirstCaughtException != nullptr)
    {
      std::rethrow_exception(m_FirstCaughtException);
    }
  }

private:
  std::exception_ptr m_FirstCaughtException;
};


/** \class WorkBatch
 * \brief Jobs `function(i)`, for `i` in `[0, count)`, queued in the thread pool.
 *
 * The thread that waits for a job runs it
 * itself when no pool thread starts it: all pool threads may be waiting for queued jobs. A pool thread does so
 * immediately, other threads after the polling interval, because they report progress while they wait. */
template <typename TFunction>
class WorkBatch
{
public:
  WorkBatch(ThreadPool & threadPool, const bool isPoolThread, const SizeValueType count, TFunction function)
    : m_RunUnstartedJobs(isPoolThread)
    , m_Jobs(std::make_shared<Jobs>(count, std::move(function)))
    , m_Futures(threadPool.AddWorkBatch(count, [jobs = m_Jobs](const SizeValueType i) { jobs->RunUnlessStarted(i); }))
  {}

  /** Returns when job `i` has finished, or rethrows its exception. Calls `poll` regularly while waiting. */
  template <typename TPoll>
  void
  Finish(const SizeValueType i, const TPoll & poll)
  {
    if (m_RunUnstartedJobs && m_Jobs->RunUnlessStarted(i))
    {
      return;
    }
    while (m_Futures[i].wait_for(threadCompletionPollingInterval) != std::future_status::ready)
    {
      poll();
      if (m_Jobs->RunUnlessStarted(i))
      {
        m_RunUnstartedJobs = true;
        return;
      }
    }
    m_Futures[i].get();
  }

private:
  struct Jobs
  {
    Jobs(const SizeValueType count, TFunction && function)
      : m_Function(std::move(function))
      , m_Started(count)
    {}

    bool
    RunUnlessStarted(const SizeValueType i)
    {
      if (m_Started[i].exchange(true))
      {
        return false;
      }
      m_Function(i);
      return true;
    }

    const TFunction                m_Function;
    std::vector<std::atomic<bool>> m_Started;
  };

  bool                           m_RunUnstartedJobs;
  std::shared_ptr<Jobs>          m_Jobs;
  std::vector<std::future<void>> m_Futures;
};

template <typename TFunction>
WorkBatch(ThreadPool &, bool, SizeValueType, TFunction) -> WorkBatch<TFunction>;
} // namespace


PoolMultiThreader::PoolMultiThreader()
  : m_ThreadPool(ThreadPool::GetInstance())
{
  ThreadIdType defaultThreads = std::max(1u, GetGlobalDefaultNumberOfThreads());
  if (defaultThreads > 1) // one work unit for only one thread
  {
    defaultThreads *= ScaleByWorkUnitPerThreadRatio(GetGlobalDefaultWorkUnitPerThreadRatio(), defaultThreads);
  }

  m_NumberOfWorkUnits = defaultThreads;
  m_MaximumNumberOfThreads = m_ThreadPool->GetMaximumNumberOfThreads();
}

PoolMultiThreader::~PoolMultiThreader() = default;

void
PoolMultiThreader::SetSingleMethod(ThreadFunctionType f, void * data)
{
  m_SingleMethod = std::move(f);
  m_SingleData = data;
}

void
PoolMultiThreader::SetMaximumNumberOfThreads(ThreadIdType numberOfThreads)
{
  Superclass::SetMaximumNumberOfThreads(numberOfThreads);
  const ThreadIdType threadCount = m_ThreadPool->GetMaximumNumberOfThreads();
  if (threadCount < m_MaximumNumberOfThreads)
  {
    m_ThreadPool->AddThreads(m_MaximumNumberOfThreads - threadCount);
  }
  m_MaximumNumberOfThreads = m_ThreadPool->GetMaximumNumberOfThreads();
}

void
PoolMultiThreader::SetNumberOfWorkUnits(ThreadIdType numberOfWorkUnits)
{
  m_NumberOfWorkUnits = std::max<ThreadIdType>(1, numberOfWorkUnits);
}

void
PoolMultiThreader::SetNumberOfWorkUnitsFromThreadRatio(ThreadIdType ratio)
{
  const ThreadIdType threadCount = this->GetMaximumNumberOfThreads();
  this->SetNumberOfWorkUnits(threadCount * ScaleByWorkUnitPerThreadRatio(ratio, threadCount));
}

void
PoolMultiThreader::EnsureWorkUnitInfoArraySize(std::size_t size)
{
  const std::size_t currentSize = m_WorkUnitInfoArray.size();
  if (size > currentSize)
  {
    m_WorkUnitInfoArray.resize(size);
    for (std::size_t i = currentSize; i < size; ++i)
    {
      m_WorkUnitInfoArray[i].WorkUnitID = static_cast<ThreadIdType>(i);
    }
  }
}

void
PoolMultiThreader::SingleMethodExecute()
{
  if (!m_SingleMethod)
  {
    itkExceptionStringMacro("No single method set!");
  }

  this->EnsureWorkUnitInfoArraySize(m_NumberOfWorkUnits);

  for (ThreadIdType threadLoop = 1; threadLoop < m_NumberOfWorkUnits; ++threadLoop)
  {
    m_WorkUnitInfoArray[threadLoop].UserData = m_SingleData;
    m_WorkUnitInfoArray[threadLoop].NumberOfWorkUnits = m_NumberOfWorkUnits;
  }
  WorkBatch workBatch(
    *m_ThreadPool,
    ThreadPool::IsPoolThread(),
    m_NumberOfWorkUnits - 1,
    [method = m_SingleMethod, workUnits = m_WorkUnitInfoArray.data()](SizeValueType i) { method(&workUnits[i + 1]); });

  // Now, the parent thread calls this->SingleMethod() itself
  m_WorkUnitInfoArray[0].UserData = m_SingleData;
  m_WorkUnitInfoArray[0].NumberOfWorkUnits = m_NumberOfWorkUnits;
  ExceptionHandler exceptionHandler;
  exceptionHandler.TryAndCatch([this] { m_SingleMethod(&m_WorkUnitInfoArray[0]); });

  // The parent thread has finished SingleMethod()
  // so now it waits for each of the other work units to finish
  for (ThreadIdType threadLoop = 1; threadLoop < m_NumberOfWorkUnits; ++threadLoop)
  {
    exceptionHandler.TryAndCatch([&workBatch, threadLoop] { workBatch.Finish(threadLoop - 1, [] {}); });
  }

  exceptionHandler.RethrowFirstCaughtException();
}

void
PoolMultiThreader::ParallelizeArray(SizeValueType             firstIndex,
                                    SizeValueType             lastIndexPlus1,
                                    ArrayThreadingFunctorType aFunc,
                                    ProcessObject *           filter)
{
  if (!this->GetUpdateProgress())
  {
    filter = nullptr;
  }

  if (firstIndex + 1 < lastIndexPlus1)
  {
    const SizeValueType numberOfItems = lastIndexPlus1 - firstIndex;
    SizeValueType       chunkSize = numberOfItems / m_NumberOfWorkUnits;
    if (numberOfItems % m_NumberOfWorkUnits > 0)
    {
      ++chunkSize; // we want slightly bigger chunks to be processed first
    }
    const SizeValueType roundingLeftover = numberOfItems % chunkSize > 0 ? 1 : 0;
    const SizeValueType workUnit = numberOfItems / chunkSize + roundingLeftover;
    itkAssertOrThrowMacro(workUnit <= m_NumberOfWorkUnits, "Number of work units was somehow miscounted!");

    auto lambda = [aFunc](SizeValueType start, SizeValueType end) {
      for (SizeValueType ii = start; ii < end; ++ii)
      {
        aFunc(ii);
      }
    };

    const auto processChunk = [lambda, firstIndex, chunkSize, lastIndexPlus1](SizeValueType i) {
      const SizeValueType start = firstIndex + (i + 1) * chunkSize;
      lambda(start, std::min(start + chunkSize, lastIndexPlus1));
    };
    WorkBatch workBatch(*m_ThreadPool, ThreadPool::IsPoolThread(), workUnit - 1, processChunk);

    ProgressReporter reporter(filter, 0, workUnit);

    // execute this thread's share
    ExceptionHandler exceptionHandler;
    exceptionHandler.TryAndCatch([lambda, firstIndex, chunkSize, &reporter] {
      lambda(firstIndex, firstIndex + chunkSize);
      reporter.CompletedPixel();
    });

    // A throwing progress observer must not end the wait: workers still reference the caller's data.
    const auto pollProgress = [filter, &exceptionHandler] {
      if (filter)
      {
        exceptionHandler.TryAndCatch([filter] { filter->IncrementProgress(0); });
      }
    };

    // now wait for the other computations to finish
    for (SizeValueType i = 1; i < workUnit; ++i)
    {
      exceptionHandler.TryAndCatch([&workBatch, &pollProgress, &reporter, i] {
        workBatch.Finish(i - 1, pollProgress);
        reporter.CompletedPixel();
      });
    }

    exceptionHandler.RethrowFirstCaughtException();
  }
  else if (firstIndex + 1 == lastIndexPlus1)
  {
    aFunc(firstIndex);
  }
  // else nothing needs to be executed
}

void
PoolMultiThreader::ParallelizeImageRegion(unsigned int         dimension,
                                          const IndexValueType index[],
                                          const SizeValueType  size[],
                                          ThreadingFunctorType funcP,
                                          ProcessObject *      filter)
{
  if (!this->GetUpdateProgress())
  {
    filter = nullptr;
  }

  const size_t numberOfPixels = std::accumulate(size, size + dimension, size_t{ 1 }, std::multiplies<>());

  if (m_NumberOfWorkUnits == 1 || numberOfPixels <= 1) // no multi-threading wanted
  {
    ProgressReporter reporter(filter, 0, 1);
    funcP(index, size); // process whole region
    reporter.CompletedPixel();
    return;
  }

  const ImageIORegion region(dimension, index, size);

  const ImageRegionSplitterBase * splitter = ImageSourceCommon::GetGlobalDefaultSplitter();
  const ThreadIdType              splitCount = splitter->GetNumberOfSplits(region, m_NumberOfWorkUnits);
  ProgressReporter                reporter(filter, 0, splitCount);
  itkAssertOrThrowMacro(splitCount <= m_NumberOfWorkUnits, "Split count is greater than number of work units!");

  // Captured by value: a shared or stack-aliased region here regresses large-region performance (cache contention).
  const auto processSplit = [funcP, region, splitter, splitCount](SizeValueType unit) {
    ImageIORegion      iRegion = region;
    const ThreadIdType i = static_cast<ThreadIdType>(unit) + 1;
    const ThreadIdType total = splitter->GetSplit(i, splitCount, iRegion);
    if (i >= total)
    {
      itkGenericExceptionMacro("Could not get work unit "
                               << i << " even though we checked possible number of splits beforehand!");
    }
    funcP(&iRegion.GetIndex()[0], &iRegion.GetSize()[0]);
  };
  WorkBatch workBatch(*m_ThreadPool, ThreadPool::IsPoolThread(), splitCount - 1, processSplit);

  ImageIORegion iRegion = region;
  splitter->GetSplit(0, splitCount, iRegion);

  // execute this thread's share
  ExceptionHandler exceptionHandler;
  exceptionHandler.TryAndCatch([funcP, iRegion, &reporter] {
    funcP(&iRegion.GetIndex()[0], &iRegion.GetSize()[0]);
    reporter.CompletedPixel();
  });

  // A throwing progress observer must not end the wait: workers still reference the caller's data.
  const auto pollProgress = [filter, &exceptionHandler] {
    if (filter)
    {
      exceptionHandler.TryAndCatch([filter] { filter->IncrementProgress(0); });
    }
  };

  // now wait for the other computations to finish
  for (ThreadIdType i = 1; i < splitCount; ++i)
  {
    exceptionHandler.TryAndCatch([&workBatch, &pollProgress, &reporter, i] {
      workBatch.Finish(i - 1, pollProgress);
      reporter.CompletedPixel();
    });
  }

  exceptionHandler.RethrowFirstCaughtException();
}

void
PoolMultiThreader::PrintSelf(std::ostream & os, Indent indent) const
{
  Superclass::PrintSelf(os, indent);
}

} // namespace itk
