# Dependencies for the official EntisGLS source build

`EntisGLS/EntisGLS4.07.03/Makes/Android/jni/jni/Android.mk` requires
Loquaty's C++ sources and TinyGLTF. The SDK distribution does not contain them;
`EntisGLS/loquaty_lib_1.02` contains script libraries, documentation and Windows
tools, rather than the Loquaty C++ implementation.

Aether uses vcpkg for TinyGLTF, stb, nlohmann-json and the Loquaty sources. The engine builds the Loquaty translation units with platform-specific overlays in the build directory.

Standalone builds without vcpkg use the release archives in [official-entis-dependencies.json](official-entis-dependencies.json). CMake verifies each archive against its SHA-256 before extraction.

* [Loquaty 1.02](https://github.com/leshade/loquaty) uses the [Apache 2.0 license](../assets/licenses/Loquaty.txt).
* [TinyGLTF 2.9.7](https://github.com/syoyo/tinygltf) ships with [license and dependency notices](../assets/licenses/TinyGLTF.txt).
