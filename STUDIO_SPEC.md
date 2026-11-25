# Shika Studio Spec v0.1

Date: 2026-11-25
Source: Studio Concept Worksheet (answers 2.1 to 16.9)
Test game: RM, Chapter 1 scene (Awakening in White, canon outline)
Platforms: Windows, macOS, Linux (web cut)
Video: .ogv (Ogg Theora), 1920x1080, 12 fps
Engine: Godot 4.7.2-stable, modified build (editor only)

## Principles

- Simplicity over features. Each system should be usable without reading code.
- Story data is stored as readable text files (for git, proofreading, and AI help).
- One studio, many installments. Each installment is its own game project made from one template.
- Installments share the studio, not content. Progress and assets are not shared across games.
- Notes and canon references never appear in the built game.

## MUST

Story and scenes
- Story-mode scene editor: image layers, parallax presets with per-layer override, spawn points, exits, trigger zones
- Shaders and effects as switches with sliders, plus mood presets (user-extensible)
- Depth lanes with per-scene manual scale and darkening
- Foreground overlap handled per object ("in front" flag) and by manual cut-out layers
- Safe-area guide and floor/ground guides in the scene editor
- Markers placed on the picture and listed in a side panel, with a live position readout
- Scene entries and exits: door, screen edge, locked (with message). Fade to black by default; per-exit transition choice including custom video transitions
- Music carries over across scenes unless the next scene sets its own

Scene format decisions (resolved 2026-11-25)
- Scene IDs follow `<installment>_ch<NN>_scene_<slug>` (for example `rm_ch01_scene_dorm_room`).
- Each scene is saved as tab-indented JSON at `res://scenes/<scene_id>.json` with `schema_version: 1`, `id`, `title`, `chapter`, `width` (default 1920), `floor_y` (default 860), `music`, `mood`, `layers`, `characters`, `spawns`, `exits`, and `triggers`.
- Positions: `x` and `y` are the bottom-center (feet) point, in scene pixels. The view is 1920x1080; wider scenes pan horizontally.
- `music`: an audio path (`.ogg`, `.mp3` or `.wav`). Empty keeps the previous scene's music playing.
- `mood`: `{"preset": "<neutral | warm_evening | sterile_white | cold_blizzard>", "<effect>": {"enabled": bool, "amount": 0.0-1.0}}` for each effect: `vignette`, `fog`, `dust`, `rain`, `color_grade`, `glow`. Choosing a preset sets every effect; each one can then be adjusted.
- `layers`: drawn in list order, so the first is furthest back. Each has `name`, `texture` (a PNG path), `offset_x` (-4096 to 15360, default 0) and `offset_y` (-2160 to 2160, default 0) for the image's top-left corner in scene pixels, `scale` (0.05-10.0, default 1.0), `parallax_x` and `parallax_y` (0.0-2.0, where 1.0 moves with the scene and 0.0 stays fixed to the screen), `opacity` (0.0-1.0), and `in_front` (drawn over the player). A layer is drawn at `(offset_x - camera_x * parallax_x, offset_y)` with size `texture size * scale`. Files without the three new fields load with the defaults.
- `characters` (placed cast): `character_id` (from `res://data/characters.json`), `x`, `y`, `facing` (`right` or `left`).
- `spawns`: `id`, `x`, `y`, `walk_in_steps`.
- `exits`: `id`, `type` (`door`, `screen_edge` or `locked`), `x`, `y`, `width`, `height`, `target_scene`, `target_spawn`, `locked_message`, `transition` (`fade` or `video`), and `transition_video` (the video path when `transition` is `video`).
- `triggers`: `id`, `type` (`tripwire`, `interact` or `on_enter`), `x`, `y`, `width`, `height`, `dialogue_id`, `once`.

Dialogue
- Script-style text editor with autocomplete and live preview
- Dialogue tags: speed, wait, pause, expression, and per-character voice (example: `[Happy]` plays Nova's happy snippet when Nova speaks)
- Speaker name box and portrait selection (face chosen from a sheet, MZ-sized)
- Named switches and plain-word conditions (hybrid: type or click-to-build), with a Flags list
- Branching with choices; each choice can run commands and set a switch
- Notes and canon references per scene and line (never exported to the game); a notes list that jumps to the location
- Export all dialogue to a text file for proofreading, and import edits back

Dialogue format decisions (resolved 2026-11-25)
- Dialogue IDs follow `<installment>_ch<NN>_dlg_<slug>` (for example `rm_ch01_dlg_dorm_wake`).
- Each dialogue is saved as tab-indented JSON at `res://dialogue/<dialogue_id>.json` with `schema_version: 1`, `id`, `title`, `scene_id`, `lock_movement` (default true), `notes`, and `script` (an array of script lines).
- Script syntax, one line per entry:
  - Dialogue line: `Speaker [Expression]: text`. The text can contain:
    - `[WAITn]`: a pause of n frames at 60 fps (for example `[WAIT60]` is one second).
    - `[TEXT_SPEED1]` to `[TEXT_SPEED5]`: typing speed from that point in the line. 1 is 8 frames per character, 2 is 4, 3 is 2 (the default), 4 is 1, and 5 shows 2 characters per frame.
    - `[UNSKIPPABLE]`: the line can't be skipped while it types.
    - `[AUTO]`: 30 frames after the line finishes, it moves on by itself.
    - `[THOUGHT]`: the whole line is inner monologue (shown in italics, dimmed).
    - `[SFX: file.ogg]`, `[MUSIC: file.ogg]`, `[FADE_OUT]`, `[FADE_IN]` and `[CAMERA: shake]`.
    - Any other `[Name]` is an expression change for the speaker.
    - `:VoiceTag:`: a voice snippet from the speaker's `voices` map (for example `:Surprise:`). The tag is letters, digits or underscores with no spaces, can't start with a digit, and matches the map case-insensitively. Text like `10:30` is left alone because `30` isn't a valid tag.
    - `[Expression]` face changes and `:VoiceTag:` snippets can go anywhere in the text: at the very start after `Speaker:` or mid-sentence. Each one runs at that exact character position, so `Sora: [Confused]Wait...` shows the confused face from the first character.
  - Commands: `@set <flag> = true|false`, `@if <flag> == true|false`, `@endif`, and `@choice "Label" -> set <flag> = true|false`.
  - Section headers: `@ <Header Title>` (at-sign and space). They divide a script into sections for authors and are never exported to the runtime.
  - Author and canon notes: `# note text`. Notes are never exported to the runtime.

Characters and sprites
- Sprite sheet import: frame size, rows, columns, animation names, and a preview of each animation
- Naming-rule import: files named `res://characters/<name>_sprites.png` and `res://characters/<name>_portraits.png`, with configurable Columns and Rows (frame size calculated from the sheet) and a preview to confirm
- Portrait sheet selection for dialogue
- Left-facing sprites mirrored or drawn separately (per character)

Character data decisions (resolved 2026-11-25)
- Frame grid: each sprite sheet sets its Columns and Rows. Frame width and height are calculated from the sheet size (for example, an 832x512 sheet with 13 columns and 4 rows gives 64x128 px frames).
- Portraits: a separate MZ-style portrait sheet, 4 columns by 2 rows of 144x144 px cells (slots 0-7). Each slot maps to an expression name (neutral, happy, sad, confused, and so on).
- Naming rule for characters: IDs use `<installment>_char_<name>` (for example `rm_char_nova`). Files are `res://characters/<name>_sprites.png`, `res://characters/<name>_portraits.png`, and optionally `res://characters/<name>_rpg.png`.
- RPG link: the character record in `res://data/characters.json` has an optional `rpg_sprite_sheet` string field (`res://characters/<name>_rpg.png`) for the top-down 4-direction chibi sprite. It's empty by default. The sheet's grid is set by `rpg_columns` (default 3, the frames per direction) and `rpg_rows` (default 4, one row per direction in MZ order: down, left, right, up). Frame size is calculated from the sheet.
- Voices: each character record can have an optional `voices` dictionary that maps lowercase voice tag names (for example `"surprise"`, `"laugh"`, `"sigh"`) to audio file paths (`.ogg`, `.wav` or `.mp3`, kept in `res://characters/`). It's empty (`{}`) by default, and older files without it load as empty.
- Picked frames: each animation can have an optional `frames` list of integer cell indices (`row * columns + col`). It's empty by default. When it isn't empty, those cells play in order instead of Row, Start Frame and Frame Count.

Exploration (RPG) mode
- Tile maps, 48 px tiles, default 50x50 (no hard limit)
- Ground painted by tile; decoration and objects placed freely
- Tile layers: ground, decoration, objects, above-player, plus the ability to add layers
- Tileset import with a tile-size prompt (MZ-format tilesets accepted as WANT)
- Smooth free movement in four directions
- Painted collision per tile; "walk behind" areas
- RPG character sprites: 3 frames per direction, linked to the same character record as the story sprite
- Quest markers on the map

Map format decisions (resolved 2026-11-25)
- Map IDs follow `<installment>_ch<NN>_map_<slug>` (for example `rm_ch01_map_dorm_hall`).
- Each map is saved as tab-indented JSON at `res://maps/<map_id>.json` with:
  - `schema_version: 1`, `id`, `title`, `chapter`
  - `tile_size` (default 48), `width` (default 50) and `height` (default 50), in tiles
  - `tileset` (a PNG path) and `music`
  - `layers`: an ordered array of tile layers, bottom to top, each `{ "name": "Ground", "visible": true, "tiles": [[...]] }`, where `tiles` is a 2D array of tile indices with -1 for an empty tile. New maps have one layer, `Ground`. Extra layers (for example carpets or decor over floors) can be added, reordered and hidden. Older maps with a single `ground` 2D array open as one `Ground` layer.
  - `collision`: a 2D array of 0/1 passability
  - `props`, `characters`, `spawns` and `triggers`
  - `exits`, each with `target_type` (`"map"` or `"scene"`), `target_id`, `target_spawn`, `locked_message` and `transition`
- Grids: each layer's `tiles` and `collision` have `height` rows of `width` cells. They're written one row per line so maps stay readable in git. A tile index counts tileset cells left to right, then top to bottom (`row * columns + col`).
- Units: cast, spawns, exits and triggers use tile coordinates, where `x`/`y` is the top-left tile and `width`/`height` are in tiles. Props use pixels, where `x`/`y` is the prop's bottom-center point.
- `characters` (placed cast): `character_id` (from `res://data/characters.json`), `x`, `y`, `facing` (`down`, `up`, `left` or `right`).
- `props`: `id`, `texture` (a PNG path), `x`, `y` (pixels), `scale` (0.05-10.0, default 1.0), `above_player` (drawn over the player, for "walk behind" areas). Whether props get their own collision is still open.
- `spawns`: `id`, `x`, `y`, `facing`.
- `exits`: `id`, `x`, `y`, `width`, `height`, `target_type`, `target_id`, `target_spawn`, `locked_message`, `transition` (`fade` or `video`), and `transition_video` (the video path when `transition` is `video`).
- `triggers`: `id`, `type` (`tripwire`, `interact` or `on_enter`), `x`, `y`, `width`, `height`, `dialogue_id`, `once`.

Mode switching
- Sidescroller and RPG switch through doors and area changes; both are story-capable
- Story is an always-active main quest; side quests are trackable and can be disabled by story
- Switching keeps the time of day and story flags; camera cuts with a short fade; music crossfades and resumes per mode
- Any switch can override these defaults

Quests
- Quest list with a step list ("Done when" menu, "where" field: story, RPG, or both)
- Rewards table: item, experience, story flag, unlock scene, character joins; given at turn-in by default (or on completion)
- Popup listing what was received
- Quests can unlock scenes, and scenes can unlock quests
- Quest log screen in the pause menu, both modes; pinned tracker for one quest
- Hidden quests appear after discovery
- Quests can fail and be retried

Items and progression
- Shops (buy and sell, usable for trading)
- Inventory with slot and stack limits (per installment)
- Chapter number as the main story-progress marker

Cutscenes and audio
- Play prerendered .ogv videos with their own audio and burned-in subtitles
- Cutscene triggered by a scene event or story flag
- Player can pause, skip where allowed, and adjust volume subtly
- Player cannot open the menu during cutscenes; progress saves after a cutscene
- Volume sliders for music, effects, and voice

Database
- Tabs: Characters, Quests, Items, Music, Flags (more later)
- Entries with readable IDs (for example `rm_ch01_scene_dorm_room`)

Playtest and testing
- Play button that starts from the current scene
- "Start from here with these flags" (test presets, each with chapter, flags, items, and location)
- Jump to any story state for testing

Saves and menus
- Save anywhere, except during dialogue, cutscenes, and automated movement
- Four manual save slots and one automatic crash-recovery slot
- Saves show chapter name and playtime; saves survive game updates (strict)
- Title, load, options, gallery, extras (installable side stories), credits
- Pause menu: items, quests, save, settings
- Options: volume, text speed, window mode, key rebinding, language (English only)
- Keyboard and mouse controls, with rebinding
- Gallery of unlocked cutscenes and music

Studio
- Tabs along the top: Story, Maps, Database, Characters, Assets, Cutscenes, Play
- Hide Godot panels that are not needed (3D view and others)
- Manual asset import screen with bulk import
- One-click playtest
- Undo and redo everywhere, including scene dragging
- Problem checker: missing portrait, flag used but never set, unreachable scene, broken exit, broken reward
- Errors shown as a problem list that highlights the broken item
- Export for Windows, macOS, Linux, and web (one-click export is not required)

## WANT

- Auto-sorted props by their base when depth lanes exist
- Blur by depth (scene-specific)
- Tile autotiles and MZ-format tilesets
- Warnings when RPG and story sprite palettes drift apart
- Shops, grinding systems, and stat/level tables (after the story core works)
- Relationship changes via rewards (after affinity is decided)
- Quest step flow graph for branching or parallel quests
- Journal line in the narrator's voice per quest step
- Reward given by a story scene right away
- Visual branch graph for dialogue choices
- Table export of dialogue for proofreading
- Scene templates (for example, a classroom with different lighting)
- Prop library shared across scenes and installments
- Time-of-day preview in the scene editor
- Ambience per scene (music, loops, particles)
- Mini-map in RPG mode
- Progress screen showing chapter, reached milestones with future ones as "???", and quest counts (no percentages)
- Map screen in RPG mode that reveals as you explore

## LATER

- Choose-one and conditional rewards
- Story markers on the map
- Lip sync for sprites (simple pixel shift)
- Text effects (shake, color, glitch, ruby)
- Automatic checking of notes against canon files
- Own drawn tilesets
- Streaming large maps in chunks (only if performance requires it)
- Cutscene sequencer (timeline) beyond the basic video player
- Reward previews and map pins
- Mobile builds
- Achievements, analytics, and online features
- Accessibility options (large text, color-blind, reduced flashing)
- Auto-derived RPG sprites for crowd NPCs
- Crafting and trading beyond shops
- Blur and other heavy effects on low-spec machines

## Out of scope for v0.1

- Combat and battle system (minigames only, later)
- Leveling formulas and stat curves
- Affinity / relationship system
- Day/night cycle
- Voice acting (the voice system in dialogue is separate and covered later)
- Installer for side stories
- Publishing to Steam or itch.io (later)

## Open

- Inventory slot count and stack limit per installment.
- Quest step and save data format details (decide when building the quest editor).
- Naming rule for non-character assets (decided in the file browser and naming slice). Character and scene naming are resolved under "Character data decisions" and "Scene format decisions".
- How the studio shows "everything used in this chapter" (list view design).
- Test preset format (fields for chapter, flags, items, location).
- Final choice for the web export (cutting web was your decision; recheck if the decision changes).
- RPG map: whether props have their own collision or only tiles do.
- Cutscene export toolchain: DaVinci Resolve to .ogv (FFmpeg settings to verify before the first cutscene).

## Status

Draft for review. Items here are decisions from the worksheet. Open items are not decided.
