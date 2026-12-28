# Building, platforms and static analysis

Checked 2026-12-28.

## Local setup

Download the SDK for the current system:
`https://vcvrack.com/downloads/Rack-SDK-latest-<lin-x64|win-x64|mac-x64|mac-arm64>.zip`

- macOS packages: `brew install git wget cmake autoconf automake libtool jq python zstd pkg-config`
- Windows: build inside the MSYS2 MinGW64 shell.
- New plugin: `<SDK>/helper.py createplugin MyPlugin`, then `createmodule MyModule res/MyModule.svg src/MyModule.cpp`.
  `createplugin` asks questions, so an AI must pipe the answers in or write the files by hand (`development/guide.md`,
  Makefile below). It refuses a folder that already exists, and its default license is `proprietary`: set the right one.
- **Its `.gitignore` contains `/dep`.** If your own dependencies are in `dep/`, git silently leaves them out and the build fails
  at VCV. Remove that line or use another folder.
- `make` builds, `make dist` packages into `dist/<slug>-<version>-<os>-<cpu>.vcvplugin`, and `make install` also installs.
- Set `RACK_DIR` to the SDK folder. Do not put your own absolute path in the committed Makefile.

Minimal Makefile:

```make
RACK_DIR ?= ../..
SOURCES += $(wildcard src/*.cpp)
DISTRIBUTABLES += res
DISTRIBUTABLES += $(wildcard LICENSE*)
DISTRIBUTABLES += $(wildcard presets)
include $(RACK_DIR)/plugin.mk
```

`DISTRIBUTABLES` decides what users receive. Include every folder loaded at run time and keep out working files.

## All four targets

Every module must work on `lin-x64`, `win-x64`, `mac-x64` and `mac-arm64`. The official way to build them all is
https://github.com/VCVRack/rack-plugin-toolchain. With Docker:

```
JOBS=$(nproc) make docker-build                             # once; slow and large
make -j$(nproc) docker-plugin-build PLUGIN_DIR=/path/to/plugin
make -j$(nproc) docker-plugin-analyze PLUGIN_DIR=/path/to/plugin
```

Read that repository's README first: the macOS SDK must be made on a Mac. Its README gives about 1 hour, 8 GB RAM and
15 GB disk for the toolchain. Paths must not contain spaces. If it cannot be run, tell the author which targets
were not built. Do not claim they pass.

Common causes of "works on my Mac, fails at VCV":

- File name case. macOS and Windows usually ignore it; Linux does not.
- A missing `#include` (`<array>`, `<cstring>`, `<algorithm>`, `<functional>`...) that another compiler pulled in by accident.
- Dependencies present on disk but not committed, or submodules not declared in `.gitmodules`.
- `-march=native` or `-mcpu=...` flags. The SDK already sets the right CPU flags; leave them alone.
- Single-system code (Objective-C++, CoreAudio, AVFoundation, Win32) without an equivalent for the others.
- The SDK compiles as C++11. If a library needs newer, set it in the Makefile and build with the official toolchain to confirm.

The packages must run on glibc 2.23, macOS 10.9 (x64) and macOS 11.0 (arm64). The official toolchain takes care of this.

## Compiler warnings

Fix every warning that points into the plugin's own `src/`. Leave warnings from the SDK, Xcode or system headers alone, for example
"The selected platform is no longer supported by libc++", and do not change compiler flags to hide them.

## Static analysis

1. cppcheck: `bash scripts/run_cppcheck.sh PLUGIN_DIR RACK_SDK_DIR`
   The script first checks that cppcheck can find a planted mistake. "NOT ANALYSED" means the result says nothing: cppcheck can stop
   at an SDK header and never reach the plugin, which otherwise looks clean. Treat it as not tested.
   VCV's report of 2026-09 used cppcheck 2.21. Other versions report more or fewer items, so a clean local run does not guarantee
   a clean review. The official toolchain's own analyze target also exists (above).
2. clang-tidy with the clang analyzer:
   ```
   clang-tidy -checks='-*,clang-analyzer-*' --header-filter='^src/' src/File.cpp -- \
     -std=c++11 -I<SDK>/include -I<SDK>/dep/include
   ```
   Use the same `-std` as the Makefile. On macOS with Homebrew LLVM also add `-isysroot "$(xcrun --show-sdk-path)"`.

Findings from a real review (109 items in one plugin) and the fixes:

- **Uninitialised members** (`uninitvar`, `uninitMemberVar`): give every member a default, including widget pointers.
  `float phase = 0.f; Widget* display = nullptr;`
- **File reads** (`unix.Stream`, `DivideZero`, `TaintedDiv`): check every `fread`/`fseek` result, and check values
  from a file (sample rate, channels, block size) before dividing by them or using them as a size.
- **Array bounds** (`ArrayBound`): clamp indexes from params, CV or JSON: `clamp(i, 0, N - 1)`.
- **Dead stores**: remove values that are written and never read. First check that it is not a real logic mistake.
- **Float loop counters**: loop with an int and compute the float from it.
- **Missing base call** (`missingBaseEventCall`): an overridden `onReset(const ResetEvent& e)` or
  `onRandomize(const RandomizeEvent& e)` should call `Module::onReset(e)` / `Module::onRandomize(e)`,
  otherwise the params are not reset or randomised.
- **Null module** (`nullModuleDrawBailout`): in the browser and for library screenshots `module` is null. Draw
  background, labels and an idle state first, then check:
  ```cpp
  void draw(const DrawArgs& args) override {
      drawBackground(args);
      if (!module) return;
      drawLiveData(args);
  }
  ```
- **ODR violations**: two `.cpp` files with different structs of the same name. Put file-local types in
  `namespace { ... }`. The linker does not report this, and it can crash.
- **`std::rand`**: use Rack's `random::uniform()`.

Do not silence findings with suppress comments just to get a clean list. If one is a false positive, say why.

## Audio-thread and lifetime problems a reviewer can hit

- No file access, memory allocation or locks in `process()`.
- Stop and join worker threads in the destructor; otherwise deleting the module can hang Rack.
- Do nothing audible or global until the user adds a module. Loading the plugin alone must have no effect.
- Do not save `Font` or `Image` handles across frames; load them in `draw()` with `APP->window->loadFont(...)`.
- Guard against NaN and infinity in outputs and in drawing sizes.

## Panels

- Height 128.5 mm; width a multiple of 5.08 mm (1 HP).
- Convert all text to paths. Rack does not draw live SVG text.
- Rack supports only simple two-colour linear gradients, and only basic inline fill/stroke styles. No masks, filters or
  CSS classes.
- Placeholder shapes on a layer named `components` are read by `helper.py createmodule`: params `#ff0000`, inputs `#00ff00`,
  outputs `#0000ff`, lights `#ff00ff`, custom widgets `#ffff00`. Hide that layer before release.
- A maintainer has cited 136 HP as the widest usable panel at 400% zoom. [experience]
