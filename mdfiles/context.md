# Project Context - MikuMikuWorld Chart Editor Modifications

This document outlines the basic structure of the **MikuMikuWorld** project, the features/bugfixes we have worked on, and the key source files most commonly edited for timeline and editor adjustments.

---

## 1. What We Are Doing
We are updating and debugging a desktop chart editor for rhythm games (MikuMikuWorld). Our focus is on fixing bugs and improving features related to:
* **Speed Changes**: Positioning, text sizing, text visibility, independent values, and click hitboxes.
* **Timeline Controls**: Dragging speed changes, restricting lane snapping, remapping shortcut keys, and preventing phantom note generation.
* **Modifier Keys**: Re-implementing interpolation toggling (`Y` key), marker keys (`M`, `N`), and remapping Redo (`Ctrl+Shift+Z`) to avoid hotkey conflicts.
* **Audio Sinks**: Resolving play offset issues when starting audio playback.

---

## 2. Project Architecture & Directory Layout

```
MMW4A_v4.3.1_src/
├── MikuMikuWorld/              # Core application source code
│   ├── Audio/                  # Audio engine and manager (Miniaudio wrapper)
│   │   ├── AudioManager.cpp
│   │   └── AudioManager.h
│   ├── res/                    # Textures, sound files, translations
│   ├── Score.h / Score.cpp     # Data structures representing notes, holds, speed changes
│   ├── ScoreContext.cpp / .h   # Managing score editing state (selections, undo/redo, paste)
│   ├── ScoreEditor.cpp / .h    # Main UI wrapper, window initialization, key shortcuts
│   ├── ScoreEditorTimeline.cpp # Main timeline viewport drawing, note rendering, input logic
│   └── ScoreEditorWindows.cpp  # Sidebar panels (properties, layer manager, presets, etc.)
└── MikuMikuWorld.sln           # Visual Studio MSBuild solution file
```

---

## 3. Mostly Used Files & Their Roles

Here are the primary files where modifications happen:

### 1. `ScoreEditorTimeline.cpp` / `ScoreEditorTimeline.h`
* **Role**: Handles rendering of the grid, drawing notes/hold steps/speed changes, capturing mouse clicks in coordinates, rendering preview placement notes under the cursor, and evaluating hitboxes.
* **Key Sections**:
  * `update()`: Main window loop, calculates mouse coordinates, updates scroll offsets, and controls `mouseInTimeline` bounds checks.
  * `updateNotes()`: Loops through notes/speed changes and calls drawing functions.
  * `updateSpeedChange()` / `speedChangeNoteControl()`: Hitbox calculations and selection handling for speed changes.
  * `updateNote()` / `noteControl()`: Hitbox calculations and selection handling for standard notes.
  * `isNoteVisible()`: Returns whether notes fall in the visible Y range and valid lane X range.
  * `handleKeyboardShortcuts()`: Intercepts keys (like `Y` for easing, `M` to mark, `N` to clear marker) while notes/speed changes are selected or hovered.

### 2. `ScoreEditor.cpp` / `ScoreEditor.h`
* **Role**: Controls toolbar layout, menus, toolbars, playback state, and edits global state in response to hotkeys (e.g. WASD keys changing speed values).
* **Key Sections**:
  * Keyboard shortcut blocks for modifying speed change values.

### 3. `ScoreEditorWindows.cpp`
* **Role**: Implements the ImGui panels displayed alongside the timeline.
* **Key Sections**:
  * `addFloatProperty()` / Property panels: Displays and handles editing fields for selected notes/speed changes (snapping offsets, comments, etc.).

### 4. `ScoreContext.cpp` / `ScoreContext.h`
* **Role**: Coordinates chart operations (pasting, selection clearing, history pushing).
* **Key Sections**:
  * `confirmPaste()`: Instantiates copied notes/speed changes onto the score grid.

### 5. `Score.h` / `Score.cpp`
* **Role**: Declares the primary structures (`Note`, `SpeedChange`, `HoldNote`) and metadata of the rhythm chart.

### 6. `ApplicationConfiguration.h`
* **Role**: Declares the keyboard bindings and configuration structures.
* **Key Sections**:
  * Input bindings definitions (e.g., Redo shortcut).

### 7. `Audio/AudioManager.cpp`
* **Role**: Wraps Miniaudio initialization, loading audio files, handling seeking, and syncing the play head position with the timeline cursor.
