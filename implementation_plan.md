# Speed Changes as Timeline Notes & Interpolation

This plan outlines the architecture changes required to turn `SpeedChange` objects into standard timeline notes, implement speed interpolation with sublayers, and add the new "Quantize" feature.

## User Review Required

> [!IMPORTANT]
> **Sublayer Interpolation Approximation**: When both a parent layer and a sublayer are interpolating speed simultaneously, we need to approximate the product curve for Sonolus serialization. Standard Sonolus only supports linear interpolation between two points. The product of two linear interpolations is a quadratic curve. 
> To "approximate a curve", I propose inserting extra intermediate `TimeScaleChange` entities in the exported JSON at fixed intervals (e.g., every 1/16th beat or every few ticks) during the overlapping interpolation regions. 
> **Question**: Is this approximation approach acceptable, and what resolution (interval) would you prefer for the generated intermediate points?

> [!IMPORTANT]
> **Beat 0 Default Speed Change**: You mentioned keeping the beat 0 speed change on the side. Should it remain locked to the side UI entirely, or should it just be clamped to tick 0 but still be drawn with the new UI styles?

> [!IMPORTANT]
> **Serialization of New Attributes**: MikuMikuWorld reads/writes Sonolus format. Since standard `TimeScaleChange` doesn't have `lane` or `width`, I plan to store these new `lane`, `width`, and `interpolation` attributes inside the `#DATA` or similar custom data array in the exported JSON, so they persist across loads.

## Proposed Changes

### `MikuMikuWorld/Score.h` & `MikuMikuWorld/Tempo.h`
Summary of changes to the core data structures.

#### [MODIFY] Score.h
- Add `float lane` and `float width = 1.0f` to `struct SpeedChange` to make it positionable.
- Add `bool interpolation` flag to `struct SpeedChange`.
- Ensure these new fields are properly initialized and handled when cloning/copying speed changes.

### `MikuMikuWorld/Score.cpp`
Summary of serialization updates.

#### [MODIFY] Score.cpp
- Update `serializeScore` and `deserializeScore` to read/write `lane`, `width`, and `interpolation` to/from the custom JSON fields.
- **Sublayer Magic for Interpolation**: Modify the export logic to resolve implicit/explicit speed changes into a flattened list of `TimeScaleChange` events. 
- Implement the quadratic curve approximation by generating intermediate linear `TimeScaleChange` nodes when a parent layer and sublayer are simultaneously interpolating.

### `MikuMikuWorld/ScoreEditorTimeline.cpp`
Summary of UI, rendering, and interaction updates.

#### [MODIFY] ScoreEditorTimeline.cpp
- **Drawing Speed Changes**: 
  - Stop drawing speed changes in the side margin (except the beat 0 base speed).
  - Draw them on the timeline grid using `lane` and `tick`.
  - Dynamically determine if a speed change is an `EaseStart`, `EaseMid`, `EaseEnd`, or `None` by checking the `interpolation` flag of it and its preceding speed change on the same layer.
  - Pick from the 8 new textures (`speed_change_negative`, `speed_change_positive_ease_mid`, etc.) based on the speed value (`< 0` or `>= 0`) and the ease state.
  - Render the numeric speed value in the center of the drawn icon.
- **Interactions**:
  - Remove locks that prevented sublayer speed changes from being dragged.
  - Allow `SpeedChange` items to be selected, dragged (modifying both tick and lane), and resized (if applicable) alongside normal notes.
- **Quantize Feature**:
  - Add a "Quantize" option to the right-click context menu (and bind a hotkey shortcut).
  - Implement quantize logic: For all selected notes and speed changes, calculate their nearest valid tick based on the current timeline divisor (`TICKS_PER_BEAT / divisor`) and snap them to it.

### `MikuMikuWorld/ApplicationConfiguration.h` & `cpp`
Summary of hotkey additions.

#### [MODIFY] ApplicationConfiguration.h / cpp
- Add a new hotkey binding `Action quantize` to the input configuration.

## Verification Plan

### Automated Tests
- The project will be built to verify all compilation constraints.

### Manual Verification
- Place speed changes on the timeline, verify they render correctly with the right icons (positive/negative, start/mid/end).
- Toggle the interpolation flag and verify the icon dynamically updates.
- Create a sublayer with an overlapping interpolation over a parent layer's interpolation, save, and verify the resulting JSON contains the approximated curve points.
- Select off-grid notes and speed changes, use the "Quantize" context menu/hotkey, and verify they correctly snap to the nearest current divisor.
- Move a grouped sublayer (notes + speed changes) and verify everything shifts cleanly.
