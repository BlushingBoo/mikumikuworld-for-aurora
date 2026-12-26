Place custom stageskin folders next to this Default folder, e.g.:
  res/textures/stageskins/MyCustomStage/

Supported optional PNG files inside a stageskin folder:
  - portal.png        (or spawn.png / note_spawn.png)       : Top-center note spawn portal.
                      Scales with image resolution treating 200x200 as 1.0x (e.g. 450x450 = 2.25x for outer glow).
  - receptor.png      (or lane_ball.png / judgment.png)     : The 9 bottom judgment lane receptors.
                      Scales with image resolution treating 200x200 as 1.0x.
  - arc.png           (or judgment_line.png / judgeline.png): Sonolus-style vertical cross-section sprite (e.g. 1x32)
                      stretched and bent seamlessly along the entire curved judgment arc.
  - stage.png         (or stage_cover.png)                  : Full 16:9 stage overlay replacing the judgment arc.

Any omitted file automatically falls back to the default procedural Aurora stage element.
Select your stageskin in Options -> Preview -> Preview Stageskin.
