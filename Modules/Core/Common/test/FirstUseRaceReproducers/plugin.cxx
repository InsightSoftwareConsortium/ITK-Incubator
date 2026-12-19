// A second, separately linked copy of ITKCommon, as a static Python module has.
#include "itkObjectFactoryBase.h"
#include "itkSingleton.h"
#include "itkVersion.h"
#include <string>

namespace
{
class PluginFactory : public itk::ObjectFactoryBase
{
public:
  using Self = PluginFactory;
  using Pointer = itk::SmartPointer<Self>;
  itkFactorylessNewMacro(Self);
  const char *
  GetNameOfClass() const override
  {
    return "PluginFactory";
  }
  const char *
  GetITKSourceVersion() const override
  {
    return ITK_SOURCE_VERSION;
  }
  const char *
  GetDescription() const override
  {
    return "plugin";
  }
};
template <int N>
class TypedFactory : public itk::ObjectFactoryBase
{
public:
  using Self = TypedFactory;
  using Pointer = itk::SmartPointer<Self>;
  itkFactorylessNewMacro(Self);
  const char *
  GetNameOfClass() const override
  {
    static const std::string name = "Plugin" + std::to_string(N);
    return name.c_str();
  }
  const char *
  GetITKSourceVersion() const override
  {
    return ITK_SOURCE_VERSION;
  }
  const char *
  GetDescription() const override
  {
    return "typed";
  }
};
} // namespace

extern "C"
{
  __attribute__((visibility("default"))) void
  plugin_register(int n)
  {
    for (int i = 0; i < n; ++i)
    {
      itk::ObjectFactoryBase::RegisterFactoryInternal(PluginFactory::New());
    }
  }
  __attribute__((visibility("default"))) void
  plugin_register_types()
  {
    itk::ObjectFactoryBase::RegisterFactoryInternal(TypedFactory<1>::New());
    itk::ObjectFactoryBase::RegisterFactoryInternal(TypedFactory<2>::New());
    itk::ObjectFactoryBase::RegisterFactoryInternal(TypedFactory<3>::New());
  }
  __attribute__((visibility("default"))) void
  plugin_set_index(void * index)
  {
    itk::SingletonIndex::SetInstance(static_cast<itk::SingletonIndex *>(index));
  }
  __attribute__((visibility("default"))) void
  plugin_first_use()
  {
    itk::ObjectFactoryBase::CreateInstance("none");
  }
  __attribute__((visibility("default"))) void
  plugin_strict()
  {
    itk::ObjectFactoryBase::GetStrictVersionChecking();
  }
  __attribute__((visibility("default"))) void *
  plugin_index()
  {
    return itk::SingletonIndex::GetInstance();
  }
}
