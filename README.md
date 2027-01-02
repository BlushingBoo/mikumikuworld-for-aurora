**English** / [日本語](./README.ja.md)

# MikuMikuWorld for Aurora (MMW4A)

A C++20 / OpenGL rhythm game chart editor forked from [MikuMikuWorld](https://github.com/crash5band/MikuMikuWorld) and tailored for **Aurora** (Ensemble Stars-style 9-lane curved arc gameplay), now featuring an integrated real-time **Game Preview** and **MP4 Video Exporter**.

---

## Key Features

### Aurora Charting & Timeline
- **9-Lane Aurora Gameplay Format**: Taps, directional Flicks (Left / Right / Up / Down), Holds (Start, Normal/Skip/Hidden Mids, Ends), and simultaneous lines.
- **Layers & Sublayers**: Multi-layer timeline with sublayer inheritance, additive/multiplicative speed & opacity composition, one-click layer deletion with atomic Undo, and auto-focused layer creation.
- **Timeline Modifiers**: Speed Changes (with easing), Time Skips (early & late), Note Hiders, Connector Hiders, Early Window modifiers, BPM changes, Time Signatures, Waypoints, and Comments.
- **Custom SFX**: Per-note and per-connector SFX variants (`Default`, `Alt2`, `Alt3`, `Alt4`, `Mute`) and customizable sound packs with automatic container detection (MP3, WAV, FLAC, OGG Vorbis, Opus).
- **Editing Quality of Life**:
  - Visual **Copy History** with **Pin / Unpin** support.
  - **Middle-click** any non-sublayer hold node to select the entire hold (`Ctrl + Middle-click` to toggle).
  - Beat-fraction **Timeline Ruler** visually distinguishing 1/2, 1/3, 1/4, 1/6, 1/8, 1/16+ beat subdivisions.
  - Configurable granular **Chart Statistics** (Taps, Flicks, Holds, Hold Ticks, Modifiers, Speed Changes, Time Skips, Note/Connector Hiders, Sublayers, Hidden Notes, Total, Combo, NPM, NPS/KPS, Difficulty).
  - Normalized `_autosave` recovery and resilient `.gz` chart import.

### Charting Together
- **Cross-Platform Sessions**: Edit the same chart at the same time with others in MMW4A or the web editor [Aurora Eclipse Editor](https://github.com/BlushingBoo/aurora-eclipse-editor), through the same invite links. The toolbar has the network menu, **Quick connect**, disconnect and the connection status.
- **Others at a Glance**: Everyone's cursor, name and selection on the timeline, and a **Chat** that can be moved and resized anywhere in the window.
- **Songs Come Along**: The song goes directly from one person to the other (WebRTC), not through the server. Received songs go to `shared_songs`, a folder of your choice, or wherever you say for each song.
- **Host Rules**: Whoever shares a chart is its host, marked with a crown. Only the host can change the song, open another chart for everyone, hand the role over, and remove someone for the rest of the session, optionally rolling the chart back to before that person's first edit.

### In-Editor Game Preview
- **Accurate 9-Receptor Aurora Bowl**: Calibrated curved judgment arc, top-center spawn portal, ESM approach curve, reverse-speed note support, and FBO-fused seamless hold connectors (zero segment overlap artifacts).
- **Sonolus-Style Particles**: 5-sprite tinted hit effects, inward-spraying hold star particles, and fully configurable 6×3 Hex particle colors.
- **Customizable Appearance**:
  - Separate **Preview Noteskin** and **Preview Stageskin** (`res/textures/stageskins/<Name>/` supporting `portal.png`, `receptor.png` with 200×200 resolution scaling, Sonolus-style bent `arc.png`, or full `stage.png`).
  - Independent sliders for Note Speed (1–20), Note Size, Particle Size, Lane Balls Size, Star Spray Distance, Connector Opacity, and Background Blur / Mask.
- **Interactive Controls**: Mouse-wheel / drag / arrow-key scrubbing, waypoint markers on the scrub bar, current segment HUD, and **Lock Playback** mode for touchscreen playtesting.

### YouTube-Ready MP4 Video Export
- **High-FPS Offscreen Rendering**: Export at **720p** or **1080p** and **30 / 60 / 120 / Custom FPS** using **H.264** or **H.265 (HEVC)** via FFmpeg.
- **Offline Audio Mixer**: Mixes chart music (aligned to `musicOffset`, with optional pre-start fade-in) and all note/hold sound effects into 48 kHz stereo audio.
- **Custom Image or Video Backgrounds**: Supports static images or looping video backgrounds with blur, RGBA mask, **Chart Music Offset Sync**, signed 3-decimal **Video Offset** (negative delays with black padding, positive seeks), **Fade In / Fade Out**, and **Custom Time Range** sync (`Also applies to video`).
- **Pure-OpenGL Intro Slide**: Session-only customizable intro card with album cover art, pop-out accent triangle, free-form chart level stamp (e.g. `28+`), title, and multi-line credits rendered directly in OpenGL.
- **Pre-Start Delay**: Suppresses early notes/SFX and smoothly fades in music before chart start.

---

## Requirements

- **OS**: 64-bit Windows 10/11 (primary), macOS, or Linux.
- **Windows Runtime**: [Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- **GPU**: OpenGL 3.3+ (4.6 Core recommended) with up-to-date drivers.
- **Video Export *(Optional)***: `ffmpeg` installed in `PATH` or `ffmpeg.exe` placed next to `MikuMikuWorld.exe` (official Gyan.dev / BtbN `ffmpeg-release-essentials` recommended on Windows).

---

## Building from Source & Documentation

- **Build & Runtime Setup**: See [instruction.md](./instruction.md)
- **Dependencies & Portability**: See [DEPENDENCIES.md](./DEPENDENCIES.md)
- **Contributing Translations**: See [TRANSLATION.md](./TRANSLATION.md)
- **Keybinds Reference**: Open [readme.html](./readme.html) in a browser

---

## Translations

- 日本語 (Japanese) by @sevenc_nanashi
- Español (Spanish) by @mi.honesta.reaccion
- Русский (Russian) by @\_notfallen\_
- Tiếng Việt (Vietnamese) by @uwulovecrosshand
- 한글 (Korean) by @fjordic
- Türkçe (Turkish) by @sctech-tr
