# Building MikuMikuWorld

This document details how to build the MikuMikuWorld rhythm editor from source on Windows, macOS, and Linux using the new CMake build system.

---

## 1. Prerequisites (All Platforms)
- **CMake**: Version 3.20 or newer is required to configure the project.
- **Git**: Required to checkout submodules and download dependencies during the build.
- **C++20 Compiler**: A compiler supporting C++20 (GCC 10+, Clang 10+, MSVC 19.30+).

---

## 2. Windows Build Instructions

### Option A: Using Visual Studio 2022 (Recommended)
1. Ensure the **Desktop development with C++** workload is installed.
2. Open Visual Studio 2022 and select **Open a local folder**.
3. Choose the root folder of the repository (`MMW4A_v4.3.1_src`).
4. Visual Studio will automatically detect the `CMakeLists.txt` file and configure the project.
5. In the top dropdown menu, select `MikuMikuWorld.exe` as the startup item and choose the build configuration (e.g., `x64-Release`).
6. Click **Build > Build All** or press `F5` to compile and run.

### Option B: Using the Command Line (MSVC / MinGW / Ninja)
1. Open your developer command prompt (e.g. *Developer Command Prompt for VS 2022*).
2. Configure the project:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   ```
3. Compile the binary:
   ```bash
   cmake --build build --config Release
   ```
4. The executable `MikuMikuWorld.exe` along with the resources folder `res` will be generated in `build/Release` (or `build/` depending on the generator).

---

## 3. macOS Build Instructions

### Prerequisites
1. Install the **Xcode Command Line Tools**:
   ```bash
   xcode-select --install
   ```
2. Install **CMake** via Homebrew:
   ```bash
   brew install cmake
   ```

### Compile the Application (.app Bundle)
1. Configure the CMake project:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   ```
2. Build the application:
   ```bash
   cmake --build build --config Release
   ```
3. A native macOS App Bundle `MikuMikuWorld.app` will be created under `build/` with the resources directory `res/` bundled inside (`MikuMikuWorld.app/Contents/Resources/res`).
4. To launch the app, run:
   ```bash
   open build/MikuMikuWorld.app
   ```

---

## 4. Linux Build Instructions

### Prerequisites (Ubuntu/Debian example)
1. Install compilation tools and dependencies:
   ```bash
   sudo apt-get update
   sudo apt-get install -y \
     build-essential \
     cmake \
     git \
     libx11-dev \
     libxrandr-dev \
     libxinerama-dev \
     libxcursor-dev \
     libxi-dev \
     libgl1-mesa-dev \
     libglu1-mesa-dev \
     libxxf86vm-dev \
     libasound2-dev \
     libdbus-1-dev
   ```

### Compile the Application
1. Configure the CMake project:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   ```
2. Compile the binary:
   ```bash
   cmake --build build --config Release
   ```
3. The executable `MikuMikuWorld` along with the copied `res/` assets folder will be located in the `build/` directory.
4. Run the editor:
   ```bash
   ./build/MikuMikuWorld
   ```
