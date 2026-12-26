# Build & Runtime Instructions

This guide covers building **MikuMikuWorld for Aurora (MMW4A)** from source on Windows, macOS, and Linux, as well as setting up optional runtime assets (FFmpeg, Noteskins, Stageskins, and Sound Packs).

---

## Prerequisites (All Platforms)

- **Git** (with submodules initialized: `git submodule update --init --recursive`)
- **CMake 3.20+**
- **C++20 Compiler**: MSVC 2022 (19.30+), Clang 10+, or GCC 10+
- **OpenGL 3.3+ / 4.6** graphics driver
- *(Optional, for Preview Video Export)* **FFmpeg** (7.x or newer with `libx264`, `libx265`, `aac`, and video filters `scale`, `crop`, `fps`, `setpts`, `boxblur`, `drawbox`, `tpad`, `fade`, `overlay`, `vflip`)

---

## 1. Windows

### Option A: Build via CMake (Recommended for Fresh Clones)

Open a **Developer Command Prompt for VS 2022** (or PowerShell with VS Build Tools) and run:

```powershell
# 1. Configure (fetches GLFW, portable-file-dialogs, libogg, libopus, opusfile)
cmake -B build -DCMAKE_BUILD_TYPE=Release

# 2. Compile
cmake --build build --config Release
```

**Output:**
- Executable: `build\Release\MikuMikuWorld.exe`
- Copied assets: `build\Release\res\` and `build\Release\readme.html`

### Option B: Build via Visual Studio 2022 / MSBuild (`MikuMikuWorld.sln`)

The Visual Studio solution links against the CMake-fetched dependencies under `build\_deps\` (`portable-file-dialogs`, `ogg`, `opus`, `opusfile`). On a fresh clone, run the CMake configure + build step once first to populate `build\_deps\`, then build with MSBuild:

```powershell
& "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe" MikuMikuWorld.sln /p:Configuration=Release /p:Platform=x64
```

**Output:**
- Primary output: `x64\Release\MikuMikuWorld.exe` (with `x64\Release\res\` and `x64\Release\readme.html`)
- Post-build copy: `..\MMW4A_v4.3.1_Output\` (copies `MikuMikuWorld.exe`, `res\`, `readme.html`, and `ffmpeg.exe` if present in `x64\Release\`)

---

## 2. macOS: Build `.app` Bundle

Install Xcode Command Line Tools (`xcode-select --install`) and CMake (`brew install cmake`):

```bash
# 1. Configure
cmake -B build -DCMAKE_BUILD_TYPE=Release

# 2. Compile
cmake --build build --config Release

# 3. Launch
open build/MikuMikuWorld.app
```

**Output:**
- Native App Bundle: `build/MikuMikuWorld.app`
- Bundled resources: `build/MikuMikuWorld.app/Contents/Resources/res/`

---

## 3. Linux

Install system development libraries (Ubuntu/Debian example):

```bash
sudo apt-get update && sudo apt-get install -y \
  build-essential cmake git zlib1g-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
  libgl1-mesa-dev libglu1-mesa-dev libxxf86vm-dev libasound2-dev libdbus-1-dev
```

Configure and build:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/MikuMikuWorld
```

---

## 4. Runtime Setup (Video Export & Custom Skins)

### FFmpeg for Game Preview MP4 Export
To enable **Export Preview Video (MP4)** in the Game Preview tab:
- **Windows:** Download an official release build of FFmpeg (e.g., Gyan.dev or BtbN `ffmpeg-release-essentials`) and place `ffmpeg.exe` next to `MikuMikuWorld.exe`, or add `ffmpeg` to your system `PATH`.
- **macOS / Linux:** Install via package manager (`brew install ffmpeg` or `sudo apt install ffmpeg`) so `ffmpeg` is available on `PATH`.

### Custom Noteskins
Drop skin folders into `res/textures/timeline/<SkinName>/` next to the executable (selectable independently for **Timeline** and **Preview** in **Options**).

### Custom Stageskins (Game Preview)
Drop stageskin folders into `res/textures/stageskins/<SkinName>/` next to the executable (selectable in **Options → Preview → Preview Stageskin**). Supported optional PNG files:
- `portal.png` *(or `spawn.png` / `note_spawn.png`)* — Top-center spawn portal (scales with image resolution treating `200×200` as `1.0×`, e.g. `450×450` renders `2.25×` larger for outer glow).
- `receptor.png` *(or `lane_ball.png` / `judgment.png`)* — The 9 judgment arc receptors (scales with resolution treating `200×200` as `1.0×`).
- `arc.png` *(or `judgment_line.png` / `judgeline.png`)* — Sonolus-style vertical cross-section sprite (e.g. `1×32`) stretched and bent smoothly along the entire judgment arc.
- `stage.png` *(or `stage_cover.png`)* — Full 16:9 stage overlay replacing the judgment arc.

Any omitted file automatically falls back to the default procedural Aurora stage element.

### Custom Sound Packs
Drop sound pack folders into `res/sound/<PackName>/` next to the executable (`perfect*.mp3`, `flick*.mp3`, `tick*.mp3`, `connect*.mp3`). Container format is auto-detected by magic bytes (MP3, WAV, FLAC, OGG Vorbis, Opus).
