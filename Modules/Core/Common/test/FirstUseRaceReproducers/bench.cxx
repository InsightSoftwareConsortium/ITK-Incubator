// Cost per call of the paths that ObjectFactoryBase::Initialize() guards.
#include "itkObject.h"
#include "itkObjectFactoryBase.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

int
main(int argc, char * argv[])
{
  const std::string what = argv[1];
  const int         numberOfThreads = std::atoi(argv[2]);
  const long        iterations = std::atol(argv[3]);
  using Clock = std::chrono::steady_clock;

  const auto t0 = Clock::now();
  itk::ObjectFactoryBase::Initialize();
  const auto firstUse = std::chrono::duration<double, std::micro>(Clock::now() - t0).count();

  std::atomic<int>         ready{ 0 };
  std::atomic<bool>        go{ false };
  std::vector<std::thread> threads;
  for (int t = 0; t < numberOfThreads; ++t)
  {
    threads.emplace_back([&] {
      ++ready;
      while (!go)
      {
      }
      if (what == "init")
      {
        for (long i = 0; i < iterations; ++i)
        {
          itk::ObjectFactoryBase::Initialize();
        }
      }
      else
      {
        for (long i = 0; i < iterations; ++i)
        {
          const auto object = itk::Object::New();
        }
      }
    });
  }
  while (ready < numberOfThreads)
  {
  }
  const auto t1 = Clock::now();
  go = true;
  for (auto & thread : threads)
  {
    thread.join();
  }
  const auto ns = std::chrono::duration<double, std::nano>(Clock::now() - t1).count();
  std::cout << what << " threads=" << numberOfThreads << " ns_per_call=" << ns / iterations
            << " first_use_us=" << firstUse << '\n';
  return 0;
}
