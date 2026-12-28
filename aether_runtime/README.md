# Aether EntisGLS / Cotopha provider

The `aether` branch of [AetherKiri/EntisGLS-SDL3](https://github.com/AetherKiri/EntisGLS-SDL3/tree/aether)
contains Aether's public provider, engine adaptations and synthetic regression
tests. Aether pins this repository as `packages/EntisGLS-SDL3`; AetherInternal is
not required. The upstream launcher and its history are retained.

## Integration

`AetherEntisGLSProvider()` implements `engine_runtime_provider_v1_t` with runtime
ID `entisgls`. Detection reads explicit XML/EXE configurations, `entis-launcher.xml`,
`cotopha.xml`, PE `IDR_COTOMI` resources, or validated NOA/CSX fallback scripts.
Ambiguous configurations require an explicit selection. Windows executables
supply resources only; they are not executed.

The provider embeds the traditional Cotopha interpreter, NOA storage, SDK image
and audio codecs, text and fonts, sprites, saved object graphs, and motion/PSB
support. It executes scripts on a worker and presents RGBA frames from an
embedded SDL/OpenGL context on the host main thread. It restores the host CGL
context on macOS and the host EAGL context (including a Metal host's null binding)
on iOS. Hidden SDL symbols and distinct Objective-C class names allow
other runtimes to load their own SDL without collisions.

The host supplies input in game coordinates and handles presentation, cursor,
IME and fullscreen requests. Pause suspends script execution, SDK clocks and
audio while preserving script-owned pauses. Only one session can use SDK globals
at a time. Destruction wakes suspended execution, cancels the interpreter, joins
the worker and releases SDK resources before another session opens.

## Saved games

Saved data is read and written directly under **`<game directory>/savedata`**.
The normalized `storage://game/savedata` URL and legacy `local://savedata` URL
resolve to that same directory. Existing saves are available immediately;
starting a game creates the directory when necessary and preserves its contents.
Save commands update the slots selected by the game, using the runtime's atomic
replacement implementation. A non-writable game directory reports an error.

The host's writable-data directory does not relocate saves. Runtime caches stay
under `<host cache>/entisgls/<game ID>`; changing the cache does not move or hide
saved games. Earlier experimental builds used a host-data save tree. Those files
are not automatically copied over existing game saves.

## Game-local Lua hooks

The provider runs a game-root `aether.lua` once before opening the session, using
Aether's shared API v1 (`aether.engine == "entisgls"`). Register native CSX or
resource bytes with `add_file`, or mount an extracted directory with `mount_dir`.
Logical names override matching NOA members and loose game resources; unspecified
resources retain native lookup. Missing scripts preserve native behavior and
script errors stop startup. Detection does not run Lua.

Overrides use a session-owned host cache. Relative image references resolve back
through the game environment, and caches are removed when their session releases
them. Save paths and native writes remain outside the override layer. `set_font`
selects a physical game-local font for all script-requested families while
retaining their size and style; session teardown clears the selection. CSX has
its own Unicode representation: `set_encoding` is rejected explicitly, while
`transcode` remains available for patch bytes. Launch configuration discovery
still uses native files.

See Aether's [English API reference](https://github.com/AetherKiri/Aether/blob/main/bridge/game_hooks/README.md)
and [中文接口文档](https://github.com/AetherKiri/Aether/blob/main/bridge/game_hooks/README.zh-CN.md).

## Build and tests

Inside Aether, the usual desktop build enables this provider independently of
`AETHERKIRI_ENABLE_INTERNAL`. Set `AETHERKIRI_ENABLE_ENTISGLS=OFF` to exclude it,
or set `AETHERKIRI_ENTISGLS_DIR` to another checkout while developing. The desktop
packaging manifest includes the provider's shared library.

### iOS embedding

The provider builds as `AetherEntisGLS.framework` for device ARM64 and the iOS
simulator. The framework exports only `AetherEntisGLSProvider`; its SDL3, TJS and
SDK objects must **not** be merged into the host's static archive. Aether's iOS
export stages this framework from the configured build manifest and includes it
as a GDExtension dependency for linking, embedding and signing.

The embedded iOS backend uses a private OpenGL ES 3 EAGL framebuffer. It creates
no UIKit window or view: Aether retains presentation, safe areas, orientation and
touch/IME handling. The original UIKit backend remains available to the
standalone launcher. Both backends resolve the nonzero EAGL drawable framebuffer
for rendering and pixel readback, and share textures with E-mote contexts.
The portable interpreter is used without executable-memory allocation.

For an iOS-configured provider build, enable
`AETHERKIRI_BUILD_ENTISGLS_IOS_TESTS=ON` and build
`aether_entisgls_ios_host_test`. Install the resulting app with `simctl` and launch
`org.aetherkiri.entisgls.graphics-test`. It checks actual pixel colors, resize,
shared contexts, audio pause/resume, three start/stop cycles, and preservation of
the host UIKit hierarchy. The app writes `Documents/result.json`; no game assets
or signing exceptions are required for the simulator test.

Aether installs the pinned SDL and Loquaty sources through its vcpkg overlay ports. The runtime compiles those sources with its own platform drivers and generated SDK changes. TinyGLTF, stb, nlohmann-json, FreeType, zlib, Oniguruma, Boost, fmt and spdlog come from the host manifest.

For a standalone build of this public package without the Aether toolchain:

```sh
cmake -S aether_runtime -B out/aether -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DAETHER_ENTISGLS_HOST_ROOT=/path/to/Aether
cmake --build out/aether --parallel 3
ctest --test-dir out/aether --output-on-failure --no-tests=error
```

The host path supplies public ABI headers in `abi/include` and the shared
`bridge/game_hooks` module. Dependencies are CMake, a C++17 compiler, Python 3,
Bison 3.8.2+, FreeType, nlohmann-json, Oniguruma, Lua 5.4, Boost.Locale, zlib and
zstd, plus the platform's OpenGL/SDL development dependencies. Oniguruma
is located through its CMake package (vcpkg) or pkg-config (Homebrew/Linux).
With Homebrew's `lua@5.4`, use `-DCMAKE_PREFIX_PATH="$(brew --prefix);$(brew --prefix lua@5.4)"` and
`-DTJS_BISON="$(brew --prefix bison)/bin/bison"`. Aether's vcpkg toolchain and
installed packages can also be supplied normally.

The CTest groups need no commercial game. They cover provider lifetimes,
discovery and configuration decoding, text/font restoration, input, sprite
hotspots and image replacement, camera invalidation, pause and audio, object
graph serialization, bounded scene records, save directories, atomic save failure
recovery, Lua overrides and platform I/O. Lua tests execute a replaced CSX,
check native/Lua coexistence, relative image references, failed-script retries
and cache teardown. Game-local storage tests read existing saves, write through both URL
schemes, reopen the SDK, switch games and change cache directories. Tests include
Unicode game paths. The default build includes all registered test executables;
`AETHERKIRI_BUILD_ENTISGLS_TESTS=OFF` excludes them from product-only builds.

Android builds also provide the opt-in `aether_entisgls_android_host_test` target. Push its executable to a device and run it with `adb shell` to check initialization without a JVM or SDLActivity, offscreen GLES readback, POSIX file access, event delivery, OpenSL ES audio and repeated startup. The embedded Android provider uses these native services while the host supplies input, lifecycle, orientation and game/cache paths.

`.github/workflows/aether.yml` runs standalone tests on macOS and Linux without
private credentials. Game-specific JSON probes are local development artifacts
and are not part of this integration package.

## Scope

The provider targets traditional Cotopha CSX. It does not claim compatibility
with arbitrary Loquaty programs or every title using Entis codecs. Desktop and
mobile integrations provide their own presentation and lifecycle; Web embedding
is not supported. iOS validation covers ARM64 device compilation and simulator
provider-host gameplay, including Chinese text, progression and save/reload.
It does not establish physical-device or complete Aether IPA validation.
PRIMAL×HEARTS supplied the actual-game regression cases for
progression, save/load, lower-menu hover, START camera animation and save-screen
text replacement. These checks do not establish that every route or Cotopha
title is compatible. Auxiliary windows and full opening/ending movie playback
have not been validated with that game.

## Provenance and licenses

The integration started from upstream commit
`8235a2afc57cb3284fe76d53998fd1b99e6b3e41`; Git history records the adaptations.
Retain the existing SDK and third-party notices, including `EntisGLS/license.txt`,
`assets/compat/licenses`, and `assets/licenses/SDL3.txt`. The SDK has its own terms;
this integration does not relicense it. No commercial scripts, assets or saves
are included.
