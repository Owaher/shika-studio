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
- Three pillars: the Scene Builder (Story and Maps tabs) places spatial things, the Event Manager (Events tab) decides what happens, and the Dialogue Editor (Dialogue tab) holds what is said
- Story-mode scene editor: image layers, props, parallax presets with per-layer override, a start point, doors (exits), trigger zones
- Shaders and effects as switches with sliders, plus mood presets (user-extensible)
- Depth lanes with per-scene manual scale and darkening
- Foreground overlap handled per object ("in front" flag) and by manual cut-out layers
- Safe-area guide and floor/ground guides in the scene editor
- Markers placed on the picture and listed in a side panel, with a live position readout
- Scene entries and exits: door, screen edge, locked (with message). Fade to black by default; per-exit transition choice including custom video transitions
- Music carries over across scenes unless the next scene sets its own

Scene format decisions (resolved 2026-11-25)
- Scene IDs follow `<installment>_ch<NN>_scene_<slug>` (for example `rm_ch01_scene_dorm_room`).
- Each scene is saved as tab-indented JSON at `res://scenes/<scene_id>.json` with `schema_version: 1`, `id`, `title`, `chapter`, `width` (default 1920), `floor_y` (default 860), `player_scale`, `camera_zoom`, `camera_offset_y`, `music`, `mood`, `layers`, `props`, `characters`, `start`, `exits`, and `triggers`.
- Positions: `x` and `y` are the bottom-center (feet) point, in scene pixels. The view is 1920x1080; wider scenes pan horizontally.
- Scene framing: `player_scale` (0.25-4.0, default 1.0) scales only the player in sidescroller mode, so the player matches the background's perspective. The Story tab labels it **Player Size**. Placed cast use only their own `scale`, never `player_scale`. `camera_zoom` (0.5-2.5, default 1.0) and `camera_offset_y` (pixels, default 0) are the Play tab's starting camera for the scene. Files without these fields load with the defaults. An older file's `character_scale` loads as `player_scale` and is not written back.
- `music`: an audio path (`.ogg`, `.mp3` or `.wav`). Empty keeps the previous scene's music playing.
- `mood`: `{"preset": "<a mood preset ID: neutral, warm_evening, sterile_white, cold_blizzard, or a custom preset from the Database>", "<effect>": {"enabled": bool, "amount": 0.0-1.0}}` for each effect: `vignette`, `fog`, `dust`, `rain`, `color_grade`, `glow`. Choosing a preset sets every effect; each one can then be adjusted.
- `layers`: drawn in list order, so the first is furthest back. Each has `name`, `texture` (a PNG path), `offset_x` (-4096 to 15360, default 0) and `offset_y` (-2160 to 2160, default 0) for the image's top-left corner in scene pixels, `scale` (0.05-10.0, default 1.0), `parallax_x` and `parallax_y` (0.0-2.0, where 1.0 moves with the scene and 0.0 stays fixed to the screen), `opacity` (0.0-1.0), and `in_front` (drawn over the player). A layer is drawn at `(offset_x - camera_x * parallax_x, offset_y)` with size `texture size * scale`. Files without the three new fields load with the defaults.
- `props`: `id`, `texture` (a PNG path), `x`, `y` (bottom-center, scene pixels), `scale` (0.05-10.0, default 1.0), `in_front` (drawn over the player). Same shape as map props, so one prop editor serves both.
- `characters` (placed cast): `character_id` (from `res://data/characters.json`), `x`, `y`, `facing` (`right` or `left`), `scale` (0.25-4.0, default 1.0; not affected by `player_scale`).
- `start`: the scene's single start point, `{ "x", "y", "walk_in_steps" }`. Doors bring the player to other doors (see "Universal doors"), so there are no other spawn points. An older file's `spawns` loads as `start` (the spawn named `start`, else the first); the rest are dropped on save, and the status line says so.
- The **Spawns** tab (under Cast, Spawns, Exits & Triggers, in both the Story and Maps tabs) always holds exactly one entry, **Player**, which edits `start`. It has no `Insert +` row, so no other spawn (such as `spawn_1`) can be made. Its popup has no Delete button, and the Delete key does nothing on it. Both canvases draw it as a green `Player` marker.
- `exits` (doors): `id` (the Door ID, see "Universal doors"), `type` (`door`, `screen_edge` or `locked`), `x`, `y`, `width`, `height`, `target_door`, `locked_message`, `transition` (`fade` or `video`), and `transition_video` (the video path when `transition` is `video`).
- `triggers`: `id`, `type` (`tripwire`, `interact`, `on_enter` or `auto`; see "Autorun triggers"), `x`, `y`, `width`, `height`, `event_id` (runs `res://events/<event_id>.json`), `once`. The trigger popup's button is **Edit Event**. An older trigger with only `dialogue_id` still plays that dialogue in the Play tab, and Edit Event on it creates an event holding one Dialogues & Text command for that dialogue.

Universal doors (resolved 2026-11-26)
- Every exit in every scene and map is a door with a Door ID that is unique across the whole installment, following `<installment>_ch<NN>_door_<slug>` (for example `rm_ch01_door_dorm_to_hall`). Saving refuses a Door ID already used by another scene or map.
- `target_door` names the Door ID to arrive at, in any scene or map. The player appears at that door (bottom-center of the door box in scenes, its top-left tile in maps) and that door can't fire again until the player has stepped out of it.
- An empty or unknown `target_door` sends the player to the target area's `start` when the area is known, and otherwise shows "This door isn't linked yet" in the Play tab.
- Arrival priority: arriving through a linked `target_door` (by walking through a door or by a `change_area` command) places the player at that door's position and ignores the area's `start` (the Player block). The Player block is used only when play starts in that area or the player enters through an unlinked transfer.
- The Exit popup picks the target with a Target Area dropdown (every scene and map) and a Target Door dropdown (that area's doors). **Create Return Door** adds a door to the target area, at its `start`, whose `target_door` is this door, names it `<this id>_return` (editable), sets this door's `target_door` to it and saves the target file. It refuses when the target area is open with unsaved edits on another tab.
- Older exits keep `target_scene` / `target_type` / `target_id` / `target_spawn` in the file until a Target Door is set; until then the Play tab sends the player to that area's `start`.

Dialogue
- Script-style text editor with autocomplete and live preview
- Dialogue tags: speed, wait, pause, expression, and per-character voice (example: `[Happy]` plays Nova's happy snippet when Nova speaks)
- Speaker name box and portrait selection (face chosen from a sheet, MZ-sized)
- Named switches and plain-word conditions (hybrid: type or click-to-build), with a Flags list
- Branching with choices; each choice can run commands and set a switch
- Notes and canon references per scene and line (never exported to the game); a notes list that jumps to the location
- Export all dialogue to a text file for proofreading, and import edits back

Dialogue format decisions (resolved 2026-11-25, revised 2026-11-26)
- The Dialogue tab holds conversations only: what is said, by whom, with which face, voice and timing. Anything that changes the world (flags, camera, music, screen effects, movement, area changes) belongs to an event.
- **Title is the dialogue's ID.** There is no separate Dialogue ID or Scene ID field. Titles are unique ignoring case (for example `Dorm Wake-Up`). Events and the Play tab find a dialogue by matching its `title` (ignoring case and surrounding spaces).
- Each dialogue is saved as tab-indented JSON at `res://dialogue/<slug>.json`, where the slug is the title in lowercase with each run of characters other than `a-z` and `0-9` replaced by one `_`, trimmed of `_` at both ends (`Dorm Wake-Up` becomes `dorm_wake_up.json`; an empty slug becomes `untitled`). Two titles with the same slug can't both exist; saving says which dialogue already uses it.
- Fields: `schema_version: 1`, `title`, `notes` (the outline shown in the Event Manager's picker), and `script` (an array of script lines). Unknown keys survive a save. An older file's `id` and `scene_id` are dropped on its next save. Lock Movement moved to the Dialogues & Text command (see "Lock Movement"): new files no longer get `lock_movement`, and an older file's `lock_movement` is kept as-is and used only by commands saved without their own.
- Renaming a title moves the file to the new slug (the old file is removed only after the new one is written) and the status line lists how many events still name the old title.
- Lookups for older references (a trigger's `dialogue_id`) match the title first and then the file name without `.json`, so files from before this change keep working until they are renamed.
- Script syntax, one line per entry:
  - Dialogue line: `Speaker [Expression]: text`. The text can contain:
    - `[WAITn]`: a pause of n frames at 60 fps (for example `[WAIT60]` is one second).
    - `[TEXT_SPEED1]` to `[TEXT_SPEED5]`: typing speed from that point in the line. 1 is 8 frames per character, 2 is 4, 3 is 2 (the default), 4 is 1, and 5 shows 2 characters per frame.
    - `[UNSKIPPABLE]`: the line can't be skipped while it types.
    - `[AUTO]`: 30 frames after the line finishes, it moves on by itself.
    - `[THOUGHT]`: the whole line is inner monologue (shown in italics, dimmed).
    - `[SFX: file.ogg]`, `[MUSIC: file.ogg]`, `[FADE_OUT]` and `[FADE_IN]`.
    - Camera commands, in both sidescroller scenes and RPG maps:
      - `[CAMERA: shake]`: a short shake.
      - `[CAMERA: zoom <factor>]`: smoothly zooms to the area's `camera_zoom` times the factor. `zoom 1.0` returns to the area's base zoom.
      - `[CAMERA: focus <who>]`: smoothly pans to a placed cast member, or back to `player`. `<who>` matches a `character_id` or a display name (case-insensitive), like speaker names, so `focus rm_char_nova` and `focus Nova` both work.
      - `[CAMERA: reset]`: smoothly returns the zoom factor to 1.0 and the focus to the player, with the area's base offsets.
    - Any other `[Name]` is an expression change for the speaker.
    - `:VoiceTag:`: a voice snippet from the speaker's `voices` map (for example `:Surprise:`). The tag is letters, digits or underscores with no spaces, can't start with a digit, and matches the map case-insensitively. Text like `10:30` is left alone because `30` isn't a valid tag.
    - `[Expression]` face changes and `:VoiceTag:` snippets can go anywhere in the text: at the very start after `Speaker:` or mid-sentence. Each one runs at that exact character position, so `Sora: [Confused]Wait...` shows the confused face from the first character.
  - Conversational choices: `@choice "Label" -> set <flag> = true|false` (the `-> set ...` part is optional). Bigger branches that run commands use the Event Manager's Show Choice Branch.
  - Section headers: `@ <Header Title>` (at-sign and space). They divide a script into sections for authors and are never exported to the runtime.
  - Author and canon notes: `# Note: text`. Any line starting with `#` is a note, and the `Note:` prefix is optional. Notes are never exported to the runtime.
  - Kept for older scripts: `@set`, `@if` / `@endif`, `[SFX: ...]`, `[MUSIC: ...]`, `[CAMERA: ...]`, `[FADE_OUT]` and `[FADE_IN]` still run in the preview and the Play tab, but the Dialogue Commands popup no longer offers them; the preview log suggests the matching event command.
- Editor layout:
  - **Quick Access** (left): an outline of the script. Each `@` header is a top-level entry, and the `#` notes after it are indented under it. Notes before the first header sit under a `(Top)` entry. Clicking a header or note moves the caret to that line and scrolls it to the middle of the editor. **Play Section** plays the section that holds the caret, up to the next `@` header.
  - **Dialogue Commands popup**: double-clicking an empty line, or the empty space after the end of a line, opens a categorized popup (Speaker, Expression, Voice, Timing & Style, Choices & Structure, Flag). Picking an entry inserts it at that spot. Double-clicking on words still selects the word.

Events (Event Manager)
- An event is an ordered list of commands that triggers (and other events) run: show dialogue, set flags, move the camera, change area, and so on. It replaces scripting world changes inside dialogue.

Event format decisions (resolved 2026-11-26)
- Event IDs follow `<installment>_ch<NN>_evt_<slug>` (for example `rm_ch01_evt_dorm_wake`).
- Each event is saved as tab-indented JSON at `res://events/<event_id>.json` with `schema_version: 1`, `id`, `title`, `notes`, and `commands`. Unknown keys survive a save. Save creates `res://events` when it's missing.
- `commands` is a flat array, run top to bottom. Each entry is `{ "cmd": "<name>", ...parameters }`. Blocks are written flat, as in RPG Maker, and the editor works out their indentation:
  - `if` ... optional `else` ... `end`
  - `choice` ... one `when` per option (`{ "cmd": "when", "index": n }`) ... `end`
  - `random_branch` ... one `when` per branch (`index` 0-3) ... `end` (Stage 4D Part 2)
  - On load, an `else`, `when` or `end` that doesn't fit its block is kept as a comment, and a block without `end` gets one at the end of the list. The status line lists each repair, and the event counts as edited so saving keeps the repairs.
- Missing parameters load with their defaults. An unknown `cmd` is kept as-is, shown in grey and skipped by the Play tab.
- Commands and their parameters. Coordinates use the area's units: scene pixels (bottom-center) or map tiles. `who` is `player`, a `character_id`, or a display name, matched like dialogue speakers. `frames` count at 60 fps; `wait` (true or false) makes the event wait for the command to finish.
  1. Dialogue & Text
     - `dialogue` (Dialogues & Text...): `title`, `lock_movement` (bool, default true). Plays the dialogue with that Title. With `lock_movement` false the player can walk while it's open (see "Lock Movement"). The row adds `[player can walk]` when it's off.
     - `choice` (Show Choice Branch...): `options` (2-6 labels), `cancel` (-1 for none, or the option index that Esc picks).
     - `bubble` (Show Quick Bubble...): `who`, `text`, `frames` (default 120). A short line over a character's head, no dialogue box.
  2. Progression & Flags
     - `set_flag` (Control Switches...): `flag`, `value` (true or false).
     - `set_counter` (Control Variables...): `counter`, `op` (`set`, `add` or `sub`), `value` (integer). Counters start at the values in the optional `counters` dictionary of `res://data/flags.json`, otherwise 0.
     - `quest` (Update Quest...): `quest_id`, `action` (`start`, `advance`, `complete` or `fail`), `step`.
     - `item` (Give / Take Item...): `item_id`, `action` (`give` or `take`), `count` (default 1).
  3. Flow Control
     - `if` (If Condition...): `kind` (`flag`, `counter`, `item` or `quest`), `key`, `op` (`==`, `!=`, `>=`, `<=`, `>` or `<`), `value`, `has_else` (adds the `else` row).
     - `random_branch` (Random Branch...): `branches` (2-4, default 2), `weight_1` ... `weight_4` (0-1000, default 50 each; only the first `branches` count). Play picks one branch with probability weight / total and runs its `when` rows' commands, then carries on after `end`. Its `When` rows read `When [Random n: p%]`. Lowering Branches refuses while a removed branch still holds commands (like Show Choices). All weights 0 is refused in the popup and is an error in the Problem Checker.
     - `common_event` (Run Common Event...): `event_id`. Runs that event, then carries on. An event can't run itself, even indirectly.
     - `wait` (Wait...): `frames` (default 60).
     - `stop` (Stop Event): ends this event.
     - `comment` (Comment...): `text`. An author note, never run.
  4. Camera, Mood & Shaders
     - `camera_zoom`: `factor` (0.25-4.0), `frames`. `camera_focus`: `who`, `frames`. `camera_shake`: `power` (1-9), `frames`. `camera_reset`: `frames`. These behave like the dialogue `[CAMERA: ...]` commands.
     - `mood_preset` (Set Mood Preset...): `preset` (a mood preset name), `frames` (blend time).
     - `shader` (Set Shader Effect...): `effect` (`vignette`, `fog`, `dust`, `rain`, `color_grade` or `glow`), `enabled`, `amount` (0.0-1.0), `frames`.
     - `fade` (Fade Screen Out/In): `direction` (`out` or `in`), `frames` (default 30), `color` (default black).
     - `tint` (Tint/Flash Screen...): `mode` (`tint` or `flash`), `color`, `frames`, `wait`.
     - `set_light` (Set Light / Ray...): `target` (a light or god ray ID; the picker lists every ID in `res://scenes` and `res://maps`), `enabled` (default true), `change_color` (default false) and `color`, `intensity` (-1, the default, keeps it; 0-2 otherwise), `frames` (0: at once; otherwise color and intensity blend over that many frames). It changes every light and ray with that ID in the current area until the area changes. See "Lights and god rays".
     - `set_atmosphere` (Set Atmosphere...): `blur`, `heat`, `grain` (0.0-1.0 each), `seconds` (fade time, 0-30, default 1). Fades the atmosphere from its current values; the area's own values come back when the area changes. See "Atmosphere effects".
  5. Characters & Movement
     - `move` (Move Character / Player...): `who`, `x`, `y`, `speed` (1-6), `wait`.
     - `set_position` (Set Character Position...): `who`, `x`, `y`, `facing`.
     - `animation` (Play Character Animation...): `who`, `animation` (an animation name from the character), `wait`.
     - `emote` (Show Emote Balloon...): `who`, `balloon` (`exclamation`, `question`, `music`, `heart`, `anger`, `sweat`, `frustration`, `silence`, `light` or `zzz`), `wait`.
     - `visibility` (Show / Hide Character...): `who`, `visible`.
     - `collision` (Set Character Collision...): `who`, `passable` (default true). See "Cast collision".
     - `ambience` (Set Ambience Crowd...): `pool`, `density`, `visible`, `behavior`. See "Ambience crowds".
  6. Audio, Cutscenes & Transitions
     - `change_area` (Change Area (Door Transfer)...): `door_id`. Moves the player to that door, like walking through it.
     - `music` (Play/Fade Music...): `action` (`play` or `fade_out`), `path`, `frames`. The popup has Browse... and a dropdown of Database > Music entries (picking one fills in its path). A track with a Database entry plays at its volume and honours its loop points.
     - `sfx` (Play SFX...): `path`, `volume` (0.0-1.0, default 1.0). Browse... starts in `res://sfx`, and a dropdown lists Database > SFX entries.
     - `cutscene` (Play Cutscene Video...): `path` (an `.ogv` in `res://cutscenes`), `skippable`.
     - `minigame` (Start Minigame...): `minigame_id`. Logged only until minigames exist.
     - `save_screen` (Open Save Screen) and `title_screen` (Return to Title). Logged only until saves and menus exist.
- The Event Manager (Events tab):
  - Left: the event list, + New Event, Save Event and Delete Event (asks first).
  - Center: ID, Title and Notes, then **Event Contents**, an RPG Maker-style list. Every command is a `◆` row, with `: ` rows for `Else`, `When` and `End`. Rows alternate between two dark stripes and are colored by category. `◆ If` and `◆ Show Choice` blocks fold and unfold. Every block, and the list itself, ends with an empty `◆` row.
  - Double-clicking an empty `◆` row opens the **Event Commands** popup with the six categories above; picking a command opens its parameter popup and then inserts it there. Double-clicking a command row edits it. Delete removes the selected command (a block takes its contents with it) after confirmation. Ctrl+Up and Ctrl+Down move a command.
  - Mouse-first editing, so an event can be built and arranged without the keyboard:
    - The clicked row gets a clear selection outline and highlight drawn over its category color, so it's always obvious which row is selected.
    - Rows can be dragged to reorder them. A dragged `◆ If` or `◆ Show Choice` row moves its whole block (its `Else` / `When` / `End` rows and every command nested in it). A block can't be dropped inside itself, and `Else`, `When` and `End` rows can't be dragged on their own. The drop line shows where the command will land.
    - Keyboard shortcuts on Event Contents, acting on the selected row like the menu items: **Ctrl+C** Copy, **Ctrl+X** Cut, **Ctrl+V** Paste, **Ctrl+D** Duplicate. Each takes a whole `If` / `Show Choice` block with its nested rows.
    - Right-clicking a row opens a menu with **Duplicate** (copies the command, or the whole block, just below it), **Copy**, **Cut**, **Paste** (inserts above the clicked row, at an empty `◆` row, or first in the branch of a clicked `Else` / `When` row) and **Delete** (red, asks first). The clipboard holds whole commands or blocks and lasts until the editor closes, so it can carry commands between events.
  - Double-clicking a `Dialogues & Text` row opens the dialogue picker: a Title box with a filtered list of every dialogue Title, and, for the entry clicked, a read-only **Notes / Outline** and a scrollable **Script** view. **Open in Dialogue Editor** stores the picked Title in the command and switches to the Dialogue tab with that dialogue open, or a new unsaved one with that Title if none exists yet.

Characters and sprites
- Sprite sheet import: frame size, rows, columns, animation names, and a preview of each animation
- Naming-rule import: files named `res://characters/<name>_sprites.png` and `res://characters/<name>_portraits.png`, with configurable Columns and Rows (frame size calculated from the sheet) and a preview to confirm
- Portrait sheet selection for dialogue

Character data decisions (resolved 2026-11-25)
- Frame grid (labels revised 2026-11-26): in the Characters tab, **Rows** is the horizontal, left-to-right frame count and **Columns** is the vertical, up-and-down count, with Rows listed first on the Story Sprite, RPG Sprite and Portrait Sheet forms. An animation's strip field is labeled **Column**. Only the labels changed: Rows is stored in `columns` (`rpg_columns`, `portrait_columns`), Columns in `rows` (`rpg_rows`, `portrait_rows`), and the strip in `row`. Frame width is still the sheet width divided by `columns` and frame height the sheet height divided by `rows`, so existing files keep identical frame sizes (for example, an 832x512 sheet with Rows 13 and Columns 4 gives 64x128 px frames). The rest of this spec uses the key names.
- Facing: sidescroller sprites have no left-facing setting. The Characters tab has no Left-Facing option and no "Preview facing left" toggle; older records' `left_mode` / `flip_left` keys are dropped on their next save, and the Play tab always mirrors the frame when a character faces left (Stage 4B). The mirrored frame stays centered on the character's bottom-center point, covering the same `[x - w / 2, x + w / 2]` as facing right, so turning around doesn't shift the sprite.
- Portraits: a separate MZ-style portrait sheet, 4 columns by 2 rows of 144x144 px cells (slots 0-7). Each slot maps to an expression name (neutral, happy, sad, confused, and so on).
- Naming rule for characters: IDs use `<installment>_char_<name>` (for example `rm_char_nova`). Files are `res://characters/<name>_sprites.png`, `res://characters/<name>_portraits.png`, and optionally `res://characters/<name>_rpg.png`.
- RPG animations (Stage 4B): the record has an optional `rpg_fps` (default 6) and an `rpg_animations` list with the same shape as `animations` (`name`, `fps`, `loop`, `frames`, or `row` / `start_frame` / `frame_count`), with cells counted on the RPG sheet. The Play tab's maps play `walk_down`, `walk_left`, `walk_right` and `walk_up` while moving and `idle_down`, `idle_left`, `idle_right`, `idle_up` (or `idle`) while standing, when they exist; otherwise they fall back to the standard rows (down, left, right, up) with the 0-1-2-1 walk cycle. **Auto-Fill 4-Dir Walk** creates the four `walk_*` animations (and `idle_*` on the middle frame) from the sheet's first four `rows` (the first four Columns in the tab's labels), replacing animations with those names.
- RPG link: the character record in `res://data/characters.json` has an optional `rpg_sprite_sheet` string field (`res://characters/<name>_rpg.png`) for the top-down 4-direction chibi sprite. It's empty by default. The sheet's grid is set by `rpg_columns` (default 3, the frames per direction) and `rpg_rows` (default 4, one row per direction in MZ order: down, left, right, up). Frame size is calculated from the sheet.
- Voices: each character record can have an optional `voices` dictionary that maps lowercase voice tag names (for example `"surprise"`, `"laugh"`, `"sigh"`) to audio file paths (`.ogg`, `.wav` or `.mp3`, kept in `res://characters/`). It's empty (`{}`) by default, and older files without it load as empty.
- Characters tab layout (Stage 4B), in framed `HSplitContainer` columns:
  - Left: the character roster, `+ New Character`, and a red Delete (asks first).
  - Center: one row with Character ID and Display Name side by side, above three tabs:
    - **Story Sprite**: sheet path + Browse..., Rows, Columns, Default FPS, the calculated frame size, and the Animations list with + Animation, Remove (asks first), Name, FPS, Loop, Manual Frame Pick and Clear Frames.
    - **RPG Sprite**: the same for the RPG sheet and its `rpg_animations`, plus Auto-Fill 4-Dir Walk.
    - **Portraits & Voices**: portrait sheet path + Browse..., Rows, Columns, a thumbnail grid where clicking a cell sets its expression name, and Voice Snippets (+ Voice, Remove, tag, audio path + Browse..., ▶ Play).
  - Right, split by a draggable `VSplitContainer`, following whichever sprite tab is open: the live animated preview (Play / Pause, Step Frame, 1x / 2x / 3x) above the clickable sheet grid (yellow outline on the current frame, blue on picked frames; clicking a cell adds it to the selected animation while Manual Frame Pick is on).
- Portrait grid: `portrait_rows` (default 2) and `portrait_columns` (default 4), MZ style; older records without them load as 2 x 4.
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
  - `props`, `characters`, `start` and `triggers`
  - `exits` (doors), each with `target_door`, `locked_message` and `transition` (see "Universal doors")
- Map framing: `camera_zoom` (0.5-2.5, default 1.0) scales the Play tab's 16 x 9 tile view, and `camera_offset_x` / `camera_offset_y` (pixels, default 0) shift where the camera centers relative to the player, kept within the map. Files without these fields load with the defaults.
- Grids: each layer's `tiles` and `collision` have `height` rows of `width` cells. They're written one row per line so maps stay readable in git. A tile index counts tileset cells left to right, then top to bottom (`row * columns + col`).
- Units: cast, spawns, exits and triggers use tile coordinates, where `x`/`y` is the top-left tile and `width`/`height` are in tiles. Props use pixels, where `x`/`y` is the prop's bottom-center point.
- `characters` (placed cast): `character_id` (from `res://data/characters.json`), `x`, `y`, `facing` (`down`, `up`, `left` or `right`), `passable` (default false: solid). See "Cast collision".
- `props`: `id`, `texture` (a PNG path), `x`, `y` (pixels), `scale` (0.05-10.0, default 1.0), `above_player` (drawn over the player, for "walk behind" areas). Whether props get their own collision is still open.
- `start`: the map's single start point, `{ "x", "y", "facing" }`. Older `spawns` load as in scenes.
- `exits` (doors): `id` (the Door ID), `x`, `y`, `width`, `height`, `target_door`, `locked_message`, `transition` (`fade` or `video`), and `transition_video` (the video path when `transition` is `video`).
- `triggers`: `id`, `type` (`tripwire`, `interact`, `on_enter` or `auto`), `x`, `y`, `width`, `height`, `event_id`, `once`, as in scenes.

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

Cutscene decisions (resolved 2026-11-26, Stage 4A)
- The **Cutscenes** tab lists every `.ogv` in `res://cutscenes/` (file-name order). Per-video settings live in `res://data/cutscenes.json`: `{ "schema_version": 1, "cutscenes": [ { "path", "title", "skippable", "volume" } ] }`, where `title` defaults to the file name, `skippable` to true and `volume` to 1.0 (0.0-1.0). A video without an entry uses the defaults; an entry whose file is gone is kept and listed as missing.
- Layout, in framed `HSplitContainer` columns: the video list on the left; a 16:9 `VideoStreamPlayer` preview in the center with Play / Pause, a timeline scrubber (drag to seek) and a time readout; the selected video's Title, Skippable and Volume (slider + SpinBox) on the right. Edits are saved with Save All.
- The Play tab plays real `.ogv` video, over the whole game view, for `cutscene` commands and for doors whose `transition` is `video` (`transition_video`, played before the area changes). A video can be skipped with E / Enter / Space only when both the command's `skippable` (doors have none) and the video's `skippable` allow it. The video's `volume` applies.

Database
- Tabs: Characters, Quests, Items, Music, Flags (more later)
- Entries with readable IDs (for example `rm_ch01_scene_dorm_room`)

Database decisions (resolved 2026-11-26, Stage 4A)
- The **Database** tab manages nine registries, all in `res://data/`. Characters stay on the Characters tab.
  1. **Flags** (`flags.json`, `flags`): each entry has `id`, `default` (bool) and `description`.
  2. **Counters** (`flags.json`, `counters`): each entry has `id`, `default` (integer) and `description`.
  3. **Items** (`items.json`): `{ "schema_version": 1, "items": [ { "id", "name", "icon" (optional PNG path), "description", "key_item" (bool) } ] }`.
  4. **Quests** (`quests.json`): `{ "schema_version": 1, "quests": [ { "id", "title", "description", "steps": [ { "id", "text" } ] } ] }`. Steps are ordered.
  5. **Mood Presets** (`mood_presets.json`): `{ "schema_version": 1, "presets": [ { "id", "builtin", "vignette", "fog", "dust", "rain", "color_grade", "glow" } ] }`, each effect `{ "enabled": bool, "amount": 0.0-1.0 }`. The four built-ins (`neutral`, `warm_evening`, `sterile_white`, `cold_blizzard`) are always listed, can be adjusted but not renamed or deleted, and fall back to Studio's defaults when the file doesn't have them. Custom presets are added and removed freely. Built-ins keep their color tint in the Play tab; custom presets tint white.
  6. **Music** (`music.json`, Stage 4D Part 2): `{ "schema_version": 1, "tracks": [ { "id", "name", "path", "volume" (0-1, default 1), "loop" (default true), "loop_start" (seconds, default 0), "loop_end" (seconds; 0, the default, means the track's end), "description" } ] }`. The fields have inline **Play**, **Play from Loop Start** and **Stop** buttons; the preview honours the loop points. In Play, a track with an entry (matched by path) plays at its volume and, with Loop on, jumps back to `loop_start` when it reaches `loop_end` (or its end).
  7. **SFX** (`sfx.json`): `{ "schema_version": 1, "sounds": [ { "id", "name", "path", "volume", "description" } ] }`, with Play and Stop.
  8. **Custom Shaders** (`shaders.json`): `{ "schema_version": 1, "shaders": [ { "id", "name", "path" (a `.gdshader`), "params" (`name = value` lines, applied as uniforms by the Stage 5 runtime), "description" } ] }`.
  9. **Prop Library** (`prop_library.json`): `{ "schema_version": 1, "props": [ { "id", "name", "texture", "display_name", "npc_preset", "scale" (default 1), "passable" (default false), "description" } ] }`. Story and Maps place them with **Place from Library...** (see "Prop Library").
- New IDs in Music, SFX, Custom Shaders and the Prop Library are `<installment>_<kind>_<NN>` (`rm_music_01`, `rm_sfx_01`, `rm_shader_01`, `rm_prop_01`). Their files are written only once they have edits, and missing fields load with their defaults.
- `flags.json` keeps its existing shape so every reader still works: `flags` maps each flag ID to its default (`{ "rm_ch01_met_nova": false }`) and `counters` maps each counter ID to its default integer. Descriptions sit beside them in `descriptions`: `{ "flags": { "<id>": "text" }, "counters": { "<id>": "text" } }`. Other keys in the file (such as `_comment` and `_example`) survive a save.
- IDs are lowercase letters, digits and `_`, not starting with a digit, unique within their registry (and step IDs unique within their quest). The naming rule is `<installment>_ch<NN>_<kind>_<slug>` by convention, as a reminder only.
- Layout, in framed `HSplitContainer` columns: the registry list (Switches, Variables, Items, Quests, Mood Presets, Music, SFX, Custom Shaders, Prop Library) on the left; that registry's entries with `Insert +` in the center; the selected entry's fields on the right. Numbers use slider + SpinBox pairs. The red Delete button asks first with a `ConfirmationDialog`. A quest's steps have their own list with + Step, Remove (asks first), Up and Down.
- Saving goes through Save All (Ctrl+S) and the tab shows ` *` with unsaved edits, like the other tabs. Saving refuses invalid or duplicate IDs, shows why, and Save All stops on the Database tab.
- Other tabs read the registries when they're shown, so new entries appear in their pickers without restarting.

Event Manager database pickers (resolved 2026-11-26, Stage 4A)
- The parameter popups of Control Switches (`flag`), Control Variables (`counter`), Update Quest (`quest_id`, and `step` from the chosen quest's steps), Give / Take Item (`item_id`), If Condition (`key`, listing flags, counters, items or quests to match the chosen `kind`) and Set Mood Preset (`preset`, built-in and custom presets) have a **Pick...** dropdown filled from the Database registries beside a text box. Typing an ID that isn't in the Database yet is still allowed.
- Stage 4D Part 2: Play/Fade Music and Play SFX have a Database dropdown next to Browse..., and the Story and Maps **Music** field has a **Database...** dropdown of Music entries; picking one fills in the path. The dropdown lists jump to an entry as you type its first letters.
- The Story tab's Mood preset dropdown lists the built-in and custom presets; choosing one copies its effect values into the scene's `mood`. A scene whose preset was deleted keeps its effect values and shows the preset name as missing.

Playtest and testing
- Play button that starts from the current scene
- "Start from here with these switches" (test presets, each with chapter, switches, variables, items, and location)
- Jump to any story state for testing

Playtest decisions (resolved 2026-11-26, Stage 4B)
- Names follow RPG Maker MZ in every Studio label: flags are **Switches** and counters are **Variables** (Database registries, the Control Switches... / Control Variables... commands and their `◆ Control Switches:` / `◆ Control Variables:` rows, If Condition, the Play tab's overrides and log). The files keep their keys (`flags`, `counters`, `set_flag`, `set_counter`, `kind: "flag"` / `"counter"`), so existing files load unchanged.
- Scene props draw in the Play tab as in the Story preview: the image stands on `(x, y)` (bottom-center) at `scale`; props with `in_front` false draw behind the player and cast, with `in_front` true in front of them.
- Playtest log: one short line per event, in a `RichTextLabel`, colored by kind: dialogue gold / white; switches, variables, items and quests coral; doors and triggers sky blue; camera, mood, shaders and audio mint; problems red.
- **Save / Load** (Play tab button, and the `save_screen` event command): six slots at `user://saves/<installment>/slot_1.json` to `slot_6.json`, outside the project. A slot stores `schema_version`, `saved_at`, the area (`kind`, `id`), player position and facing, switches, variables, items, quests, mood amounts and screen tint, and the music path. Saving over a used slot asks first. Loading enters the area at the saved position without running its `on_enter` triggers. Saving is refused while a dialogue, choice, cutscene, area change or event is running, except from the popup an Open Save Screen command opened (the event then continues when the popup closes; loading a slot from it starts fresh without the event). These are testing saves; the shipped game's save system is separate.
- **Test presets** (`res://data/test_presets.json`): `{ "schema_version": 1, "presets": [ { "name", "chapter", "kind", "area_id", "door" (empty for the Player start), "switches": {id: bool}, "variables": {id: int}, "items": {id: count} } ] }`. The Play tab's Test Presets panel lists them with New, Delete (asks first) and **Launch**, and an editor for the selected preset (Name, Chapter, Start Area, Door, and Switches / Variables / Items as `id = value` lines, ON / OFF for switches); **Save as Preset** copies the current launch choices and switch overrides. Edits are saved with Save All, and the Play tab shows ` *` while they're unsaved.

Play tab decisions (resolved 2026-11-25)
- The Play tab is an in-editor playtest. It reads the installment's files directly and never writes to them:
  - `res://data/characters.json` (the player and cast sprites, portraits, expressions, voices)
  - `res://data/flags.json` (starting flag values)
  - `res://scenes/<scene_id>.json`
  - `res://maps/<map_id>.json`
  - `res://dialogue/<slug>.json`
  - `res://events/<event_id>.json`
- The shipped game's runtime is separate and comes later. The Play tab is for checking content while editing.
- Before starting, you pick:
  - a start target: any scene or map
  - where to begin in it: its `start`, or any of its doors
  - the player character
  - flag overrides on top of the `flags.json` defaults
- Scenes play as a sidescroller. Maps play top-down with free 4-direction movement and per-tile collision.
- Triggers run their event: `tripwire` when the player walks in, `interact` with E / Enter / Space, `on_enter` when the area loads. A `once` trigger fires once per playtest. Player movement is locked while an event runs, except during a `move` of the player.
- Events run one command at a time. Commands that wait (dialogue, choices, `wait`, `wait: true` movement, fades) pause the event until they finish. Mood and shader commands blend the area's mood over `frames` and last until the area changes.
- In sidescroller scenes the player walks left and right along the floor, so a door or trigger zone counts by x only: the player is in it while its x is inside the zone's width, whatever the player's y. The zone's `y` and `height` only place the box. This works the same whether play starts in the scene or the player arrives from a map. In maps, the player's feet must be inside the zone's tiles.
- Exits move the player to their `target_door`, with a fade. A `video` transition fades in the Play tab. `locked` exits show their `locked_message`.
- Dialogue runs with the same script rules as the Dialogue preview. Flag changes from events and dialogue stay in effect for the rest of the playtest.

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
- Tabs along the top: Story, Maps, Events, Dialogue, Database, Characters, Assets, Cutscenes, Play
- Installment folders: `res://backgrounds`, `res://characters`, `res://dialogue`, `res://events`, `res://music`, `res://cutscenes`, `res://scenes`, `res://maps`, `res://data`
- Hide Godot panels that are not needed (3D view and others)
- Manual asset import screen with bulk import
- One-click playtest
- Undo and redo everywhere, including scene dragging
- Problem checker: missing portrait, flag used but never set, unreachable scene, broken exit, broken reward
- Errors shown as a problem list that highlights the broken item

Problem Checker decisions (resolved 2026-11-26, Stage 4B)
- A **Problems** button in the top Studio bar scans `res://scenes`, `res://maps`, `res://events`, `res://dialogue`, `res://data`, `res://cutscenes` and `res://characters` and opens a list of errors (red) and warnings (yellow), with the count on the button.
- Errors: a `target_door` no scene or map has; a Door ID used in more than one area; a trigger whose `event_id` has no event file; a `dialogue` command naming a Title no dialogue has; a dialogue without a Title; a texture, audio or video path that doesn't exist; an event whose blocks don't close (`else` / `when` / `end` out of place, or a block with no `end`); a JSON file that can't be read.
- Warnings: an unknown `[Expression]` or `:VoiceTag:` for a speaker who is a known character; a trigger with neither `event_id` nor `dialogue_id`; a switch used in an event or dialogue that isn't in the Database; an older exit with only `target_scene` / `target_id`.
- Stage 4D Part 2 adds:
  - errors: a Random Branch whose weights are all 0; a Database Music, SFX or Shader entry with no file or a missing one, and a Prop Library texture that's missing
  - warnings: a light or god ray with no ID, or an ID used twice in one area; a light or ray whose Only When Switch isn't in the Database; an autorun trigger with Once off and no Switch condition (it runs on every entry); a Display Name over 40 characters or with a line break; a prop whose `library_id` is no longer in the Prop Library; an ambience pool with no NPC presets; a Set Light / Ray whose ID no scene or map has; Music Loop End not after Loop Start; a Custom Shader path that isn't a `.gdshader`
- The Problems window has two tabs: **Problems**, and **Chapter Manifest** (see "Chapter Manifest & Notes Index").
- Double-clicking a problem switches to its tab and opens the file (and selects the entity, command row or dialogue line where there is one). **Rescan** runs it again.
- Export for Windows, macOS, Linux, and web (one-click export is not required)

Studio UI conventions (resolved 2026-11-26)
- Numeric fields pair an `HSlider` with a `SpinBox` that share one range, so both drag and typing work.
- Line borders: every major panel (sidebars, toolbars, list containers, canvas frames and inspector or property sections) on the Story, Maps, Events, Dialogue, Characters and Play tabs sits in a `PanelContainer` with a crisp 1 px outline (a `StyleBoxFlat` with a subtle contrast border and inner padding), so each section has a distinct shape. One shared helper builds the style, so every tab looks the same.
- Outer columns on the Story, Maps, Events, Dialogue, Characters, Database, Cutscenes and Play tabs are separated by draggable `HSplitContainer`s, so side panels can be narrowed to enlarge the center canvas or workspace.
- Vertically stacked panels inside a column are separated by draggable `VSplitContainer`s on the Story, Maps, Events, Dialogue, Characters, Cutscenes and Play tabs (for example the Story preview over the click hint, the Maps scene list over the tileset palette, the event info over Event Contents, the Dialogue notes over the script, the Characters preview over its sheet, the Cutscenes preview over its transport, and the Play launch bar over the log), so panels resize vertically too.
- Story canvas right-click: a menu over the placed item under the cursor (Cast, Props, Doors or Triggers) with **Copy**, **Paste** (at the clicked point) and a red **Delete** that asks first. Paste gives a copied door or trigger a fresh unique ID. Each is one undo step.
- Saving: one **Save All** button in the top Studio bar, also **Ctrl+S** while focus is anywhere in the Studio. The tabs have no Save buttons of their own. Every top tab with unsaved edits shows a ` *` after its name (Story, Maps, Events, Dialogue, Characters). Save All saves each tab with unsaved edits in tab order and shows a combined summary next to the button (hover for every line). If a tab refuses to save (for example a duplicate Door ID or an empty dialogue Title), Save All shows that tab's reason, switches to it, and stops; tabs before it stay saved.
- Delete buttons inside entity and command popups are red. Deleting an entity, a layer, an event or an event command always asks first with a `ConfirmationDialog`.
- Undo and redo keep 30 steps, with Ctrl+Z and Ctrl+Y (also Ctrl+Shift+Z), on the Maps and Story tabs.
- Props, in both scenes and maps, are an entity tab (**Props**) beside Cast, Spawns, Exits and Triggers: placed by clicking the canvas and edited by double-clicking.
- Layers, in both scenes and maps, are managed in a **Layers popup**, opened by double-clicking the open scene or map in its list or with a compact `Layers...` button. It holds the layer list with + Layer, Remove (asks first), Up and Down, and the selected layer's properties.

Scene and map management (resolved 2026-11-28, Stage 4C)
- The Story and Maps lists have **Rename...**, **Duplicate** and a red **Delete** button under the list. Their right-click menus have **Rename...** plus the shared entry items (see "Folders and sorting"). Each acts on the selected entries (Rename on one), or on the open scene or map when nothing is selected. Duplicate copies every selected entry.
- **Rename** asks for the new ID, renames the file to `<new id>.json` and sets its `id`. The new file is written before the old one is removed. Door IDs don't change, so every `target_door` link into the area keeps working. Older exits that name the area itself (`target_scene` / `target_id`) and test presets (`area_id`) are updated to the new ID. Rename refuses while the area has unsaved edits (Save All first). The status line says what was updated.
- **Duplicate** writes `<id>_copy.json` (then `_copy_2`, ...) with title `<title> (Copy)`, the same folder and a new `created` time. Every door gets a new Door ID (`<old>_copy`, `_copy_2`, ...) and every trigger a new Trigger ID, unused by any scene or map. A link between two of the copy's own doors follows the new IDs; links to other areas are kept. Unsaved edits aren't copied (the status line says so), and the copy opens when this tab has no unsaved edits.
- **Delete** asks first with a `ConfirmationDialog` listing the files, how many doors in other areas lead into them, and whether unsaved edits will be lost. The files go to the system trash when possible. A deleted open scene or map is closed.

Folders and sorting (resolved 2026-11-28, Stage 4C)
- The lists of the Story (scenes), Maps (maps), Events (events), Dialogue (dialogues), Database (the entries of each registry) and Characters (the roster) tabs are a collapsible Tree, `StudioFolderTree`, shared by all six. Folder rows come first, alphabetically, with the entry count; entries without a folder follow at the top level.
- Folders are one level deep. An entry's folder is its optional `folder` field (a name; missing or empty means the top level). Folder names are unique ignoring case and can't contain `/` or `\`. Every folder of a list, including empty ones, is kept in `res://data/studio_folders.json`: `{ "schema_version": 1, "lists": { "<list>": [...] } }`, where the lists are `story`, `maps`, `events`, `dialogue`, `characters`, and `database_switch`, `database_variable`, `database_item`, `database_quest` and `database_mood`. A folder named in an entry is shown even if the file doesn't list it.
- **+ New Folder** above the list (also on the right-click menu). Right-clicking a folder row offers **Rename Folder...** (moves its entries to the new name) and a red **Delete Folder...**, which asks first and moves its entries back to the top level; no files are deleted.
- Selecting: a click opens the entry, as before. **Ctrl+Click** adds or removes entries and **Shift+Click** selects a range, without opening anything. Double-clicking a folder folds or unfolds it.
- Moving: drag one entry, or every selected entry, onto a folder row (or onto an entry in that folder); dropping on empty space or a top-level entry moves to the top level. The right-click menu's **Move to Folder** lists **(No Folder)**, every folder and **New Folder...** (creates the folder and moves the entries into it).
- Entry right-click menu (Stage 4C.5), the same on all seven lists (Story, Maps, Events, Dialogue, Database, Characters > Cast and Characters > NPC Generator). It acts on every selected entry, or on the clicked one when it isn't selected:
  - the tab's own items (Story and Maps: **Rename...**)
  - **Duplicate** (Ctrl+D)
  - **Cut** (Ctrl+X): the cut entries dim until they're pasted
  - **Paste Into "<folder>"** / **Paste Here (No Folder)** (Ctrl+V): moves the cut entries into the clicked entry's folder, the clicked folder row, or the top level from empty space. Ctrl+V pastes into the selected row's folder. Cut and Paste only change folders; nothing is copied.
  - a red **Delete...** (Delete key)
  - **Move to Folder**
- Duplicate makes copies with unique IDs, keeping the original's folder:
  - Scenes and maps: as under "Scene and map management".
  - Events: the file is copied to `<id>_copy.json` (then `_copy_2`, ...) with `(Copy)` after its title.
  - Dialogues: copied with the title `<Title> (Copy)` (then `(Copy 2)`, ...), which is also its file name.
  - Database entries, characters and NPC presets: `<id>_copy` (then `_copy_2`, ...) at the end of the list. A copied character's Display Name gets `(Copy)`, and a copied mood preset is never built in. These are saved with Save All.
  - The copy of an open file is its saved version; unsaved edits aren't copied, and the status line says so.
- Delete always asks first:
  - Scenes and maps use their own question, with the door-link count.
  - The other lists ask in a shared red `ConfirmationDialog` naming the entries, with a line about what still refers to them.
  - Event and dialogue files go to the system trash, and a deleted open file is closed. The Dialogue tab's status line counts the event commands that still name a deleted title.
  - Database entries, characters and NPC presets are removed from the list and saved with Save All. Built-in mood presets are kept, with a note.
- Where `folder` lives:
  - Scenes, maps, events and dialogues: in their own files. Moving writes `folder` straight to each file, and the open file gets it in memory too, so its other unsaved edits stay unsaved.
  - Characters: in each record of `characters.json`. Items, quests and mood presets: in each row of their files. These are saved with Save All, and the tab shows ` *` after a move.
  - Switches and Variables: their files map IDs to defaults, so folders sit beside `descriptions` in `flags.json`: `"folders": { "flags": { "<id>": "<folder>" }, "counters": { ... } }`, written only when some entry has a folder. Saved with Save All.
- The sort toggle above the list switches between **A -> Z** (by name) and **Recent** (Most Recent Created first, by the entry's `created` Unix time; files without it use their modified time). The choice is kept per list in the project's editor settings. New scenes, maps, events, dialogues, characters, items, quests and mood presets get `created` when they're made. Records without it sort by file order (later ones count as newer), and Switches and Variables always use file order.
- The Database's Delete key and the Characters / Database name fields work as before: typing an ID or name updates its row in place.

Studio-wide search (resolved 2026-11-28, Stage 4C)
- A search box sits in the top Studio bar, after the tabs. **Ctrl+F** anywhere in the Studio focuses it and selects its text.
- It searches the saved files, re-read each time the box gets focus:
  - scenes and maps (ID, title, folder), and their doors (ID, `target_door`, locked message), triggers (ID, `event_id`), props (ID, image file) and placed cast (`character_id`)
  - events (ID, title, notes, folder) and every command: its name and parameter values, as `cmd: key=value, ...` (`else` / `when` / `end` rows are skipped)
  - dialogues (Title, notes, folder) and every non-empty script line
  - characters (ID, Display Name, folder)
  - Database Switches and Variables (ID and description)
- Matching ignores case, and every word typed must appear (in any order). Each kind's label (Scene, Door, Command, Line, Switch, ...) is searchable too, so `door dorm` finds doors with "dorm" in them.
- Results float under the box: kind and text, with the area, event or dialogue in the tooltip, up to 150 rows (the count line says how many matched). **Up / Down** move through them while typing, **Enter** or a click opens one, and **Esc** closes the list.
- Opening a result switches to its tab and shows it, the same way as the Problem Checker: the area (and a door's, trigger's or prop's popup), the event at that command row, the dialogue with the caret on that line, the character, or the Switch / Variable in the Database. A tab with unsaved edits to another file asks first or says so, as with the Problem Checker.

Conditional visibility (resolved 2026-11-28, Stage 4C)
- Placed cast, props, triggers, lights and god rays (Stage 4D Part 2), in both scenes and maps, have two optional fields: `condition_switch` (a Switch ID; empty means always) and `condition_state` (`on`, the default, or `off`). Their popups show them as **Only When Switch** (a dropdown with **(always)** first, then the Database's Switches; an ID missing from the Database is kept and marked) and **Switch Is** (on / off).
- Files keep the two keys only when `condition_switch` is set, so existing scenes and maps save unchanged. Lists and canvas labels show a set condition after the entry, as `[<switch> ON]` or `[<switch> OFF]`.
- In the Play tab, checked against the playtest's current Switches (Database defaults, overrides, test presets, events, choices and loaded saves):
  - cast members and props are drawn only while their condition matches. An event's `visibility` command still hides or shows a cast member, and both must allow it.
  - triggers run only while their condition matches: `on_enter` when the area loads, `auto` once the area has faded in (see "Autorun triggers"), `interact` on E / Enter / Space, and `tripwire` while the player is inside. A tripwire whose Switch changes while the player stands in it fires then. `once` still counts per playtest.
- The Story and Maps editors always show every entity, whatever its condition.

Cast collision (resolved 2026-11-28, Stage 4C)
- Placed cast on maps have `passable` (the popup's **Passable** checkbox). It's off by default, so a cast member is solid: the player can't walk through it in Play. Lists and canvas labels show `[passable]` when it's on. Map files gain the key the next time they're saved. Sidescroller scenes have no cast collision and no Passable field.
- In Play, a solid cast member blocks the player's feet box with most of its tile (90% wide, from its feet up 70%), the same way blocked cells do. Only cast members that are shown block: hidden by a `visibility` command or a Switch condition means they don't. One the player already overlaps (placed on the spawn, turned solid, or moved onto the player) doesn't block, so the player can always step away. Scripted `move` and `set_position` commands ignore collision.
- `collision` (Set Character Collision..., Characters & Movement) sets `passable` on `who` while the area is loaded:
  - a cast member: true lets the player walk through it, false makes it solid again
  - the player: true lets the player walk through every cast member, false brings back their collision; tiles still block either way
  - It lasts until the area is entered again, which goes back to the map's values. In a sidescroller scene it changes nothing and logs a note, and a `who` that isn't in the area logs an error.

Cast tiers and NPC presets (resolved 2026-11-28, Stage 4C.5)
- Four tiers of people:
  - Tier 1, main cast, and Tier 2, side-quest actors: full character records in `res://data/characters.json`, edited on **Characters > Cast**.
  - Tier 3, ambience NPCs: background walkers spawned in Play by a scene's or map's Ambience Crowd. They can't be talked to and never block anyone.
  - Tier 4, prop NPCs: placed props that show an NPC preset's sprite, with State Pages and Quick Talk.
- The Characters tab has two sub-tabs: **Cast** (the existing editor, unchanged) and **NPC Generator**. Save All saves both, Cast first, and the tab's `*` covers both.
- NPC presets live in `res://data/npc_presets.json`, written tab-indented as `{"schema_version": 1, "presets": [...]}`. Unknown keys are kept. The file is created by the first save, and a file that can't be read is never overwritten. Each preset has:
  - `id`: lowercase letters, digits and `_`, unique. The naming rule is `<installment>_npc_<name>`.
  - `folder` (optional, as in "Folders and sorting"), `created`
  - `pool`: a lowercase tag such as `facility_students`. Presets with the same pool crowd together, and an empty pool is fine for presets used only as prop NPCs.
  - `story_sheet`, `story_columns` (frames across, default 8), `story_rows` (strips down, default 2) and `story_animations`
  - `rpg_sheet`, `rpg_columns` (default 3) and `rpg_rows` (default 4, MZ layout: down, left, right, up) and `rpg_animations`
  - Animations (Stage 4C.5): both lists have the Cast sub-tab's shape: `name`, `fps` (1-60), `loop`, and `row` / `start_frame` / `frame_count`, or picked `frames` (cell indices, `row * columns + col`), which win when set. The game uses them like this:
    - Story sheets: `walk` while walking and `idle` while standing. Story sprites face right and are mirrored for left.
    - RPG sheets: `walk_<facing>`, then `walk`, while walking; `idle_<facing>`, then `idle`, while standing.
    - With no idle animation the sprite shows cell 0. With no walk animation it keeps the idle frame while it moves.
    - Prop NPCs show the idle frame in the Story and Maps editors and in Play.
  - Default animations, given to new and batch-imported presets, and once to presets without the lists:
    - story: `idle` (cell 0) and `walk` (the second strip, or the first on a one-strip sheet), at 8 fps
    - RPG with 4+ strips: `walk_down` / `_left` / `_right` / `_up` (0-1-2-1 on 3-frame sheets) and `idle_<dir>` (the middle frame), at 6 fps
    - a Stage 4C.5 Part 1 preset's `story_walk_row` and `fps` become its walk animation's Column and FPS, and both keys are dropped
  - `scale_min` / `scale_max` (0.25-4.0, default 1.0; max is never below min): each crowd walker gets a random size in this range.
  - `tints`: optional, up to 8 `"#rrggbb"` colors. Each spawned walker picks one at random, multiplied over the sheet; with none, the sheet is drawn as-is.
- On the NPC Generator, labels follow the Cast sub-tab: **Rows** is the frames across (stored in `*_columns`) and **Columns** the strips down (stored in `*_rows`). An animation's strip is its **Column**.
- NPC Generator layout, in framed, draggable columns:
  - Left: the preset list (folders, multi-select and sorting as on the other tabs; each row shows `id [pool]`), **+ New Preset** (joins the open preset's pool), **+ Batch Import Sheets...** and a red **Delete...** (asks first).
  - Center: one row with Preset ID and Pool (typed, or picked from **Existing Pools...**) above three tabs:
    - **Story Sheet**: path + Browse..., Rows, Columns, the frame size, **Default Idle + Walk**, and the Animations list with + Animation, Remove (asks first), Name, FPS, Loop, Column, Start Frame, Frame Count, Manual Frame Pick and Clear Frames, as on the Cast sub-tab.
    - **RPG Sheet**: the same, with **Auto-Fill 4-Dir Walk** instead.
    - **Variety**: Scale Min / Max and the tint list (+ Tint, a color button and a red Remove per tint).
  - Right, split by a draggable `VSplitContainer`, following whichever sheet tab was opened last:
    - the animated preview of the selected animation, with Play / Pause and a tint dropdown to preview each tint
    - the clickable sheet grid: yellow on the playing frame, blue on the animation's frames. With Manual Frame Pick on, clicking a cell adds it and right-clicking removes the last.
- **+ Batch Import Sheets...** picks several PNGs at once, then asks for:
  - a Pool tag
  - **Sheets Are**: Auto (the default), All Story Sheets or All RPG Sheets. In Auto, `name_rpg.png` is an RPG sheet and `name.png` or `name_sprites.png` a story sheet, and the two pair into one preset named `name`.
  - the story and RPG grids
  It creates one preset per name, as `<installment>_npc_<name>` (lowercased, other characters become `_`, made unique with `_2`, `_3`, ...), with the default animations for the chosen grids. Nothing is written until Save All.

Ambience crowds (resolved 2026-11-28, Stage 4C.5)
- Scenes and maps have optional area fields:
  - `ambience_pool` (an NPC preset pool)
  - `ambience_density_min` / `ambience_density_max` (0-20, default 6 / 6): the range of walkers Play aims for at once (Stage 4D Part 2). An older file's single `ambience_density` loads as both ends and is replaced by the pair on the next save.
  - `ambience_spawn_min` / `ambience_spawn_max` (0.5-30 seconds, default 2 / 6): the random wait before another walker enters while the crowd is below its target
  - `ambience_behavior`: `mixed` (the default, not written), `pass_through`, `stroll_pause` or `door_to_door`
  - `ambience_switch` / `ambience_state` (`on` or `off`)
- They're edited in an **Ambience Crowd** section: Pool (a dropdown with **(none)** first, then every pool in `npc_presets.json`), **Density Min**, **Density Max**, **Spawn Every Min (s)**, **Spawn Every Max (s)**, **Behavior**, **Only When Switch** and **Switch Is**. Moving one end of a range past the other drags the other end along, and saving always writes min <= max. The section sits on the Story tab after Scene & Audio and on the Maps tab after Map Settings.
- Files keep these keys only while a pool is chosen, and the Switch keys only while a Switch is chosen, so older files save unchanged. A pool or Switch that's gone is kept and marked in its dropdown.
- In Play, while the crowd is on (a pool is set, Density Max is above 0, the Switch condition matches and no event hid it):
  - each walker picks a random preset of the pool that has a sheet for the mode (story sheet in scenes, RPG sheet on maps), one of its tints and a size in its scale range
  - they play the preset's walk and idle animations, never block the player or the cast, can't be interacted with, and draw behind the cast and the player. Scenes keep them on the floor line (`floor_y`); maps walk them along the shortest 4-direction path around blocked cells.
  - A pool with no usable presets logs an error and spawns nobody.
- Off-screen lifecycle (Stage 4D Part 2). The visible rect is the live camera view in world pixels: the camera position (which follows the player plus `camera_offset_x` / `camera_offset_y`) and the view size divided by the effective zoom (`camera_zoom` times any Camera Zoom), grown by a margin (48 px in scenes, 3/4 of a tile on maps) and tested against each walker's whole sprite.
  - A walker never appears or vanishes inside that rect. New walkers start just outside it (scenes: past the left or right edge; maps: a walkable cell 1-4 cells beyond any edge of the view) or fade in (0.5 s) on a doorway. They leave by walking until they're fully outside it, or by fading out on a doorway.
  - When an area loads, the first crowd (a target rolled in Density Min..Max) is placed across the area while the screen is still black from the fade, already heading somewhere. After that, while fewer walkers are out than the target, one more enters after a random Spawn Every Min..Max wait, and the target is re-rolled in the range, so the crowd ebbs and flows.
  - When the pool, visibility or Switch condition changes, or the density drops, the walkers that are out leave out of view (they're never removed on screen), and the new crowd builds up from off-screen.
  - A walker whose exit point ended up inside the view (the camera moved) keeps walking further out. One that has spent 25 s out of view on its last leg is removed.
  - On a map that fits entirely inside the view there's no off-screen cell, so walkers only come and go through doors, fading.
- Behaviors, per walker (Mixed rolls 50% Pass Through, 30% Stroll & Pause, 20% Door to Door; Door to Door needs a door, else it's Pass Through):
  - `pass_through`: from just outside one side, across the view and out the other side.
  - `stroll_pause`: walks to a spot 15-85% across the view, stands 1-3 s in its idle animation, turning to look around, then walks on out of view the way it was heading.
  - `door_to_door`: from off-screen to a door, where it fades out; or (half of them) fades in at a door and walks off-screen.
  - Doors are the area's exits other than `screen_edge` ones (map doors need a walkable center cell).
- `ambience` (Set Ambience Crowd..., Characters & Movement): `pool` (empty keeps the area's pool; a picker lists every pool), `density` (-1, the default, keeps the area's range; 0-20 sets both ends), `visible` (default true; false sends the crowd off-screen), `behavior` (`area`, the default, keeps the area's; or `mixed`, `pass_through`, `stroll_pause`, `door_to_door`). An event can start a crowd in an area that has none by naming a pool; the density is the area's, or 6. The overrides last until the area changes.

Prop NPCs and State Pages (resolved 2026-11-28, Stage 4C.5 Part 3)
- Placed props in scenes and maps have optional fields:
  - `npc_preset`: an NPC preset ID. The popup's **NPC Preset** dropdown starts with **(none: static image)**, and a missing ID is kept and marked.
  - With a preset, `facing` (scenes `right` / `left`; maps `down` / `up` / `left` / `right`) and `passable` (default false: solid in Play)
  - `pages` (State Pages)
- With a preset, the popup shows Facing and Passable and hides Texture. Without one, it's a static image prop as before.
- Files keep `npc_preset`, `facing` and `passable` only while a preset is set, and `pages` only while there are some, so older files save unchanged.
- Scale, In Front of Player / Above Player and the prop's own Only When Switch / Switch Is work for both kinds of prop.
- A prop NPC shows its preset's idle frame: the preset's `idle` animation (or `idle_<facing>` on maps), else cell 0, using the story sheet in scenes and the RPG sheet on maps. In scenes it's mirrored when facing left.
- Prop list labels add `[npc <preset>]` (`, passable` when set) and `[N pages]`.
- **State Pages...** in the prop popup (it reads **State Pages (N)...** when there are pages) opens a shared dialog (`StudioPropPagesDialog`): the page list (+ Page, Remove, Up, Down) and the selected page's fields. **Apply Pages** writes them as one change (one undo step on Story).
- Each page has these keys, in this order. Empty optional keys are dropped and unknown keys are kept.
  - `condition_switch` / `condition_state` (`on` or `off`): **Only When Switch** / **Switch Is**. With no Switch, the page always matches.
  - `visible` (default true)
  - `facing` and `npc_preset`: optional overrides; empty uses the prop's own
  - Quick Talk: `speaker` (optional name), `lines` (1-4 lines; empty lines are dropped, and no lines means no Quick Talk), and `set_switch` / `set_switch_state` (`on` or `off`), set when the conversation ends
- Pages are checked from the last to Page 1, and the first page whose Switch matches is used. When none matches, the prop shows as placed and has no Quick Talk. The prop's own Only When Switch still applies: a page can hide a shown prop but not show a hidden one.
- The Story and Maps canvases show each prop's active page, judged by the Switches' Database defaults: its preset and facing. A prop the page hides is drawn faint, so it can still be selected and moved.
- In Play, judged by the playtest's current Switches:
  - Props draw with their active page's preset, facing and visibility; hidden ones aren't drawn.
  - A prop NPC that's shown and not `passable` blocks the player. On maps it uses the same box as a solid cast member; in scenes it covers a span around its x (30% of its drawn width plus 30 px on each side). A player who already overlaps it isn't trapped, and Set Character Collision with the player passable walks through prop NPCs too. Static image props never block.
  - Pressing E / Enter / Space checks doors and locked exits, then interact triggers, then the nearest shown prop in reach whose active page has Quick Talk lines. Reach on maps: within 1.5 tiles of its feet. Reach in scenes: within half its drawn width plus 90 px across and 240 px up or down.
  - The player turns to face the prop. Then its lines play in the dialogue box as a short built-in event, with no event file: `<speaker>: <line>` each, so inline tags work, and the optional Set Switch follows the last line. Movement is locked while it plays, as for any event, and the log shows `Talk to <prop> (page N)`.

Hover nameplates (resolved 2026-11-28, Stage 4D Part 1)
- Props, exits (doors) and triggers in scenes and maps have an optional `display_name` (the popup's **Display Name**, after the ID), written only when set.
- The name shown for each kind:
  - Cast: the character's Display Name, then `name`, then the character ID.
  - Props: `display_name`, then the active State Page's speaker, then its NPC preset, then the prop ID.
  - Doors: `display_name`, then "To <title of the area the door leads into>", then the Door ID. Locked doors add "(locked)".
  - Triggers: `display_name`, then the ID.
- A nameplate is the name in white text with a thin dark outline (2 px, scaled with the editor) and no background box. It sits just below-right of the mouse cursor (+14 px, +16 px) and is pushed back inside the visible view near its edges, so it never clips.
- Only the entity under the mouse gets a nameplate (the smallest one, when several overlap); nothing else is labeled.
- Story and Maps canvases: the cast member, prop, door or trigger under the mouse shows its name at full opacity. Nothing shows while the mouse is off the canvas or over empty space.
- Play:
  - Only interactable things get nameplates: shown cast members, props whose active page has Quick Talk lines, doors, and interact triggers whose Switch condition matches.
  - The name is at full opacity when the player can reach the entity, and 40% (text and outline) when not. Reach means: cast within 1.5 tiles on maps, or 150 px across and 240 px up / down in scenes; props in Quick Talk reach; doors and triggers when the player is inside their zone.
  - No nameplate shows during dialogue, cutscenes, fades or running events.
  - Nameplates draw on the HUD layer, so the atmosphere effects never blur them.

Lights and god rays (resolved 2026-11-28, Stage 4D Part 1)
- Two new entity tabs in Story and Maps, **Lights** (`lights`) and **God Rays** (`god_rays`), with the usual list, Insert +, popup, click-to-place, undo and (Story) copy / paste. Positions are pixels in both scenes and maps (like props). Files keep the lists only while they have entries.
- Lights are centered on (x, y), and new ones in scenes start 320 px above the floor. Fields:
  - `id` (`light_<n>`), `x`, `y`
  - `color` (`rrggbb`, default `ffd9a0`, edited with a color button)
  - `radius` (16-4000 px, default 280) and `intensity` (0-2, default 1)
  - `softness` (0.1-2.0, default 1.0): higher widens and softens the falloff
  - `style`: `smooth` (the default: a smooth falloff to zero at the radius), `warm_glow` (a wide exponential halo that warms toward its edge) or `spotlight` (an even pool with a soft rim)
  - `flicker_speed` (0-10) and `flicker_amount` (0-1), both default 0
  - `affect_characters` (**Tint Characters**, default on)
  - `condition_switch` / `condition_state` (**Only When Switch** / **Switch Is**, Stage 4D Part 2; written only while a Switch is set)
- God rays shine from (x, y), and new ones in scenes start at the top. Fields:
  - `id` (`ray_<n>`), `x`, `y`
  - `angle` (degrees from straight down, -180 to 180, positive leans right, default 15)
  - `width` (8-4000 px, default 220) and `length` (16-8000 px, default 700)
  - `color` (default `fff2c0`), `intensity` (0-2, default 0.7) and `shimmer` (0-1, default 0.3: a slow pulse, as through moving leaves)
  - `softness` (0.1-2.0, default 1.0): softer sides and a longer fade
  - `dust` (0-1, default 0.4): light streaks down the shaft and floating motes
  - `condition_switch` / `condition_state`, as for lights
- Rendering: lights and rays are drawn per pixel by shaders, add-blended, the same in the Story and Maps previews and in Play. There are two layers over the view, rays and then lights, under the atmosphere overlay.
  - Each light or ray is one quad, with its settings packed into the quad's UVs.
  - Lights: the style's falloff plus a soft hotspot in the middle, with no banding.
  - Rays: a rectangle the shader tapers from 30% to full width, with feathered sides, a soft start, an exponential fade into the air, and drifting streaks and dust motes. Dust and shimmer animate in the shader.
- Editors: each light and ray has a small handle with its ID, and rays add a tick showing their direction. In Story the handles are hit-tested first for the right-click menu.
- Play:
  - Lights and rays shake with the camera.
  - Lights flicker by `flicker_speed` / `flicker_amount`.
  - A light with Tint Characters tints the cast members, prop NPCs, ambience walkers and player standing inside its radius toward its color, by up to 60%, strongest at the center and weighted by intensity and flicker.
  - Stage 4D Part 2: a light or ray is drawn (and tints) only while its Only When Switch matches the playtest's Switches and a Set Light / Ray hasn't turned it off (`enabled`). Set Light / Ray edits the area's in-memory copy, so leaving and re-entering the area restores the file's values.
- Editors (Stage 4D Part 2): a light or ray whose Switch condition is off with the Database's default Switches draws at 25% strength, so it's still visible to place.

Play mouse controls (resolved 2026-11-28, Stage 4D Part 1)
- The first click on the game view only takes keyboard focus ("Click here to control the player"). After that, left-clicks act:
  - During dialogue: a click advances like E / Enter / Space. It finishes the line being typed (unless it's unskippable), else shows the next one. Choices still need their buttons or 1-9.
  - During a skippable cutscene: a click skips it, like the keys.
  - Otherwise, on an interactable thing (the same targets as the hover nameplates), the player turns to face it, then:
    - in reach: a prop runs its Quick Talk, a door transfers (or shows its locked message), an interact trigger fires, and a cast member fires the interact trigger it stands in. A cast member without one shows "<name> has nothing to say right now".
    - out of reach: "<name> is out of reach. Walk closer." shows next to the cursor for about 1.5 seconds, fading. The player doesn't walk there.
- Clicks do nothing during fades or while an event runs. Keyboard controls are unchanged.

Atmosphere effects (resolved 2026-11-28, Stage 4D Part 1)
- Scenes and maps have `atmo_blur`, `atmo_heat` and `atmo_grain` (0-1, default 0, written only above 0). They're edited as **Blur**, **Heat Shimmer** and **Film Grain** in an **Atmosphere** section, after Scene & Audio on Story and Map Settings on Maps.
- A screen-texture shader overlay redraws the view: Blur softens it (mipmap blur), Heat Shimmer wobbles it like rising air, and Film Grain adds moving noise. It runs over the Story and Maps canvases as a preview and over the Play view. It's hidden while all three are 0.
- In Play, it sits above the world and the lights but under the HUD (fades, nameplates and the focus hint).
- Stage 4D Part 2: Play starts each area at its own three values; **Set Atmosphere** fades each one to its new value over `seconds` (0 changes it at once).

Lock Movement (resolved 2026-11-28, Stage 4D Part 2 follow-up)
- Lock Movement is a checkbox in the Events tab's Dialogues & Text picker (under the Title list), saved as the command's `lock_movement` (default true). The Dialogue tab no longer has it.
- Older files:
  - A `dialogue` command without `lock_movement` uses its dialogue file's `lock_movement`, else true. The picker opens showing that value, and OK writes it into the command.
  - A trigger with only `dialogue_id` (no event) uses the dialogue file's value, as before.
- Play, with Lock Movement off:
  - The player walks in Story and Maps while the dialogue box is open, although the event that showed it is waiting on it. A dialogue `@choice` (and an event's Show Choices) still holds the player until it's picked.
  - E / Enter / Space and left-clicks only advance the text; they never open doors, fire interact triggers or start Quick Talk. For 0.25 s after any dialogue closes, interacting is ignored, so the press that ended the text can't also interact.
  - Tripwire, autorun and interact triggers wait until the dialogue closes. A tripwire the player is still standing in then fires.
  - Walking into a screen-edge exit (or any other area change) closes the dialogue first and skips the rest of its event, so nothing from it runs in the next area. The log says so.
  - Hover nameplates and point-and-click stay off while the box is open.

Autorun triggers (resolved 2026-11-28, Stage 4D Part 2)
- Trigger Type `auto` (**Autorun on Area Enter**) in Story and Maps, next to `tripwire` (walk-in, "touch"), `interact` and `on_enter`. Its zone size doesn't matter.
- In Play, every `auto` trigger is armed when the area loads (loading a save slot arms none, like `on_enter`). Once the fade-in has finished and no dialogue, choice, cutscene, video transition or event is running, the first armed `auto` trigger (in list order) whose Only When Switch passes starts its event. The others wait their turn: they're checked again each frame after that event ends.
- `once` (the default) keeps it to one run per playtest. With Once off, it runs once per area entry, and re-arms whenever its Switch condition stops passing, so flipping the Switch off and on starts it again. It never re-runs on its own while its condition keeps passing, so it can't loop.
- Difference from `on_enter`: `on_enter` fires during the area load, under the black fade, and only then; `auto` waits for the screen to settle and can run later when its Switch turns on.

Prop Library (resolved 2026-11-28, Stage 4D Part 2)
- The Props tab in Story and Maps has **Place from Library...** under Insert +. It lists Database > Prop Library entries; picking one inserts a prop like Insert + (in the middle of the view) and copies the entry's `texture`, `display_name`, `npc_preset`, `scale` and `passable` (empty values are skipped). The prop also gets `library_id`, the entry's ID, which Search shows and the Problem Checker checks. It's an ordinary prop afterwards: editing the library entry doesn't change props already placed.

Script export and re-import (resolved 2026-11-28, Stage 4D Part 2)
- The Dialogue tab's **Export Script...** saves the open script as `.txt` or `.md` (by the file name chosen) for proofreading:
  - `.txt`: `#!` header lines (title, notes, instructions), then one line per script line as `[L001] <line>`. Commands and choices (lines starting with `@` other than `@ ` headers) are marked `[L004] ~ @choice ...`.
  - `.md`: `# <Title>`, the notes in italics, a `<!-- shika-script -->` marker, then each line followed by `<!-- L001 -->`: `@ Header` as `## Header`, `# Note: text` as `> Note: text`, `Speaker: text` as `**Speaker:** text`, commands and choices in backticks.
- **Re-Import Script...** merges a proofread export back into the open script:
  - each marked line takes the file's text, in the file's order (so lines can be reordered); unmarked non-empty lines are new lines; marked lines missing from the file are removed
  - commands and choices always keep their original text, wherever the file has them; ones missing from the file go back after the closest earlier original line
  - the dialogue's Title, notes and file are unchanged; the status line reports lines changed, added and removed, and commands kept or restored
  - a file with no markers at all (the older plain export) replaces the script, as before
  - nothing is saved until Save All (Ctrl+S)
- An export re-imported unchanged gives back the same script.

Assets tab (resolved 2026-11-28, Stage 4D Part 2)
- Under the installment folder list (which now includes `res://sfx`, `res://props` and `res://shaders`), **Import Assets**:
  - **Route to**: Auto (by file type and name), `characters/`, `backgrounds/`, `props/`, `music/`, `sfx/` or `cutscenes/`. Auto sends `.ogv` to `cutscenes/`, `.gdshader` to `shaders/`, `.wav` and audio named `sfx...`, `_sfx`, `se_`, `click` or `step` to `sfx/`, other audio to `music/`, images named `char`, `portrait`, `sprite`, `npc` or `_rpg` to `characters/`, `prop`, `item` or `icon` to `props/`, and other images to `backgrounds/`.
  - **Import Files...** picks files anywhere on disk and copies them in. An existing file is kept and the copy gets `_2`, `_3`, ... unless **Overwrite** is on. The editor's file system rescans so the files import. The list shows each file's result.
- **Scan Unused Assets** lists the images, audio, videos and shaders in the asset folders (and `res://shaders`) that no JSON file in `res://scenes`, `res://maps`, `res://events`, `res://dialogue` or `res://data` mentions, by full path or file name, with their sizes. It's a report only: nothing is deleted, and code or `.tres` references aren't scanned.

Chapter Manifest & Notes Index (resolved 2026-11-28, Stage 4D Part 2)
- The Problems window's **Chapter Manifest** tab groups the installment by chapter: a scene's or map's `chapter` (else the `_ch<NN>_` in its ID), and an event's or dialogue's ID or file name. Items with no chapter are listed last.
- Each chapter lists its scenes and maps (door, trigger, autorun, light and god ray counts), events (command counts) and dialogues (section and spoken-line counts), then a **Notes Index**: dialogue `# Note:` lines, dialogue notes, event notes and event Comment commands.
- Double-clicking a row opens it on its tab (and the line or command for notes). It refreshes with Rescan.

Story camera guides (resolved 2026-11-28, Stage 4D Part 1)
- **Camera Guides** under the Story preview, with **Horizon Y** (0-1080 px, default 420), draws editor-only aids:
  - the Play camera's frame for the scene's Camera Zoom and Camera Offset Y (centered on the current view), with a dashed 90% safe area and rule-of-thirds lines
  - a horizon line with a vanishing point in the middle and perspective lines running down through the floor line
- Nothing is written to the scene. The toggle and Horizon Y are kept in the project's editor settings (`studio_story_guides`).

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
- Final choice for the web export (cutting web was your decision; recheck if the decision changes).
- RPG map: whether props have their own collision or only tiles do.
- Where minigame IDs come from for event commands (typed as text until minigames exist). Quest, item, counter, flag and mood-preset IDs come from the Database tab (Stage 4A).
- Cutscene export toolchain: DaVinci Resolve to .ogv (FFmpeg settings to verify before the first cutscene).

## Status

Draft for review. Items here are decisions from the worksheet. Open items are not decided.
