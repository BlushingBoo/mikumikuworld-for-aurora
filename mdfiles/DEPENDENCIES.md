# Dependencies Report

## Summary
- **Total Dependencies**: 11 (including libraries, font assets, and platform SDKs)
- **Cross-Platform Dependencies**: 10 (Dear ImGui, GLFW, GLAD, DirectXMath, miniaudio, stb_image, stb_vorbis, JSON for Modern C++, cpp-httplib, zlib)
- **Windows-Only Dependencies**: 1 (Windows SDK / Win32 API)
- **Build Tools**: Visual Studio / MSBuild, Ruby (Rake), NSIS (Nullsoft Scriptable Install System), 7-Zip

---

## Dependency Table

| Library | Version | Purpose | Used In | Platform | Notes / How Included |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Dear ImGui** | v1.92.5 | GUI framework for the editor interface | `ImGuiManager.cpp`, `ScoreEditorWindows.cpp`, `UI.cpp`, and other editor screens | Cross-platform | Required. Included manually as source files inside `Depends/ImGui` and compiled directly with the project. |
| **GLFW** | 3.4 | Window creation, OpenGL context management, and input handling | `main.cpp`, `Application.cpp`, `OpenGlLoader.cpp` | Cross-platform | Required. Included as precompiled static library (`glfw3.lib`) and headers under `Depends/GLFW`. |
| **GLAD** | 0.1.36 | OpenGL loader for dynamic function pointer retrieval (OpenGL 4.6 Core + s3tc extension) | `OpenGlLoader.cpp`, `Rendering/` components | Cross-platform | Required. Included as source file (`glad.c`) under `Depends/glad` compiled directly with the project. |
| **DirectXMath** | 3.20b | SIMD-accelerated math/linear algebra for vertex transformations and rendering matrices | `Rendering/Camera.cpp`, `Rendering/Quad.cpp`, `Rendering/Renderer.cpp`, `Rendering/VertexBuffer.cpp` etc. | Cross-platform | Required. Included as header-only library under `Depends/DirectXMath/Inc` in search path. |
| **miniaudio** | v0.11.23 | Audio playback engine, device management, and volume controls | `Audio/Sound.cpp`, `Audio/Sound.h`, `Audio/AudioManager.cpp` | Cross-platform | Required. Included as header-only library under `Depends/miniaudio`, implementation generated in `Audio/Sound.cpp`. |
| **stb_image** | v2.30 | Single-file public domain image loading | `Rendering/Texture.cpp`, `OpenGlLoader.cpp` | Cross-platform | Required. Included as header-only library under `Depends/stb_image`, implementation generated in `OpenGlLoader.cpp`. |
| **stb_vorbis** | v1.22 | Single-file public domain Ogg Vorbis audio decoding | `Audio/Sound.cpp`, `Audio/Sound.h` | Cross-platform | Required. Included as source file under `Depends/stb_vorbis` and compiled directly with the project. |
| **JSON for Modern C++** | 3.12.0 | Serialization/deserialization of chart files, configuration, and settings | `Score.cpp`, `Application.cpp`, `ApplicationConfiguration.cpp`, etc. | Cross-platform | Required. Included as header-only library under `Depends/json` in search path. |
| **cpp-httplib** | 0.30.1 | Single-file header-only C++ HTTP client/server (specifically gzip compression helpers) | `Score.cpp` (uses gzip compressor/decompressor) | Cross-platform | Required. Included as a Git submodule under `Depends/cpp-httplib` and headers in search path. |
| **zlib** | 1.3.2 | General-purpose data compression (deflate/gzip algorithms) | Linked by `cpp-httplib` for chart file compression/decompression | Cross-platform | Required. Linked statically as `zlibstatic.lib` (`zlibstaticd.lib` in Debug) under `Depends/zlib/lib`. |
| **Windows SDK / Win32 API** | Windows 10/11 SDK | Operating system interface (Window procedure subclassing, registry, locale detection, native dialogs, drag & drop, file metadata) | `main.cpp`, `Application.cpp`, `IO.cpp`, `File.cpp`, `Utilities.cpp` | Windows-only | Required. Included via standard system headers (`<Windows.h>`, `<commdlg.h>`, etc.) and linked system libraries (`opengl32.lib`, `Version.lib`). |
| **FontAwesome (Solid)** | 5.x | Icon font for editor controls, toolbar buttons, and properties panels | `ImGuiManager.cpp` and throughout UI code via `IconsFontAwesome5.h` | Cross-platform | Required. Font file loaded at runtime from `res/fonts/fa-solid-900.ttf`, macro defines in `IconsFontAwesome5.h`. |
| **Noto Sans CJK** | Noto CJK | Standard fallback font supporting English, Japanese, Korean, Russian, etc. character sets | `ImGuiManager.cpp` | Cross-platform | Required. TTC font loaded at runtime from `res/fonts/NotoSansCJK-Regular.ttc`. |

---

## Build System
The project's build system is structured as follows:
- **Build Configurations**: Managed through a Visual Studio 2022 Solution (`MikuMikuWorld.sln`) containing a C++ project file (`MikuMikuWorld.vcxproj`). Preprocessor settings target C++20 (`stdcpp20`).
- **Dependency Management**: Dependencies are manually vendored and managed under the `/Depends` directory at the root:
  - Precompiled binary static libraries (`glfw3.lib`, `zlibstatic.lib`) are checked directly into version control.
  - Submodules are used for `cpp-httplib`.
  - Header-only and source-compiled libraries are referenced in `AdditionalIncludeDirectories` and compiled as part of the main executable.
- **Automation**: A Ruby `Rakefile` is used to automate build-related tasks on Windows:
  - `build:msbuild`: Compiles the project using VS `msbuild` in Release (x64) mode.
  - `build:copy`: Copies the compiled binaries and assets (under `res/`) to a `build/` directory.
  - `build:installer`: Automatically reads the version number from `MikuMikuWorld.rc` and builds a Windows setup installer via NSIS (`makensis` using `installerBase.nsi`).
  - `build:zip`: Packages the build files into a `.zip` file using 7-Zip.
  - `check:translation`: Computes localization completion percentages by analyzing CSV template files inside `res/i18n`.

---

## Third-Party Components
All bundled third-party libraries are located in the `Depends/` folder:
- **cpp-httplib** (`Depends/cpp-httplib`): Managed as a submodule. Used for gzip compression.
- **DirectXMath** (`Depends/DirectXMath`): MIT open-source vector math library.
- **GLFW** (`Depends/GLFW`): Precompiled binaries and headers for windowing and input callbacks.
- **ImGui** (`Depends/ImGui`): Dear ImGui library including the GLFW and OpenGL 3 backends.
- **glad** (`Depends/glad`): OpenGL loader generated for OpenGL 4.6 Core Profile with texture compression support.
- **json** (`Depends/json`): Niels Lohmann's JSON parser.
- **miniaudio** (`Depends/miniaudio`): Audio engine and playback device wrapper.
- **stb_image** (`Depends/stb_image`): Single-file public domain PNG/JPG loader.
- **stb_vorbis** (`Depends/stb_vorbis`): Ogg Vorbis audio decoder.
- **zlib** (`Depends/zlib`): Data compression libraries (specifically precompiled static libraries for MSVC).

---

## Platform-Specific Code
The repository contains several key integrations with the Windows operating system via the **Win32 API/Windows SDK** (`<Windows.h>`):

1. **Window Procedure Subclassing (`main.cpp`, `Application.cpp`)**:
   - The application intercepts window messages by subclassing the GLFW-created window procedure using `SetWindowLongPtrW(hwnd, GWLP_WNDPROC, ...)` and `GetWindowLongPtrW`.
   - Handles `WM_DROPFILES` to receive drag-and-dropped audio or chart files (`DragQueryFileW` and `DragFinish`).
   - Hooks `WM_ENTERSIZEMOVE` / `WM_EXITSIZEMOVE` to track window resizing/dragging state.
   - Listens to `WM_TIMER` (`SetTimer`) to update the application layout dynamically while the window is being dragged/resized (which ordinarily blocks GLFW's event loop).
2. **Native File Dialogs (`File.cpp`)**:
   - The `FileDialog` class wraps the Win32 Common Dialog APIs `GetOpenFileNameW` and `GetSaveFileNameW` using the `OPENFILENAMEW` struct to show standard Windows open and save file dialogs.
3. **Application Version Metadata (`Application.cpp`)**:
   - Reads version information directly from the compiled `.exe` using the Windows Version API: `GetFileVersionInfoSizeW`, `GetFileVersionInfoW`, and `VerQueryValueW`.
4. **Native Dialog Boxes (`IO.cpp`, `main.cpp`)**:
   - Displays native message dialogs (e.g. error alerts, unsaved changes confirmation) using `MessageBoxExW`.
5. **Character Encoding Conversions (`IO.cpp`)**:
   - Translates wide-character strings (UTF-16) to multi-byte strings (UTF-8) and vice-versa using `WideCharToMultiByte` and `MultiByteToWideChar`.
6. **Command-Line Parsing (`main.cpp`)**:
   - Uses `CommandLineToArgvW(GetCommandLineW(), &argc)` to parse command-line arguments as Unicode wide-character strings.
7. **System Locale Detection (`Utilities.cpp`)**:
   - Determines the active user's system locale using `GetUserDefaultLocaleName`.

---

## Portability Assessment

### Portability Status: **Semi-Portable (Requires Refactoring)**

The project uses mostly cross-platform dependencies, which are fully supported on macOS and Linux. However, it cannot be compiled on other platforms in its current state due to build system and source code lock-in on the Windows API.

#### 1. Portability of Key Libraries
- **Dear ImGui, GLFW, GLAD, OpenGL**: Fully portable. They run natively on macOS (with OpenGL or Metal) and Linux (with X11 or Wayland).
- **miniaudio**: Extremely portable. It wraps WASAPI on Windows, CoreAudio on macOS, and ALSA/PulseAudio/JACK on Linux automatically.
- **DirectXMath**: Despite its name, this is a header-only library under a permissive MIT license. It supports SSE2/AVX instructions on x86/x64 platforms and ARM64 NEON instructions on macOS/Linux using GCC or Clang. It is portable.
- **cpp-httplib, nlohmann/json, zlib, stb_image, stb_vorbis**: Highly portable, standard C++ libraries.

#### 2. Major Portability Blockers
- **Visual Studio Project Files (`.vcxproj` / `.sln`)**: macOS and Linux systems do not run MSBuild projects natively. 
  * *Remedy*: Write a `CMakeLists.txt` build configuration for the repository.
- **Win32 Window Message Interceptions (`main.cpp`, `Application.cpp`)**: Subclassing the window procedure is Win32-only.
  * *Remedy*: Abstract drag-and-drop handling via GLFW's built-in callback `glfwSetDropCallback`. Abstract timer and resizing logic to utilize GLFW window refresh/size callbacks instead of Win32 `WM_TIMER` and `WM_ENTERSIZEMOVE`.
- **Win32 Common File Dialogs (`File.cpp`)**: The file picker depends on `GetOpenFileNameW` and `GetSaveFileNameW`.
  * *Remedy*: Abstract file dialog calls into a cross-platform wrapper like [portable-file-dialogs](https://github.com/samhocevar/portable-file-dialogs) or [tinyfiledialogs](https://github.com/nativetoolkit/tinyfiledialogs).
- **Windows System APIs (`Utilities.cpp`, `IO.cpp`, `main.cpp`)**:
  * Locale checking (`GetUserDefaultLocaleName`) must be replaced with standard C++ `std::locale` or platform-specific checks.
  * Native message boxes (`MessageBoxExW`) should be replaced with portable dialog libraries or ImGui popup widgets.
  * Version extraction from the binary metadata (`GetFileVersionInfoW`) needs to be replaced with a macro define resolved at compile time.
  * Unicode command-line parsing (`CommandLineToArgvW`) must be normalized to standard cross-platform `main(int argc, char** argv)`.
- **Precompiled Binary Libraries (`Depends/GLFW/lib`, `Depends/zlib/lib`)**: The static `.lib` archives are compiled only for Windows (MSVC).
  * *Remedy*: On Linux/macOS, link to system packages (e.g. GLFW and zlib installed via `apt` or `brew`) or use CMake to compile them from source.
