# Reproducers for races on the first use of the object factories

These programs are not part of the ITK build. Configure them against an
ITK build tree, preferably one built with `-fsanitize=thread`:

```bash
cmake -S . -B bld -GNinja -DITK_DIR=<ITK build tree> \
  -DCMAKE_CXX_FLAGS=-fsanitize=thread -DCMAKE_BUILD_TYPE=RelWithDebInfo
ninja -C bld
```

The ITK build must be static, so that `plugin` gets its own copy of
ITKCommon, as a static Python module does.

- `init_race`: several threads make the first factory call at the same
  time. It prints a line and returns 1 when a thread finds no factory.
  From a review comment by Dženan Zukić on ITK pull request 7389.
- `sync_race <mode> <count> <plugin>`: the executable and the plugin each
  hold a copy of ITKCommon and share one singleton index.
  - `s0`: no threads; prints the factory order and the time to synchronize.
  - `s1`: the plugin synchronizes while the main copy creates objects.
  - `s2`: two threads make the first calls of the plugin.
  - `s3`: one thread registers and unregisters a factory while another
    creates objects. No plugin is needed.
  - `order`: prints the order of the factories after synchronizing.
- `bench <init|new> <threads> <iterations>`: time per call of
  `ObjectFactoryBase::Initialize()` or `Object::New()`.
