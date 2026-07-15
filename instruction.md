# Build Instructions

This guide provides simple command-line instructions to compile the MikuMikuWorld rhythm editor into a Windows `.exe` and a macOS `.app` bundle using CMake.

---

## 1. Windows: Build `.exe` via Command Line

Ensure you have CMake installed and are using a command prompt with compile tools available (such as **Developer Command Prompt for VS 2022**).

### Commands:
```batch
# 1. Configure the build directory
cmake -B build -DCMAKE_BUILD_TYPE=Release

# 2. Compile the project
cmake --build build --config Release
```

### Result:
- The compiled executable will be located at:  
  `build\Release\MikuMikuWorld.exe`
- The `res` folder containing textures and translation scripts will be automatically copied next to the executable at:  
  `build\Release\res\`

---

## 2. macOS: Build `.app` Bundle via Terminal

Ensure you have Xcode Command Line Tools (`xcode-select --install`) and CMake (`brew install cmake`) installed.

### Commands:
```bash
# 1. Configure the build directory
cmake -B build -DCMAKE_BUILD_TYPE=Release

# 2. Compile the project
cmake --build build --config Release
```

### Result:
- The native macOS App Bundle will be created at:  
  `build/MikuMikuWorld.app`
- The resources folder is bundled directly inside the App package under:  
  `build/MikuMikuWorld.app/Contents/Resources/res/`
- To run the application from the terminal, execute:
  ```bash
  open build/MikuMikuWorld.app
  ```
