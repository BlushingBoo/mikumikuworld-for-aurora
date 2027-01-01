Place custom noteskin folders next to the ones in this folder, e.g.:
  res/textures/timeline/MyCustomSkin/

Any PNG file missing from a noteskin folder falls back to the one of the Aurora noteskin.

A noteskin can also bring the colors of its hit effects in the preview, in a file named particles.json.
Copy the one from the Aurora folder and change the colors, written as "#rrggbb":
  - tap, hold, flick_left, flick_right, flick_up, flick_down : The kind of note.
  - ring  : The ring around the hit.
  - star1 : The first color of the stars.
  - star2 : The second color of the stars.

Any omitted color, or the whole file, falls back to the standard color.
Colors that users change in the settings are kept in app_config.json for each noteskin, not in this file.
