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
- Three pillars: the Scene Builder (the 3D Side Scroll and Maps tabs; the 2D editors described below are retired) places spatial things, the Event Manager (Events tab) decides what happens, and the Dialogue Editor (Dialogue tab) holds what is said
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
  - Dialogue box: `& <BOX_ID>` (ampersand and space) on its own line switches the box frame for the lines after it, until the next `& <BOX_ID>` line or the end of the dialogue. See "Dialogue boxes". It is separate from `[THOUGHT]`, and the two combine.
  - Section headers: `@ <Header Title>` (at-sign and space). They divide a script into sections for authors and are never exported to the runtime.
  - Author and canon notes: `# Note: text`. Any line starting with `#` is a note, and the `Note:` prefix is optional. Notes are never exported to the runtime.
  - Kept for older scripts: `@set`, `@if` / `@endif`, `[SFX: ...]`, `[MUSIC: ...]`, `[CAMERA: ...]`, `[FADE_OUT]` and `[FADE_IN]` still run in the preview and the Play tab, but the Dialogue Commands popup no longer offers them; the preview log suggests the matching event command.
- Editor layout:
  - **Quick Access** (left): an outline of the script. Each `@` header is a top-level entry, and the `#` notes after it are indented under it. Notes before the first header sit under a `(Top)` entry. Clicking a header or note moves the caret to that line and scrolls it to the middle of the editor. **Play Section** plays the section that holds the caret, up to the next `@` header.
  - **Dialogue Commands popup**: double-clicking an empty line, or the empty space after the end of a line, opens a categorized popup (Speaker, Expression, Voice, Timing & Style, Choices & Structure, Flag, Dialogue Box). The **Dialogue Box** menu above the script also inserts `& <BOX_ID>` lines. Picking an entry inserts it at that spot. Double-clicking on words still selects the word.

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
     - `emote` (Show Emote Balloon...): `who`, `balloon` (an ID from the Database's Balloons registry), `wait` (default true: for the balloon's duration). See "Emote balloons".
     - `visibility` (Show / Hide Character...): `who`, `visible`.
     - `set_character` (Swap Character Sprite...): `who` (default `player`), `character_id`. See "3D inline props and parity pass, Phase 2".
     - `collision` (Set Character Collision...): `who`, `passable` (default true). See "Cast collision".
     - `ambience` (Set Ambience Crowd...): `pool`, `density`, `visible`, `behavior`. See "Ambience crowds".
  6. Audio, Cutscenes & Transitions
     - `screen_fade_out` / `screen_fade_in` (Screen Fade Out / In...): `style` (`black`), `frames` (default 30), `wait` (default true). `show_image` (Show Image...): `slot` (1-99, default 1), `path`, `layout` (`centered`, `fit` or `custom`), `offset` (`[x, y]`), `scale`, `frames` (fade-in, default 15), `wait`. `hide_image` (Hide Image...): `slot`, `all` (default false), `frames` (default 15), `wait`. See "Screen fades and images".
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
- **Database > Cutscene Videos** (the top-level Cutscenes tab until Milestone 3; Save All and the Problem Checker go there) lists every `.ogv` in `res://cutscenes/` (file-name order). Per-video settings live in `res://data/cutscenes.json`: `{ "schema_version": 1, "cutscenes": [ { "path", "title", "skippable", "volume" } ] }`, where `title` defaults to the file name, `skippable` to true and `volume` to 1.0 (0.0-1.0). A video without an entry uses the defaults; an entry whose file is gone is kept and listed as missing.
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
- The shipped game's runtime is separate (see "Shipped game runtime"). The Play tab is for checking content while editing.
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

Shipped game runtime (resolved 2026-11-29, Stage 5 Part 1)
- The game runs from GDScript and `.tscn` files inside the installment's own project, under `res://runtime/`. It reads the same JSON as the Play tab and behaves the same way; only the editor-only parts (launch bar, test presets, log panel) are left out.
- Three autoloads, in this order:
  - **SettingsManager** (`runtime/autoload/SettingsManager.gd`): `user://settings.cfg`, applied live.
    - General: `autosave_enabled` (default on), `text_speed` (characters per second; 30, the default, is the Studio's speed 3, and other values scale every `[TEXT_SPEED]` level), `font_preset` (`small`, `normal`, `large`, `x_large`) and `font_scale`.
    - Audio: `master`, `music`, `ambience`, `sfx`, `voice` (0.0-1.0) and `mute_voices`. Missing buses (Master, Music, Ambience, SFX, Voice) are created at startup.
    - Display: `fullscreen`, `max_fps` (0: unlimited), `show_fps` (an overlay).
    - Controls: `move_up`, `move_down`, `move_left`, `move_right`, `interact`, `cancel` and `menu`, saved per action. Defaults: WASD / arrows / D-pad / left stick; `interact` E, Enter, Space, pad A; `cancel` Backspace, X, pad B; `menu` Esc, Tab, pad Start. Rebinding takes the input off every other action.
  - **GameState** (`runtime/autoload/GameState.gd`): Switches (`flags.json` defaults plus overrides), Variables, items (ID to count), quests (the Play tab's status strings: `started`, `advanced:<step>`, `complete`, `failed`), triggers that already fired, the area, the player's position and facing, chapter, chapter title, location title, a custom sub-header and playtime. Saves keep only overrides, so new Database defaults reach older saves. Global unlocks (`cgs`, `cutscenes`, `side_stories`, `music`) live in `user://global_unlocks.json`, shared by every save; cutscenes and music unlock when they first play.
  - **SaveManager** (`runtime/autoload/SaveManager.gd`): slots `user://saves/slot_1.json` to `slot_4.json` and the crash-recovery `slot_auto.json`. Each file holds `schema_version`, `meta` (chapter, chapter title, location title, sub-header, playtime, timestamp, `saved_at`, description, optional base64 PNG thumbnail at 320 x 180), `game_state` and `runtime` (mood amounts and tint, screen tint, atmosphere, music). Files are written to `.tmp` and then moved into place. `autosaved` fires after each autosave, and the runner shows "Autosaved!".
- **Game Runner** (`runtime/game_runner.tscn` / `.gd`, a port of the Play tab), in a letterboxed 16:9 frame: World, god rays, lights, Atmosphere, HUD, dialogue box, cutscene video and toast. It differs from the Play tab only here:
  - `once` triggers count per playthrough and are saved, rather than per playtest.
  - Autosaves happen, when the setting is on, after a `cutscene` command and after arriving through a door. Each waits until the area has settled and no event, dialogue, autorun or scripted move is running, so a crash-recovery save never lands mid-event.
  - Saving is refused during dialogue, choices, cutscenes, area changes, running events (except Open Save Screen) and scripted player movement. The pause menu can't open during cutscenes or video transitions.
  - `save_screen`, `title_screen` and `minigame` emit signals for the menus (Part 2) to handle. `item` also accepts `give_item`.
  - Loading a save, like the Play tab, re-enters the area without its `on_enter` triggers and arms no autorun triggers.
- **Smoke test** (`runtime/tests/smoke_test.tscn`) was the main scene until the Title & Menu UI existed; it stays in the project as a developer tool. It has New Game, Continue and slot loading, an in-game log (F1), quick save and load (F2 / F3), debug zones (F4), autosave now (F6), FPS (F7), and a pause menu with slots and settings. Run Automated Checks (also headless, exit code 0 or 1: `godot --headless --path <project> res://runtime/tests/smoke_test.tscn -- --smoke-test`, or `godot --headless --path <project> -s res://runtime/tests/smoke_cli.gd`; the main scene is now the Title Screen, so `-- --smoke-test` alone no longer runs it) checks area loading, movement, triggers, doors, the event runner, save and load, autosave, settings and unlocks.
- **3D core (Milestone 3 Part 3a)**: `runtime/core/prop_builder.gd`, `scene3d_builder.gd` and `camera_director_3d.gd` are ports of StudioPropBuilder, StudioScene3D (runtime build only, no editor gizmos) and StudioCameraDirector with the same defaults, formulas and constants. `prop_builder.gd` also lists exported `.glb` props by their `.import` / `.remap` entries. `shika_data.gd` gains `is_3d()`, `get_vec3()` and `vec3_array()`, counts 3D exit triggers' `door_id`s as doors, and starts a 3D area without `start` at its Player Spawn. GameState saves `player.position_3d` only when `has_position_3d` is set. The smoke test checks the builders, the director and the save fields on in-memory fixtures.
- **3D Game Runner (Milestone 3 Part 3b)**: `game_runner.gd` plays `"world": "3d"` scenes and maps like the Play tab (see "3D Play"): `Mode.SCENE_3D` and `Wait.CAMERA`, a `World3D` SubViewportContainer (stretch, its own World3D and Camera3D, mouse ignored) under World, the same player, NPC, movement, walk bounds, prop blocking, trigger, exit, camera and command rules and constants, and the 2D-only notices. An area with no lights gets a default sun (rotation -50, -30, 0, with shadows), standing in for the Studio viewport's built-in sun. `_enter_area()` reads the file and calls `_enter_area_data()`; `debug_start_area_data()` plays an in-memory area and `debug_teleport_3d()` moves the 3D player (smoke tests). Saves keep the area's kind (`scene` / `map`), GameState's `player.position_3d` and the runtime state's `camera_3d`. The smoke test loads in-memory 3D scenes and maps (spawn, prop blocking, touch / action / once triggers, exits by target_position and target_door, Camera Move cut and slide, Camera Follow, free movement and walk bounds, save and load) and every 3D area in the project.
- **Milestone 3 is complete**: 3D camera commands and the Event Previewer, 3D Maps, 3D Play in the Studio, and the same 3D runtime in exported games.

Shipped game UI (resolved 2026-11-29, Stage 5 Part 2; GDScript and scenes only)
- Lives in `res://runtime/ui/`. **Main Scene is `ui/title_screen.tscn`**; the smoke test is unchanged.
- **One theme, `ui/default_theme.tres`**, styles every menu through theme variations (`RailPanel`, `FramePanel`, `OpenPanel`, `CardPanel`, `BannerPanel`, `SlotPanel`, `RailButton`, `TabButton`, `CardButton`, `DangerButton`, `Heading`, `Dim`, `Badge`). It sets no font sizes, so SettingsManager's Font Size preset still scales everything. Re-make it with `godot --headless --path . --script res://runtime/ui/tools/build_theme.gd` after editing the palette in that script, or edit the `.tres` in the editor.
- **Layout**: `ui/components/split_shell.tscn` is the shared shell: a full-rect `BackgroundTexture` and `BackgroundVideo` slot, then a 3 : 7 split of a left navigation rail (`RailTop` logo, `RailButtons`, `RailBottom`) and a framed right workspace (`Content`). The workspace drops its frame (`OpenPanel`) in the Title Screen's default view so the background art shows.
- **Shared panels** (`ui/components/`):
  - `options_panel`: tabs General (Autosave, Text Speed slider with Slow / Normal / Fast presets, Font Size Small / Normal / Large / X-Large), Audio (Master, Music, Ambience, SFX, Voice sliders 0-100% and Mute Voices), Display (Fullscreen, Max FPS, Show FPS) and Controls (keyboard and gamepad binding buttons per action through `SettingsManager.rebind_action`, a Reset per action and Reset All; Esc cancels a rebind). Changes apply and save at once.
  - `save_slots_panel`: tabs File 1-4 and Auto over a details card (`chapter_title`, `location_title`, `sub_header`, `playtime_text`, `saved_at`, a 320 x 180 `Screenshot` TextureRect, and the `description` note). Title Mode has Load. Pause Mode has Save (asks before overwriting, writes the note, disabled with the reason while `GameRunner.can_save()` refuses and for the Auto file), Load and Delete (always asks first). Confirmations are inline Yes / No bars, so they work with a gamepad. Loading is reported with the `load_requested(slot)` signal.
- **Title Screen**: rail New Game, Save Files, Options, Extras, Credits, Quit.
  - New Game starts at `start` in `res://data/config.json`: `{ "start": { "kind": "scene" | "map", "id", "door", "player" } }` (the keys `area` / `area_id`, `door_id` and `player_id` also work). Missing, or naming a file that does not exist, it starts at the first scene, else the first map. `config.json` can also set `title_background`, `title_video`, `logo`, `key_art` and `status_portrait` (res:// paths); the scenes' exports do the same.
  - Extras has two cards. **Gallery** counts items of `res://data/gallery.json` unlocked under the global unlock kinds `cgs` or `gallery`: `{ "items": [ { "id", "title", "caption", "image", "thumbnail" } ] }`, with a progress bar, a scrollable list (thumbnail, title, UNLOCKED / LOCKED), and a large preview with title and caption. **Side Stories** reads `res://data/side_stories.json`, unlocked under `side_stories`: `{ "stories": [ { "id", "title", "synopsis", "thumbnail", "banner", "start": { "kind", "id", "door", "player" } } ] }`, with a list, a banner, a READY TO PLAY badge, the synopsis and Launch (a New Game at the story's `start`, else the default start). Locked entries show `???`.
  - Credits reads `res://data/credits.json`: `{ "title", "sections": [ { "heading", "names": [] } ], "footer" }`.
  - `gallery.json`, `side_stories.json` and `credits.json` are created with a starter template the first time they are opened.
- **Game session** (`ui/game_session.tscn`): wraps `game_runner.tscn`. `SessionRequest` (static) carries New Game or a slot to load from the Title Screen. The runner's `menu_requested` opens the Pause Menu and pauses the tree (the runner already refuses it during cutscenes and video transitions); `save_screen_requested` opens it on Save Files and calls `save_screen_closed()` when it closes; `title_screen_requested` returns to the Title Screen. A corner "Autosaved!" fade toast shows on `SaveManager.autosaved` (the runner's own toast is turned off with its `autosave_toast` export).
- **Pause Menu** (`ui/pause_menu.tscn`): the same shell. Rail: a `GameLogo` slot, Resume, Save Files, Inventory, Story Tracker, Options and Quit, then a prompt line (it shows the current bindings) and a status card (`StatusPortrait` slot, location and playtime; hide it with the `show_status_card` export). Workspace: a banner with `GameState.chapter_title` and the sub-header (else the location), and one view:
  - default: a full-height `KeyArt` slot
  - Save Files in Pause Mode
  - Inventory: tabs All / Items / Key Items (`key_item`), a grid of held items from `GameState.items` and `items.json`, and a description card
  - Story Tracker: tabs Story Goal (active quests: title and description), Story Objective (active quests' steps from `quests.json`: `[x]` done, `[>]` current, `[ ]` to do, from the quest's `advanced:<step>` status) and Completed (complete, and failed marked)
  - Options
  - Quit: "Unsaved progress may be lost." with Yes / No; Yes returns to the Title Screen
- **Input**: every screen works with mouse, keyboard and gamepad. Focus moves with the `ui_*` actions and lands on the first control of each view; `cancel` steps back one level (extras sub-view, then the view, then Resume); `menu` closes the Pause Menu. The rail keeps the open view highlighted.
- Headless check: `godot --headless --path . res://runtime/tests/ui_test.tscn` (exit code 0 or 1; it saves and deletes File 4 only when that slot is empty).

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
- Outer columns on the Story, Maps, Events, Dialogue, Characters, Database, Cutscenes and Play tabs are separated by draggable `HSplitContainer`s, so side panels can be narrowed to enlarge the center canvas or workspace. Superseded on the Side Scroll, Maps, Events, Dialogue, Characters (Cast), Assets and Prop Library views by the floating sub-windows (see "Dock windows").
- Vertically stacked panels inside a column are separated by draggable `VSplitContainer`s on the Story, Maps, Events, Dialogue, Characters, Cutscenes and Play tabs (for example the Story preview over the click hint, the Maps scene list over the tileset palette, the event info over Event Contents, the Dialogue notes over the script, the Characters preview over its sheet, the Cutscenes preview over its transport, and the Play launch bar over the log), so panels resize vertically too. Superseded on the Side Scroll, Maps, Events, Dialogue, Characters (Cast), Assets and Prop Library views by the floating sub-windows (see "Dock windows").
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

Database sub-tabs and 3D props (Milestone 1)
- Database has three sub-tabs: **Registries** (the existing editor; the 2D registry is now titled "Prop Presets (2D)", file `res://data/prop_library.json` unchanged), **Raw Assets** (the importer below, moved from the Assets tab) and **Prop Library** (3D props).
- A 3D prop is `res://props/<id>.json`: `id`, `name`, `tags`, `pivot_preset` (`bottom_center`, `center`, `back_center` = the +Z face), `has_collision`, and `parts` (`name`, `shape` box/wedge/cylinder/sphere/cone/quad, `position`, `rotation_deg`, `scale` = size in metres, `material`: `tint`, `texture_path`, `triplanar` (default on), `uv_scale` (tiles per metre), `roughness`, `emission_color`, `emission_energy`, `filter_nearest`, `face_textures` for box and wedge). Round shapes use one diameter (z = x).
- **StudioPropBuilder** builds the Node3D from that JSON for the Prop Maker, the Prop Library and future Side Scroll and Maps editors.
- **Assets tab = Prop Maker**: one-row toolbar matching Side Scroll: `+ Add` (Box, Wedge, Cylinder, Sphere, Cone, Quad, added at the prop origin sitting on y = 0) · Select (V) / Move (M) / Scale (E) / Rotate (R) · Grid 0.05/0.1/0.25 · Angle 15/45 · Mirror X/Y/Z (mirrored copies named `<name>_mirror`) · Snap to Floor · Undo / Redo · New Prop / Save Prop (IDs are slugified and unique; changing the ID renames the file). Pivot is in the inspector's Prop section. Multi-selection like Side Scroll: Shift+click toggles a part, drag on empty space box-selects (Shift adds), Ctrl / Shift+click in the Parts list; the last picked part is the primary (gizmo and inspector). Move, Scale (each part in place) and Rotate (around the primary) apply to the whole selection, as do Duplicate, Copy / Paste, Delete, Mirror and Snap to Floor (the selection drops as one block); each is one undo step. A quick right-click opens Add Box … Add Quad (placed on the clicked part surface or the ground, snapped to the grid, sitting on its bottom), Mirror X/Y/Z, Focus, Snap to Floor, Duplicate, Copy, Paste, Delete. Unsaved edits show `*` and are asked about before discarding; Save All saves them.
- **Prop Library**: lists `.json` props and `.glb` models in `res://props` (PNGs ignored), **Import 3D Model...** and a Model Blueprint inspector for model props (see "3D model props"), search and tag filter, Open in Prop Maker (not for `.glb` or model props), Duplicate, Delete (to trash), left-drag 360 degree preview with Daylight, Night / Dark and Collision Wireframe (a `.glb` shows its bounding box).

Prop Maker upgrades and selection locking
- Material fields also include `metallic` (0), `alpha` (1; below 1 is see-through) and `uv_offset` (`[0, 0, 0]`). Parts may carry `editor_locked` (false). A prop may carry `lights`: `name`, `type` omni/spot, `position`, `rotation_deg`, `color`, `energy`, `range`, `spot_angle`, `god_ray`, `ray_opacity`, `shadow_enabled`, `editor_locked`. Both builders (`StudioPropBuilder::build`, `PropBuilder.build`) create them under the pivoted `Parts` node, so every placed prop brings its lights, including a prop made only of lights. Set Light / Ray doesn't target them. God rays don't count toward bounds.
- **Selection locking** (Prop Maker, Side Scroll 3D, 3D Maps): **Lock Selection** (Ctrl+L), **Unlock Selection** (Ctrl+Shift+L) and **Unlock All** in the viewport's and the list's right-click menus. It saves `editor_locked` on parts and lights (Prop Maker) or objects and lights (3D editor); an exit's `locked` is unrelated. A locked item can't be moved, rotated, scaled, edited, deleted, copied or duplicated; viewport clicks and box selection go through it; the list shows `[Locked]` and can still select it, read-only. The scene camera and its markers can't be locked. A locked trigger doesn't follow its `attach_to` object. Play ignores the flag.
- **Character Reference** (toolbar): None or a character from `res://data/characters.json`, drawn as its idle sprite frame with Sheet (Side Scroll / RPG), Facing (Down and Up need the RPG sheet), a metres-per-pixel size (0.01), drag (Alt+drag: up and down) and Reset Position. A viewport overlay, never saved. **Night Preview** dims the viewport.
- **Face Resize** (T): a plate on each face of the primary part; dragging one snaps that face to the grid while the opposite face stays. Round shapes keep z = x.
- **Surface Snap**: click a face to add a 0.5 m part of the chosen shape flush on it, turned to the face's normal; Ctrl+click moves the selection there. **Scatter**: select source parts, turn it on, click or drag over faces to stamp copies with a random turn and 0.8x to 1.2x size (one undo step per stroke). **Eyedropper / Paint Bucket** copy a material between parts. Esc leaves a tool.
- **Symmetry** (Off / Mirror X / Mirror Z, across the prop origin): new, moved, resized and painted parts are mirrored. Twins are recognised by geometry; deletes aren't mirrored.
- **Rotate About**: Centre, or a corner or edge middle of the primary part.
- Lights: **+ Add** > Add Omni Light / Add Spot Light; a Lights list and inspector; one selected at a time, with Move and Rotate.
- Materials: presets Matte Wood, Polished Metal, Clear Glass, Frosted Glass (transparent and rough, no blur), Neon Glow, Stone / Brick, Fabric.
- **Punch Opening** (Box): a Doorway or Window through local Z or X, with width, height and offsets, splitting the box into boxes. A walkable doorway needs more than 0.5 m of width. **Hollow Box**: walls of a thickness, optional floor and ceiling. **Flush / Trim Seams**: other selected boxes or quads (turned in 90 degree steps of the primary) close gaps up to one grid step to the primary, or are trimmed so they stop overlapping it.

Side Scroll 3D scenes (Milestone 2)
- The Story tab is now **Side Scroll**, the 3D Diorama editor (see "Base Studio polish and 2D editor retirement", below).
- 3D scene file (`res://scenes/<id>.json`): `schema_version` 2, `world: "3d"`, `id`, `title`, `chapter`, `music`, `camera` (`position`, `rotation_deg`, `fov` default 30, `markers`: `id`, `name`, `position`, `rotation_deg`, `fov`), `environment` (`background_color`, `ambient_color`, `ambient_energy`, `fog`: `enabled`, `mode` exponential/linear, `color`, `density`, `start`, `end`), `lights` (`name`, `type` directional/omni/spot, `position`, `rotation_deg`, `color`, `energy`, `range`, `spot_angle`, `shadow_enabled`), `objects` and `start` (`x`, `z`, mirrored from the player spawn).
- Objects (`id`, `kind`, `name`, `position`, `rotation_deg`): `prop_3d` (`prop_id` = a `res://props/` `.json` or `.glb`, `scale`), `sprite_2d`, `npc` (`character_id`) and `player_spawn` (all Sprite3D: `texture_path`, `billboard_mode` disabled/fixed_y/enabled, `filter_nearest`, `scale`; fixed at 0.01 m per pixel (100 px per metre), so Scale is the one sizing control. New objects don't write `pixel_size`; a legacy `"pixel_size"` in an existing scene is still read; their origin is at the feet). **Sprite Media** is a `sprite_2d` with `"media_type": "sprite"` (see "Add Media and Sprite Media" below), `trigger_3d` (Area3D box: `size`, `trigger_type` event/exit/area, `event_id`, `target_scene`; exits may also carry `door_id`, `target_door`). One player spawn per scene. Unknown keys are kept.
- **Camera Mode** renders through the last selected camera (the scene camera or a Camera Angle Marker; selecting and editing objects keeps that view) at 16:9 with the scene's fog and ambient light; **Free Roam** is the fly camera and draws the scene camera and markers as frustum gizmos. Triggers draw as colour-coded wireframes (exit cyan, event orange, area yellow).
- Layout (Milestone 2 cleanup): left, the 3D Scenes browser (New, Convert 2D..., Delete...) over the Scene Hierarchy (Ctrl / Shift for several); one toolbar row `[Camera Mode | Free Roam]` `[+ Add]` `[Select (V)] [Move (E)] [Scale (T)] [Rotate (R)]` `[Grid] [Angle]` `[Snap to Floor]` `[Undo] [Redo]` `[Save Scene]`; right, the selected item first, then collapsed **Scene Settings** and **Environment & Lighting** sections.
- **3D viewport shortcuts** (Side Scroll and Maps; none fire while a text field has focus or while the right mouse button flies the camera, which keeps W A S D, Q / E and Shift): `E` Move (`M` still works), `R` Rotate, `T` Scale, `V` Select, `G` Focus Selected, `F` 3D Viewport Fullscreen, `` ` `` (backtick) Outlines on / off, `Esc` leaves fullscreen. Fullscreen maximizes the viewport's dock window over the Studio canvas and hides every editor outline; leaving it restores the window's earlier maximized state and the Outlines choice. **Outlines** are the selection box, trigger wireframes, light icons and Camera / Camera Angle Marker frustums (builder nodes carry the `studio_helper` meta so they toggle without a rebuild; the transform gizmo stays). Backtick also hides the floor grid and its axis lines (not the scene's floor texture).
- **Shift-scaling**: dragging an axis handle in Scale mode with Shift held scales X, Y and Z together by the dragged axis's factor, keeping the object's axis ratios (Alt still scales from the centre; the dragged edge still snaps to the grid). Group selections follow by the same per-axis ratios.
- **Add Media and Sprite Media**: **Add Media** (the old Add Sprite (2D Cutout)) is a submenu like Add Light: **Static Image (2D Cutout)** is the unchanged cutout; **Sprite Media** is a `sprite_2d` that plays a spritesheet like a Character animation. Flat keys on the object: `media_type` `"sprite"`, `media_hframes` / `media_vframes` (the sheet grid, cell = texture / grid), `media_frames` (text such as `"0-3, 6"`, ranges may run backwards, each cell clamped to the sheet; empty = every cell), `media_fps` (1-60) and `media_loop`; `texture_path`, `billboard_mode`, `filter_nearest` (Nearest / Linear), `opacity` and `scale` work as for any sprite. Playback: `cells[int(t * fps) % n]`, or the last cell held without Loop. Code: `StudioSpriteMedia` (`studio_sprite_media.{h,cpp}`, a Sprite3D that ticks itself) built by `StudioScene3D`; twin `runtime/core/sprite_media.gd` built by `scene3d_builder.gd` (`is_sprite_media`, `sprite_media_cells`). It animates in the editor viewport, Event Previewer, Play tab and the game with no extra ticker. Smoke test: `_check_sprite_media()`.
- Adding: **+ Add** (at the middle of the view) or a quick right-click in the viewport (where you click on the ground): Add Prop... (a searchable picker of `res://props` `.json` / `.glb`), Add Media (Static Image, Sprite Media), Add NPC, Add Player Spawn, Add Light (Directional Sun, Omni Point, Spot), Add Trigger Volume, Add Camera Angle Marker (from the current view). The right-click menu also has Set Scene Camera from Current View, Focus, Snap to Floor, Duplicate, Copy, Paste and Delete.
- Selection: click selects, **Shift+click** adds or removes, dragging on empty space draws a box that selects every item whose screen rectangle overlaps it or whose centre is inside it (Shift+drag adds). The last item picked is the primary one: the gizmo sits on it and the inspector edits it. Gizmo drags apply to the whole selection (Move offsets all, Rotate turns them about the primary, Scale multiplies each one's own scale or size in place), and so do Duplicate, Copy / Paste, Delete and Snap to Floor (onto the highest prop or trigger top beneath that isn't selected, else y = 0); each is one undo step.
- Play runs 3D scenes and maps (Milestone 3 Part 2b; see "3D Play"). The Problem Checker checks 3D scenes and maps (Milestone 3): one Player Spawn, unique object and marker IDs, every `prop_id` resolves, NPC characters exist, sprite textures exist, event triggers' events exist, exits have a Target Scene or Target Door that exists, and `movement` / `activation` values are valid.
- Milestone 3 fields (shared by Side Scroll and 3D Maps): scene `movement` is `side` (the player moves along X; the default for scenes) or `free` (X and Z; the default for 3D maps), shown as **Movement** in Scene Settings. `trigger_3d` gains `activation` (`touch`, the default, or `action` for the interact key), and exits gain `door_id` (this exit's own door), `target_door` and `target_position` (`[x, y, z]`, used when the target is a 3D area and no `target_door` is set). Object nodes built by `StudioScene3D::build` carry their ID as the `studio_object_id` meta.
- Milestone 3 Part 2 fields: scene `camera_follow_player` (default true; **Camera Follows Player**): in Play the camera keeps the scene camera's starting offset from the Player Spawn and follows the player; Camera Move turns it off and Camera Reset turns it back on. `use_bounds` (default false; **Walk Bounds**) with `bounds_min` / `bounds_max` (`[x, y, z]`) limits walking; with it off, Play limits walking to the box around every object plus 1 m. `trigger_3d` gains `once` (default true; **Once**): an event trigger runs once per playtest unless it's off.

3D Maps (Milestone 3 Part 2)
- The Maps tab edits 3D maps. 3D maps (`res://maps/<id>.json`, the same format as 3D scenes) open in the same 3D editor as Side Scroll, pointed at `res://maps`: props from `res://props`, sprites, NPCs, the player spawn, lights, Camera Angle Markers and trigger volumes, with multi-select, the gizmos and the menus.
- New 3D maps start with `"movement": "free"`, a camera at (0, 12, 10) tilted -50 degrees with a 40 degree fov, and a 1 m grid. Convert 2D... isn't offered for maps. The 3D editor's grid sizes are 0.05, 0.1, 0.25, 0.5 and 1 m.
- Doors: an exit trigger's `door_id` counts as a door of its scene or map, so `target_door`, Change Area and the door checks find doors in 3D areas.
- Save All and the tab's " *" cover the open file. Problems in a 3D scene or map open it in Side Scroll's or Maps' 3D view and select the object or Camera Angle Marker they're about.

3D Play (Milestone 3 Part 2b)
- The Play tab runs `"world": "3d"` scenes and maps. The area is built by `StudioScene3D::build` into a 3D view behind the game canvas (no orbit, fly or grid). In 3D areas the canvas skips its black fill and the 2D world, and still draws mood, bubbles, tint and flash; the HUD, fades, dialogue box, choices and `.ogv` videos stay on top.
- The player is a Sprite3D at the Player Spawn (at 0.01 m per pixel, or the spawn's legacy `pixel_size` when it has one; feet at the origin), animated by the same frame picking as 2D Play. `side` movement uses the sidescroller sheet along X (left / right, mirrored); `free` movement uses the RPG sheet when the character has one (else the sidescroller sheet) and moves on X and Z relative to the camera, facing up / down / left / right. A character with no sheet walks the Player Spawn's own sprite instead.
- Walking stays inside Walk Bounds when `use_bounds` is on, else inside the box around every object plus 1 m. The player climbs slopes, ramps and steps and drops off ledges (see "3D elevation", below). Anything rising more than 0.45 m within the body's 1.6 m blocks the 0.5 m footprint; the player slides along it, and can walk out of a prop it starts inside.
- `npc` objects with a `character_id` are actors that `move`, `set_position`, `visibility`, `animation` and `emote` work on; one without a `texture_path` is animated from its character's sheet. Bubbles and balloons are drawn at the head (2 m up), projected through the camera.
- Triggers test the feet (0.1 m up) against each `trigger_3d` box, rotation included. Touch event triggers fire on entering (once per playtest unless Once is off); action triggers (event or exit) wait for E, Enter or Space; touch exits leave on entering; area triggers log entering and leaving and run their `event_id` on every entry. Exits go to `target_door` (any 2D or 3D area), else `target_scene` (res://scenes, else res://maps) at its `target_position` when that's set (not 0, 0, 0) and the target is 3D, else its Player Spawn. Arriving through a door puts the player on its box's floor, and that door can't fire until the player has stepped out of it.
- The camera starts at the scene camera. With `camera_follow_player` on it keeps that camera's offset from the Player Spawn and follows the player (catch-up rate 6 per second). Camera Move ends following; Camera Reset slides back to the default framing and turns it back on. In 3D areas Camera Zoom slides the fov (scene fov / factor), Camera Focus follows that character, Camera Shake jitters the camera, and dialogue `[CAMERA: shake / zoom n / focus who / reset]` tags do the same (zoom and reset over 0.5 s). A Smooth Slide with `wait_for_completion` holds the event until it ends.
- `move` and `set_position` use their 3D `position` in 3D areas (a command without one is logged and skipped). Camera Move and Camera Follow in a 2D area are logged and skipped. 2D lights and god rays aren't drawn in 3D areas. Set Ambience Crowd, Set Light / Ray, Set Collision, hover nameplates and point-and-click work there too, in the Play tab (Phase 2, below) and in the GDScript runtime (Phase 3, "3D runtime parity").
- Save slots made in a 3D area add `player.position_3d` (`[x, y, z]`) and `camera_3d` (the camera director's snapshot: the shot, with a slide saved at its end, and the follow settings). The area's `kind` is `scene` or `map` as before. Older and 2D saves load unchanged; a 3D save without these starts at the Player Spawn.
- The Play tab's door list for a 3D area includes its exit triggers' `door_id`s.

3D quality-of-life pass, Phase 1 (Milestone 3 QoL)
- **3D inspector typing**: editing a text field no longer rewrites that field (which put the caret at 0 and typed backwards), and text that changes nothing in the view (names, IDs, event and door fields) no longer rebuilds the 3D world on every key.
- **Sprite Sheet** (scene `sprite_sheet`: `auto`, the default, `side` or `rpg`; Scene Settings): `auto` uses the RPG sheet only with Free movement, `side` always the sidescroller sheet, `rpg` always the RPG sheet (the sidescroller sheet when a character has none). It applies to the player and to NPCs drawn from their character's sheet.
- **Live NPC sprites**: an `npc` with a `character_id` and no `texture_path` shows its character's idle frame in the editor, the Event Previewer and Play (`StudioScene3D::build` reads characters.json, cached until it changes). Frame picking is `StudioScene3D::character_frame()`, shared by the builder and Play; NPC bounds use the frame size.
- **Walk Speed** (scene `walk_speed`, 4.2 m/s; Scene Settings) is the 3D player's walking speed and the base of 3D `move` speeds.
- **`set_speed`** (Set Move Speed, under Characters & Movement): `{ "cmd": "set_speed", "who": "player", "speed": 1.5 }`. A multiplier of the area's walking speed (1 = normal) for the player or a character, in 2D and 3D, for free walking and `move`. It lasts across areas until set back to 1 and is kept in save slots (`speed_multipliers`).
- **`camera_zoom_3d`** (Camera Zoom (3D)): `{ "cmd": "camera_zoom_3d", "zoom_factor": 2.0, "fov": 0, "duration": 0.5, "ease": "in_out", "wait_for_completion": true }`. An optical zoom: only the fov blends (to `fov` when above 0, else the scene camera's fov / `zoom_factor`, so 1 zooms back out); position, rotation and a running follow are untouched. The older Camera Zoom and `[CAMERA: zoom]` use the same zoom in 3D.
- **`camera_move` `follow_player`** (Follow Player After Move, default false): after the cut, or when the slide ends, the camera keeps its new rotation and fov and follows the player at the offset it has then.
- **3D `camera_reset`**: slides to the scene camera's rotation and fov at its Player Spawn offset from the player's current position, and follows the player again when Camera Follows Player is on.
- **Center Camera on Player** (Scene Settings button): moves the scene camera so the Player Spawn (0.9 m above its feet) is in the middle of its view, keeping its rotation, fov and viewing distance; one undo step.
- The camera director's fov zoom runs alongside follow; Wait Until Done on camera commands waits for a slide or a zoom. Snapshots keep a zoom's end fov and a pending follow-after-move.
- **NPC events**: `npc` objects get `event_id` (with Select Event...), `interact_radius` (1.2 m) and `once` (default false). In Play the interact key runs the event of the nearest NPC within its radius (on X and Z), wherever it has walked, after action triggers.
- **Attached triggers**: `trigger_3d` `attach_to` (an object ID, or `player`). In Play the volume keeps the offset it had from that object when the area loaded and moves with it; in the editor, dragging the object with the gizmo moves its attached volumes.
- **Autorun** (`activation: "autorun"`, Autorun (On Enter)): armed on each area entry (not when a save loads), runs once the fade has settled and nothing else runs, respecting Once.
- **Select Event...** (`StudioEventPicker`): a searchable list of res://events with a preview of the selected event's title, notes and commands; Select (or double-click) fills the field, Open in Events shows it on the Events tab. Used by `trigger_3d` and `npc` Event fields in Side Scroll and 3D Maps.
- **Fly speed**: changing the fly speed with the wheel shows "Fly speed: N m/s" over the viewport for 1.5 s; Ctrl+0 resets it to 4 m/s.
- Problem Checker: Sprite Sheet and Walk Speed values, NPC events, `attach_to` targets, and `autorun` as a valid activation.

3D inline props and parity pass, Phase 2 (C++ editor and Play tab; ported to the GDScript runtime in Phase 3, below)
- **Object names**: an object or light with an empty `name` gets a node named after its `kind` / `type` (both builders).
- **Base Camera**: Camera Move's marker list starts with **Base Camera** (`marker_id: "__base__"`), the active scene's own camera.
- **Player character**: `player_spawn` has an optional `character_id` (inspector). Entering a 3D area uses it, else the first character in characters.json, unless Swap Character Sprite (or a save made after one, `player.character_override`) set the player. 2D areas keep the current player; a playtest starts as the first character. The Play toolbar's Player Character list is gone.
- **Who**: `player` (or empty) is the only way to mean the player. Anything else names a placed NPC by object ID (3D), character ID or display name; a name that only matches the player's character is reported with a hint.
- **`set_character`**: swaps the player's sprite (kept across areas and in saves) or an NPC's (until the area changes; the NPC keeps its ID).
- **Inline props**: a `prop_3d` with an empty `prop_id` may keep its parts in `prop` (`pivot_preset`, `has_collision`, `parts`). **Add Inline Prop** makes one; **Edit Parts...** opens the Prop Maker in a window with Apply / Cancel (on a referenced `.json` prop, Apply gives the object its own copy; `.glb` props can't be edited); Apply is one undo step. **Save as Reusable Prop...** writes `res://props/<id>.json` and switches the object to `prop_id`; **Edit in Prop Maker** opens the referenced file on the Assets tab.
- **God rays**: spot and omni lights have `god_ray` and `ray_opacity`; see "God rays" below.
- **Lights**: every 3D light has an `id`; Set Light / Ray changes the lights with that ID until the area changes (`intensity` is the light's energy, -1 keeps it; color and energy blend over `frames`; the god ray follows the color).
- **NPCs**: `display_name`, `facing` (down / up / left / right), `passable` (default true; false blocks a 0.5 m footprint without trapping a player already inside it; Set Collision changes it), `condition_switch` / `condition_state`. Several `npc` objects may share a character: its actor is the first whose condition passes; the others are hidden, don't block and can't be used. Switch changes apply at once; a newly shown object starts where it was placed.
- **Triggers**: `display_name`, `condition_switch` / `condition_state` (an inactive trigger doesn't fire, show a name or count as entered; autorun stays armed until it passes), and on exits `locked`, `locked_message` (default "It's locked.") and `transition_video` (.ogv, played before the transfer).
- **Hover and click in 3D**: NPC sprites and `action` triggers show a nameplate under the mouse (full in reach, 40% out; the nearest wins; props don't hide them). Names: `display_name`, else the character's, else "To <area>" for a linked exit, else name / ID; locked exits add "(locked)". A click in reach uses it; out of reach the player walks straight there (no path finding) and uses it on arrival. Keys, another click, dialogue, events or an area change cancel; a blocked walk says it's out of reach. An NPC without an event runs an action trigger it stands in.
- **Crowd zones** (`crowd_zone_3d`, **Add Crowd Zone**): a box (`size`; floor at its bottom) with `pool`, `density` (0-20) and `behavior` (`pass_through` | `stroll_pause`). Passersby cross it along X (and between depths with free movement), never block or interact, and fade in and out. Set Ambience Crowd overrides every zone until the area changes (`door_to_door` acts as pass through; `mixed` rolls the other two). NPC presets have an optional `character_id` (NPC Generator, Variety tab): such a preset doesn't walk while that character's NPC is shown.
- **Scene Settings**: Mood Preset (saved as the same `mood` a 2D area keeps), `atmo_blur`, `atmo_heat`, `atmo_grain`; applied in Play.
- Problem Checker: inline props, Player Spawn and `set_character` characters, crowd zone pools and behavior, NPC / trigger switches, transition videos, NPCs that can never appear.

3D runtime parity, Phase 3 (GDScript runtime in `res://runtime/`)
- The runtime follows the two passes above: `camera_director_3d.gd` (zoom track, follow after move, `__base__`), `scene3d_builder.gd` (new defaults, Sprite Sheet and Walk Speed, `uses_rpg_sheet()` and `character_frame()`, inline props, god rays, `crowd_zone_3d`) and `game_runner.gd` (the commands, NPCs, triggers, exits, lights, crowds, hover and click, autorun).
- The player in the runtime: a character passed to `start_new_game()`, or set by Swap Character Sprite, is kept everywhere (`player.character_override` in saves). Otherwise `default_player_id` (a Game Runner export, empty by default and not in the Studio) when it's in characters.json, else a 3D area's Player Spawn `character_id`, else the first character. No character ID is built in.
- As in the Play tab, only `player` (or empty) means the player; events that named the player's character ID to move or focus the player must say `player`.
- Saves add `player.character_override` and `speed_multipliers`; older saves load without them.
- Smoke test: the New Game player list starts with **Area default** (passes no character). The shipped title screen has no player picker; it passes `data/config.json`'s start player when one is set, which then counts as chosen.
- Automated checks use in-memory 3D scenes and synthetic characters for the camera tracks, the builder additions, and every runtime feature above.

3D elevation (slopes, ramps and stairs; Play tab and GDScript runtime)
- The walkable surfaces are the parts of every solid `prop_3d` (`has_collision` on) plus the scene's floor. Scene `floor_height` (default 0; Scene Settings **Floor Height**) is a surface everywhere; a player already below it with nothing underfoot keeps its height.
- The test is analytic (no physics, so it works headless): each part is a convex solid in world space, clipped against the player's 0.5 m square footprint. Box, Wedge and Quad parts are exact at any rotation and scale, Cylinder is a 12-sided prism, Sphere and Cone are their box and can't be stood on, and a `.glb` or missing prop is its box with a flat, walkable top. A prop with `has_collision` off neither blocks nor supports.
- A surface is walkable up to a 50 degree slope. On a slope the player stands at the height under the middle of the feet; on flat tops and stair edges, at the highest point under the footprint. Stepping off the side of a slope waits until the whole footprint has cleared it.
- A rise of up to 0.45 m is climbed; anything higher within the body's 1.6 m blocks. Long frames are walked in steps of at most 0.1 m. A drop of up to 0.45 m snaps down; a bigger one falls (20 m/s²).
- Walking, click-to-walk and arrivals use these rules (an arrival settles onto a surface within 0.45 m). The follow camera and Camera Reset keep their offset from the player's full position, height included, and saves keep it. NPCs, crowds, `move` and `set_position` keep their authored heights; a player placed by an event stays there until it walks.
- `StudioScene3D::append_walk_solids()` / `probe_walk()` and `scene3d_builder.gd`'s functions of the same names are the same math.

3D weather and ambience (Play tab, editors and GDScript runtime)
- Event command **Set Weather / Ambience FX...** (Camera, Mood & Shaders): `{ "cmd": "weather_3d", "preset": "none" | "snow" | "rain" | "dust_motes" | "leaves" | "embers" | "ash" | "fireflies" | "wind_streaks", "intensity": 1.0, "wind": [0.0, 0.0], "color": "", "transition": 1.0 }`. `intensity` (0-3) scales the particle count (0 shows nothing); `wind` is metres per second on X and Z (zero gives leaves and wind streaks a light default); `color` is hex, empty for the preset's own; `transition` is seconds to cross-fade (`none` fades out and frees the emitter). The command doesn't hold the event. In a 2D area it's logged and skipped.
- Scene Settings **Weather** / **Weather Intensity** (`weather_preset`, default `none`; `weather_intensity`, default 1) are what an area starts with, already in full. A command's weather lasts until the area changes, and each area starts with its own default again.
- Save slots made in a 3D area keep `weather_3d` (`{preset, intensity, wind, color}`); loading restores it. Older saves use the area's default.
- Particles are `CPUParticles3D` with textures generated in code, emitted in a box kept around what the camera looks at, in world space. `StudioWeather3D` (3D editor preview, Event Previewer, Play tab) and `runtime/core/weather_3d.gd` hold the same preset table. In the Event Previewer, Step applies the command at once.
- Problem Checker: Floor Height, weather preset and intensity on areas; preset and color on `weather_3d`.

3D camera commands (Milestone 3)
- Two Event commands under **4. Camera, Mood & Shaders**. Unlike the older camera commands they use seconds, not frames:
  - `camera_move`: `{ "cmd": "camera_move", "mode": "cut" | "smooth_slide", "marker_id": "", "position": [x, y, z], "rotation_deg": [x, y, z], "fov": 30, "duration": 1.0, "ease": "linear" | "in_out" | "out" | "in", "wait_for_completion": true }`. A non-empty `marker_id` wins and is looked up in the **active** scene's `camera.markers` when the command runs; when it's missing the command's own position, rotation and fov are used and the log says so. Cut ignores `duration` and `ease`. A move starts from wherever the camera is (even mid-slide) and turns Camera Follow off.
  - `camera_follow`: `{ "cmd": "camera_follow", "enabled": true, "target_id": "player", "offset": [x, y, z], "smoothing": 4.0 }`. `target_id` is `player`, a character ID or display name (an NPC object with that `character_id`), or an object ID or name. The camera keeps its rotation and fov and moves to the target's position + `offset`; `smoothing` is a catch-up rate per second (0 snaps). `enabled: false` stops following where the camera is.
- Easing (identical in the editor and runtime/core/camera_director_3d.gd): linear `t`; in `t²`; out `1-(1-t)²`; in-out `2t²` below 0.5, else `1-(-2t+2)²/2`. Position and fov blend linearly; rotation slerps between quaternions.
- In 3D areas, `camera_reset` slides back to the scene camera over its frames and `camera_zoom` slides the fov to the scene camera's fov divided by the factor.
- `move` and `set_position` gain `position` (`[x, y, z]` in metres), used in 3D areas; `x` / `y` stay for 2D areas.
- `StudioCameraDirector` (C++) holds the camera maths for the Event Previewer and the Play tab.

Event Previewer (Milestone 3)
- The event info has **Preview Scene** (a 3D scene or map; saved as the event's `preview_scene`, editor only), **Auto** (picks the 3D scene or map whose trigger runs the event) and a **Previewer** toggle that shows the previewer under Event Contents, with a draggable split.
- Camera Move's **Camera Angle Marker** field lists the Preview Scene's markers (typing another ID is fine) and has **Use Previewer Camera**, which copies the previewer's view into Position, Rotation and FOV.
- Toolbar: Play from Start, Play from Selected, Pause / Resume, Stop (puts the scene back as placed), Step Next (finishes a running slide, walk, wait or one dialogue line, then starts the next command), Camera View / Free Roam, and the time and command counter. The view is 16:9 with a fade layer and a dialogue box; clicking the view moves the dialogue on.
- It runs Camera Move, Camera Follow, Camera Reset, Camera Zoom, Move / Set Position (3D `position`), Show / Hide, Wait, Fade, Dialogues & Text (spoken lines without tags, about 1 s + 40 ms per character each) and Quick Bubble. If and choices take their first branch; Stop Event ends it. Everything else is listed as skipped; nothing is saved or changed. The row being run is selected in Event Contents.
- Viewport camera (Prop Maker, Prop Library and Side Scroll): hold the right mouse button and drag (or press a fly key) to look around with the cursor captured and fly with W A S D, Q (down), E (up), Shift (3x); the keys are physical keys, read only while the right button is held, and flying ends when the button is released (the cursor returns to where it was pressed), on Escape, or when the window loses focus. The wheel changes fly speed while flying and zooms otherwise; middle-drag orbits (Shift pans). A quick right-click without dragging opens the owner's context menu (Side Scroll and the Prop Maker) instead of flying.
- Viewport keys (Prop Maker and Side Scroll; quiet while flying or while a text field has focus): **V** or **Esc** Select (no gizmo; Esc in Select mode clears the selection), **M** Move, **E** Scale, **R** Rotate, **F** focus, **End** snap to floor, **Ctrl+D** duplicate, **Ctrl+C / Ctrl+V** copy / paste, **Ctrl+Z** undo, **Ctrl+Y / Ctrl+Shift+Z** redo, **Delete / Backspace** delete, and in Side Scroll **Tab** switches Camera Mode / Free Roam (once per press; it never moves GUI focus there).
Base Studio polish and 2D editor retirement
- **Side Scroll** and **Maps** are 3D editors only (`StudioScene3DEditor`, pointed at `res://scenes` and `res://maps`). The 2D Scene Builder and 2D Tile Map editors are removed, and nothing creates new 2D files. This supersedes every earlier description in this spec of their tools, popups and tabs (including Create Return Door, the Spawns tab, the Lights and God Rays tabs and the Story camera guides). 2D files keep playing in the Play tab and the Game Runner, and their file formats above stay valid.
- **Area browser**: a folder tree of the page's files with New, Convert 2D... (Side Scroll), Rename, Duplicate and Delete. 2D files are listed and can be renamed, duplicated, moved or deleted, but not opened. Renaming, duplicating and the incoming-link count read 3D exit triggers' `door_id` as well as 2D `exits`.

Hierarchy folders, locking and snaps
- Scene files may carry `folders`: `[{ "id", "name", "collapsed", "editor_locked" }]`, and objects and lights a `folder_id`. Both are optional; flat files load unchanged and a `folder_id` naming no folder is dropped.
- Objects and lights drag into and out of folders. A locked folder locks everything in it. The right-click menu on the hierarchy has New Folder, Group Selection into Folder, Ungroup, Rename..., Focus Camera on Object, Duplicate, Delete, Lock Selection (Ctrl+L), Unlock Selection (Ctrl+Shift+L) and Unlock All.
- The Grid and Angle dropdowns in the 3D editor and the Prop Maker also take a custom step: 0.01 to 100 m, and 0.5 to 180 degrees. The choice is kept in the project's editor settings.

God rays
- Spot and omni lights (scene lights and prop lights) have `god_ray` (false) and `ray_opacity` (0-1, default 0.25). A light with a ray casts real shadows.
- The ray is volumetric: nested cones and radial planes for a spotlight, nested spheres and radial disks for an omni light, drawn by an additive shader with a soft depth fade, edge-on softening and radial shafts (`StudioGodRays`; `runtime/core/god_rays.gd` and `runtime/fx/volumetric_ray.gdshader`).
- Solid geometry (the walk solids of props and collision tiles, and the floor) shortens the rays; parts with material `alpha` under 0.5 let them through. Moving characters cut them in the shader as boxes, at most 16.
- Limits: a prop with `has_collision` off doesn't block, a `.glb` prop blocks as its box, thin bars may alias, and many shadowed omni lights are expensive.
- Set Light / Ray also takes `change_ray` (default false), and with it `god_ray` (default true) and `ray_opacity` (-1 keeps the light's own).

3D tilesets
- `res://data/tilesets.json`: `{ "schema_version": 1, "tilesets": [{ "id", "name", "path", "tile_width", "tile_height", "margin", "spacing" }] }`; images usually live in `res://tilesets`.
- The **Tileset Palette** in the 3D editor lists them, has **Add Tileset...**, and picks one tile or a dragged region. **Tile Stamp** paints with it (click or drag, Ctrl+drag erases, Esc stops); **Apply Palette Tile** changes selected tiles.
- A tile is an object of `kind: "tile_3d"`: `tileset_id`, `texture_path`, `uv_rect` (`[x, y, w, h]` in atlas pixels), `size` (`[width, height]` in metres), `orientation` (`floor` or `wall`), `has_collision` (false), plus the usual position, rotation and scale. It's drawn Nearest-filtered. With collision on it is walkable, blocks and stops god rays.
- Scene Settings may set `floor_texture`: `{ "enabled", "tileset_id", "texture_path", "uv_rect", "tile_size": [1, 1], "extent": [100, 100] }`, the picked region repeated across the ground at `floor_height`, centred on the origin.

Walk up / down and movement mode
- A sidescroller sheet may define `walk_up` and `walk_down` (and `idle_up` / `idle_down`) animations (**+ Walk Up / Down** in Characters). In Free (X/Z) movement, W plays `walk_up` and S `walk_down`; without those rows the sheet keeps walking the side it faced last.
- Event command **Set 3D Movement Mode...**: `{ "cmd": "set_movement_3d", "movement": "side" | "free" }`. It lasts until the area changes, and a 3D save made meanwhile keeps `movement_3d`. Switching to side keeps the player's Z. Sprite Sheet `auto` follows the new mode. In a 2D area it's logged and skipped.

Opacity
- `opacity` (0-1, step 0.05, default 1) on `prop_3d`, `sprite_2d`, `npc`, `player_spawn`, `tile_3d` and `crowd_zone_3d` objects (3D inspector), and on a prop and each of its parts (Prop Maker). Object, prop and part values multiply with each other and with material `alpha`. Lights, god rays and triggers aren't affected.
- A sprite takes it as modulate alpha, with the alpha-cut discard kept at 1 and off below 1. A mesh gets its own see-through copy of each material below 1; at 1 nothing changes. Shadow blobs fade too. The walking player takes the Player Spawn's opacity, and walkers take their crowd zone's.
- God rays pass through anything whose combined alpha and opacity is under 0.5. Collision doesn't change.

Movement lock, skipped dialogue and the opening
- `set_speed` also takes `lock_movement` (false), **Lock Movement**. It locks the player's input, whoever Who names, until a later `set_speed` has it false. A command without the key leaves the lock as it is. It lasts across areas and is kept in saves (`input_locked`). Events can still move the player.
- `dialogue` (Dialogues & Text) takes `skip_dialogue` (false), **Skip Dialogue (Test Placeholder)**: "(Title) Plays Here" (the dialogue's title, else its ID) shows for 1.5 s or until advanced, then the dialogue jumps to its first choice and carries on from there, or ends when it has none. `@set` and `@if` lines passed over still apply.
- On launch, the events that start at once (`on_enter`, autorun) take their first steps before the first frame, and Show Image textures are loaded beforehand. A Screen Fade In that opens the game starts from black, and 0 frames applies at once. A loaded save arms neither event.

Starting spawn
- Right-click a scene (Side Scroll) or map (Maps) file > **Set as Starting Spawn**; the file is marked `[Start]`. It is saved as `start` in `res://data/config.json` (`type`, `kind`, `id`, `path`); other keys are kept, and the old start's `door` is dropped. Renaming the file keeps it the start.
- New Game and F5 playtests begin there, at its `door` when one is configured, else the Player Spawn. The Play tab's Start Target defaults to it; picking another there overrides it until Studio closes. A missing start file falls back to the first area, and the Problem Checker warns.

Hierarchy and scaling
- The 3D hierarchy lists `player_spawn`, `npc` and `crowd_zone_3d` objects that are in no folder under **Player & NPCs**, below the camera rows.
- The Scale gizmo moves only the dragged end and keeps the opposite one where it is, shifting the object to match; **Alt** scales about the centre. With grid snapping the dragged edge snaps. The same applies in the Prop Maker.

Raw Assets (formerly the Assets tab, resolved 2026-11-28, Stage 4D Part 2)
- Under the installment folder list (which now includes `res://sfx`, `res://props`, `res://tilesets` and `res://shaders`), **Import Assets** (Auto sends names containing `tileset` to `tilesets/`):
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

## Pixel-art sprites in 3D areas (Phase 5)

Code: `StudioScene3D` (`sprite_settings`, `configure_sprite`, `anchor_sprite`) and `studio_sprite_outline.*`; twins `runtime/core/scene3d_builder.gd` and `runtime/core/sprite_outline.gd`. Every key is optional and none is added to existing files.

- **Render layer:** sprites, blob shadows and balloons are on layer 20 (`524288`) only. Cameras, lights and probes include it by default.
- **Object keys** (`sprite_2d`, `npc`, `player_spawn`), also allowed in a `characters.json` record's `sprite3d` block (the object wins):

| Key | Default | Values |
|---|---|---|
| `shaded`, `cast_shadow`, `double_sided` | true | bool |
| `mipmaps` | false | bool (Nearest only; the texture must be imported with mipmaps) |
| `alpha_cut` | `discard` | `discard`, `opaque_prepass`, `disabled` |
| `alpha_threshold` | 0.5 | 0..1 |
| `render_priority` | 0 | -128..127 (see-through sprites only) |
| `sorting_offset` | 0 | -1000..1000 (see-through sprites only) |
| `ground_offset_px` | 0 | -512..512 texture pixels; **positive moves the art down** (closes padding under the feet), negative raises it |
| `billboard_pivot` | `center` | `center`, `feet` (an `enabled` billboard turns about its feet) |
| `highlight` | `none` | `none`, `hover` (pointer over an NPC), `interact` (player within `interact_radius`), `always` |
| `highlight_color` | `#ffe66dff` | RGBA |

- **Opacity:** below 1 a sprite blends (`alpha_cut` disabled); back at 1 it gets its configured `alpha_cut`.
- **Outline:** a `material_overlay` on the sprite painting transparent texels next to opaque ones inside the current frame. Art touching a frame's edge is not outlined there; leave 1 px of padding.
- **Interactables:** an `npc` with a `texture_path` and no `character_id`.
- **Validator:** `INVALID_SPRITE`, `SPRITE_VALUE_CLAMPED`, `SPRITE_HIGHLIGHT_IGNORED`, `SPRITE_TEXTURE_VRAM_COMPRESSED`, `SPRITE_MIPMAPS_MISSING` (`.import` files are only read).
- **Deferred:** per-sprite fog exemption (Sprite3D has no such flag; it needs a custom material). Fog, SSAO and DOF apply to sprites as to any geometry; `shaded: false` keeps lights from pushing a sprite over the glow threshold.
- **Compatibility renderer:** no decals there; check the outline and glow by eye.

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

### Emote balloons

- `res://data/balloons.json`, `{ "balloons": [ ... ] }`, edited on the Database tab (Balloons). A row: `id`, `name`, `texture_path`, `mode` (`animated` or `static`), `hframes` and `vframes` (default 1), `frame_count` (default 1), `fps` (default 8), `offset_y` (metres above the head, default 0.2; 100 scene pixels in 2D), `scale` (default 1), `duration` (seconds, default 1.0), `description`.
- `emote` shows the balloon above the target in the Event Previewer, the Play tab and the Game Runner. There are no built-in balloons: events that still name an old preset are reported by the Problem Checker until a row with that ID exists. An unknown ID is logged and skipped.

### Dialogue boxes

- `res://data/dialogue_boxes.json`, `{ "boxes": [ ... ] }`, edited on the Database tab (Dialogue Boxes). A row: `id` (UPPERCASE letters, digits and `_`, for example `THOUGHT`, `RADIO`, `SHOUT`), `name`, `image` (a res:// MZ-style square frame texture; empty means the code-drawn box), `slice_top` / `slice_right` / `slice_bottom` / `slice_left` (9-slice insets in image pixels, default 16), `margin_top` / `margin_right` / `margin_bottom` / `margin_left` (text padding in game pixels, default 12; editor previews multiply by the editor scale), `tint` (`#rrggbb`, default `#ffffff`).
- `DEFAULT` is built in: always listed first (even before the file exists), can't be renamed or deleted, and **Reset to Code-Drawn Default** returns it to no image, default slices and padding, and a white tint. No other box can take the ID.
- Every dialogue, Quick Talk, message and event choice opens on DEFAULT. `& <BOX_ID>` (case-insensitive; stored and shown uppercase) switches the box until the next one. In skipped `@if` blocks it has no effect; Play Section starts with the last `& <BOX_ID>` above the section.
- A box with no image, an image that can't be loaded, or an ID that isn't registered draws each surface's existing code-drawn box, unchanged: the Dialogue tab, Play tab and Database preview share one (navy at 92%, 2 px light border, 6 px corners, 12 px padding, times the editor scale), the Event Previewer keeps its compact one, and the runtime keeps its 1920x1080 one (3 px border, 10 px corners, 22 px padding). Otherwise the box is a 9-slice StyleBoxTexture with those slices, padding and tint.
- The Database preview shows the box with sample text at a chosen width (slider, 320 / 640 / 960, or Fill).
- Code: `editor/plugins/studio_dialogue_boxes.{h,cpp}` (namespace `StudioDialogueBoxes`: `parse_directive()`, `find()`, `is_known()`, `list_ids()`, `make_style()`, `style_for()` and `make_editor_default_style()`, the shared code-drawn editor box) serves the Database page, the Dialogue tab's previewer, the Event Previewer and the Play tab. `runtime/core/dialogue_boxes.gd` is its GDScript twin, used by `runtime/dialogue_box.gd`.
- Renaming or deleting a box doesn't rewrite dialogue scripts: the Problem Checker warns about each `& <BOX_ID>` line that names an unregistered box, and about a box whose image is missing, whose slices don't fit its image, or whose ID is invalid or repeated.

### Screen fades and images

- Both draw over the world and HUD and under the dialogue box and menus, and last until changed (they survive area changes, are cleared when a playtest or playthrough starts, and are not kept in save slots).
- `screen_fade_out` / `screen_fade_in` fade a full-screen black overlay in or out over `frames`. The older `fade` command is unchanged and separate.
- Images are drawn in slot order, under the screen fade; showing into a used slot replaces it. `centered` draws the texture at its own size in the 1920x1080 design view, `fit` scales it to the screen, `custom` applies `offset` (pixels from the centre) and `scale`.

### Character shadows, sprites and idle facing

- Scene field `character_shadows` (Scene Settings **Character Shadows**, default true; 3D scenes and maps): a pixelated dark circle, generated in code, under the Player Spawn, NPCs, the player and crowd passersby, on the floor or surface under their feet.
- Cutout and character sprites discard transparent pixels (alpha under 50%), so their quads draw no faint border against god rays or fog; pixel art samples nearest without mipmaps.
- Side Scroll: the main idle shown right after walking is not mirrored, whichever way the character walked. A facing set otherwise (as placed, Set Position, turning to interact) still mirrors.

### Switching events and Auto-Save

- Switching events never asks: picking another event in the list, **+ New Event**, and opening an event from Story, Search or the Problem Checker keep the open event's unsaved edits in memory with it (its fields, commands and folded blocks) and open the other one. Going back restores them.
- Every event with unsaved edits shows ` *` after its list label. A new event is listed as `<id>  (unsaved) *` until it's written.
- Save All (Ctrl+S) writes every event with unsaved edits. One that can't be saved (an invalid or taken ID, a write error) keeps its edits and its ` *`; the rest are still saved, and one warning lists the problems.
- **Auto-Save** (a toggle beside Previewer; on by default, remembered per project) saves the open event 0.5 s after its last edit, reporting in the status line only. It waits while the Event ID field has focus, and doesn't rename a saved event: a changed ID of a saved event waits for Save All, which writes the new file and keeps the old one. Events switched away from aren't auto-saved; they wait for Save All or for being opened again. Opening a file never rewrites it, even when its older format was repaired in memory.
- Deleting an event drops its unsaved edits; moving one to a folder moves its unsaved copy too. Duplicate copies the saved file.
- Code: `editor/plugins/studio_events_page.{h,cpp}`: `buffers` (event key to its unsaved state), `autosave_enabled`, `autosave_timer` (one-shot, 0.5 s, restarted by each edit) and the **Auto-Save** toggle. The Studio's quit and tab checks count buffered events as unsaved (`has_unsaved_changes()`).

### Lighting presets

- 3D scenes and maps: the environment has `sky` (`enabled`, `top_color`, `horizon_color`, `ground_color`, `energy`: a ProceduralSkyMaterial gradient that replaces the flat `background_color`) and `glow` (`enabled`, `intensity`, `strength`, `bloom`, `hdr_threshold`), both off by default, so older files look the same. Ambient light is always `ambient_color`. Fog is the existing `fog` block (`enabled` false, `mode` `"exponential"`, `color` `#8a8f9a`, `density` 0.02, `start` 8, `end` 40). The Studio viewport, Play tab, Event Previewer and runtime (`runtime/core/scene3d_builder.gd`) build them alike.
- The top of **Environment & Lighting** has a **Lighting Preset** dropdown and **Apply**: it copies the preset's background, ambient light, fog, sky and glow into the scene, and its sun angle, colour, energy and shadows onto the first directional light (adding a Sun if there's none). It's one undo step, and saved with the scene; the scene doesn't remember the preset.
- Built-in presets come first and can't be changed: Daylight Clear, Golden Hour, Overcast / Foggy, Moonlit Night, Indoor Warm, Overcast Rain, Fluorescent Interior and Dramatic Interior.
- A preset that lacks the newer blocks (`ambient_source`, `reflected_light_source`, `ssr`, `sdfgi`, `volumetric_fog`, `adjustments`, the fog extras, `camera.dof`) leaves the scene's own values alone. Tick **Reset effects the preset doesn't define** before Apply to clear them.
- **Save Current as Preset...**, **Overwrite**, **Rename...** and **Delete...** (the last three for the project's own presets only) write `res://data/lighting_presets.json` at once: `{ "schema_version": 1, "presets": [ { "id", "name", "environment": { "background_color", "ambient_color", "ambient_energy", "fog": {...}, "sky": {...}, "glow": {...} }, "sun": { "rotation_deg", "color", "energy", "shadow_enabled" } } ] }`. The ID is made from the name (lowercase) and never changes; a preset saved from a scene without a directional light has no `sun`. If the file isn't valid JSON, its presets aren't listed and nothing is written over it.
- Code: `editor/plugins/studio_lighting_presets.{h,cpp}` (namespace `StudioLightingPresets`: `list()`, `find()`, `is_builtin()`, `capture()`, `apply()`, `load_user()`, `write_user()`, `make_id()`); the preset bar lives in the 3D editor's inspector. Presets are editor-only: the runtime only reads what Apply wrote into the scene.

### Lighting, reflections, atmosphere and depth of field

Every key is optional; a file without it looks as before, and the Studio writes it only once you change it. All heavy effects are off by default and need Forward+. C++ (`StudioScene3D`) and `runtime/core/scene3d_builder.gd` build them alike.

- `environment.ambient_source`: `background`, `disabled`, `color` or `sky`. `environment.reflected_light_source`: `background`, `disabled` or `sky`. Omitted keeps the older behaviour (`sky_radiance`).
- `environment.fog`: `sky_affect`, `height`, `height_density`, `depth_curve` (linear mode only), `sun_scatter`, `aerial_perspective`.
- `environment.ssr`: `{enabled, max_steps, fade_in, fade_out, depth_tolerance}`. `environment.sdfgi`: `{enabled, cascades, min_cell_size, use_occlusion, energy}`.
- `environment.volumetric_fog`: `{enabled, density, albedo, emission, emission_energy, anisotropy, length, ambient_inject, sky_affect, detail_spread}`.
- `environment.adjustments`: `{enabled, brightness, contrast, saturation, color_correction}`; the last is a `res://` Texture3D or GradientTexture1D. A missing or wrong one warns and is ignored.
- `camera.dof`: `{near: {enabled, distance, transition}, far: {enabled, distance, transition}, amount}`. Play, the game and the editor's Camera Mode show it; Free Roam and the Event Previewer don't.
- Scene and prop lights: `shadow_bias`, `shadow_normal_bias` (0 to 10; omitted keeps the engine default for the light type). Prop lights have no inspector row for them yet.
- Object kind `reflection_probe`: `size` [x,y,z], `intensity`, `max_distance`, `box_projection`, `interior`, `update_mode` (`once` by default, or `always`), `enable_shadows`. No collision, and left out of walk, support and sightline queries. Added from the 3D editor's Add menu; picked and drawn like a box volume.
- A build from before this shows an unknown object kind as a sprite, so the probe is written with `opacity` 0.
- The inspector's **Environment** and probe panels are `editor/plugins/studio_scene3d_env_panel.{h,cpp}`; the light panel has a shadow bias override and a Kelvin helper that writes the hex colour.

### Database folders

The Registries lists have **Expand All** and **Collapse All**, and remember which folders are folded (editor project metadata, not `studio_folders.json`). Opt-in per list: `StudioFolderTree::enable_fold_controls()`.

### Transform Prop

- Event command **Transform Prop (Move / Rotate / Scale)...** (Characters category), for 3D scenes and maps: `{ "cmd": "transform_prop", "target": "<object id>", "mode": "relative" | "absolute", "change_position": bool, "position": [x,y,z], "change_rotation": bool, "rotation_deg": [x,y,z], "change_scale": bool, "scale": [x,y,z], "hinge": [x,y,z], "duration": 0.5, "ease": "linear" | "in" | "out" | "in_out", "wait": true, "collision": "keep" | "disable" | "enable" }`. A missing `change_*` means "change it if its value is given".
- The target is picked from the event's Preview Scene (props, 3D tiles and 2D sprites) or typed as an ID. Relative adds to the position and rotation and multiplies the scale; Absolute sets them. `duration` 0 is instant (0-600 s); Wait holds the event until it ends.
- The prop turns and scales about its saved pivot (bottom / centre / back centre). `hinge` is an offset from the pivot in the prop's own space that stays put instead (a door's edge).
- Collision stays as it was while it moves and is rebuilt when it ends: **Disable Collision on Finish** removes its walk solids, **Enable** adds them even for a prop or tile made without collision.
- Changes last until the area is entered again; they're never saved to the scene or the save file. The Event Previewer resets them on restart, and Play from Selected applies earlier Transform Props instantly. 2D areas skip it with a note.
- Problem Checker: no object picked, an ID not in the Preview Scene (or in no scene or map when there's no Preview Scene), or a kind it can't move.
- Code: `editor/plugins/studio_prop_motion.{h,cpp}` (namespace `StudioPropMotion`: `Motion`, `is_movable_kind()` (`prop_3d`, `tile_3d`, `sprite_2d`), `find_object()`, `start()`, `step()`, `apply()`, `finish()`, `describe()`) drives the Event Previewer (`studio_event_previewer.cpp`) and the Play tab (`studio_play_page.cpp`, wait state `WAIT_PROP`); `runtime/core/prop_motion.gd` is its twin in `runtime/game_runner.gd`. A motion changes the area's in-memory object (`position`, `rotation_deg`, `scale`, and `collision_override`, which `append_walk_solids()` honours) and then places its node.
- The node is fetched with `editable_object_node()` (see "Placed tiles"), so a tile drawn by a tile batch is moved out of it first.

### Physics props

- A 3D prop (Assets > 3D Prop Maker) has `physics_mode`: `static` (the default: no body, like before), `dynamic` (falls and settles) or `pushable` (the player can shove it). Tuning: `mass` 1.0 (kg, 0.01-10000), `friction` 0.8 (0-1), `bounce` 0.1 (0-1), `gravity_scale` 1.0 (-10..10) and, for pushable, `push_impulse` 2.5 (0-100). A prop file stores a physics key only when it differs from the default; values out of range are clamped on load.
- Prop Maker: a **Physics** dropdown (Static / Dynamic (falls and settles) / Pushable (the player can push it)) and five number fields, editable only when the mode isn't static (Push Impulse only for pushable).
- Per instance (Side Scroll and Maps inspector, `prop_3d`): **Physics** (Use Prop / Static / Dynamic / Pushable) and the five numbers, shown at the prop's value until changed. The keys are stored on the placed object and win over the prop's; **Use Prop** erases all six.
- Building (`StudioPropBuilder::build()`, options `physics`, `physics_override`, `scale`): a moving prop's root is a `RigidBody3D` (mass, gravity scale, a `PhysicsMaterial` with friction and bounce; meta `studio_physics_mode`, `studio_push_impulse`) with one `CollisionShape3D` per part. A body can't be scaled, so the object scale goes on its `Parts` node and into the shape sizes; the holder keeps position and rotation (`StudioScene3D::item_transform`). Pushable bodies lock X and Z rotation so they slide and turn but don't tip.
- States (`StudioPropBuilder::PhysicsState`): `PHYSICS_OFF`, `PHYSICS_FROZEN` (the default: a kinematic, frozen, sleeping body; the editor viewport and Event Previewer) and `PHYSICS_ACTIVE` (the Play tab and the game). Active areas with a moving prop also get a `PhysicsFloor` (a `WorldBoundaryShape3D` at the floor height) and static collision bodies for static props, so bodies land on them.
- The player isn't a physics body: moving props add their walk solids every frame from the live body transform (`append_moving_walk_solids()`; `append_walk_solids()` skips them), and a blocked step pushes a pushable prop it runs into (`push_moving_props()` → `push_body()`: an impulse of `push_impulse` along the step, at most every 200 ms). `place_object_node()` puts a moved prop back (Transform Prop, area re-entry) and zeroes its velocity.
- Code: `editor/plugins/studio_prop_builder.{h,cpp}` (`get_physics_modes()`, `physics_defaults()`, `clamp_physics_value()`, `resolve_physics()`, `physics_moves()`, `find_body()`, `make_physics_floor()`, `push_body()`), `studio_scene3d_builder.{h,cpp}` (`object_prop()`, `object_moves()`, `has_moving_props()`, `append_moving_walk_solids()`, `push_moving_props()`, `place_object_node()`), `studio_assets_page.*`, `studio_scene3d_editor.cpp`, `studio_play_page.*`, `studio_event_previewer.cpp`. Runtime twins: `runtime/core/prop_builder.gd`, `runtime/core/scene3d_builder.gd` (`build(source, characters, physics)`), `runtime/game_runner.gd` (builds with `PHYSICS_ACTIVE`). The smoke test's `_check_physics_props()` covers the builder states, overrides, the floor and pushing.

### Studio UI feedback

- `editor/plugins/studio_ui_fx.{h,cpp}` (editor only): popups (Event Commands, the event list menu, Dialogue Commands, the dialogue Box menu) rise 6 px and fade in over 0.10 s; the 3D inspector's fold sections fade; toasts slide in at the bottom right for about 2.2 s (Save All, duplicates, lighting presets) and never take clicks or focus.
- Short UI sounds are synthesised once when the Studio opens (no audio files): tab switch, button click, popup open, save, play start and warning. A repeat within 40 ms is dropped; nothing plays while the Studio is built. Auto-Save is silent.
- API (namespace `StudioUiFx`): `init()` / `shutdown()` (the Studio plugin), `animate_popup()` / `watch_popup()`, `animate_panel_reveal()`, `show_toast(host, message, kind)` and `play_sfx()`. The sounds are `AudioStreamWAV`s generated in code.
- The **SFX** toggle in the top bar turns sounds on or off. Editor Settings: `studio/ui_fx/sfx_enabled` (on), `studio/ui_fx/sfx_volume_db` (-40 to 0, default -12), `studio/ui_fx/animations` (on).

### Placed tiles

- **Scene Hierarchy**: `tile_3d` objects in no folder are listed in their own **Tiles (N)** section after Objects (N counts them), not under Objects. Tiles in a folder stay in that folder. The section starts folded; it stays as you leave it while the editor is open, isn't saved and doesn't mark the scene changed. Selecting a tile in the viewport unfolds it so the row shows. Dropping rows on it takes them out of their folder, like Objects.
- **Lock Tiles** (3D toolbar, next to Tile Stamp; on by default, remembered per project as Editor Settings project metadata `studio_scene3d/lock_tiles`): viewport clicks and box selects pass through `tile_3d` objects, so props, lights and triggers on them are easy to pick. Tiles can still be selected in the hierarchy and moved with the gizmo. While Tile Stamp is on it's bypassed and greyed out; stamping and Ctrl-erase are unaffected.
- **Batching** (Studio viewport, Play tab, Event Previewer and runtime): two or more fully opaque tiles (`opacity` 1) with the same `StudioTiles::batch_key()` (texture path, `uv_rect`, `size` and `orientation`) are drawn as one `MultiMeshInstance3D` named `TileBatch<n>` (meta `studio_tile_batch`), sharing one mesh and material from `StudioTiles::build_tile()`, the same ones `make_tile()` uses. A single tile, a tile below opacity 1 or a tile with no twin keeps its own `MeshInstance3D`.
- Each batched tile keeps its holder node (meta `studio_object_id`, plus `studio_batch_node` and `studio_batch_index`) with no mesh, so `find_object_node()` still finds it. Walk solids, god-ray occlusion, character shadows, picking, box select and selection outlines come from the object data, so batching doesn't change them.
- `StudioScene3D::editable_object_node(root, object)` (C++) and `S3.editable_object_node(root, object)` (`runtime/core/scene3d_builder.gd`) return the object's node, and for a batched tile first hide its instance and give the holder its own "Tile" mesh. Transform Prop uses it (Play tab, Event Previewer, Game Runner), as does the Game Runner's RM cart lookup.
- Code: `editor/plugins/studio_tiles_3d.{h,cpp}`, `studio_scene3d_builder.{h,cpp}`, `studio_scene3d_tree.cpp`, `studio_scene3d_editor.{h,cpp}`; runtime `core/scene3d_builder.gd`. The smoke test's `_check_tile_batching()` builds the same layout batched and unbatched and compares placement, mesh, material, shadows, collision and taking one tile out.

### Runtime autoload access

- `runtime/` scripts don't name autoloads as global identifiers, so they compile even before the project's autoloads are registered (a `-s` script's `_init`, or a project without them). They use `runtime/core/autoloads.gd`: `const AL = preload("res://runtime/core/autoloads.gd")`, then `AL.settings()`, `AL.state()` and `AL.saves()` (typed against `SettingsManager.gd`, `GameState.gd` and `SaveManager.gd`, cached, null when not mounted) or `AL.node(name)` for any other autoload.
- Game-specific autoloads are optional: `game_runner.gd` finds `/root/RMSurvival` with `get_node_or_null()`, wires its callbacks and loads `res://rm_systems/ui/rm_survival_hud.tscn` only when it's there; without it every exploration hook is skipped.
- `runtime/tests/smoke_cli.gd` (extends SceneTree) is the `-s` entry for the smoke test: on its first frame it mounts any autoload listed in Project Settings that isn't under `/root` yet, then runs `smoke_test.tscn` with `force_auto_mode` and quits with its exit code (0 all passed, 1 otherwise). `-- --smoke-screenshot=<path>` still works.

### RM Systems (rm-studio branch only)

- **Database > RM Systems** is the native editor for Reality's Mirage data, ported from the `addons/rm_studio` pop-out (`rm_systems_editor.gd`). The sub-tab is listed only when `res://data/rm_survival_config.json` exists. It edits five files: `rm_survival_config.json`, `rm_expeditions.json`, `rm_actions.json`, `rm_trio_config.json` and `rm_crafting_config.json`.
- Sections: **Survival & Zones** (characters, zones, time blocks, campfire), **Exploration Areas** (expeditions with a Target Scene / Map and Linked Rooms picked from `res://scenes/*.json` and `res://maps/*.json`; one area can't be bound to two expeditions), **Actions & Rests**, **Trio & Pushcart** (controls, pushcart, carrying Sora, comfort tether, wheel blockers, safe spots) and **Cargo & Crafting** (cargo, items with `use_effect`, recipes with ingredients).
- **Simple Mode** (on by default; project metadata `rm_systems/simple_mode`, shared with the add-on) hides Cargo & Crafting, the Time Blocks card, Wheel Blockers and the advanced multiplier fields. Hidden values are never changed, and a refused save says when Simple Mode hides the field at fault.
- Files are loaded whole and edited in place, so keys the page doesn't show survive. A file is written only when its serialized text changed; the output (`JSON.stringify` with a tab indent, key order kept, whole numbers without `.0`, trailing newline) is byte-identical to the add-on's. Load checks the files' shape (editing is disabled when they don't load); saving refuses unknown references (zones, time blocks, items, modes, categories, doubly-bound areas).
- Ids can't be empty or contain `:`. Renaming a zone, time block or item updates every reference to it; deleting one that is still used is refused, with a warning toast.
- Every command row has **Copy** (to the clipboard) and **Gen Event**: writes `res://events/<name>.json`, folder `00_RM_Auto`, holding the one `minigame` command (`rm_explore:action:survey` becomes `rm_act_survey`, "RM: Survey"); a file with other contents is overwritten only after a confirmation.
- Saving goes through Save All (Ctrl+S): the Database tab shows ` *`, and a refused save stops Save All on this sub-tab with the reason in its status line. The page reloads from disk when shown without unsaved edits; Reload from Disk asks first when there are some.
- While `res://addons/rm_studio/plugin.cfg` is still enabled, a banner warns that two editors can write the same files.
- Code: `editor/plugins/studio_rm_systems.{h,cpp}` (`StudioRmSystems`), hooked into `studio_database_page.cpp`.

### RM event commands (rm-studio branch only)

- The Event Commands popup has a 7th category, **7. Reality's Mirage**, with five structured commands. Dropdowns are read from `res://data/rm_*.json` each time the parameter popup opens; an ID that's no longer in the data is kept and shown as "(missing)".

| cmd | Popup entry | Parameters |
|---|---|---|
| `rm_set_zone` | Set Temperature Zone... | `zone_id`: a key of `rm_survival_config.zones` |
| `rm_run_action` | Run Exploration Action / Rest... | `action_id`: a key of `rm_actions.actions`, then `rm_actions.rests` |
| `rm_campfire` | Campfire Control... | `mode`: `ignite`, `extinguish` or `tend` |
| `rm_trio_action` | Trio & Pushcart Action... | `action`: `cart_hitch`, `cart_park`, `cart_unblock`, `sora_carry`, `sora_board_cart`, `sora_place`, `spot_set` or `spot_clear`; `spot_tag`: a key of `rm_trio_config.safe_spots` (used by `spot_set`, optional otherwise) |
| `rm_if_condition` | If Survival Condition... | `metric`: `ap`, `warmth`, `stamina`, `discovery_pct`, `sora_in_range`, `carrying_sora`, `cart_hitched` or `last_ok`; `who`: `nova` or `sora` (for warmth / stamina); `op`: `==`, `!=`, `>=`, `<=`, `>` or `<`; `value` (int; yes / no metrics are 1 / 0); `has_else` |

- `rm_if_condition` is a block head shaped like `if`: an optional `else` row and an `end`, with the same indent, folding, Else Branch toggle and normalization (`StudioRmEvents::is_if_head()` in the Events page, Play tab, Event Previewer and Problem Checker; `SD.is_block_head()` in the runtime).
- Game (`game_runner.gd`): the four action commands call `/root/RMSurvival` directly (`set_zone`, `perform` with rests picked when the ID is only in `rests`, `ignite_campfire` / `tend_campfire` / `extinguish_campfire`, and `run_trio_command` with the action spelled as `rm_trio:<group>:<verb>[:<spot_tag>]`). A refusal sets `rm_last_ok = 0` and is logged. `rm_if_condition` reads `ap()`, `warmth(who)`, `stamina(who)`, `discovery_pct()`, `sora_reach().in_range`, `is_carrying_sora()`, `is_cart_hitched()` or the `rm_last_ok` Variable, and takes Else when RMSurvival isn't loaded or the metric is unknown. The `minigame` strings (`rm_explore:`, `rm_trio:`, `rm_cargo:`, `rm_craft:`) still work unchanged; `rm_explore:campfire:extinguish` is new.
- `extinguish_campfire()` (RMSurvival) puts a lit fire out at once for no AP or Stamina; it's refused when no fire is lit.
- Studio Play tab: no RMSurvival, so the four action commands are logged and skipped, and `rm_if_condition` takes its Else branch (or skips the block). The Event Previewer logs them and previews `rm_if_condition`'s first branch, like `if`.
- Problem Checker: errors for an `rm_set_zone` / `rm_run_action` ID that isn't in the data, an unknown Campfire mode or Trio action; warnings for `spot_set` without a known safe spot and for an unknown `rm_if_condition` metric, compare or character. Data checks (when RM data exists): each expedition's `area_id` and `linked_areas` must be a `res://scenes/<id>.json` or `res://maps/<id>.json` (error), and `rm_trio_config.carry.sora_character_id` / `carry_character_id` must be in `characters.json` (error; empty is a warning).
- RM Systems' Copy and Gen Event still produce the `minigame` strings.
- Code: `editor/plugins/studio_rm_events.{h,cpp}` (`StudioRmEvents`), hooked into `studio_events_page.*`, `studio_play_page.cpp`, `studio_event_previewer.cpp` and `studio_problem_checker.cpp` (lines marked `rm-studio only`); runtime in `game_runner.gd` (`_exec_rm_command`, `_rm_condition`), `core/shika_data.gd` and `rm_systems/rm_survival_state.gd`.

### RM viewport overlays and inline RM triggers (rm-studio branch only)

- 3D editor toolbar (Side Scroll and Maps), shown only when `res://data/rm_survival_config.json` exists: **+ Add RM Trigger ▾** and the **RM Overlays** toggle. The toggle is on by default and is remembered per project (`studio_scene3d/rm_overlays` project metadata).
- **RM Overlays** draws lines in the viewport without Play or F5. They are redrawn after every rebuild, gizmo drag, selection change and `event_id` / `id` edit. RM data is read only, and re-read when a file's modified time changes.

| Overlay | Drawn for | Look |
|---|---|---|
| Sora comfort ring | `npc` whose `character_id` is `rm_trio_config.carry.sora_character_id` | ground ring of `comfort.base_comfort_radius_m`; dashed ring at base + `radius_per_comfort_lv_m` × `max_comfort_lv` |
| Pushcart ring | `prop_3d` / `sprite_2d` whose object `id` is `rm_trio_config.cart.cart_object_id` | double ground ring, 1.2 m × the larger of scale X / Z |
| Safe spot | `trigger_3d` whose command is `rm_trio_action` `spot_set` (or minigame `rm_trio:spot:set:<tag>`) | double ring filling the box floor |
| Temperature zone | `trigger_3d` whose command is `rm_set_zone` (or minigame `rm_explore:zone:<id>`) | box edges redrawn in the zone colour plus a floor cross: `warm` amber, `sheltered` green, `exposed` ice blue, `windstorm` violet, other configured zones grey, a zone missing from the config red |
| Campfire / rest | `trigger_3d` whose command is `rm_campfire` or an `rm_run_action` of a rest | dashed orange floor ring |

- A trigger's command is its inline `rm_cmd`. Failing that, it is the RM command of its event `res://events/<event_id>.json`, but only when that event is that one command (blank and comment rows aside). Gen Event stubs in `00_RM_Auto` count.
- **Inline `rm_cmd`**: a `trigger_3d` may carry one `rm_set_zone`, `rm_run_action`, `rm_campfire` or `rm_trio_action` command, shaped exactly like the event command, for example `"rm_cmd": {"cmd": "rm_set_zone", "zone_id": "warm"}`.
  - When the trigger fires, the command runs first, then `event_id` if it has one. `once` and the fired-key rules are unchanged.
  - A trigger with only `rm_cmd` is complete: no "has no event" error.
  - Area triggers (`trigger_type: "area"`) also fire on entry for `rm_cmd`.
  - Triggers with only `event_id`, and the `00_RM_Auto` stub events, work as before.
- **+ Add RM Trigger** presets. Each adds a `trigger_3d` (`trigger_type: "event"`, no `event_id`) in one undo step, pre-filled with the first ID in the data. A preset is disabled when its table is empty.

| Preset | Activation | once | rm_cmd |
|---|---|---|---|
| Temperature Zone (4 × 2 × 4 m) | touch | false | `rm_set_zone`, first zone |
| Safe Spot | touch | false | `rm_trio_action` `spot_set`, first safe spot |
| Campfire / Rest | action | false | `rm_campfire` `ignite` (the first rest via `rm_run_action` when the config has no `campfire`) |
| Resource / Landmark | action | true | `rm_run_action`, first action |

- **Inspector**: a selected `trigger_3d` gets a **Reality's Mirage** section.
  - With `rm_cmd`: a Command dropdown (Set Zone, Run Action / Rest, Campfire, Trio Action), a Zone / Action / Mode / Trio dropdown, and a Spot dropdown for `spot_set`. IDs come from `StudioRmEvents::list_ids()`; an ID that's no longer in the data is kept and shown as "(missing)". **Remove Inline RM Command** deletes the key.
  - Without `rm_cmd`: **Convert to Inline RM Trigger**. If the event is a single RM command (a Gen Event stub, `minigame` strings included), that command moves onto the trigger and `event_id` is cleared; the event file stays. Otherwise the trigger gets a Set Zone and keeps its event.
- Studio Play tab: an inline `rm_cmd` is logged ("Trigger <id>: Reality's Mirage <cmd>: …: runs in the game only; skipped.") and then the trigger's event runs as usual.
- Problem Checker: an `rm_cmd` whose `cmd` isn't one of the four is an error. A valid one gets `StudioRmEvents::check_command()`'s checks. An event trigger with `rm_cmd` and no `event_id` is not flagged.
- Game (`game_runner.gd`): `_trigger_rm_command()` reads `rm_cmd` (`RM_INLINE_COMMANDS`; any other cmd is logged and ignored), and `_fire_trigger()` runs it through `_exec_rm_command()` before the event.
- Code: `editor/plugins/studio_rm_gizmos.{h,cpp}` (`StudioRmGizmos`: overlays, `classify()`, `command_from_event()`, presets; `StudioRmTriggerPanel`: the inspector section). It is hooked into `studio_scene3d_editor.*`, `studio_play_page.cpp` and `studio_problem_checker.cpp` (lines marked `rm-studio only`). `StudioScene3DEditor::_add_object()` gains an optional `p_extra` Dictionary of keys merged into the new object.

### RM Batch 3 commands and the glossy screen (rm-studio branch only)

- New RM command strings (event `minigame` rows, or a trigger's inline `rm_cmd`), checked by `StudioRmEvents::check_command_string()`:
  - `rm_minigame:<firecraft|forage|spearfish|hunt>[:<param>]` (forage takes a subtype: berries, mushrooms, deadwood, fruit, plus any in `rm_crafting_config.minigames.forage.kinds`).
  - `rm_cabin:open`, `rm_cabin:install:<slot>:<upgrade>` (the upgrade must be in that slot's `upgrades`), `rm_cabin:remove:<slot>`, `rm_cabin:toggle_light:<slot>` (`rm_crafting_config.cabin`).
  - `rm_explore:start|action|rest|zone|campfire|end|logbook|discover|storm|advance_day|night_entry:<id>|choice:<key>:<value>|use:<gear item>`; `rm_trio:sora:task:<task|cancel|collect>` and `rm_trio:spot:set:<tag>`; `rm_cargo:open|give|take|withdraw|use|deposit_all|transfer:<from>:<to>:<item>`; `rm_craft:open|make|delegate:<recipe>`.
- Inline `rm_cmd` also takes `{"cmd": "rm_minigame", "minigame_id": "rm_minigame:forage:berries"}` and `{"cmd": "rm_command", "command": "rm_cabin:open"}`, or either as a plain string (read like `game_runner.gd`'s `_trigger_rm_command()`). The inspector's Command dropdown gains **Minigame** (a Minigame dropdown, plus a Forage dropdown for forage) and **RM Command (typed)** (shown in the summary; edit the text in `rm_cmd`).
- **+ Add RM Trigger** gains **RM Minigame** (action key, repeatable, `rm_minigame:firecraft`). Its overlay is a target: outer and inner floor rings with four ticks, gold for firecraft, green forage, blue spearfish, red hunt.
- Problem Checker: unknown minigame kinds, forage subtypes, Cabin slots or upgrades (or an upgrade in the wrong slot), expeditions, actions, zones, night entries, items, recipes and Sora tasks are errors; an unknown safe spot is a warning. `StudioRmEvents::list_ids()` gains `minigame_kinds`, `forage_kinds`, `cabin_slots`, `cabin_upgrades`, `items`, `recipes`, `sora_tasks`, `expeditions` and `night_entries`.
- **Glossy screen**: a Dialogue Box is glossy when its `glossy_screen` key says so, else when it has `front_image`, `glow` or `grid` or is `RM_SCREEN`. The Database keeps those keys (rows are edited key by key). The Dialogue tab preview, the Event Previewer and the Play tab draw a glossy box like the game's `GlossyScreenPanel`: the 9-slice `image` (or a dark navy fill), the project's `res://runtime/ui/glossy_screen_glow.gdshader` inset by the slices, and a double-line grid (or `front_image`), with the box's `margin_*` as padding.
- Code: `studio_rm_events.{h,cpp}`, `studio_rm_gizmos.{h,cpp}`, `studio_problem_checker.cpp`, and `editor/plugins/studio_rm_glossy_screen.{h,cpp}` (`StudioRmGlossyScreen::apply()`), hooked into `studio_dialogue_editor.cpp`, `studio_event_previewer.cpp` and `studio_play_page.cpp` (lines marked `rm-studio only`). Game side: `rm_systems/rm_survival_state.gd` (`run_any_command()`), `runtime/game_runner.gd`, `runtime/ui/glossy_screen_panel.gd`.

### Event editor inputs

- Wait's `frames` is a plain number box, 1-6000. Set Move Speed steps by 0.05, and other numeric fields keep their own ranges and steps.

### Dock windows (FL Studio-style sub-windows)

- `StudioDockCanvas` (the workspace) and `StudioDockWindow` (a framed sub-window), in `editor/plugins/studio_dock_window.{h,cpp}`, replace the rigid `HSplitContainer` / `VSplitContainer` columns on the authoring tabs. Windows float on the canvas, can overlap, and keep the page's own widgets inside (a window's content scrolls when the window is smaller than its minimum size).
- Header: the title, a **shade** button (collapse to the title bar) and a **maximize / restore** button (double-clicking the header does the same). Dragging the header moves the window. The focused window has a blue border; a click anywhere inside a window raises it to the front.
- Resize: 8 handles (4 edges, 4 corners, 5 px wide, with the matching resize cursors) and a minimum size per window. A shaded window resizes sideways only; a maximized one doesn't resize.
- Magnetic snapping ("clipping"): within **12 px** of another visible window's edge or the canvas border, the moving edge snaps flush and a yellow guide line is drawn. Dragging farther lets windows overlap freely. Hold **Alt** while dragging to switch snapping off.
- Reflow: each window stores its rect as fractions (0.0 to 1.0) of the canvas width and height, plus `shaded`, `maximized` and its stacking order, so the layout scales when the editor window resizes. A window's title bar stays reachable when the canvas shrinks.
- Layout file: `res://data/studio_layout.json`, `{"version": 1, "pages": {page id: {window id: {"x", "y", "w", "h", "shaded", "maximized", "z"}}}}` (tab indent, trailing newline, written only when its text changed; the other pages' entries are kept). A window with no saved entry uses its default rect. The Side Scroll tab's page ID is `side_scroll`, Maps `maps`, plus `events`, `dialogue`, `characters`, `assets` and `prop_library`.
- **Reset Layout** (top bar, next to Godot Advanced) asks for confirmation (a `ConfirmationDialog`), then resets the windows of the tab that is showing to their default rects and saves.
- Windows by tab:
  - Side Scroll and Maps (`StudioScene3DEditor`): Area Browser, Scene Hierarchy, 3D Viewport, Selected Object Inspector, Scene Settings, Environment & Lighting.
  - Assets (3D Prop Maker): 3D Prop Viewport, Parts Hierarchy, Part & Material Inspector.
  - Events: Events Browser, Command Sequence (the event info and Event Contents), Command Inspector (the selected command as JSON, with Edit Command...) and Event Previewer (shown with the Previewer toggle).
  - Dialogue: Dialogues Browser, Dialogue Tree / Editor, Line & Choice Inspector (the preview column).
  - Characters (Cast): Characters Browser, Character Properties, Sprite Sheet & Animation Preview. The NPC Generator and the Database registries keep their columns.
  - Database > Prop Library: Catalog List, 360° Turntable Preview, Prop Inspector. Registries, Raw Assets and Cutscene Videos keep their columns.

### Godot Advanced menu

- The top bar's **Godot Advanced ▾** button opens a popup under it. While the Studio tab is showing, Godot's side docks (distraction-free mode), its menu bar, workspace buttons, run / renderer toolbar and bottom dock strip are hidden so the Studio keeps the whole screen.
  - **Godot Menus**: Scene, Project, Debug, Editor and Help open Godot's own `PopupMenu` under the button.
  - **Workspaces**: 2D, 3D, Script, Game, Asset Store and Studio switch the main screen (a button is disabled when this build has no such workspace).
  - **Bottom Docks**: Output, Debugger, Audio, Animation and Shader Editor open that bottom panel; clicking the open one closes it and hides the native strip again (a button is disabled when the dock isn't there).
  - **Utilities**: Project Settings, Editor Settings, Reload Project and **Pin Native Bars**, which keeps the side docks and the native bars showing in the Studio.
- Leaving the Studio tab brings every hidden bar back.

### Event command picker

- `+ Add Command` (the ◆ row) opens Event Commands: at most 75% of the editor window tall and 90% wide, centered, resizable. A **Search commands...** box (focused on open) filters live across every category by words in the label or command ID; **Enter** picks the first match. A left rail (**All** and each category) filters by category, and the command list scrolls.

### RM flow graphs (rm-studio branch only)

- `studio_rm_flow_graph.{h,cpp}` use `GraphEdit` / `GraphNode`. Node positions persist in `res://data/rm_flow_layout.json`: `{"version": 1, "topology": {key: [x, y]}, "events": {event id: {node: [x, y]}}}` (tab indent, trailing newline, written only when changed).
- **Topology Graph** (Database > RM Systems > Topology Graph, `StudioRmTopologyGraph`): one node per scene and map (`StudioDoors::list_areas()`), plus one per expedition in `res://data/rm_expeditions.json`.
  - An area node shows its Exploration Area (the expeditions whose `area_id` is this area), the default temperature zone and starting AP of that expedition, and **Linked Room** (yes with in / out counts, no, or broken when an exit's `target_door` names a missing door).
  - Output ports: one per exit door (`trigger_3d` with `trigger_type` exit, or an older 2D map exit) and one per `change_area` command in the events its triggers run. They are wired to the room that holds the target door. Expeditions are wired to their area.
  - Drag a door port onto a room to set that exit's `target_door` (a menu picks the door when the room has several); drag a connection off to clear it. The area file is written with `StudioAreas::write()`; reopen the area in its tab if it was open. `change_area` links and expedition `area_id` are shown only (edit them in the Events tab and Database > RM Systems > Exploration).
  - **Refresh** reloads from disk; **Auto Layout** arranges and stores the positions.
- **Event graph** (Events > Event Contents > **List | Graph**, `StudioRmEventGraph`): the open event's commands as connected cards. An Event Start card leads into the first command; each command's **Next** port leads to the following one. `if` and `rm_if_condition` blocks get **True** and **Else** ports, Show Choices and Random Branch one port per `when`; the commands of a branch hang off its port and the branches rejoin at the card after the block.
  - The graph is a view of the command array. A card click selects the same row as the list, double-click edits the command (the list's own dialogs), right-click opens the list's context menu (copy, cut, paste, duplicate, delete), and **+** on a card or port opens Event Commands to insert there. Every change rebuilds both views, so Auto-Save and the Command Inspector stay in step.
  - Dragging connections between cards isn't supported: the order is the array's order; use + or the List view to change it.

### 3D model props

A `.glb` / `.gltf` becomes a placeable prop through a **blueprint**, an ordinary prop file `res://props/<id>.json` with a `model_path`. Everything that takes a prop (Side Scroll and Maps palettes, drag and drop, Add Prop, Transform Prop, the Event Previewer, the Play tab and the game runtime) takes it by ID like any other prop. A bare `.glb` dropped into `res://props` still works as before (its bounding box, bottom-centre, collision on); once a blueprint wraps it, the Prop Library and ID lookups list the blueprint only.

```json
{
  "id": "oak_chair", "name": "Oak Chair", "tags": ["furniture"],
  "parts": [], "lights": [],
  "model_path": "res://assets/models/oak_chair.glb",
  "base_scale": [1, 1, 1],
  "pivot_preset": "bottom_center",
  "has_collision": true,
  "collision_mode": "auto",
  "collision_size": [1, 1, 1],
  "collision_offset": [0, 0, 0],
  "tint": "#ffffff",
  "opacity": 1.0,
  "model_aabb": {"position": [-0.3, 0, -0.3], "size": [0.6, 0.9, 0.6]}
}
```

- `model_path` (required for a model prop): a `res://` `.glb`, `.gltf` or any PackedScene. `parts` stays `[]` so every reader that expects a prop keeps working; a prop is a model prop when `model_path` is not empty. Physics keys (`physics_mode`, `mass`, ...) work as for any prop.
- `base_scale`: x, y, z (a single number fills all three), at least 0.01. It scales the model before the pivot is taken.
- `pivot_preset`: `bottom_center` (default), `center` or `back_center`, as for part props, taken on the **scaled** model AABB: bottom_center is (centre x, min y, centre z), center is the box centre, back_center is (centre x, centre y, max z). The model is offset by minus that point, so the pivot sits at the object's origin.
- `has_collision`, `collision_mode`, `collision_size`, `collision_offset`: collision is one box. `auto` (Auto-Fit) is the scaled model AABB with the pivot applied. `custom` is `collision_size` metres, centred on `collision_offset` (metres, relative to the pivot, after `base_scale`). `has_collision` off means no walk solid and no body; the object's own `collision_override` still wins. The box is the walk solid (a flat, walkable top; god rays stop at it only while the combined prop and object opacity is at least 0.5) and the shape of a moving prop's RigidBody3D.
- `tint`: multiplied into every mesh material of the model, on copies (the imported resource is never changed); `#ffffff` changes nothing. A mesh with no material shows white times the tint.
- `opacity`: 0 to 1, multiplied with the placed object's own opacity, through the same see-through copies as every prop.
- `model_aabb`: the unscaled AABB measured at import. It is re-measured from the model when it loads (cached per file and modified time) and used when the model can't load, so bounds, walk solids and the Problem Checker still work. A missing or unloadable model builds a magenta box of that size.
- Bounds: `prop_bounds()` of a model prop is the model AABB times `base_scale`, so `pivot_point()`, `bounds_by_id()`, the selection box, gizmos, Snap to Floor and the walk solids all agree. `model_collision_box()` is the box above. C++ is `StudioPropBuilder` (`is_model_prop`, `model_bounds`, `model_collision_box`, `make_model_prop`, `apply_tint`, `build`), GDScript is `prop_builder.gd` with the same names; `StudioScene3D` / `scene3d_builder.gd` add the box in `_append_prop_solids`.

**Import 3D Model...** (Database > Prop Library): pick a `.glb` or `.gltf`. Outside the project it is copied to `res://assets/models/` (a `.glb` gets a numeric suffix on a name clash; a `.gltf` goes to a folder of its own with its `.bin` and textures), then the editor filesystem is scanned and the model reimported so its AABB can be measured. A blueprint with the defaults above is written to `res://props/<slug>.json` and selected. A selected model prop shows a **Model Blueprint** section in the Prop Inspector: Display Name, Tags, Base Scale (with Uniform scale), Pivot, Collision, Auto-Fit / Custom Box (Size and Offset), Tint and Opacity. Every change is saved at once and the turntable rebuilds; Collision Wireframe shows the box. Open in Prop Maker is off for model props; Delete moves only the blueprint to the trash and leaves the model file.

**Problem Checker**: a placed model prop whose model file is missing is a warning (it shows as a magenta box), and so is a blueprint in `res://props` whose model is missing. A blueprint whose `node_path` isn't inside its model is a warning too (the whole model shows instead).

#### GLB sub-node props (`node_path`)

A model blueprint may carry `"node_path": "Crate"` (a path relative to the model's root, default `""` = the whole model). Only that 3D node and its children are the prop; the siblings are discarded when the model loads.

- The node keeps the rotation and scale it has inside the model, but its origin is reset, so `pivot_preset`, `base_scale` and the collision box apply to the piece itself.
- `model_bounds(path, fallback, node_path)` walks the subtree's `GeometryInstance3D` nodes (meshes and other drawn geometry; lights, cameras and plain nodes are skipped) and merges their `abs()` bounds. Cached per file, modified time and `node_path`.
- A `node_path` that isn't a 3D node inside the model (or names the root) prints a warning and builds the whole model; the Problem Checker lists the blueprint.
- `normalize()` writes `node_path` for every model prop (`""` when absent). Other unknown keys already survive a load and save.
- C++: `StudioPropBuilder::model_bounds`, `model_has_node`, `model_node_paths`; GDScript: `prop_builder.gd` `_extract_subtree`, `_instantiate_model`, `model_bounds`.

**Split GLB into Props...** (Database > Prop Library, with a `.glb` or model blueprint selected): the `.glb` is never changed, and nothing is written until it is ticked (nothing starts ticked). Candidates are **Top-level children** (default) or **Individual MeshInstance3D nodes**. Rows group by name family (trailing numbers and separators stripped) and by shared mesh or equal vertex count and size; **Pick 1 Sample** / **Pick 1 per Group** tick representatives. Search only filters the view; **Exclude** keywords and **Min size** also keep a piece from being saved. The preview shows one piece, or the **Whole pack**, where a click on a mesh toggles it and jumps to its row. Saving more than 50 files asks first and offers one per group. Each prop is `res://props/<id>.json` with a `node_path` into the same `.glb` and the tag `pack:<model file name>`; an existing ID is skipped unless **Overwrite existing** is on.

**Cleanup:** **Manage / Delete by Source GLB...** trashes every blueprint with a given `model_path`. The list allows Ctrl / Shift multi-selection for **Delete**. Bulk deletes only move JSON files to the trash and never touch a model file.

### Lifelike lighting (Environment & Lighting, light inspectors, 3D Prop Maker)

New keys, all optional so older files load as before. C++ is `StudioScene3D` / `StudioPropBuilder`, GDScript is `scene3d_builder.gd` / `prop_builder.gd`, kept line for line.

- `environment.tonemap_mode`: `linear`, `filmic`, `aces` or `agx`. **A file that omits it is `linear`; new scenes are written with `agx`.** `environment.tonemap_exposure`: 0.1 to 4.0, default 1.0.
- `environment.ssao` and `environment.ssil`: `{enabled: false, radius, intensity}`. SSAO defaults to radius 1.0, intensity 2.0; SSIL to radius 5.0, intensity 1.0. Off in older files.
- `environment.sky_radiance`: bool, default false. With the sky on it makes the sky light the ambient (`AMBIENT_SOURCE_SKY`) instead of `ambient_color`; with the sky off it does nothing.
- `shadow_blur` (0.0 to 10.0, default 1.0) on scene lights (directional, omni, spot), embedded prop lights (omni, spot) and `sun.shadow_blur` in `res://data/lighting_presets.json`. Applied as `Light3D.shadow_blur`.
- Lighting presets save, apply and overwrite the five environment keys and `sun.shadow_blur`. Presets saved before this keep working (missing keys take the defaults); the built-in presets use the defaults (linear).
- Inspector: Tonemap, Tonemap Exposure, Sky Lights Ambient, SSAO and SSIL rows in **Environment & Lighting** (Side Scroll and Maps); a **Shadow Blur** row in the Side Scroll / Maps light inspector and the Assets light panel.
- Prop material: `normal_texture_path` (default ""), `normal_scale` (-4.0 to 4.0, default 1.0) and `roughness_texture_path` (default ""), on primitive parts. They follow `triplanar`, `uv_scale`, `uv_offset` and `filter_nearest` like the albedo texture. 3D Prop Maker: Normal Map (Browse, Clear), Normal Scale and Roughness Map (Browse, Clear).

### Playtest fixes

- The walking player takes the Player Spawn's **Scale** (Play tab and `game_runner.gd`); before, only its pixel size carried over.
- **F5** runs the project (its Title Menu) and **F6** the current scene while the Studio hides the editor's run bar (`EditorRunBar::play_main_scene` / `play_current_scene`). Not with Ctrl, Shift or Alt, and not while Pin Native Bars shows the editor's own bar. They are handled in `StudioEditorPlugin::shortcut_input`, so focus doesn't matter.
- The Play tab's game canvas and HUD show no editor-theme focus ring. The canvas stays focusable for keys; the runtime's own menus keep their amber focus style.

### Prop caching and gizmo drags
- `StudioPropBuilder` / `prop_builder.gd` cache parsed prop files (by path and modified time) and an ID index; `resolve_prop_id()` tries `props/<id>.json` before any scan. A model prop with a `node_path` is packed once into its own scene. `clear_prop_cache()` / `clear_model_cache()` forget them.
- Side Scroll and Maps gizmo drags move only the dragged nodes; one full rebuild runs when the drag ends (shadows, god rays, resized volumes).
- Move snaps the distance moved, so an off-grid item doesn't jump. A handle seen end-on holds its last value, and a lost mouse release ends the drag.
- Dock windows keep one dark border whether or not they are active.

## Status

Draft for review. Items here are decisions from the worksheet. Open items are not decided.

### Material presets and channels (Phase 2A)

C++ is `StudioMaterialPresets` and `StudioPropBuilder`; GDScript is `runtime/core/material_presets.gd` and `prop_builder.gd`.

**Preset files.** `res://data/materials/<id>.json`: `{"schema_version": 1, "id", "name", "material": {...}}`. The ID is the file name (a-z, 0-9, _). `material` is partial and holds only the keys the preset decides: any part material key except `face_textures`, `face_presets`, `preset` and `preset_overrides`. A part keeps its own value of every other key. Built-ins (Matte Plaster, Warm Wood, Brushed Metal, Dark Rubber, Frosted Glass, Rough Stone) set tint, roughness, metallic, alpha and no emission, and have no textures; a file with a built-in's ID is merged over it.

**Linking.** A part material may have `preset` (ID), `preset_overrides` (keys where the part's value wins) and `face_presets` (`{face: ID}`, box and wedge). Precedence: `face_textures[face]` (that face's albedo texture) > `face_presets[face]` > `preset` with `preset_overrides` > the part's own flat values. The flat values are a snapshot: they render when the preset is missing, and are refreshed from the preset when the prop is saved. All three keys are stored only when set.

**Prop Maker.** Preset picker (None detaches), Reset Override (one key or all), Detach Preset, Save as Preset (surface values plus whatever differs from a new material), Update Preset (the preset's keys plus this part's overrides), and a preset picker per face. Other views rebuild when you switch to them; nothing polls the disk. Preset files are reread when their modified time or size changes, and `reload_scene_live` with a `data/materials` path refreshes the Side Scroll and Maps views.

**New material keys** (all optional; the defaults render as before):

| Key | Default | Values |
|---|---|---|
| `metallic_texture_path`, `ao_texture_path`, `emission_texture_path` | `""` | res:// texture; set on the material only when non-empty (emission also needs `emission_energy` > 0) |
| `ao_light_affect` | 0.0 | 0 to 1 |
| `transparency` | `auto` | `auto` (blend when alpha < 1), `opaque`, `alpha`, `scissor`, `hash` |
| `alpha_scissor_threshold` | 0.5 | 0 to 1 |
| `cull_mode` | `auto` | `auto` (both sides of a quad), `back`, `front`, `disabled` |
| `triplanar_sharpness` | 4.0 | 0.1 to 64 |

Height/parallax maps are left out: Godot doesn't support them with triplanar mapping. Presets don't apply to tiles or imported glTF models.

### Vegetation, wind and scatter (Phase 4)

Code: `studio_foliage.*` / `runtime/core/foliage_builder.gd` (twins), panels in `studio_scene3d_foliage_panel.*`.

**Wind** (`environment.wind`, optional; omitted = still):
`{"enabled": false, "strength": 0.2, "direction_deg": 0, "speed": 1.0, "gust": 0.25}`. Ranges: strength 0..2, direction -360..360 (0 blows toward +Z, 90 toward +X), speed 0..8, gust 0..1. Only foliage materials move.

**Foliage** (a part or scatter material's optional `foliage`; omitted = an unchanged StandardMaterial3D):
`{"enabled": false, "mode": "grass", "sway_strength": 0.15, "sway_speed": 1.2, "sway_frequency": 1.5, "gust_strength": 0.3, "backlight_color": "#d8f09c", "backlight_strength": 0, "double_sided": true, "alpha_scissor_threshold": 0.5}`. Modes: `grass` (held at the base), `leaf` (edge flutter), `vine` (held at the top). Triplanar is ignored: the shader uses UVs. Transparency is alpha scissor, never blending.

**Scatter** (`"kind": "scatter_3d"`, a box of `size`):
`{"id", "name": "Scatter", "position", "rotation_deg", "size": [6, 2, 6], "opacity": 0.0, "region_shape": "rect"|"circle", "source": "grass_clump"|"shrub_cluster"|"vine_drape"|"prop", "prop_id": "", "seed": 1337, "count": 120, "scale_range": [0.8, 1.25], "yaw_range_deg": [0, 360], "tilt_max_deg": 8, "min_spacing": 0, "max_slope_deg": 45, "align_to_normal": false, "ground_snap": true, "require_ground": false, "cast_shadow": false, "visibility_range_end": 0, "visibility_range_fade_margin": 0, "color_a": "#6ca14c", "color_b": "#8fbe58", "material": {}}`
- Built-in meshes: grass_clump (30 triangles), shrub_cluster (28), vine_drape (44, hangs from the box's top face, no ground snap). They are tinted between `color_a` and `color_b` and sway unless `material.foliage` says otherwise.
- `prop` merges the prop's meshes and keeps its materials (`material` is ignored). Missing or rigged props leave the scatter empty with a warning.
- Ground snap: the highest upward surface inside the box's height, from the floor and static collidable props and tiles. Surfaces steeper than `max_slope_deg` are skipped. With no hit the instance sits at the box's floor, or is dropped when `require_ground` is true.
- Placement: xorshift32 seeded from `seed`, 8 draws per candidate; up to 4 candidates per instance, 8 with `min_spacing`.
- No collision: not walkable, not supporting, not blocking sight, and left out of walk limits. In the 3D editor its origin marker is picked first and its box last, so things standing in grass stay selectable.

## AI tools

Editor-only tools for AI authoring: `StudioAI` (`editor/plugins/studio_ai*.{h,cpp}`). Every tool takes and returns a Dictionary; `ok: false` with `error` means the call failed. They never change project sources. The only writes are caches in `res://.godot/studio_ai`, `write_schemas` and `get_texture_catalog` with `write`.

- Tools: `get_engine_capabilities`, `get_scene_schema`, `get_map_schema`, `get_prop_schema`, `get_schema` (name: scene, map, prop, material, environment, event_commands), `write_schemas` (folder, default `res://data/ai`), `get_asset_catalog`, `get_texture_catalog`, `validate_scene`, `validate_map`, `validate_prop`.
- Through MCP: the project addon `addons/studio_ai` registers them with Godot AI (the editor must be open).
- Command line: `godot --headless --path <project> -s res://runtime/tools/ai/studio_cli.gd -- <tool> [key=value ...] [--out=<file>]`; `list_tools` lists them. Exit 0 done, 1 failed, 2 validation errors.
- Schemas come from the `default_*()` functions, `StudioScene3D::get_number_ranges()` (the limits `normalize()` applies) and the Event Manager's tables (`StudioEventsPage::get_command_schema()`). Enums, units and renderer needs are listed in `studio_ai_schema.cpp`; prop and material limits there repeat `StudioPropBuilder`'s clamps.
- Asset catalog: props, unwrapped models and (with `include_nodes` or `type=glb_node`) every node inside them. Models are read from the glTF JSON, never instantiated. `approximate` marks skinned, quantized or renamed nodes. Thumbnails aren't made yet. `limit` is 100 by default, 500 at most.
- Validation: the Problem Checker's findings for that file, plus (3D areas) unknown fields, transforms, markers, asset import state, spawn and exit placement, floating, sunken and coincident objects, and light counts. Heuristic findings are warnings. Path reachability isn't checked. 2D areas get the Problem Checker's checks only.
- Tests: `.\tools\studio_ai_test.ps1 -Project "<game project>"` runs the smoke test and `runtime/tests/ai_test.gd` on a scratch copy.
- Exporting a game: exclude `addons/studio_ai/*` and `runtime/tools/ai/*` in the export preset.

Import and capture (1B):
- `import_assets` / `refresh_assets {paths, force}` import only the listed files (and a glTF's own textures and buffers), verify each against the importer's checksum, and drop only their catalog entries. In the editor it is a job that reimports one file per tick (each file still blocks while it imports). Without the editor it runs Godot's `--import`, which rescans the project; don't do that while the editor has the project open.
- `render_camera_marker` / `render_all_camera_angles` start `runtime/tools/ai/render_area.gd` in a windowed off-screen process and write images, `contact_sheet.png` and `diagnostics.json` under `res://.tmp/review/<area>/`. A missing, unimported or stale referenced asset refuses the render (`STALE_ASSETS`). Headless, blank and unreadable images fail. UI and the screen overlay are not captured.
- `get_job_status` / `cancel_job {job_id}` follow a job. `runtime/tools/render_snapshot.gd` is a wrapper over `runtime/tools/ai/capture.gd`.
- `get_asset_catalog` re-hashes unchanged files only with `verify_checksums: true`.

Inspection, preview and reload (1C; how to use them: AI_GUIDE.md):
- `inspect_scene_3d` builds the area with `StudioScene3D::build()` and answers support, visible, region, sightline, walkable and floor queries with the builder's own bounds and walk solids. Boxes, not meshes; frustums are 16:9. 50 items a page, 200 at most.
- `preview_event` `backend: "game"` runs `runtime/tools/ai/preview_run.gd`: the real runner off-screen at a fixed 60 fps, started like a loaded save, without the area's triggers. `user://` is redirected to a temporary folder through `APPDATA` / `LOCALAPPDATA` / `XDG_DATA_HOME`, checked by the child before anything runs, and removed when the job ends. `backend: "studio"` drives a hidden `StudioEventPreviewer` (trace only). `parity_gaps` comes from `StudioEventPreviewer::is_previewed_command()`: keep it beside `_exec()`.
- `reload_scene_live` calls `StudioScene3DEditor::reload_live()`. `safe` refuses over unsaved edits (`CONFLICT`); `take_disk` puts the editor's version on the undo stack; `keep_mine` keeps it. Selection (by ID) and the view camera stay. Nothing polls.
- Saving a scene or map that changed on disk since it was opened or saved asks: Overwrite, Reload from Disk or Cancel. Save All reports it as not saved.
- Prop files are no longer hashed by the catalog; `verify_checksums` reads them again. Models and textures are still checked.
- Tests: `ai_inspect_test.gd`, `ai_preview_test.gd` and `ai_reload_test.gd` (in the headless editor, through a throwaway plugin) are part of `tools/studio_ai_test.ps1`.

### Procedural part shapes (Phase 3A)

A prop part's `shape` may also be `frame`, `tube`, `elbow`, `arch`, `stairs` or `railing`, and a `box` may be beveled. Settings live in an optional `shape_params` object that only holds values differing from the default; a part without any keeps the JSON it had. C++ is `StudioPropShapes` (`studio_prop_shapes.*`), the twin is `runtime/core/prop_shapes.gd`.

Every shape fills its part's `scale` box, centred on the part's origin, with +Z at the back, so pivots, gizmos and floor snap work as for the six older shapes. Sizes in `shape_params` are metres and don't scale with the gizmo.

| Shape | `scale` | Parameters: default (limits) |
|---|---|---|
| `box` | size | `bevel` 0 (0..10), `bevel_segments` 1 (1..4) |
| `frame` | outer width, height, depth | `border` 0.1 (0.005..10), `sill` true, `panel` 0 (0..10) |
| `tube` | diameter, length, diameter (z is forced to x) | `wall` 0.05 (0.005..10), `sides` 16 (6..32), `collision` solid / shell |
| `elbow` | footprint x, pipe diameter, footprint z | `wall` 0.05, `bend_deg` 90 (15..180), `sides` 16 (6..24), `segments` 8 (4..24), `collision` solid / shell |
| `arch` | width, height, depth | `thickness` 0.2 (0.005..10), `rise` 0 (0..100), `segments` 16 (4..32) |
| `stairs` | width, rise, run toward +Z | `steps` 8 (1..64), `style` solid / open, `collision` auto / ramp / steps |
| `railing` | length, height, post depth | `post_spacing` 1.0 (0.1..100), `rails` 2 (1..6), `rail_size` 0.06, `baluster_spacing` 0.15 (0..10, 0 = none), `baluster_size` 0.025 |

Rules:

- **Bevel:** used as `min(bevel, smallest side / 2 - 0.001)` when the mesh is built; the file keeps what was typed. Under 0.0005 m the box is the ordinary box. One segment is a flat chamfer; 2..4 are rows on each face's half of a round, smooth across the round with flat faces kept flat. The six face slots stay (each face takes half of every adjoining edge). Collision is the plain box.
- **Frame:** the border is used as `min(border, 0.45 x min(width, height))`. `panel` is the thickness of a back panel, flush with the back face (+Z), clamped to the depth; 0 leaves it open. `sill: false` leaves the bottom open (a doorway).
- **Tube:** outer radius = scale x / 2. A wall at least as thick as the radius gives a solid rod. `solid` collision is one cylinder; `shell` is at most 12 wall pieces, so the bore is open.
- **Elbow:** pipe radius = `min(y / 2, x / 3, z / 3)`. The centerline is an arc of an ellipse in the XZ plane: it starts at the -Z face heading +Z and turns toward +X by `bend_deg`. Its two radii are solved (fixed iteration) so the swept pipe's outline touches all four sides of the x-z footprint at any bend. `solid` collision is at most 8 pieces; `shell` at most 4 slices x 4 walls = 16. A very small footprint with a thick pipe can pinch the inside of the bend.
- **Arch:** a half ellipse, width x `rise` (0 = half the width, clamped to the height), of the given thickness (at most 0.9 x the smaller of half-width and rise). Whenever height > rise it stands on two solid piers reaching the bottom; otherwise it is the curve alone. Collision: the piers and at most 8 curve pieces.
- **Stairs:** `open` is treads (up to 5 cm thick) between two sloped side stringers. `collision`: `auto` is a ramp up to 45 degrees and steps above; an explicit `ramp` or `steps` is always honoured. A ramp is one wedge under the whole flight. Steps collide as boxes to the floor (`solid`) or as the treads (`open`). The player climbs at most 0.45 m per step and slopes up to 50 degrees.
- **Railing:** posts at both ends, then evenly so no span exceeds `post_spacing` (at most 31 spans); rails between posts, the top one flush with the top; at most 128 balusters. Collision is one box of the whole `scale`.
- **Walking:** an opening needs to be wider than 0.5 m and taller than 1.6 m.
- New shapes have no face slots; materials, linked presets and triplanar apply to the whole part. New meshes carry tangents and UVs in metres.
- Studio builds before Phase 3A read a new shape as a box, and saving there drops it.

### Extruded paths (Phase 3B)

A part with `"shape": "path"` sweeps a 2D profile along Bezier control points. It uses the same `shape_params`, C++ and GDScript twins and cache as the shapes above, with these differences:

- **Scale and pivot:** `points` are metres from the part's origin and `scale` multiplies them (and their handles). The profile doesn't scale, so a molding keeps its thickness. The part's box is what's swept, possibly off-centre; pivot, floor snap, gizmo, picking and Surface Snap use it.
- **Parameters:** `points` (2..64 of `{"p", "in", "out"}`, handles relative to `p`, each coordinate -500..500; always stored), `profile` circle / rect / l_molding / custom, `profile_size` [0.1, 0.1] (0.005..10), `profile_sides` 8 (3..16, circle), `profile_points` (3..16 x,y in -0.5..0.5 of `profile_size`), `flip_profile` false, `sample_length` 0.2 (0.02..5), `closed` false (needs 3 points), `caps` true, `collision` pieces / none.
- **Profiles:** x is sideways (+Z on a path heading +X), y is up. `circle` uses the width as its diameter. `l_molding` is a floor leg and a back leg, each a quarter of the smaller side. A custom outline that crosses itself or has under 3 corners is drawn as `rect`.
- **Sampling:** each span by `Curve3D.sample`, about one sample per `sample_length`; a straight span of an open path is one segment. At most 256 samples (the spacing is stretched). Points under 1 mm apart are dropped.
- **Frames:** carried from segment to segment by the smallest rotation (rotation-minimizing, no Frenet flips); a loop's leftover twist is spread along its length. Corners get one mitred ring, stretched at most 3x.
- **UVs:** U is metres along the path, V metres around the profile; caps are planar. Triplanar works as for any part.
- **Collision:** convex hulls between rings along runs that follow the path within 1 cm, at most 32 (two per run for `l_molding`). A concave custom outline collides as its convex hull. `none` still picks in the editor.
- **Mirror:** negates the points' x and toggles `flip_profile`, so asymmetric profiles mirror truly.
- **Editing (Prop Maker, also "Edit Parts..."):** Edit Points, then click a point or handle and drag it with the Move gizmo; Insert, Delete (or the Delete key), Smooth, Corner; "Closed" closes the loop; all undoable.
- Studio builds before Phase 3B read a path as a box, and saving there drops its points.

### Decals (Phase 3B)

A Scene3D object of `"kind": "decal_3d"`: a box (`size`, 0.01..500) that projects textures along its local -Y onto what's inside it. Rotate it 90 degrees for a wall. Inspector: the Decal section of the lighting panel.

| Key | Default | Limits |
|---|---|---|
| `albedo_path`, `normal_path`, `orm_path`, `emission_path` | "" | `res://` textures |
| `emission_energy` | 1 | 0..16 |
| `modulate` | "#ffffffff" | RGBA |
| `albedo_mix` | 1 | 0..1 |
| `normal_fade` | 0 | 0..0.999 |
| `upper_fade`, `lower_fade` | 0.3 | 0..8 |
| `distance_fade` | enabled false, begin 40, length 10 | 0..4096 |
| `cull_mask` | 1048575 | 20 layer bits |

- A missing albedo file shows magenta; other missing maps are left out. The validator reports both.
- No collision, support or sightline, and no part in automatic walk limits. `opacity` is 0 so builds before 3B draw nothing for it.
- **Sprites:** decals skip cutouts, characters, blob shadows and balloons (render layer 20, Phase 5) unless the decal has `"affect_sprites": true`. The mask used is `cull_mask & ~524288`; the saved `cull_mask` is never rewritten.
- **Renderer:** nothing is drawn with Compatibility (`RENDERER_UNSUPPORTED`). Texture filtering follows the project-wide decal filter setting, not the material settings.

## Map traversal (Phase 6A)

Every key is optional and absent means off. Loading, normalizing and saving never add them; only New 3D Map sets `ground_snap` and `walk_slide`.

| Where | Key | Meaning |
|---|---|---|
| area | `ground_snap` (bool) | NPCs on entry, scripted moves and crowd passersby follow surfaces |
| `npc`, `crowd_zone_3d` | `ground_snap` (bool) | overrides the area |
| area | `walk_slide` (bool) | free movement slides along angled walls |
| area | `camera_bounds` `{"min": [x, z], "max": [x, z]}` | the followed player point is clamped to it |
| `player_spawn` | `facing` (`down`, `up`, `left`, `right`) | starting direction |
| exit `trigger_3d` | `arrival_facing` (same values) | direction on arriving through its `door_id` |

- **walk_slide:** a substep tries straight, then up to 3 projections along the blocking wall (stopping under 2 mm or when the motion turns back), then X, then Z. Side movement never slides.
- **ground_snap:** feet move in substeps of 0.1 m and take the ground within the 0.45 m step; where there is none, the move's own height is used. A scripted move walks on X / Z and replaces the target's height with the ground on arrival; a move with no X / Z distance is the straight 3D move. Idle characters are not re-probed. Moving platforms do not carry anyone.
- **camera_bounds:** corners in any order; an axis with no width holds the camera at that value; a malformed block is ignored. Only the player follow is limited: Camera Focus on another character is not.
- **Shared code:** `StudioScene3D::walk_substep`, `walk_slide_motion`, `ground_walk`, `ground_step`, `clamp_camera_point` and their twins in `core/scene3d_builder.gd`.
- **Editor (Walk View menu, all off by default):** walkable / blocked cells, triggers with door links (red: no such door), walk bounds, camera bounds, facing arrows. New items are placed on the surface under the pointer, else at `floor_height`.
- **Reachability** (`studio_walk_check.cpp`, editor only): a flood fill from the Player Spawn on a 0.25 to 0.5 m grid, at most 62,500 columns and 90,000 nodes, over a window of 125 x 125 m around the spawn; levels closer than 0.2 m in one column are one. NPCs, locked doors, conditions and moving props are ignored, and narrow gaps can be missed, so results are warnings. A partial check reports nothing as unreachable.
- **Validator codes:** `DOOR_TARGET_MISSING` (error), `INVALID_CAMERA_BOUNDS` (error), `DOOR_DUPLICATE_ID`, `DOOR_ARRIVAL_BLOCKED`, `EXIT_UNREACHABLE`, `NPC_UNREACHABLE` (NPCs with an event), `SPAWN_ENCLOSED` (under 2 m2, or 1.5 m in side movement), `NPC_OFF_GROUND`, `WALK_BOUNDS_SUSPECT`, `CAMERA_BOUNDS_DEGENERATE`, `INVALID_FACING`, `INVALID_TYPE`.
- **inspect_scene_3d queries:** `walk_path` (`from`, `moves`, optional `slide`), `ground_walk` (`from`, `to`), `camera_point` (`position`).

## Terrain: `terrain_3d` (Phase 6B)

Heightfield patches, built by `studio_terrain.{h,cpp}` and its twin `runtime/core/terrain_builder.gd`.

| Key | Default | Limits |
|---|---|---|
| `position` | `[0,0,0]` | centre of the patch; heights are added to `position.y` |
| `size` | `[16,16]` | `[X, Z]` m, up to 1000, each cell at least 0.25 m |
| `cells` | `[32,32]` | `[X, Z]`, 1-128 each |
| `heights` | 1089 zeros | `(X+1)*(Z+1)` numbers, rounded to 0.001, -500 to 500; `heights[j*(X+1)+i]`, rows along +Z |
| `material` | grass green, roughness 0.95, triplanar | same as props |
| `uv_scale` | `1.0` | 0.001-1000, multiplies the material's UV scale |
| `has_collision` | `true` | |
| `cast_shadow` | `true` | |

- Never rotated or scaled.
- Each cell splits from (i, j) to (i+1, j+1) into (p00,p10,p11) and (p00,p11,p01), clockwise seen from above (Godot front face), normals +Y. Meshes are 32x32-cell chunks.
- Where a collidable patch is, it is the ground: the area floor (`floor_height`) is cut away under it, so valleys can go below the floor. Patches with `has_collision: false` cut nothing.
- Overlapping collidable patches: the higher surface is the ground (`TERRAIN_OVERLAP` warns).
- Faces up to 50 degrees are walkable; steeper ones block.
- Sculpting (3D Scene editor, terrain selected): Raise, Lower, Smooth, Flatten; radius and strength; Shift swaps Raise/Lower; Ctrl+click samples the flatten height. One drag is one undo. Chunks update during the drag; collision, scatter, shadows and god rays rebuild on release and on undo/redo.
- Validator codes: `INVALID_TERRAIN`, `TERRAIN_HEIGHTS_LENGTH`, `TERRAIN_HEIGHTS_VALUE` (errors); `TERRAIN_CLAMPED`, `TERRAIN_HEIGHT_RANGE`, `TERRAIN_STEEP`, `TERRAIN_DENSE`, `TERRAIN_OVERLAP`, `TERRAIN_TRANSFORM_IGNORED` (warnings).
- `inspect_scene_3d`: a `terrain` digest per patch; queries `terrain_height` and `terrain_brush` (a dry run, nothing is changed).

Known limits:

- The camera can clip into hills.
- Sprite bases can sink slightly into steep slopes.
- Crowd walkers and triggers don't follow terrain.
- Do not save scenes containing `terrain_3d` in `rm-studio` or `kimya-studio` until Phase 6B is merged there.

## Interchange (Phase 7A)

Moving 3D areas and props between projects and builds. C++: `studio_interchange.{h,cpp}`; GDScript twin and package tool: `runtime/tools/interchange.gd`.

### `studio_requires`

An optional array on a 3D scene, map or prop file. It is written on save only when the file uses a listed feature, sorted and without duplicates, and removed when there is none. Names a build doesn't know are kept. The canonical list:

| Name | Used when the file has |
|---|---|
| `decal_3d` | a `decal_3d` object |
| `foliage` | a part or object material with `foliage.enabled` |
| `geometry_shapes` | a `frame`, `tube`, `elbow`, `arch`, `stairs` or `railing` part, or a bevelled `box` |
| `path_shape` | a `path` part |
| `reflection_probe` | a `reflection_probe` object |
| `scatter_3d` | a `scatter_3d` object |
| `sprite3d` | a `sprite_2d`, `npc` or `player_spawn` object with a Phase 5 sprite key |
| `terrain_3d` | a `terrain_3d` object |
| `wind` | `environment.wind.enabled` |

- A scene names only what is written in it, including inline props. A referenced prop file carries its own list.
- Not counted: `sprite3d` blocks in `characters.json` and foliage that comes only from a linked material preset.
- A prop file gets the list when the Studio writes it; a scene when the 3D editor saves it, or a rename, duplicate, folder or door change rewrites it.
- Only builds from Phase 7A on check the list. Older builds keep the key but can't warn.

### Unknown keys and values

Unknown keys survive load and save at the top level of areas and props, on objects (including unknown `kind`s), in `environment` and its blocks, and on prop lights, parts, materials and foliage blocks. Not kept: unknown keys inside a part's `shape_params`.

Unknown or out-of-range values are rewritten:

| Where | Rewrite |
|---|---|
| area | `world` becomes `3d`; `schema_version` below 2 becomes 2 (higher is kept) |
| area | unknown `movement` -> `side`, `sprite_sheet` -> `auto`, `weather_preset` -> `none`; non-numeric `walk_speed`, `floor_height`, `weather_intensity` -> defaults |
| `environment` | unknown `tonemap_mode` -> `linear`; numbers clamped to their ranges; a non-dictionary `fog`, `sky`, `glow`, `ssao` or `ssil` is replaced |
| lights | unknown `type` -> `omni`; shadow bias clamped to 0-10 |
| objects | an empty `id` is assigned; an unknown `kind` gains the sprite defaults and draws as a sprite |
| folders | entries that aren't dictionaries are dropped; a `folder_id` naming no folder is removed |
| props | unknown `shape` -> `box`, `pivot_preset` -> `bottom_center`, `collision_mode` -> `auto`; numbers clamped; round shapes force `scale.z = scale.x` |
| materials | unknown `transparency` or `cull_mode` -> `auto`; numbers clamped |

### Packages

`runtime/tools/interchange.gd` zips scenes, maps or props with what they use (`ZIPPacker`):

```
godot --headless --path <project> -s res://runtime/tools/interchange.gd -- export --out=<file.zip> res://scenes/a.json
godot --headless --path <project> -s res://runtime/tools/interchange.gd -- import --zip=<file.zip> [--apply] [--force] [--allow-protected]
```

`manifest.json` (files are stored as `files/<path without res://>`):

```json
{"package_version": 1, "roots": ["res://scenes/a.json"], "studio_requires": [],
 "files": [{"path": "res://...", "sha256": "...", "bytes": 0}], "missing": []}
```

- **Followed:** `res://` strings, `prop_id`, `event_id`, `dialogue_id`, dialogue titles, `character_id`, NPC `pool`, material presets, glTF buffers and images, Godot resource dependencies, `.import` sidecars.
- **Not followed:** `target_scene` / `target_id` (other areas), and database files other than characters, NPC presets and material presets.
- `data/characters.json` and `data/npc_presets.json` travel whole; an existing different file is kept, so add the records by hand.
- **Import** checks every size and SHA-256 first and writes nothing if one is wrong. It only previews unless `--apply`; a different existing file needs `--force`. Paths with `..`, drive letters, backslashes, colons or Windows aliases are rejected. `project.godot`, `override.cfg`, `export_presets.cfg`, `runtime/`, `addons/`, `.godot/`, `.git/` and script files also need `--allow-protected`.
- **Pixel art:** texture filtering comes from the JSON material, compression and mipmaps from the `.import` sidecar. The tool warns when an image has none, and never puts a sidecar on a different image that was kept.
- Godot resources (`.tres`, `.tscn`) can carry scripts: import only packages you trust. After importing, open the editor so the new files are imported.

### Validator codes

`validate_scene`, `validate_map` and `validate_prop` add three warnings: `UNSUPPORTED_FEATURE`, `INVALID_REQUIRES`, `ABSOLUTE_PATH` (drive letter, UNC, `file://`, `/home/`, `/Users/`). 3D areas and props only.

## Prerendered video (Phase 7B)

**Render Video...** (Events tab) and the `render_event_video` tool play a saved event in the real game runner (`runtime/tools/ai/video_run.gd`, sandboxed `user://`, `--fixed-fps`) and save PNG frames; `ffmpeg`, if installed, makes an `.ogv`. No sound, no transparency. Nothing is copied into `res://cutscenes`.

### The event's `render` block

Every key is optional; tool arguments override it.

| Key | Default | Bounds |
|---|---|---|
| `area` | the event's `preview_scene` | a 3D scene or map |
| `fps` | 12 | 10-60 |
| `resolution` | `[1920, 1080]` | both even, 320-1920 by 180-1080 |
| `start_command` | 0 | a command index |
| `end_command` | -1 (to the end) | -1 or at least `start_command` |
| `max_seconds` | 120 | 1-300 |
| `include_ui` | true | |
| `seed` | 1 | |
| `dialogue_seconds` | 2.5 | 0.1-30 |
| `choices` | `[]` (first option) | option numbers from 0, in order |

The event always runs from its first command, so a range shows the same frames as the full video. Frames are numbered from `frame_00000.png`.

### Tool

`render_event_video`: `event` (required), the keys above, `output_dir` (default `res://.tmp/video/<event>`; under `res://.tmp/` or an absolute folder outside the project), `dry_run`. Returns a `vid_` job for `get_job_status` / `cancel_job`. Codes: `UNKNOWN_EVENT`, `INVALID_EVENT`, `INVALID_RENDER`, `UNKNOWN_AREA`, `NOT_3D`, `BAD_RANGE`, `BAD_ARGUMENTS`, `UNSUPPORTED_COMMAND`, `INSUFFICIENT_DISK`, `STALE_ASSETS`, `NO_VIDEO_SCRIPT`, `WRITE_FAILED`, `BUSY`, `SPAWN_FAILED`; from the job: `FOLDER_NOT_EMPTY`, `CAPTURE_FAILED`, `ENCODE_FAILED`, `NO_FRAMES`, `STALLED`, `TIMEOUT`, `PROCESS_EXITED`. Warnings: `WALL_CLOCK`, `CHANGE_AREA`, `UNKNOWN_FIELD`, `TRUNCATED`, `FFMPEG_MISSING`.

- **Unsupported:** `cutscene`, `minigame`, `save_screen`, `title_screen`, also inside common events.
- **Disk:** refused unless free space on the target drive covers 1.2 x (`max_seconds` x `fps` x width x height x 3 x 0.75) plus 1 GB.
- **One render at a time** (`res://.tmp/video/render.lock`). Cancel keeps the frames written so far.
- **Folder:** `video_meta.json` marks it; a new render replaces only the tool's own files.
- **`video_meta.json`:** `schema_version`, `event`, `area`, `fps`, `resolution`, `frame_count`, `first_simulated_frame`, `last_simulated_frame`, `start_command`, `end_command`, `seed`, `dialogue_seconds`, `include_ui`, `complete`, `truncated`, `video`, `ffmpeg_command`.
- **Encoding:** `ffmpeg -framerate <fps> -start_number 0 -i frame_%05d.png -fps_mode cfr -c:v libtheora -q:v 7 -g:v 64 -pix_fmt yuv420p -an`, to `<event>.ogv.part`, renamed on success. Without ffmpeg the command is in `encode_command.txt`.
- **Determinism:** foliage wind is set from the frame number; `wait` counts seconds. Anything a game add-on animates from the wall clock can differ between renders.
