# Implementation Plan - TimeSkip Feature & Version 4.9.0.0

Add a new **TimeSkip** timeline event feature to MikuMikuWorld for Aurora (MMW4A) on branch `4.9.0.0`. 

## Mathematical Core: Scaled Time Integration
Fundamentally, **TimeSkip** adds a discrete amount of scaled time to the timeline's distance-over-time calculation. The final scaled time (visual Y position / displacement) for any tick $T$ on a layer is the **sum of the scaled time from Speed Changes and the scaled time from Time Skips**:

$$\text{Final Scaled Time}(T) = \text{ScaledTime}_{\text{SpeedChanges}}(T) + \text{ScaledTime}_{\text{TimeSkips}}(T)$$

Where:
- $\text{ScaledTime}_{\text{SpeedChanges}}(T)$ is the integrated area under the speed curve ($\int_0^T \text{speed}(t) \, dt$).
- $\text{ScaledTime}_{\text{TimeSkips}}(T)$ is the step summation of all TimeSkips up to tick $T$:
  $$\text{ScaledTime}_{\text{TimeSkips}}(T) = \sum_{T_{\text{skip}} \le T} S_{\text{skip}}(T_{\text{skip}}) \times \text{TICKS\_PER\_BEAT}$$

A note placed at or after a TimeSkip event of $+S$ beats will render $S$ beats ahead in visual timeline distance until the playback cursor reaches the TimeSkip tick, at which point the note instantly jumps ahead by $S$ beats across frames.

---

## Proposed Changes

### Version & Branching
- Create branch `4.9.0.0` and set up git tracking.
- Update version to `4.9.0.0` in [CMakeLists.txt](file:///d:/Fiverr/MMW4A_v4.3.1_src/CMakeLists.txt) and [MikuMikuWorld.rc](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/MikuMikuWorld.rc).

---

### Core Data Models & Enums

#### [MODIFY] [TimelineMode.h](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/TimelineMode.h)
- Add `InsertTimeSkip` to `TimelineMode` enum, positioned between `InsertBPM` and `InsertTimeSign` / `InsertSpeedChange`.
- Add `TimeSkip` to `EventType` enum.

#### [MODIFY] [Score.h](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/Score.h)
- Define `struct TimeSkip`:
  ```cpp
  struct TimeSkip
  {
      static constexpr auto GROUP_MARKER{ICON_FA_LOCK};
      int ID{-1};
      int tick{0};
      float skip{0.0f}; // Distance offset in beats (e.g. +1.0 = +1 beat = +480 ticks)
      int layer_id = 0;
      uint8_t sublayer_id{0};
      float lane{0.0f};
      float width{1.0f};
      int marker{0};
      std::string comment;
  };
  ```
- Add `std::unordered_map<int, TimeSkip> timeSkips;` to `Score` struct.
- Add `nextTimeSkipID` identifier counter.

---

### Hotkeys & Toolbar Layout

#### [MODIFY] [ApplicationConfiguration.h](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/ApplicationConfiguration.h) & [ApplicationConfiguration.cpp](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/ApplicationConfiguration.cpp)
- Add `timelineTimeSkip` binding with default key `5` (`ImGuiKey_5`).
- Update toolbar hotkeys:
  - `timelineTap`: Key `1`
  - `timelineHold`: Key `2`
  - `timelineHoldMid`: Key `3`
  - `timelineBpm`: Key `4`
  - `timelineTimeSkip`: Key `5` *(NEW)*
  - `timelineSpeedChange`: Key `6` *(Shifted from 4)*
  - `timelineTimeSignature`: Key `7` *(Shifted from 5)*

---

### Texture & Resource Management

#### [MODIFY] [ResourceManager.cpp](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/ResourceManager.cpp)
- Register `skip_pos_1x.png`, `skip_pos_curr.png`, `skip_neg_1x.png`, `skip_neg_curr.png` noteskin textures.

---

### Mathematical Scaled Time & Rendering Engine

#### [MODIFY] [ScoreEditorTimeline.cpp](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/ScoreEditorTimeline.cpp) & [Score.cpp](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/Score.cpp)
- Implement combined scaled time calculation (sum of speed change integral + time skip offsets).
- Render `TimeSkip` events on timeline:
  - Sprite selection: `skip_pos_1x` / `skip_pos_curr` for positive skip values; `skip_neg_1x` / `skip_neg_curr` for negative values.
  - Draw formatted skip value text (e.g. `+1.0`, `-0.5`) inside the central black rectangle of the sprite.
- Support insertion, deletion, selection, box selection, dragging, and property editing for `TimeSkip` events.

---

### Serialization & File Specs

#### [MODIFY] [jsonIO.cpp](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/jsonIO.cpp) & [Score.cpp](file:///d:/Fiverr/MMW4A_v4.3.1_src/MikuMikuWorld/Score.cpp)
- Serialize and deserialize `TimeSkip` entities for both Sonolus format (`"TimeSkip"` archetype) and `.mmws` project format (`"timeSkips"` array).

#### [MODIFY] [mdfiles/charts.md](file:///d:/Fiverr/MMW4A_v4.3.1_src/mdfiles/charts.md)
- Add `TimeSkip` archetype and scaled time sum integration specifications to `charts.md`.

---

## Verification Plan

### Automated Build Verification
- Execute CMake Release build:
  ```powershell
  Stop-Process -Name "MikuMikuWorld" -ErrorAction SilentlyContinue; cmake --build build --config Release
  ```

### Manual Verification
1. Launch `MikuMikuWorld.exe` (v4.9.0.0).
2. Select TimeSkip tool using toolbar button or hotkey `5`.
3. Place positive and negative TimeSkip events on the timeline.
4. Verify notes after a TimeSkip render with instant vertical distance offset.
5. Play chart and verify notes jump across frames when crossing TimeSkip events.
6. Save chart to `.mmws` and Sonolus JSON, then reload to verify roundtrip serialization.
