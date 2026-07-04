# Fix SFX Integration and JSON Mapping

This plan addresses the remaining issues with the Custom SFX implementation, focusing on the UI, serialization mapping, and audio playback.

## Proposed Changes

### UI & Positioning (`ScoreEditorTimeline.cpp`, `ScoreEditorWindows.cpp`)
- **SFX Icon Position**: We will adjust the X and Y coordinates for the SFX icon so it avoids overlapping the "shorten early window" arrow. I'll experiment with placing it vertically higher.
- **Tick / Flick SFX Parameters**: Expose the SFX combobox in the properties window for `HoldMid` (ticks) and hold flicks.
- **Hide for Hidden Starts**: Hide the SFX combobox for notes with `HoldStepType::Hidden`.

### Hold Connector SFX (`Note.h`, `Note.cpp`, `Score.cpp`)
- **New Property**: Add `CustomSoundEffect connectorSfx = CustomSoundEffect::Default` to `Note.h` (to be used when `note_type == NoteType::HoldStart`).
- **Serialization**: Read/Write `holdSfx` parameter in JSON, applying the same mapping as `sfx`.
- **Connector Visuals**: In `ScoreEditorTimeline.cpp`, choose `timeline_hold_connector_alt2.png`, etc., based on `connectorSfx`.

### JSON Mapping (`Note.h`, `Score.cpp`)
- Add helper methods `toSfxInt()` and `fromSfxInt()` to `CustomSoundEffect`.
- Remap:
  - `Default` -> 0
  - `Mute` -> 1
  - `Alt2` -> 2
  - `Alt3` -> 3
  - `Alt4` -> 4

### Random Connector Sound Debugging (`ScoreEditorTimeline.cpp` or `AudioManager.cpp`)
- Investigate `playSE()` calls triggered on `ScoreEditorTimeline::play()`. Sounds like a stray connector sound effect is being queued without checking playback boundaries.

## Open Questions

- What position is best for the SFX icon? Above the note, or completely to the side of the lane? (I don't have the drawing, so please provide a hint for the offset: e.g. "x offset = 0, y offset = -20").
- For the Hold Connector sounds, do they follow the same alt-variants mapping (e.g. `SE_CONNECT2`, `SE_CONNECT3`)? The previous changes implied this, but I'll make sure it's wired correctly.

