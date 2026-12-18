// Internal factories are registered before main, as ITK's IO factories are.
// Then several threads make the first ObjectFactory call at the same time.
#include "itkObjectFactoryBase.h"
#include "itkCreateObjectFunction.h"
#include "itkVersion.h"
#include "itkObject.h"
#include <atomic>
#include <cstdio>
#include <thread>
#include <utility>
#include <vector>

template <int N>
class Factory : public itk::ObjectFactoryBase
{
public:
  using Self = Factory;
  using Superclass = itk::ObjectFactoryBase;
  using Pointer = itk::SmartPointer<Self>;
  itkFactorylessNewMacro(Self);
  const char *
  GetITKSourceVersion() const override
  {
    return ITK_SOURCE_VERSION;
  }
  const char *
  GetDescription() const override
  {
    return "test";
  }
  Factory()
  {
    if (N == 19)
      this->RegisterOverride("ReproClass", "ReproObject", "", true, itk::CreateObjectFunction<itk::Object>::New());
  }
};
template <int... I>
bool
RegisterAll(std::integer_sequence<int, I...>)
{
  (itk::ObjectFactoryBase::RegisterFactoryInternal(Factory<I>::New()), ...);
  return true;
}
static const bool registered = RegisterAll(std::make_integer_sequence<int, 20>{});

int
main()
{
  constexpr int            n = 8;
  std::atomic<int>         started{ 0 }, missing{ 0 };
  std::vector<std::thread> threads;
  for (int i = 0; i < n; ++i)
    threads.emplace_back([&] {
      ++started;
      while (started < n)
      {
      }
      if (!itk::ObjectFactoryBase::CreateInstance("ReproClass"))
        ++missing;
    });
  for (auto & t : threads)
    t.join();
  if (missing)
    std::printf("%d of %d threads found no factory\n", missing.load(), n);
  return missing ? 1 : 0;
}
