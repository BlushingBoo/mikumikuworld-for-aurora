# About MikuMikuWorld (MMW4A / Chart Cyanvas & Sonolus Edition)

**MikuMikuWorld** is a high-performance, cross-platform rhythm game chart editor written in modern C++20 and OpenGL. Designed specifically for charting **Project SEKAI: Colorful Stage!**, **Chart Cyanvas**, and **Sonolus** custom engine targets, it offers a visual workspace with fine-grained control over note placement, timeline speed dynamics, visibility masking, and sublayer organization.

---

## 📌 Project Overview

- **Repository**: [MikuMikuWorld for Chart Cyanvas](https://github.com/sevenc-nanashi/MikuMikuWorld)
- **Primary Language**: C++20
- **GUI Framework**: Dear ImGui (custom dark theme, multi-window layout, docking)
- **Rendering API**: OpenGL 3.3 Core Profile (GLFW / GLAD)
- **Audio Engine**: Miniaudio / Soloud (supports `.wav`, `.mp3`, `.ogg`, `.flac`, hit sound synthesis, audio waveforms, playback speed scaling)
- **Supported Formats**: `.mmws` (Native MikuMikuWorld Score), `.usc` (Universal Score Chart), `.sus` (Sliding Universal Score), Sonolus Engine JSON/Array serialization
- **Target OS**: 64-bit Windows 10 or higher (x64)

---

## 🚀 Key Features

### 🎵 Note & Timeline Elements
- **Standard & Advanced Notes**: Tap, Critical, Hold Starts, Hold Ends, Step/Mid Holds, Damage Notes, Trace Notes, and Friction Notes.
- **Flick Directional Modifiers**: Up, Down, Left, Right flick directions with visual indicators.
- **Guide Lines & Waypoints**: Custom colored guide lines with customizable easing curves and control points.
- **Lane-Based Speed Changes (Hi-Speed)**:
  - Lane-positioned speed changes directly integrated into sublayer timeline lanes.
  - Supports linear and custom easing/interpolation profiles between speed changes.
- **Time Skips**:
  - Precision timeline skips with previous and next speed change linkage (`prevTimeScaleChange` and `nextTimeScaleChange`).
  - Supports positive and negative speed product multipliers.
- **Hiders (Visibility Masking)**:
  - Masking and opacity manipulation (-100% to 100%) for notes and connectors.
  - Interpolation support (`Y` toggle) and reset shortcut (`Q`).

### 🛠 Sublayers & Grouping System
- **Sublayer Grouping**: Link notes, holds, speed changes, time skips, and hiders into sublayer groups for synchronized moving, transformation, and preset saving.
- **Granular Interaction Controls**:
  - **Single Click**: Targets and modifies individual member properties.
  - **Click Release (LMB Up)**: Expands selection to the full sublayer group.
  - **Drag-Move**: Translates entire sublayers across lanes and ticks seamlessly.
  - **Dragbox Selection**: Selects exact bounded objects during dragbox drawing and expands on release.
  - **Ctrl + Click**: Deselects the entire sublayer group.

### 💾 Presets & Serialization
- **Comprehensive Preset Manager**: Save and load custom patterns containing Notes, Holds, Speed Changes, Time Skips, and Hiders.
- **Sonolus Compatibility**: Native serialization of `TimeScaleGroup`, `TimeScaleChange`, `TimeSkip`, and `Hider` archetypes.

### 🎧 Audio & Timeline Tools
- Interactive waveform visualizer with adjustable height and sensitivity.
- Real-time metronome and hit sound sound-effects per note type.
- Fine-grained note snapping (divisions up to 1/192) and support for decimal lane positions and widths.
- Multilingual localization support (English, Japanese, Spanish, Russian, Vietnamese, Korean, Turkish).

---

## 💻 Building from Source

### Prerequisites
- **Visual Studio 2022** (MSVC C++20 toolset)
- **64-bit Windows 10/11**
- **OpenGL 3.3+** compatible GPU drivers

### Building via MSBuild / Visual Studio
```cmd
# Clone repository
git clone https://github.com/mUsman2003/MikuMikuWorld.git
cd MikuMikuWorld

# Build Release x64 binary
MSBuild.exe MikuMikuWorld.sln /p:Configuration=Release /p:Platform=x64 /maxcpucount
```

The compiled binary will be placed under the `x64/Release/` directory.

---

## 🌐 Localization & Translation

Language files are located in `MikuMikuWorld/res/i18n/`.
Translations can be added or expanded by creating/editing CSV localization files.

---

## 📜 License & Credits

- Original MikuMikuWorld by **crash5band**
- Chart Cyanvas & Sonolus Edition by **sevenc-nanashi**, **mUsman2003**, and contributors
