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

// First include the header file to be tested:
#include "itkPoolMultiThreader.h"
#include "itkBSplineDecompositionImageFilter.h"
#include "itkCastImageFilter.h"
#include "itkCommand.h"
#include "itkImage.h"
#include "itkImageSource.h"
#include "itkImageSourceCommon.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
constexpr unsigned int numberOfWorkUnits = 8;

class ScopedGlobalDefaultThreader
{
public:
  explicit ScopedGlobalDefaultThreader(const itk::MultiThreaderBase::ThreaderEnum threader)
    : m_Previous(itk::MultiThreaderBase::GetGlobalDefaultThreader())
  {
    itk::MultiThreaderBase::SetGlobalDefaultThreader(threader);
  }

  ~ScopedGlobalDefaultThreader() { itk::MultiThreaderBase::SetGlobalDefaultThreader(m_Previous); }

  ScopedGlobalDefaultThreader(const ScopedGlobalDefaultThreader &) = delete;
  ScopedGlobalDefaultThreader &
  operator=(const ScopedGlobalDefaultThreader &) = delete;

private:
  itk::MultiThreaderBase::ThreaderEnum m_Previous;
};


// The work units of a ParallelizeImageRegion call may refer to the caller's index and size arrays, so they must all
// have finished when the call ends, also when it ends with an exception.
void
ExpectAllWorkUnitsToFinishBeforeThrowing(const bool throwInCallersShare)
{
  const auto threader = itk::PoolMultiThreader::New();
  threader->SetNumberOfWorkUnits(numberOfWorkUnits);

  std::vector<itk::IndexValueType> index{ 10, 20 };
  std::vector<itk::SizeValueType>  size{ 64, 64 };

  const itk::ImageIORegion region(2, index.data(), size.data());
  const auto               expectedUnits =
    itk::ImageSourceCommon::GetGlobalDefaultSplitter()->GetNumberOfSplits(region, numberOfWorkUnits);
  ASSERT_GT(expectedUnits, 1u);

  const auto        callersThread = std::this_thread::get_id();
  std::atomic<int>  started{ 0 };
  std::atomic<int>  finished{ 0 };
  std::atomic<int>  outOfBounds{ 0 };
  std::atomic<bool> thrown{ false };

  const auto funcP = [&](const itk::IndexValueType * i, const itk::SizeValueType * s) {
    ++started;
    if (i[0] < 10 || i[0] + static_cast<itk::IndexValueType>(s[0]) > 74 || i[1] < 20 ||
        i[1] + static_cast<itk::IndexValueType>(s[1]) > 84)
    {
      ++outOfBounds;
    }
    const bool onCallersThread = std::this_thread::get_id() == callersThread;
    if (onCallersThread == throwInCallersShare && !thrown.exchange(true))
    {
      throw std::runtime_error("Expected exception");
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    ++finished;
  };

  EXPECT_THROW(threader->ParallelizeImageRegion(2, index.data(), size.data(), funcP, nullptr), std::runtime_error);

  // Whatever the work units may have referred to is not needed anymore.
  std::fill(index.begin(), index.end(), itk::IndexValueType{ -1000 });
  std::fill(size.begin(), size.end(), itk::SizeValueType{ 1 });

  EXPECT_EQ(started, static_cast<int>(expectedUnits));
  EXPECT_EQ(finished, static_cast<int>(expectedUnits) - 1); // all but the one that threw
  EXPECT_EQ(outOfBounds, 0);
}


// The work units of this source are slow, except the one on the thread that calls Update(). The work unit that is
// waited for first is the slowest.
class SlowImageSource : public itk::ImageSource<itk::Image<float, 2>>
{
public:
  ITK_DISALLOW_COPY_AND_MOVE(SlowImageSource);

  using Self = SlowImageSource;
  using Superclass = itk::ImageSource<itk::Image<float, 2>>;
  using Pointer = itk::SmartPointer<Self>;

  itkNewMacro(Self);
  itkOverrideGetNameOfClassMacro(SlowImageSource);

  [[nodiscard]] int
  GetNumberOfStartedWorkUnits() const
  {
    return m_Started;
  }

  [[nodiscard]] int
  GetNumberOfFinishedWorkUnits() const
  {
    return m_Finished;
  }

protected:
  SlowImageSource() = default;
  ~SlowImageSource() override = default;

  void
  GenerateOutputInformation() override
  {
    this->GetOutput()->SetLargestPossibleRegion(OutputImageRegionType(itk::Size<2>{ { 64, 64 } }));
  }

  void
  DynamicThreadedGenerateData(const OutputImageRegionType & outputRegionForThread) override
  {
    ++m_Started;
    if (std::this_thread::get_id() != m_UpdateThread)
    {
      const auto remainingRows = 64 - outputRegionForThread.GetIndex(1);
      std::this_thread::sleep_for(std::chrono::milliseconds(20 + 4 * remainingRows));
    }
    ++m_Finished;
  }

private:
  const std::thread::id m_UpdateThread{ std::this_thread::get_id() };
  std::atomic<int>      m_Started{ 0 };
  std::atomic<int>      m_Finished{ 0 };
};


struct ObserverData
{
  const SlowImageSource * Source;
  std::atomic<int>        EventsWhileRunning{ 0 };
  std::atomic<bool>       Thrown{ false };
};


// The first such event may be this thread's own progress report. The later ones are reported while waiting.
void
ThrowOnSecondEventWhileWorkUnitsAreRunning(itk::Object *, const itk::EventObject &, void * clientData)
{
  auto & data = *static_cast<ObserverData *>(clientData);
  if (data.Source->GetNumberOfFinishedWorkUnits() < data.Source->GetNumberOfStartedWorkUnits() &&
      ++data.EventsWhileRunning == 2)
  {
    data.Thrown = true;
    throw std::runtime_error("Expected exception from a progress observer");
  }
}


// Calls nestedCall from every pool thread and from the calling thread, once all of them are busy with an outer work
// unit. Aborts on a deadlock, because the blocked pool threads could not be joined at exit.
template <typename TNestedCall>
void
CallFromAllThreadsAtOnce(const TNestedCall & nestedCall)
{
  const ScopedGlobalDefaultThreader scopedThreader(itk::MultiThreaderBase::ThreaderEnum::Pool);

  const auto              threader = itk::PoolMultiThreader::New();
  const itk::ThreadIdType numberOfOuterWorkUnits = threader->GetMaximumNumberOfThreads() + 1;
  threader->SetNumberOfWorkUnits(numberOfOuterWorkUnits);

  std::mutex              mutex;
  std::condition_variable allStarted;
  itk::ThreadIdType       numberOfStartedWorkUnits{ 0 };

  auto finished = std::async(std::launch::async, [&] {
    threader->ParallelizeArray(
      0,
      numberOfOuterWorkUnits,
      [&](itk::SizeValueType) {
        {
          std::unique_lock<std::mutex> lock(mutex);
          if (++numberOfStartedWorkUnits == numberOfOuterWorkUnits)
          {
            allStarted.notify_all();
          }
          allStarted.wait(lock, [&] { return numberOfStartedWorkUnits == numberOfOuterWorkUnits; });
        }
        nestedCall();
      },
      nullptr);
  });

  if (finished.wait_for(std::chrono::seconds(60)) != std::future_status::ready)
  {
    std::cerr << "Deadlock: nested parallel calls did not finish within 60 s" << std::endl;
    std::abort();
  }
  finished.get();
}


template <typename TFilter>
void
ExpectFilterUpdatesFromAllThreadsAtOnce()
{
  std::atomic<itk::ThreadIdType> numberOfUpdates{ 0 };

  const auto updateFilter = [&numberOfUpdates] {
    const auto image = TFilter::InputImageType::New();
    image->SetRegions(itk::Size<2>{ { 16, 16 } });
    image->AllocateInitialized();

    const auto filter = TFilter::New();
    filter->SetInput(image);
    filter->SetNumberOfWorkUnits(numberOfWorkUnits);
    filter->Update();
    ++numberOfUpdates;
  };

  // The first update creates the global DataObject::ReleaseDataFlag, which is not thread-safe.
  updateFilter();
  numberOfUpdates = 0;

  CallFromAllThreadsAtOnce(updateFilter);

  EXPECT_EQ(numberOfUpdates, itk::PoolMultiThreader::New()->GetMaximumNumberOfThreads() + 1);
}
} // namespace


TEST(PoolMultiThreader, ParallelizeImageRegionWaitsForAllWorkUnitsWhenThisThreadsShareThrows)
{
  ExpectAllWorkUnitsToFinishBeforeThrowing(true);
}


TEST(PoolMultiThreader, ParallelizeImageRegionWaitsForAllWorkUnitsWhenAnotherWorkUnitThrows)
{
  ExpectAllWorkUnitsToFinishBeforeThrowing(false);
}


TEST(PoolMultiThreader, ParallelizeImageRegionKeepsWaitingWhenReportingProgressThrows)
{
  const ScopedGlobalDefaultThreader scopedThreader(itk::MultiThreaderBase::ThreaderEnum::Pool);

  const auto source = SlowImageSource::New();
  source->SetNumberOfWorkUnits(numberOfWorkUnits);

  ObserverData observerData{ source.GetPointer() };
  const auto   command = itk::CStyleCommand::New();
  command->SetCallback(ThrowOnSecondEventWhileWorkUnitsAreRunning);
  command->SetClientData(&observerData);
  source->AddObserver(itk::ProgressEvent(), command);

  EXPECT_THROW(source->Update(), std::runtime_error);

  EXPECT_TRUE(observerData.Thrown);
  EXPECT_EQ(source->GetNumberOfFinishedWorkUnits(), source->GetNumberOfStartedWorkUnits());
  EXPECT_EQ(source->GetNumberOfStartedWorkUnits(), static_cast<int>(numberOfWorkUnits));
}


TEST(PoolMultiThreader, ParallelizeImageRegionHandlesPixelCountsThatOverflow32Bits)
{
  const auto threader = itk::PoolMultiThreader::New();
  threader->SetNumberOfWorkUnits(numberOfWorkUnits);

  constexpr itk::SizeValueType side = 1u << 16; // side * side == 2^32, overflowing a 32-bit SizeValueType.
  const itk::IndexValueType    index[2]{ 0, 0 };
  const itk::SizeValueType     size[2]{ side, side };

  const itk::ImageIORegion region(2, index, size);
  const auto               expectedUnits =
    itk::ImageSourceCommon::GetGlobalDefaultSplitter()->GetNumberOfSplits(region, numberOfWorkUnits);
  ASSERT_GT(expectedUnits, 1u);

  std::atomic<int> callCount{ 0 };
  const auto       funcP = [&](const itk::IndexValueType *, const itk::SizeValueType *) { ++callCount; };

  threader->ParallelizeImageRegion(2, index, size, funcP, nullptr);

  EXPECT_EQ(callCount, static_cast<int>(expectedUnits));
}


TEST(PoolMultiThreader, CastImageFilterUpdatesInsideWorkUnits)
{
  ExpectFilterUpdatesFromAllThreadsAtOnce<itk::CastImageFilter<itk::Image<float, 2>, itk::Image<double, 2>>>();
}


TEST(PoolMultiThreader, BSplineDecompositionImageFilterUpdatesInsideWorkUnits)
{
  ExpectFilterUpdatesFromAllThreadsAtOnce<
    itk::BSplineDecompositionImageFilter<itk::Image<float, 2>, itk::Image<double, 2>>>();
}


TEST(PoolMultiThreader, ParallelizeArrayInsideWorkUnitsProcessesEveryElement)
{
  std::atomic<itk::SizeValueType> sum{ 0 };

  CallFromAllThreadsAtOnce([&sum] {
    const auto threader = itk::PoolMultiThreader::New();
    threader->SetNumberOfWorkUnits(numberOfWorkUnits);
    threader->ParallelizeArray(0, 100, [&sum](const itk::SizeValueType i) { sum += i; }, nullptr);
  });

  EXPECT_EQ(sum, 4950 * (itk::PoolMultiThreader::New()->GetMaximumNumberOfThreads() + 1));
}


TEST(PoolMultiThreader, SingleMethodExecuteInsideWorkUnitsRunsEveryWorkUnit)
{
  std::atomic<itk::ThreadIdType> numberOfCalls{ 0 };

  CallFromAllThreadsAtOnce([&numberOfCalls] {
    const auto threader = itk::PoolMultiThreader::New();
    threader->SetNumberOfWorkUnits(numberOfWorkUnits);
    threader->SetSingleMethodAndExecute(
      [](void * workUnitInfo) -> itk::ITK_THREAD_RETURN_TYPE {
        const auto * const info = static_cast<itk::MultiThreaderBase::WorkUnitInfo *>(workUnitInfo);
        ++*static_cast<std::atomic<itk::ThreadIdType> *>(info->UserData);
        return itk::ITK_THREAD_RETURN_DEFAULT_VALUE;
      },
      &numberOfCalls);
  });

  EXPECT_EQ(numberOfCalls, numberOfWorkUnits * (itk::PoolMultiThreader::New()->GetMaximumNumberOfThreads() + 1));
}


TEST(PoolMultiThreader, ParallelizeArrayInsideThreadsStartedByWorkUnitsProcessesEveryElement)
{
  std::atomic<itk::SizeValueType> sum{ 0 };

  CallFromAllThreadsAtOnce([&sum] {
    std::thread thread([&sum] {
      const auto threader = itk::PoolMultiThreader::New();
      threader->SetNumberOfWorkUnits(numberOfWorkUnits);
      threader->ParallelizeArray(0, 100, [&sum](const itk::SizeValueType i) { sum += i; }, nullptr);
    });
    thread.join();
  });

  EXPECT_EQ(sum, 4950 * (itk::PoolMultiThreader::New()->GetMaximumNumberOfThreads() + 1));
}
