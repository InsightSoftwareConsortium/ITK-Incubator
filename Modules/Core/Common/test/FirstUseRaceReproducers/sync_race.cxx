#include "itkObjectFactoryBase.h"
#include "itkSingleton.h"
#include "itkVersion.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <dlfcn.h>
#include <iostream>
#include <string>
#include <thread>

namespace
{
class MainFactory : public itk::ObjectFactoryBase
{
public:
  using Self = MainFactory;
  using Pointer = itk::SmartPointer<Self>;
  itkFactorylessNewMacro(Self);
  const char *
  GetNameOfClass() const override
  {
    return "MainFactory";
  }
  const char *
  GetITKSourceVersion() const override
  {
    return ITK_SOURCE_VERSION;
  }
  const char *
  GetDescription() const override
  {
    return "main";
  }
};
} // namespace

int
main(int argc, char * argv[])
{
  const std::string mode = argv[1];
  const int         n = std::atoi(argv[2]);
  itk::ObjectFactoryBase::CreateInstance("none");

  std::atomic<int>  ready{ 0 };
  std::atomic<bool> go{ false };
  std::atomic<bool> done{ false };
  const auto        waitForStart = [&] {
    ++ready;
    while (!go)
    {
      std::this_thread::yield();
    }
  };
  const auto start = [&] {
    while (ready < 2)
    {
      std::this_thread::yield();
    }
    go = true;
  };

  if (mode == "s3")
  {
    // Registration from one thread while another creates objects, in one copy of ITKCommon.
    std::thread a([&] {
      waitForStart();
      for (int i = 0; i < n; ++i)
      {
        const auto factory = MainFactory::New();
        itk::ObjectFactoryBase::RegisterFactory(factory);
        itk::ObjectFactoryBase::UnRegisterFactory(factory);
      }
      done = true;
    });
    std::thread b([&] {
      waitForStart();
      while (!done)
      {
        itk::ObjectFactoryBase::CreateInstance("none");
      }
    });
    start();
    a.join();
    b.join();
    std::cout << "s3 finished\n";
    return 0;
  }

  void * handle = dlopen(argv[3], RTLD_NOW | RTLD_LOCAL);
  if (handle == nullptr)
  {
    std::cerr << dlerror() << '\n';
    return 2;
  }
  const auto pluginRegister = reinterpret_cast<void (*)(int)>(dlsym(handle, "plugin_register"));
  const auto pluginSetIndex = reinterpret_cast<void (*)(void *)>(dlsym(handle, "plugin_set_index"));
  const auto pluginFirstUse = reinterpret_cast<void (*)()>(dlsym(handle, "plugin_first_use"));
  const auto pluginStrict = reinterpret_cast<void (*)()>(dlsym(handle, "plugin_strict"));
  const auto pluginIndex = reinterpret_cast<void * (*)()>(dlsym(handle, "plugin_index"));

  void * const mainIndex = itk::SingletonIndex::GetInstance();
  std::cout << "separate copies: " << (pluginIndex() != mainIndex ? "yes" : "NO") << '\n';
  itk::ObjectFactoryBase::RegisterFactoryInternal(MainFactory::New());
  pluginRegister(n);
  if (mode == "order" || mode == "s2")
  {
    reinterpret_cast<void (*)()>(dlsym(handle, "plugin_register_types"))();
  }
  pluginSetIndex(mainIndex);

  if (mode == "s1")
  {
    // The plugin synchronizes with the shared globals while the main copy creates objects.
    std::thread a([&] {
      waitForStart();
      pluginFirstUse();
      done = true;
    });
    std::thread b([&] {
      waitForStart();
      while (!done)
      {
        itk::ObjectFactoryBase::CreateInstance("none");
      }
    });
    start();
    a.join();
    b.join();
  }
  else if (mode == "s2")
  {
    // Two threads make the plugin's first calls through different entry points.
    std::thread a([&] {
      waitForStart();
      pluginFirstUse();
    });
    std::thread b([&] {
      waitForStart();
      pluginStrict();
    });
    start();
    a.join();
    b.join();
  }
  else
  {
    const auto t0 = std::chrono::steady_clock::now();
    pluginFirstUse();
    std::cout << "synchronize_us="
              << std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() << '\n';
  }
  std::cout << "order:";
  for (const auto & factory : itk::ObjectFactoryBase::GetRegisteredFactories())
  {
    std::cout << ' ' << factory->GetNameOfClass();
  }
  std::cout << '\n';
  unsigned int count = 0;
  for (const auto & factory : itk::ObjectFactoryBase::GetRegisteredFactories())
  {
    count += (std::string(factory->GetNameOfClass()) == "PluginFactory");
  }
  std::cout << mode << " finished, plugin factories registered in main: " << count << '\n';
  return 0;
}
