# Godot Studio — Step Log

## 2026-11-25

### Baseline status
- Repository: `C:\godot-studio`, branch `main`.
- Baseline commit: `9af998e` "Unmodified Godot 4.7.2-stable baseline" (2026-11-25 03:22). It contains no build output (`bin/`, `*.obj`).
- Spec commit: `8af5507` "Add Studio Spec v0.1". It adds `STUDIO_SPEC.md` at the repository root.
- `.gitignore` already ignores `bin`/`bin/`, `*.obj`, and `.sconsign*.dblite`.
- An editor binary already exists from an earlier build: `bin/godot.windows.editor.x86_64.exe`, built 2026-11-25 12:57. It was built before the Studio tab work began.

### Current milestone: baseline build + Studio tab
- [x] Baseline committed.
- [x] Studio tab drafted. These changes are uncommitted:
  - `editor/plugins/studio_editor_plugin.h` / `.cpp` (new): a main-screen `EditorPlugin` named "Studio" that shows a centered "Godot Studio" label.
  - `editor/editor_node.cpp`: includes the header and registers the plugin after the Asset Store tab.
- [x] Include fix in `editor/plugins/studio_editor_plugin.cpp`: added `#include "scene/gui/box_container.h"`. `EditorMainScreen::get_control()` returns `VBoxContainer *`, but `editor_main_screen.h:39` only forward-declares `VBoxContainer`, so calling `add_child()` on it needs the full definition. I audited the rest of the includes and every other class used already has its full definition included:
  - `EditorPlugin`: `editor/plugins/editor_plugin.h` (in the header).
  - `Label`: `scene/gui/label.h`. The header forward-declares it, which is enough because it only stores a pointer.
  - `Control`, `SIZE_EXPAND_FILL` and the alignment enums: `scene/gui/control.h`, pulled in by both `label.h` and `editor_plugin.h`.
  - `EditorNode`: `editor/editor_node.h`.
  - `EditorMainScreen`: `editor/editor_main_screen.h`. `editor_node.h:85` only forward-declares it.
  - `TTRC`: `core/string/ustring.h`. `GDCLASS` and `memnew` come from core through `editor_plugin.h`.
- [x] Rebuilt the editor with the Studio tab. `bin/godot.windows.editor.x86_64.exe` was built at 14:28, after the include fix at 14:15. Earlier, Claude's run of `scons platform=windows target=editor` had stopped during configuration because the AccessKit and D3D12 SDK dependencies were missing. The user did the successful build outside this session.
- [x] Studio tab reported working by the user. This session didn't launch the editor to check it.
- [x] Committed in `b829222` "Stage 1: Add working Studio main-screen tab".

**Stage 1 complete.**

### Next milestone: Stage 2A, a 7-tab Shika Studio shell
- [x] Code applied (not built or committed yet) in `editor/plugins/studio_editor_plugin.h` and `.cpp`:
  - Top navigation bar: a `TabBar` with Story, Maps, Database, Characters, Assets, Cutscenes and Play. Each tab switches to its own placeholder `Label` page. Only page 0 (Story) is visible at launch: `TabBar` makes its first tab current (`tab_bar.cpp:1424-1428`), and the constructor calls `_nav_tab_changed(get_current_tab())`.
  - "Godot Advanced" toggle on the right side of the bar. When it's off (the default), entering Studio hides the side docks using the editor's distraction-free mode (`EditorNode::set_distraction_free_mode()`, which calls `EditorDockManager::set_docks_visible()`). The bottom panel always stays visible. The previous distraction-free state is restored when you leave Studio, and the button stays in sync through `distraction_free_mode_changed`.
  - Headers in the `.h`: forward declarations for `Button`, `Control`, `TabBar` and `VBoxContainer`. Headers in the `.cpp`: `box_container.h`, `button.h`, `control.h`, `label.h`, `tab_bar.h` and `scene_string_names.h`.
- [x] Added `#include "core/object/callable_mp.h"` to `studio_editor_plugin.cpp`, because the file uses `callable_mp`. The include asked for was `core/object/callable_method_pointer.h`, but that file doesn't exist in 4.7.2: the macro is defined in `core/object/callable_mp.h:216`.
- [x] Checked that the Stage 1 `Label *label` member, its `class Label;` forward declaration, and the `label->set_visible()` call are gone from both files (grep finds no matches). `make_visible()` only shows or hides `main_vbox`, which the constructor always creates, so clicking the Studio tab can't hit a null `label`.
- [x] Built the editor: `bin/godot.windows.editor.x86_64.exe` at 14:47:07, after the last source edit at 14:45:41. The user ran the build outside this session.
- [x] Tested by the user: the 7 tabs switch pages, and the "Godot Advanced" toggle hides and shows the side docks. This session didn't launch the editor itself.
- [ ] Still unconfirmed: whether restarting the editor while on the Studio tab keeps the docks hidden in other screens. Check this during Stage 2B.
- [x] Committed in `ab9c784` "Stage 2A: Add 7-tab Studio workspace and dock toggle".

**Stage 2A complete and tested.**

### Next milestone: Stage 2B, installment folder scaffold and readable data schemas
- Goal, from `STUDIO_SPEC.md`: each installment is its own game project made from one template, story data is stored as readable text files, entries have readable IDs (for example `rm_ch01_scene_dorm_room`), and the database has Characters, Quests, Items, Music and Flags tabs.
- [x] Code applied (not built or committed yet) in `editor/plugins/studio_editor_plugin.h` and `.cpp`:
  - **Installment status bar** below the 7-tab bar. If `res://data/studio_project.json` is valid, it shows `Installment: <id> | <title> | Chapter <n>`. If the file is missing, it shows an ID box (default `rm`) and an "Initialize Installment" button; Enter in the box also initializes. If the file exists but can't be read, it shows an error and no button, so a broken file is never overwritten. The bar refreshes when the Studio tab opens, after initializing, and when the Assets tab is selected.
  - **Initialize Installment** checks the ID first: lowercase letters, digits and `_`, not starting with a digit. It then creates `res://backgrounds`, `characters`, `dialogue`, `music`, `cutscenes`, `scenes` and `data` with `DirAccess::make_dir_recursive_absolute()`.
  - **Starter JSON files** in `res://data/`: `characters.json` (empty `characters` list plus `_comment` and `_example`), `flags.json` (empty `flags` dictionary plus `_comment` and `_example`), and `studio_project.json` (`installment_id`, `title` = the ID in uppercase, `current_chapter: 1`, `schema_version: 1`). Each file is written only if missing, as tab-indented JSON in insertion order. `studio_project.json` is written last, so a failed run can be retried safely. The FileSystem dock is rescanned afterwards. JSON has no comments, so `_`-prefixed keys hold the notes, and Studio will ignore keys starting with `_`.
  - **Assets tab**: lists the 7 folders, each marked found or missing, and has an "Open Project Folder" button. It uses `OS::shell_show_in_file_manager()` instead of `shell_open`, because on Windows that fixes slashes and quotes the path before calling `explorer.exe`, as Godot's FileSystem dock does. The user confirmed this choice.
  - **Headers** in the `.cpp`: `core/config/project_settings.h`, `core/io/dir_access.h`, `core/io/file_access.h`, `core/io/json.h`, `core/os/os.h`, `editor/file_system/editor_file_system.h`, `editor/themes/editor_scale.h` and `scene/gui/line_edit.h` are new; the Stage 2A headers are kept. The `.h` forward-declares `Button`, `Control`, `Label`, `LineEdit`, `TabBar` and `VBoxContainer`.
- [x] Built the editor: `bin/godot.windows.editor.x86_64.exe` at 14:58:05, after the last source edit at 14:56:28. The user ran the build outside this session.
- [x] Tested by the user. This session didn't launch the editor or inspect the generated files itself.
- [x] Committed in `2332c15` "Stage 2B: Add installment folder scaffold and starter JSON schemas".

**Stage 2B complete and tested.**

### Next milestone: Stage 3A, Characters tab and sprite-sheet setup
- Goal, from `STUDIO_SPEC.md` ("Characters and sprites"): sprite sheet import with frame size, rows, columns, animation names and a preview of each animation; import by naming rule (for example `nova_walk_48x48_4f.png`) with a preview to confirm; portrait sheet selection for dialogue; left-facing sprites either mirrored or drawn separately, per character. Entries are saved to `res://data/characters.json`.
- [x] Resolved in `STUDIO_SPEC.md` ("Character data decisions (resolved 2026-11-25)"): the frame grid is configurable Columns x Rows with the frame size calculated (832x512 at 13x4 gives 64x128 px); portraits use a separate MZ-style 4x2 sheet of 144x144 px cells mapped to expression names; IDs follow `<installment>_char_<name>` with files `res://characters/<name>_sprites.png`, `_portraits.png` and optionally `_rpg.png`; and an optional `rpg_sprite_sheet` field is empty by default. These four items were removed from the spec's Open list, and the naming item there now covers only scenes and non-character assets. The MUST line "Naming-rule import (for example `nova_walk_48x48_4f.png`)" was reworded to the `<name>_sprites.png` / `<name>_portraits.png` rule with configurable Columns and Rows.
- Still carried over from Stage 2A: whether restarting the editor while on the Studio tab keeps the docks hidden in other screens.
- [x] Code applied (not built or committed yet):
  - **New `editor/plugins/studio_characters_page.h` / `.cpp`** with `StudioCharactersPage`, which inherits `HBoxContainer`; its full header, `scene/gui/box_container.h`, is included in the `.h`. It replaces the Characters placeholder and reads and writes `res://data/characters.json`.
  - **Left column:** the character list, "+ New Character", "Save Characters" (marked "(unsaved)" while there are edits), and a status line.
  - **Middle column:** Character ID, Display Name, Story Sprite Sheet with Browse (an `EditorFileDialog` limited to `res://` and `*.png`), Columns, Rows, Default FPS, Left-Facing ("Mirror right-facing frames" or "Drawn separately", saved as `flip_left`), the calculated frame size, and an Animations list with fields for name, row, start frame, frame count and fps.
  - **Right column:** a live preview (a `Timer` moves an `AtlasTexture` region at the animation's fps, shown with nearest filtering, and with an optional left-facing mirror), the Portrait Sheet with Browse, and a 4x2 grid of slot thumbnails, each with an expression name (saved as an `expressions` name-to-slot map).
  - **Safety:** an unreadable file disables New and Save, so it can never be overwritten. A save keeps top-level and per-character keys Studio doesn't know about. Invalid or duplicate IDs block saving, while IDs off the naming rule only add a status reminder. The page reloads from disk each time it's shown unless there are unsaved edits.
  - **`studio_editor_plugin.h` / `.cpp`:** includes `editor/plugins/studio_characters_page.h`, creates the page for `PAGE_CHARACTERS`, passes the active installment ID (the prefix for new character IDs), and updates the Stage 2B `characters.json` `_example` to the full record.
- [x] Built the editor: `bin/godot.windows.editor.x86_64.exe` at 15:14:04, after the last source edit at 15:12:11. Both `studio_characters_page` and `studio_editor_plugin` were compiled at 15:13. The user ran the build outside this session.
- [x] Tested by the user. This session didn't launch the editor or inspect saved files itself.
- [x] Committed in `2d27341` "Stage 3A: Add Characters tab and live sprite-sheet editor". The commit includes the new `studio_characters_page.h` and `.cpp` (both explicitly staged), the plugin changes, and `STUDIO_SPEC.md`.
- Known limits: unsaved edits are lost when the editor closes, with no prompt; there's no undo or redo on this page yet (the spec requires it everywhere); only imported PNGs preview; and each slot holds one expression name.

**Stage 3A complete and tested.**

### Stage 3A.5: Characters preview, full-sheet grid and manual frame pick
- [x] Code applied (not built or committed yet) in `editor/plugins/studio_characters_page.h` / `.cpp`, plus one line in `studio_editor_plugin.cpp`:
  - **Preview row:** an `HBoxContainer` with the animated single-frame preview (192 px, alongside its "Preview facing left" option and status) next to a full-sheet `TextureRect`.
  - **Overlay:** a transparent `Control` anchored over the sheet, with its `draw` and `gui_input` signals connected to page methods. It draws a Columns x Rows grid (white lines at 30% opacity), fills every cell the selected animation uses in translucent blue, and draws a 2 px gold border on the cell playing now. The preview calls `queue_redraw()` on every timer tick and every change. The grid repeats `TextureRect`'s keep-aspect-centered math and uses the same integer frame size as the preview, so the two line up. The overlay uses `MOUSE_FILTER_PASS`, so the mouse wheel still scrolls the column.
  - **Picked frames:** each animation has an optional `frames` list of cell indices (`row * columns + col`), `[]` by default. Loading fills it in and keeps only whole numbers of 0 or more. New animations, the new-character `idle`, and the Stage 2B starter `_example` include `"frames": []`. When the list isn't empty, those cells play in order, Row, Start Frame and Frame Count become read-only (`SpinBox::set_editable(false)`), and the animation list shows "N picked frames". Without frames, animations play from Row, Start Frame and Frame Count as before.
  - **"Manual Frame Pick" checkbox** (a page setting, not saved): when ticked, left-click on a grid cell adds it, right-click removes the last frame, and the cursor becomes a pointing hand. **"Clear Frames"** empties the list and turns the three fields back on. The label reads `Frames: [0, 1, 2, 1]`, or that none are picked. A picked cell that falls outside the grid after the grid changes shows a message in the preview.
  - **Headers checked in this 4.7.2 tree:** `core/input/input_event.h` (`InputEventMouseButton`, `MouseButton` from `input_enums.h`), `core/math/math_funcs.h` (`Math::floor`), and `scene/gui/control.h`. Also checked: `CanvasItem::draw_rect` and `draw_line`, `SpinBox::set_editable`, `Control::accept_event`, `Vector::has`, and `SceneStringName(draw)` / `SceneStringName(gui_input)`.
- [x] Built the editor: `bin/godot.windows.editor.x86_64.exe` at 15:41:04, after the last source edit at 15:39:40. Both `.obj` files were compiled at 15:40:57. The user ran the build outside this session.
- [x] Tested by the user. This session didn't launch the editor itself.
- [x] Committed in `5493bd3` "Stage 3A: Add Characters tab, full-sheet visualizer, and manual frame picker". The commit includes the explicitly staged `studio_characters_page.h` and `.cpp`.
- Not done: the optional spec line documenting `frames` under "Character data decisions" (waiting for the user's OK); undo and redo for picks.

**Stage 3A complete and tested, including the sheet visualizer and manual frame picker:** commits `2d27341` and `5493bd3`.

### Stage 3B-1, Story tab: sidescroller scene and layer builder
Stage 3B is split in two: 3B-1 builds scenes and layers, and 3B-2 adds the dialogue editor.
- Goal, from `STUDIO_SPEC.md` "Story and scenes":
  - image layers with parallax presets and per-layer overrides
  - spawn points, exits (door, screen edge, locked with a message) and trigger zones
  - depth lanes with per-scene scale and darkening
  - "in front" objects and cut-out layers
  - safe-area and floor guides
  - markers with a side list and a live position readout
  - fade-to-black transitions by default, with a choice per exit
  - music carry-over between scenes
- [x] Decided and recorded in `STUDIO_SPEC.md` under "Scene format decisions (resolved 2026-11-25)":
  - IDs follow `<installment>_ch<NN>_scene_<slug>`, and each scene is tab-indented JSON at `res://scenes/<scene_id>.json` with the 13 top-level fields.
  - Sub-fields, all approved by the user: bottom-center positions; `mood` as a preset plus `{enabled, amount}` per effect; layer fields; cast `facing`; exit and trigger `width`/`height`; exit `transition_video`.
  - Same day: the `frames` bullet was added under "Character data decisions", and the Open naming item now covers non-character assets only.
- [x] Code applied (not built or committed yet):
  - **New `editor/plugins/studio_story_page.h` / `.cpp`** with `StudioStoryPage`, which inherits `HBoxContainer`; its full header, `scene/gui/box_container.h`, is included in the `.h`. The `.cpp` includes `core/object/callable_mp.h`.
  - **Left column:** the list of `res://scenes/*.json`, "+ New Scene" (`<installment>_ch01_scene_01` or the next free number, with a `start` spawn), "Save Scene" (marked "(unsaved)" while there are edits), and a status line. Switching scenes or starting a new one with unsaved edits asks "Discard them?". A scene that can't be read or has the wrong shape is never opened, so it can't be overwritten.
  - **Center column:** a 16:9 `AspectRatioContainer` preview of one 1920x1080 screen. It draws back layers, placed-cast boxes, then front layers (each at `-camera_x * parallax_x`, with its opacity), a dashed Walkable Floor line, and color-coded exits, triggers and spawns with labels, plus a white outline on the selected item. A camera slider appears when `width` is over 1920. A `Cursor: (X, Y)` readout follows the mouse, and left-click places the selected item of the active tab.
  - **Right column (scrolls):** Scene & Audio (ID, Title, Chapter 1-99, Width 1920-15360, Floor Y 0-1080, Music with Browse for `*.ogg, *.mp3, *.wav` in `res://music`). Parallax Layers (list, + Layer, Remove, Up, Down; Name, Texture with Browse for `*.png` in `res://backgrounds`, Parallax X/Y 0-2, Opacity 0-1, In Front of Player). Mood & Shaders (presets Neutral, Warm Evening, Sterile White and Cold Blizzard fill all six effects, each with a toggle and a 0-1 `HSlider`). Cast, Spawns, Exits and Triggers tabs, each with a list, + Add and Remove, and fields built from a per-kind field table.
  - **Saving:** blocks an invalid scene ID, an ID that matches another existing file, and invalid or repeated spawn, exit or trigger IDs. An ID off the naming pattern only adds a reminder. A changed ID saves as a new file and keeps the old one. Keys Studio doesn't know about are kept.
  - **`studio_editor_plugin.h` / `.cpp`:** includes `editor/plugins/studio_story_page.h`, creates the page for `PAGE_STORY`, and passes it the active installment ID.
- [x] Built, tested and committed together with Stage 3B-1.5 (see below).
- Not in this stage: a live preview of mood effects, the safe-area guide, depth lanes, markers, cut-out layers, click-to-select on the preview, placed characters drawn as sprites, problem checks for exit targets, and undo and redo.
- Still open from earlier: undo and redo on Studio pages (the spec includes scene dragging), a save prompt when the editor closes with unsaved edits, and the Stage 2A restart check.

### Stage 3B-1.5: layer position and scale
- [x] Code applied (not built or committed yet) in `editor/plugins/studio_story_page.h` / `.cpp`, and documented in `STUDIO_SPEC.md` (the `layers` bullet under "Scene format decisions"):
  - **New layer fields:** `offset_x` (-4096 to 15360, default 0), `offset_y` (-2160 to 2160, default 0), and `scale` (0.05-10.0, default 1.0). Stage 3B-1 scene files load with these defaults through `_normalize_layer` and are written with them on the next save. New layers get them right after `texture`.
  - **Inspector:** X, Y and Scale SpinBoxes in Parallax Layers, using the existing `_layer_value_changed`.
  - **Drawing:** a new `_get_layer_rect()` places each layer at `(offset_x - camera_x * parallax_x, offset_y)` with size `texture size * scale`. Drawing, the outline, the full-screen check and click placement all use it. The selected layer gets a subtle white outline (60% opacity, 1 px) when it's smaller than the scene or its offset isn't (0, 0).
  - **"Click Canvas Moves" dropdown** under the preview: Active Entity Tab (the default, same as before) or Selected Layer. It's a page setting, not saved. In Selected Layer mode, a click sets the layer's bottom-center on that point (the top-left if no texture is loaded), and undoes parallax so the layer lands under the cursor when the camera is panned. A layer at (0, 0) that covers at least 1920x1080 is never moved by clicks; the status points to the X and Y fields.
  - No new headers. `Array::get(int)` was checked (`core/variant/array.h:106`).
- [x] Built: `studio_story_page.obj` and `studio_editor_plugin.obj` were compiled at 16:20:49-51, after the last source edit at 16:19:01. `scons platform=windows target=editor accesskit=no d3d12=no -j12`, run in this session, then linked `bin/godot.windows.editor.x86_64.exe` at 16:22:36 with no errors. It also printed a warning that the ANGLE driver dependencies aren't installed; that doesn't affect the build.
- [x] Tested by the user. This session didn't launch the editor or inspect scene files itself.
- [x] Committed in `fb4c659` "Stage 3B-1: Add Story sidescroller scene builder with layer positioning and scaling". The commit includes the explicitly staged new `studio_story_page.h` and `.cpp`, the plugin hookup, `STUDIO_SPEC.md` and `STEP_LOG.md`.

**Stage 3B-1 and 3B-1.5 complete and tested.**

### Stage 3B-2, Story tab: MZ-style script dialogue editor and live preview
- Goal, from "Dialogue":
  - a script-style text editor with autocomplete and live preview
  - tags for speed, wait, pause, expression and per-character voice (for example `[Happy]`)
  - a speaker name box and a portrait chosen from the character's 4x2 MZ portrait sheet (Stage 3A `expressions`)
  - named switches and plain-word conditions using `flags.json`
  - choices that run commands and set switches
  - per-scene and per-line notes that are never exported
  - export and import of all dialogue as text for proofreading
- [x] Decided and recorded in `STUDIO_SPEC.md` under "Dialogue format decisions (resolved 2026-11-25)":
  - IDs follow `<installment>_ch<NN>_dlg_<slug>`, and each dialogue is tab-indented JSON at `res://dialogue/<dialogue_id>.json` with `schema_version`, `id`, `title`, `scene_id`, `lock_movement` (default true), `notes` and `script` (an array of lines).
  - Script syntax: `Speaker [Expression]: text` with `[WAITn]`, `[TEXT_SPEED1..3]`, `[UNSKIPPABLE]`, `[SFX: ...]` and `[CAMERA: ...]`; the commands `@set`, `@if`, `@endif` and `@choice "Label" -> set <flag> = true|false`; and `#` notes, which are never exported.
  - Triggers link to dialogue through their existing `dialogue_id`. The editor lives inside the Story tab behind a Scene Builder | Dialogue Script toggle.
- [x] Code applied (not built or committed yet):
  - **New `editor/plugins/studio_dialogue_editor.h` / `.cpp`** with `StudioDialogueEditor`, which inherits `HBoxContainer`. The `.h` includes `scene/gui/box_container.h` and `scene/resources/atlas_texture.h`, the latter for its `Ref<AtlasTexture>` member.
  - **Left column:** the list of `res://dialogue/*.json`; "+ New Dialogue" (the next free `<installment>_ch01_dlg_NN`); "Save Dialogue" (marked "(unsaved)" while there are edits); "Export .txt" and "Import .txt" through an `EditorFileDialog` (`*.txt`, starting in the dialogue folder; the file holds exactly the script lines, so a round trip changes nothing); a status line; and "Notes in Script", which jumps to any `#` line. Switching, New, or Edit Dialogue with unsaved edits asks "Discard them?". A broken file, or one where `script` isn't a list of text lines, is never opened.
  - **Center column:** ID, Title, Scene ID, Lock Movement and Dialogue Notes fields; a wrapping tag bar with `[Happy]`, `[Sad]`, `[Confused]`, `[WAIT60]`, `[TEXT_SPEED1]`, `[TEXT_SPEED2]`, `[UNSKIPPABLE]`, `@set`, `@if`, `@endif`, `@choice` and `#` (commands and notes go on their own line); Character and Flag pickers fed from `characters.json` and `flags.json`; and the `TextEdit` script. The page compares the script text with the last loaded or saved copy, because in this tree `TextEdit::set_text` can report a change a frame later.
  - **Right column:** "Play / Restart" (flags start at their `flags.json` values) and "Next / Advance" (finishes the line unless it's `[UNSKIPPABLE]`, otherwise moves to the next). The MZ-style dialogue box uses a `PanelContainer` and `StyleBoxFlat`, with a 144x144 portrait slot from the speaker's 4x2 sheet that follows `[Expression]` tags, the speaker name, and typewriter text from a 60 fps `Timer` (`[TEXT_SPEED1..3]` shows one character every 3, 2 or 1 frames, and `[WAITn]` pauses n frames). Below it are clickable `@choice` buttons and a Preview Log of `@set` changes, choices, and warnings about unknown characters, expressions, flags and commands. SFX and camera tags are listed, not played.
  - **`studio_story_page.h` / `.cpp`:**
    - `StudioStoryPage` is now a `VBoxContainer`. It has a "Scene Builder | Dialogue Script" mode bar using a `ButtonGroup` (`scene/gui/base_button.h`), with the three Scene Builder columns moved unchanged into a `scene_builder` `HBoxContainer` and the dialogue editor beside it.
    - The Triggers tab has an "Edit Dialogue" button. When the trigger's `dialogue_id` is empty, it fills in `<installment>_ch<NN>_dlg_<trigger id>` and marks the scene unsaved. It then switches modes and calls `open_or_prepare(dialogue_id, _get_string(scene, "id"))`.
    - `set_installment_id()` forwards the ID to the dialogue editor before its early return.
- [x] Build fix: MSVC error C2445 in `studio_dialogue_editor.cpp` `_show_portrait()` (line 945). The `?:` expression mixed `Ref<Resource>` (from `ResourceLoader::load`) with `Ref<Texture2D>()`, which have no common type. It now declares `Ref<Texture2D> texture;` and assigns `ResourceLoader::load(...)` inside an `if`, using `Ref`'s cross-type `operator=` (`core/object/ref_counted.h:147`). I checked every other `?:` in the file: all have matching types on both sides (`String`, `Dictionary`, `int`, `Error`, `const char *`). The other Studio `ResourceLoader::load` calls (`studio_characters_page.cpp:86`, `studio_story_page.cpp:227`) are plain `return` statements and already compile.
- [x] Built, tested and committed together with Stage 3B-2.5 (see below).
- Not in this stage: autocomplete while typing, click-to-build conditions, exporting all dialogue at once, voice snippets, sound and camera playback, dialogue checks in the problem checker, and undo and redo beyond `TextEdit`'s own.
- Still open from earlier: undo and redo on Studio pages, a save prompt when the editor closes with unsaved edits, and the Stage 2A restart check.
- Resolved on 2026-11-25 (from Stage 2B): the character ID style and the `sprite_sheet` / `portrait_sheet` fields are settled in `STUDIO_SPEC.md` under "Character data decisions".

### Stage 3B-2.5: dialogue preview polish
- [x] Code applied (not built or committed yet) in `editor/plugins/studio_dialogue_editor.h` / `.cpp`, and documented in `STUDIO_SPEC.md` under "Dialogue format decisions":
  - **`[TEXT_SPEED1]` to `[TEXT_SPEED5]`:** 8, 4, 2 (the default), 1 frame per character, and 2 characters per frame (`SPEED_FRAMES` / `SPEED_CHARS` with a new `chars_per_tick`). Speed tags stay events at character positions. The tick now checks tags after every revealed character, including inside a 2-character burst, and a speed change resets the frame counter, so `Sora: [TEXT_SPEED1]Hey.[WAIT30] [TEXT_SPEED5] Hey` changes pace exactly at the tags. Existing `[TEXT_SPEED2]` and `[TEXT_SPEED3]` tags now play slower than before (4 and 2 frames, where they used to be 2 and 1).
  - **Section headers `@ Title`** (at-sign and space, so they never clash with `@set`, `@if`, `@endif` or `@choice`): author-only. A "Sections" list in the Preview column sits between the dialogue box and choices and the Preview Log. Clicking a section jumps the script cursor there and plays from the next line, with flags at their `flags.json` defaults, until the next `@ ` header or the end, then logs `End of section: <title>`. A false `@if` that runs past the next header also stops there. In a full Play / Restart, headers log `Section: <title>` and playback continues.
  - **New tags:**
    - `[AUTO]`: 30 frames after the line finishes, the preview moves on. Next skips the countdown, and it never picks a choice.
    - `[THOUGHT]`: the whole line is slanted through a `FontVariation` (`Transform2D(1, 0.2, 0, 1, 0, 0)`) and dimmed to blue-grey.
    - `[MUSIC: file]`, `[FADE_OUT]` and `[FADE_IN]`: recognized, so they're never treated as expressions, and logged when reached.
  - **Tag bar** order: `[Happy] [Sad] [Confused] [WAIT60] [TEXT_SPEED1] [TEXT_SPEED3] [TEXT_SPEED5] [UNSKIPPABLE] [AUTO] [THOUGHT] [MUSIC]` (inserts `[MUSIC: track.ogg]`), then `@ Header` (inserts `@ Section Title`), `@set`, `@if`, `@endif`, `@choice`, `#`.
  - **Headers:** `scene/resources/font.h` is now included in `studio_dialogue_editor.h` for the `Ref<FontVariation>` member. Also checked: `add_theme_font_override`, `remove_theme_font_override` and `remove_theme_color_override` (`control.h:801-810`).
- [x] Built: `studio_dialogue_editor.obj` and `studio_story_page.obj` were compiled at 17:14:46-47, after the last source edit at 17:11:11, and `bin/godot.windows.editor.x86_64.exe` was linked at 17:15:03. The user ran the build outside this session.
- [x] Tested by the user. This session didn't launch the editor or inspect dialogue files itself.
- [x] Committed in `477981f` "Stage 3B-2: Add MZ-style script dialogue editor, section headers, and live preview". The commit includes the explicitly staged new `studio_dialogue_editor.h` and `.cpp`, the Story page changes, `STUDIO_SPEC.md` and `STEP_LOG.md`.

**Stage 3B-2 and 3B-2.5 complete and tested.**

### Stage 3B-3: voice snippets and categorized tag bar
This stage was done before Stage 3C, which is still next.
- [x] Spec: `STUDIO_SPEC.md` documents the optional `voices` map (lowercase tag to `.ogg`/`.wav`/`.mp3` path in `res://characters/`) under "Character data decisions". Under "Dialogue format decisions" it documents the `:VoiceTag:` syntax (an identifier between colons, matched case-insensitively, so `10:30` stays text), and that `[Expression]` and `:VoiceTag:` run at their exact character position anywhere in a line.
- [x] Code applied (not built or committed yet):
  - **Characters tab** (`studio_characters_page.h` / `.cpp`):
    - `voices` is loaded with only valid lowercase tags and text paths kept, `{}` for older files, and saved. New characters get `"voices": {}`, and so does the starter `_example` in `studio_editor_plugin.cpp`.
    - A "Voice Snippets" section below the portrait grid: an `ItemList` showing `tag - filename`, + Voice / Remove / Play, Tag Name (renames in place only when the new name is valid and not a duplicate), and Audio File with Browse (the shared `EditorFileDialog` now sets its title and filter per target: `*.ogg, *.wav, *.mp3` in `res://characters`).
    - Play uses a child `AudioStreamPlayer`, `voice_preview_player`, which stops when you switch character or voice and when the page is hidden.
  - **Dialogue Script** (`studio_dialogue_editor.h` / `.cpp`):
    - `EVENT_VOICE` is parsed from `:Tag:` at its character position.
    - The line's text is parsed before the first face is shown, and tags at character 0 apply before the first frame, so `Sora: [Confused]Wait...` never flashes neutral.
    - Voices play on a child `AudioStreamPlayer`, `voice_player`: a case-insensitive lookup in the speaker's `voices`, then `ResourceLoader::load`, stopping any previous clip. The log shows `Line N: voice <tag> (<file>)`, or a warning for no speaker, no such voice, or a clip that can't load. It stops in `_clear_preview()`, `_end_preview()` and when hidden. Skipping a line with Next skips its remaining voice snippets, as it does `[WAIT]`s.
    - The flat tag buttons and two pickers are replaced by 7 `OptionButton` dropdowns in the `HFlowContainer`: Character..., Expression... (6 common faces plus every other name in `characters.json`, no duplicates ignoring case), Voice..., Timing & Style..., Stage & Audio..., Logic & Notes... and Flag.... Items carry their text and own-line setting as metadata; each dropdown resets to item 0 after inserting, and empty lists show a greyed-out "(none in ...)" item.
  - **Headers:** `scene/audio/audio_stream_player.h` (`AudioStreamPlayer`, line 41) and `servers/audio/audio_stream.h` (`AudioStream`, line 157), included in both `.cpp` files. Godot's own editor code includes `audio_stream.h` directly as well.
- [x] Built: `studio_characters_page.obj`, `studio_dialogue_editor.obj` and `studio_editor_plugin.obj` were compiled at 18:14:36-38, after the last source edit at 17:53:43, and `bin/godot.windows.editor.x86_64.exe` was linked at 18:14:46. The user ran the build outside this session.
- [x] Tested by the user. This session didn't launch the editor or play audio itself.
- [x] Committed in `f5170f8` "Stage 3B-3: Add per-character voice snippets, mid-line tags, and categorized dropdowns".

**Stage 3B-3 complete and tested.**

### Milestone summary: Characters and Dialogue Script complete and tested
- **Characters tab:** Stage 3A (`2d27341`), 3A.5 (`5493bd3`) and 3B-3 voice snippets (`f5170f8`): the character list, sprite-sheet grid and animations, full-sheet visualizer and manual frame picker, portrait slots and expressions, and voice snippets.
- **Story > Dialogue Script:** Stage 3B-2 and 3B-2.5 (`477981f`) and 3B-3 (`f5170f8`): the script editor, notes and sections, the live MZ preview with typewriter speeds, choices and flags, `:VoiceTag:` playback, and the 7 categorized dropdowns.
- **Story > Scene Builder** was finished earlier in Stage 3B-1 and 3B-1.5 (`fb4c659`).
- Still open across these pages: undo and redo, a save prompt when the editor closes with unsaved edits, autocomplete while typing, and the Stage 2A restart check.

### Next milestone (immediate): Stage 3C, Maps tab: 48 px top-down RPG map editor
- Goal, from `STUDIO_SPEC.md` "Exploration (RPG) mode":
  - tile maps with 48 px tiles, 50x50 by default and no hard limit
  - ground painted tile by tile; decoration and objects placed freely
  - layers for ground, decoration, objects and above-player, plus the ability to add more
  - tileset import with a tile-size prompt (MZ-format tilesets are a WANT)
  - painted collision per tile, and "walk behind" areas
  - quest markers on the map
  - RPG character sprites (3 frames per direction), linked through the character record's `rpg_sprite_sheet`
- Also from "Mode switching": RPG and sidescroller areas connect through doors and area changes, so maps need exits that can target story scenes (Stage 3B-1 exits use `target_scene` / `target_spawn`).
- To decide first:
  - the map file format and ID pattern (for example under `res://maps`, which Stage 2B doesn't create yet)
  - tileset storage and tile-size metadata
  - whether props have their own collision or only tiles do (open in the spec)
  - how map exits and spawns line up with scene exits and spawns
- Still open from earlier: undo and redo on Studio pages, a save prompt when the editor closes with unsaved edits, and the Stage 2A restart check.
- [x] Decided and recorded in `STUDIO_SPEC.md` under "Map format decisions (resolved 2026-11-25)":
  - IDs follow `<installment>_ch<NN>_map_<slug>`, and each map is tab-indented JSON at `res://maps/<map_id>.json` with the listed fields.
  - `ground` and `collision` grids are written one row per line, and tile indices count `row * columns + col`.
  - Cast, spawns, exits and triggers use tile units; props use pixels at their bottom-center.
  - Sub-fields, approved by the user: cast `facing`; props `id`, `texture`, `x`, `y`, `scale`, `above_player`; spawns `facing`; exits `width`, `height`, `target_type` (map or scene), `target_id`, `target_spawn`, `locked_message`, `transition`, `transition_video`; triggers `type`, `width`, `height`, `dialogue_id`, `once`.
  - Prop collision stays open.
- [x] Code applied (not built or committed yet):
  - **New `editor/plugins/studio_maps_page.h` / `.cpp`** with `StudioMapsPage`, which inherits `HBoxContainer`. The `.h` includes `scene/gui/box_container.h`, `core/object/callable_mp.h` (for the `Callable edit_dialogue_callback` member) and `scene/resources/texture.h`.
  - **Left column:** the list of `res://maps/*.json`, "+ New Map" (the next free `<installment>_ch01_map_NN`: 50x50 at 48 px with a `start` spawn), "Save Map" (marked "(unsaved)" while there are edits), a status line, and a scrollable Tileset Palette. The palette slices the tileset into `tile_size` cells; clicking one selects that tile index and switches on Paint Tile. Unsaved edits ask "Discard them?"; a broken file or one with the wrong shape is never opened.
  - **Center column:**
    - The tool bar has Paint Tile, Erase Tile, Toggle Collision (a drag applies the first cell's new state) and Place Entity (tile units, or pixels for props). A 50% / 100% / 150% zoom sits next to it.
    - The grid canvas sits in a `ScrollContainer` and draws only the visible cells, redrawing when either scroll bar moves or the view is resized. It draws ground tiles, props (below and above the player), cast, spawns, a red tint over blocked cells, exit and trigger zones, grid lines and the selection outline.
    - A `Tile (x, y) | Pixel (x, y)` readout follows the mouse.
  - **Right column:** Map Settings (ID, Title, Chapter, Width and Height 10-200, Tile Size 8-256, Tileset PNG Browse, Music Browse). Resizing keeps the cells that still fit; shrinking drops the rest. Cast / Props / Spawns / Exits / Triggers tabs work like the Story tab, and Props has a texture Browse.
  - **Edit Dialogue** on Triggers: fills an empty `dialogue_id` with `<installment>_ch<NN>_dlg_<trigger id>`, then calls the plugin's callback with `(dialogue_id, _get_string(map, "id"))`.
  - **Saving:** blocks invalid or clashing map IDs and invalid or repeated prop, spawn, exit or trigger IDs. The naming pattern is only a reminder. The grids are written one row per line, and unknown keys are kept. Save also creates `res://maps` if it's missing, so installments made before this stage work too.
  - **`studio_editor_plugin.h` / `.cpp`:**
    - Includes `editor/plugins/studio_maps_page.h`, creates the page for `PAGE_MAPS` and passes it the installment ID.
    - Adds `"res://maps"` to the installment folders, so Initialize creates it and the Assets tab lists it.
    - Adds `_edit_dialogue_from_map(const String &, const String &)`, which switches the Studio tab to `PAGE_STORY` and calls `story_page->edit_dialogue(...)`.
  - **`studio_story_page.h` / `.cpp`:** a new public `edit_dialogue(dialogue_id, owner_id)` that switches to Dialogue Script and opens or prepares that dialogue. `_edit_trigger_dialogue()` now uses it.
- [ ] Build the editor.
- [ ] Test on a scratch project:
  - New, Save and reopen a map, checking the compact grid rows in the JSON
  - the discard prompt
  - a tileset with 48 px tiles in the palette
  - paint, erase and collision with click-and-drag
  - zoom at 50/100/150%
  - scrolling a 200x200 map, which only redraws the visible cells
  - placing each entity kind, with props in pixels
  - resizing the map, and changing the tile size
  - the Cast picker
  - Edit Dialogue from a map trigger, which jumps to Story > Dialogue Script
  - a project initialized before this stage, where Save Map creates `res://maps`
  - a broken map file, which can't be overwritten
- [ ] Commit Stage 3C (stage `studio_maps_page.h` and `.cpp` explicitly).
- Not in this stage: decoration, objects and above-player tile layers and custom layers (only `ground` is painted; props marked above the player cover "walk behind"), MZ and autotile tilesets, quest markers, RPG sprites drawn on the map, checks that exit targets exist, and undo (including for resizing).

### Stage 3C.5: tile layers, map navigation, undo / redo, and RPG chibi sprites
- [x] Spec (`STUDIO_SPEC.md`):
  - "Map format decisions" now uses `layers`, an ordered array of `{name, visible, tiles}` tile layers from bottom to top. New maps have one `Ground` layer; layers can be added, reordered and hidden; older single-`ground` maps open as a `Ground` layer.
  - "Character data decisions" documents `rpg_sprite_sheet` (`res://characters/<name>_rpg.png`) with `rpg_columns` (default 3) and `rpg_rows` (default 4, MZ row order: down, left, right, up).
- [x] Code applied (not built or committed yet):
  - **Maps tab** (`studio_maps_page.h` / `.cpp`):
    - **Layers on load:** `_normalize_map` builds `layers` and converts a legacy `ground` grid into one `Ground` layer (the status says so). It also rebuilds the map in spec key order.
    - **Tile Layers panel:** a list (bottom first, hidden layers marked), + Layer, Remove (disabled at one layer), Up / Down, Name and Visible. Painting and erasing work on the selected layer and refuse a hidden one. The canvas draws all visible layers bottom to top. Saving writes each layer's `tiles` one row per line.
    - **Navigation:** Space + left-drag pans with any tool. Ctrl + wheel zooms 25 / 50 / 75 / 100 / 150 / 200% around the cursor, and the Zoom dropdown has the same steps.
    - **Undo / redo:** up to 30 snapshots of `{layers, collision, width, height}`. One step per brush stroke (recorded only when the stroke changes something), plus layer add / remove / reorder / show-hide and map resizes. There are Undo / Redo buttons, and Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z work when the canvas has focus (it takes focus when clicked).
    - **Cast sprites:** placed cast are drawn with frame 0 of their facing's row (down, left, right, up) from `rpg_sprite_sheet`, standing on the tile's bottom-center, or as the colored box if there's no sheet. `_load_characters()` runs every time the Maps tab is shown, followed by a canvas redraw, so sheets edited on the Characters tab appear straight away, even with unsaved map edits.
    - **New headers:** `core/input/input.h` and `core/templates/hash_map.h`.
  - **Characters tab** (`studio_characters_page.h` / `.cpp`): an "RPG Chibi Sprite Sheet" section below the sidescroller sheet settings, with an RPG Sheet box and Browse (`*.png` in `res://characters`), Columns (default 3), Rows (default 4), a frame-size line and Down / Left / Right / Up frame-0 previews. `rpg_columns` and `rpg_rows` are loaded with defaults and saved.
  - **`studio_editor_plugin.cpp`:** the starter `_example` gains `rpg_columns: 3` and `rpg_rows: 4`.
- [ ] Build the editor.
- [ ] Test:
  - a legacy single-`ground` map opens as `Ground` and saves as `layers`
  - add, remove, reorder, rename and hide layers; painting a hidden layer is refused; the JSON has compact rows per layer
  - Space + drag panning, and Ctrl + wheel zoom keeping the cursor point
  - undo / redo of strokes, collision, layer changes and a shrink, with both the buttons and Ctrl+Z / Ctrl+Y
  - RPG sheet preview on the Characters tab; placed cast show the facing row on the map, and edits appear after switching back to Maps
- [ ] Commit Stage 3C and 3C.5 together (stage `studio_maps_page.h` and `.cpp` explicitly).
- Not in this stage: undo for entity edits, settings other than size, and layer renames; animated cast on the map.
