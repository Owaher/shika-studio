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

### Stage 3C, Maps tab: 48 px top-down RPG map editor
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
- [x] Built, tested and committed together with Stage 3C.5 (see below).
- Not in this stage: decoration, objects and above-player tile layers and custom layers (only `ground` was painted; props marked above the player cover "walk behind"), MZ and autotile tilesets, quest markers, RPG sprites drawn on the map, checks that exit targets exist, and undo (including for resizing). Stage 3C.5 then added multiple tile layers, RPG sprites on the map, and undo for tiles, collision, layers and resizing.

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
- [x] Built: `studio_maps_page.obj`, `studio_characters_page.obj` and `studio_editor_plugin.obj` were compiled at 19:54:24-26, after the last source edit at 19:53:23; `studio_story_page.obj` at 19:22:12, after its last edit at 19:19:32. `bin/godot.windows.editor.x86_64.exe` was linked at 19:54:42. The user ran the build outside this session.
- [x] Tested by the user. This session didn't launch the editor or inspect map files itself.
- [x] Committed in `3bb95cb` "Stage 3C: Add top-down RPG map editor, multi-layer tiles, undo/redo, and RPG sprites". The commit includes the explicitly staged new `studio_maps_page.h` and `.cpp`, the Characters, Story page and plugin changes, `STUDIO_SPEC.md` and `STEP_LOG.md`.
- Not in this stage: undo for entity edits, settings other than size, and layer renames; animated cast on the map.

**Stage 3C and 3C.5 complete and tested.**

### Next milestone: Stage 3D, Play tab: playable sidescroller and RPG runtime with live dialogue and scene/map transitions
- Goal, from `STUDIO_SPEC.md`:
  - **Playtest:** a Play button that starts from the current scene; "Start from here with these flags" test presets (chapter, flags, items, location); jumping to any story state.
  - **Sidescroller runtime:** render scene layers with parallax and opacity, walk the player along `floor_y`, and use spawns, exits (door, screen edge, locked with a message; fade or video transition) and triggers (tripwire, interact, on_enter) that start dialogue.
  - **RPG runtime:** render map tile layers, smooth free movement in four directions with per-tile collision, props above the player for "walk behind", RPG sprites by facing, and map exits to maps or scenes.
  - **Live dialogue:** the MZ-style box with portraits, typewriter speeds and tags, voice snippets, choices, `@set` / `@if` flags, and `lock_movement`.
  - **Mode switching:** keep the time of day and story flags, a short fade on camera cuts, and music that crossfades and resumes per mode; empty `music` keeps the previous track.
- To decide first:
  - where the runtime lives: a separate game project made from the installment template (per the spec's "one studio, many installments"), or a runtime scene that the Play tab launches inside the open project
  - the save and test-preset format (still open in the spec)
  - how shared code is organized so the editor preview and the game read the same JSON
  - the player character and controls (keyboard and mouse with rebinding, per the spec)
  - which parts come first; for example, scene playback with dialogue before RPG maps
- Still open from earlier: undo for entity edits and the other pages, a save prompt when the editor closes with unsaved edits, autocomplete while typing, and the Stage 2A restart check.
- [x] Decided and recorded in `STUDIO_SPEC.md` under "Play tab decisions (resolved 2026-11-25)":
  - The Play tab is an in-editor playtest that only reads `res://data/`, `res://scenes/`, `res://maps/` and `res://dialogue/`. The shipped game's runtime is separate and comes later.
  - It also records the start target, spawn, player and flag overrides; the sidescroller and top-down modes; trigger, exit and transition rules; and that `@set` changes last for the playtest.
- [x] Code applied (not built or committed yet):
  - **New `editor/plugins/studio_play_page.h` / `.cpp`** with `StudioPlayPage`, which inherits `HBoxContainer`, hooked into `PAGE_PLAY` in `studio_editor_plugin.h` / `.cpp`.
  - **Launch bar:**
    - Start Target (every scene and map), Spawn (`start` or the first), Player Character (defaults to `rm_char_nova` if it exists, else the first; a previous pick is kept), Play / Restart, Stop (Esc also stops), a debug-overlay toggle, Flag Overrides from `flags.json` with Reset, a status line and the Playtest Log.
    - The lists refresh when the tab is shown. Play reloads character data but keeps the launch choices.
  - **Runtime:**
    - Runs in `_process` only while playing. Keys are read while the 16:9 game view has focus; Play gives it focus and clicking it does too.
    - **Scenes:** 1920x1080 view, A/D or arrows, a camera that follows, layers placed as in the Scene Builder, story-sheet `walk` / `idle` animation (mirrored with `flip_left`, or `walk_left` / `idle_left`), and a mood stand-in.
    - **Maps:** 16x9-tile view, WASD or arrows with per-tile collision (feet box, one axis at a time), visible tile layers including legacy `ground`, props below and above the player, and the RPG sheet by facing (walk cycle 0-1-2-1, idle on the middle frame).
    - **Triggers:** `tripwire` on entry, `interact` with E / Enter / Space, `on_enter` on arrival, and `once` per playtest.
    - **Exits:** door and locked need E (locked shows its message); screen-edge by walking in. Area changes fade (video transitions fade too) to `target_spawn`.
    - **Music:** area music, where an empty value keeps the current track.
  - **Dialogue:**
    - Same rules as the Dialogue Script preview: `@set`, nested `@if`, `@choice`, every tag, `:VoiceTag:` on one voice channel, 144x144 portraits by expression, `[THOUGHT]`, `[AUTO]`, `[UNSKIPPABLE]`, and `[WAITn]` / `[TEXT_SPEED1..5]` at 60 fps.
    - Here `[MUSIC]` and `[SFX]` play, `[CAMERA: shake]` shakes the view, and `[FADE_OUT]` / `[FADE_IN]` fade the screen. `lock_movement` freezes the player.
    - Choices are full-width, word-wrapped buttons stacked in a `VBoxContainer`. The dialogue box grows upward (`GROW_DIRECTION_BEGIN`) so 3-4 long choices stay on screen. Choices can be picked with 1-9 or by clicking. A missing dialogue shows "(Missing dialogue: id)".
  - **Headers checked in this 4.7.2 tree:** `core/input/input.h`, `core/templates/hash_set.h`, `core/math/math_funcs.h` (`move_toward`, `fmod`), `Control::has_focus` / `set_offset` / `set_v_grow_direction`, `Button::set_autowrap_mode` / `set_text_alignment`, `CanvasItem::draw_set_transform`, `SceneStringName(focus_entered / focus_exited)`, the `Key` values used, and the negative-width flip in `renderer_canvas_cull.cpp:1585/1615`.
- [x] Build the editor.
- [x] Test:
  - play a scene and a map from each spawn, with and without flag overrides
  - sidescroller walking, layers, parallax, mood, and the `walk` / `idle` animations, including facing left
  - top-down movement against collision walls and the map edge, props walk-behind, and RPG facing rows
  - tripwire, interact and on_enter triggers, including `once`
  - door, screen-edge and locked exits between scenes and maps, landing on `target_spawn`
  - dialogue: portraits, voices, speeds, waits, auto, thought, choices with 1-9 and the mouse (including 3-4 long choices), `@set` carrying over, and lock_movement
  - Stop, Esc, and leaving the tab, which all stop the playtest and its audio
- [x] Commit Stage 3D (stage `studio_play_page.h` and `.cpp` explicitly).
- Not in this stage: test presets and jumping to a story state, save / load and menus, cutscene video, music crossfade, depth lanes, `walk_in_steps`, quest markers, real mood shaders, key rebinding, and sharing one dialogue player between the Play tab and the Dialogue Script preview (the logic is duplicated for now).

### Stage 3D.5: entity popups, character scale, camera framing and camera commands
- [x] Spec (`STUDIO_SPEC.md`):
  - Scene framing: `character_scale`, `camera_zoom`, `camera_offset_y`, plus a cast `scale`.
  - Map framing: `camera_zoom`, `camera_offset_x`, `camera_offset_y`.
  - Camera commands in "Dialogue format decisions": `shake`; `zoom <factor>` (a multiplier on the area's `camera_zoom`, where 1.0 is the base); `focus <who>` (`player`, a `character_id`, or a case-insensitive display name); `reset` (factor 1.0, focus on the player, base offsets).
- [x] Code applied (not built or committed yet):
  - **Entity lists** (`studio_story_page.*`, `studio_maps_page.*`):
    - Each list has one flat, full-width **Insert +** row button under it (inserts and selects); the + Add / Remove buttons are gone.
    - The inline property forms are gone. **Double-clicking** an entry (`item_activated`) opens a modal `AcceptDialog` showing that kind's fields. The per-kind field boxes now live inside the dialog, so the existing live-edit handlers are unchanged.
    - The popup has a **Delete** button (`add_button(..., "delete")` / `custom_action`), and **Delete** on a selected list entry also removes it.
    - **Edit Dialogue** sits at the top of the trigger popup and closes it before switching. On the Maps page, prop texture Browse uses its own `EditorFileDialog`, a child of the popup, because a second exclusive window can't open from the main window while the popup is open.
  - **Story page:**
    - Scene & Audio gains Character Scale (0.25-4), Camera Zoom (0.5-2.5) and Camera Offset Y (-1080 to 1080 px); the Cast popup gains Scale (0.25-4).
    - The field table gained a float type (min / max / default are now `double`).
    - Placed cast boxes draw at `96 x 192 x character_scale x cast.scale`, anchored bottom-center.
    - New scenes get the keys after `floor_y`, and older files load with the defaults.
  - **Maps page:** Map Settings gains Camera Zoom (0.5-2.5) and Camera Offset X / Y (pixels), placed in spec key order after `music`, with defaults for older files.
  - **Play tab** (`studio_play_page.*`):
    - **Framing:** each area sets `base_zoom` and the base offsets, and resets the zoom factor and focus, snapping the camera into place. The view is the base view / (`base_zoom x script_zoom`). The camera eases toward the focus (scenes center vertically at 540 + `camera_offset_y`; maps use focus + offset), staying inside the area.
    - **Character scale:** sidescroller players draw at `character_scale`, and placed cast at `character_scale x cast.scale`.
    - **`_apply_camera_command()`:** handles `shake`, `zoom <factor>` (0.25-4, eased; invalid numbers are logged), `focus <who>`, `reset`, and logs unknown commands. For `focus`, `_resolve_character()` matches an ID, a case-insensitive display name, or the `<name>` in `<installment>_char_<name>`; a character not placed in the area is logged and the focus is kept.
  - **Dialogue Script** (`studio_dialogue_editor.cpp`): Stage & Audio... adds `[CAMERA: zoom 1.3]`, `[CAMERA: focus player]` and `[CAMERA: reset]`. The preview checks camera commands and logs what they'd do, including whether a `focus` target is an ID or display name in `characters.json`.
  - **APIs checked:** `AcceptDialog::add_button` and `custom_action`, `ItemList` `item_activated`, `Key::KEY_DELETE`, `Vector2::lerp`, `Math::exp`, `Button::set_flat`.
- [x] Build the editor.
- [x] Test:
  - Insert +, double-click to edit, Delete in the popup, and the Delete key, on every kind in both Story and Maps
  - prop Browse from inside the popup, and Edit Dialogue from the trigger popup
  - character scale in the Scene Builder and in Play
  - camera zoom and offsets on scenes and maps
  - `[CAMERA: zoom 1.3]`, `zoom 1.0`, `focus rm_char_nova`, `focus Nova`, `focus player`, `reset` and `shake` in both modes
  - older scene and map files load with the defaults
- [x] Commit Stage 3D and 3D.5 (stage `studio_play_page.h` and `.cpp` explicitly).
- Not in this stage: a camera preview in the Scene Builder, cast drawn as sprites in the Scene Builder, and undo for entity deletes.

### Pre-Stage 4, Phase A: Dialogue Editor cleanup and the Event Manager
- [x] Spec (`STUDIO_SPEC.md`), covering all of pre-Stage 4 (Phases A and B):
  - The three-pillar workflow: the Scene Builder (Story and Maps tabs) places things, the Event Manager (Events tab) decides what happens, and the Dialogue Editor (Dialogue tab) holds what is said. The tab order is now Story, Maps, Events, Dialogue, Database, Characters, Assets, Cutscenes, Play, and `res://events` is an installment folder.
  - Scene format: `player_scale` replaces `character_scale` (it scales only the player; older files still load it), scenes gain `props`, a single `start` replaces `spawns`, and triggers use `event_id` with an **Edit Event** button (older `dialogue_id` triggers still play).
  - New "Universal doors" section: Door IDs (`<inst>_ch<NN>_door_<slug>`) are unique across every scene and map, `target_door` links them, and the Exit popup gets Target Area / Target Door and **Create Return Door**. Maps get the same `start`, door and `event_id` changes.
  - Dialogue format: conversations only, and the **Title is the ID**, saved as `res://dialogue/<slug>.json`. Renaming moves the file, and older `id` / `scene_id` keys are dropped on save. World-changing tags and `@set` / `@if` still run in older scripts but are no longer offered. Adds the Quick Access outline and the Dialogue Commands popup.
  - New "Event format decisions" section: event IDs `<inst>_ch<NN>_evt_<slug>`, a flat `commands` list with `if/else/end` and `choice/when/end` blocks, all 32 commands with their parameters, load repairs, the Event Contents list and the Dialogues & Text picker.
  - The Play tab section now covers running events, doors and mood blending.
  - New "Studio UI conventions" section: `HSlider` + `SpinBox` pairs, `HSplitContainer` + `PanelContainer` columns, delete confirmations, 30-step undo, and the Layers popup.
  - Two new Open items: where quest, item, minigame and mood IDs come from, and whether `lock_movement` still matters.
- [x] Code applied (not built or committed yet):
  - **New `editor/plugins/studio_events_page.h` / `.cpp`** with `StudioEventsPage`, which inherits `HBoxContainer`, for `PAGE_EVENTS`:
    - **Layout:** an `HSplitContainer` with two framed `PanelContainer`s. Left: the event list, + New Event, Save Event, Delete Event (asks first) and a status line. Right: Event ID, Title, Notes and Event Contents.
    - **Loading:** `_normalize_commands()` fills missing parameters, keeps a stray `else` / `when` / `end` as a comment, closes open blocks, and syncs each If's `has_else`. Unknown commands are kept and shown in grey. Repairs are listed in the status line and mark the event as edited.
    - **Event Contents:** a 2-column `Tree` in row-select mode, with a fold marker (▾ / ▸) and the indented `◆` rows. Rows alternate between two dark stripes and are colored by category. Every body, and the list itself, ends with an empty `◆` row. Folding a block hides its rows through `: End`.
    - **Editing:**
      - Double-clicking an empty `◆` row opens the Event Commands popup. Double-clicking a command row opens its editor; Else and When rows open their block's first row.
      - Insert adds above the selection. Delete asks first; a block is deleted with its contents, and an Else with its body.
      - Ctrl+Up / Ctrl+Down swap the selection with its neighbor in the same body.
      - Editing an If or Show Choices adds or removes Else / When rows, and refuses to drop a branch that still has commands.
    - **Event Commands popup:**
      - A 3 x 2 grid of framed, color-coded categories holding all 32 commands.
      - Stop Event, Open Save Screen and Return to Title insert directly.
      - The rest open a parameter popup built from the `PARAMS` table: an `HSlider` + `SpinBox` sharing one range, `OptionButton`, `CheckBox`, `ColorPickerButton`, a Pick... list for flags, characters and events, and Browse for paths. The Browse `EditorFileDialog` is a child of the popup.
    - **Dialogues & Text picker:**
      - A Title box that filters every dialogue Title, with read-only Notes / Outline and a scrollable Script view.
      - OK applies the title; **Open in Dialogue Editor** applies it and switches to the Dialogue tab.
      - A row whose title has no dialogue is marked as such.
    - A public `open_or_prepare(event_id)`, ready for Phase B's Edit Event.
  - **Dialogue tab** (`studio_dialogue_editor.h` / `.cpp`): now its own Studio tab (`PAGE_DIALOGUE`) instead of a Story mode.
    - **Title as ID:** the Dialogue ID and Scene ID fields are gone.
      - Saving needs a title that's unique ignoring case and a slug no other dialogue uses, and writes `res://dialogue/<slug>.json`.
      - After a rename it removes the old file and counts events that still name the old title.
      - Loading rebuilds the file in spec key order without `id` / `scene_id`.
    - **Shared static lookups:** `slugify_title()`, `list_dialogues()`, `find_dialogue_path()` (title first, then the old file-name ID) and `find_events_using()`.
    - **Dialogue Commands popup:** replaces the seven tag-bar dropdowns. Double-clicking blank space in the script (an empty line, past a line's end, or below the text) opens a folding list: Speaker, Expression, Voice, Timing & Style, Choices & Structure, Flag. Double-clicking a word still selects it.
    - **Quick Access** (left): a `Tree` with each `@` header and its `# Note:` lines nested under it, plus `(Top)` for notes before the first header. Clicking an entry moves the caret to that line and centers it, including a second click on the same entry.
    - **Play Section:** replaces the right-side Sections list and plays the section holding the caret.
    - **Notes:** now a multi-line "Notes / Outline" box.
    - **Legacy hint:** when an older script uses `@set`, `@if`, `[SFX]`, `[MUSIC]`, `[CAMERA]` or fades, the preview logs a one-time hint naming the matching event command.
  - **`studio_editor_plugin.h` / `.cpp`:**
    - Creates the Events and Dialogue pages, adds `res://events` to the installment folders, and forwards the installment ID.
    - `_open_dialogue(key)` serves Open in Dialogue Editor.
    - `_edit_dialogue_from_trigger(id, owner)` serves the Story and Maps trigger "Edit Dialogue" until Phase B.
  - **`studio_story_page.h` / `.cpp`:** the Scene Builder | Dialogue Script mode bar, the embedded dialogue editor and `_set_mode` are gone. Trigger "Edit Dialogue" uses `set_edit_dialogue_callback`, like Maps.
  - **`studio_maps_page.h`:** comment update only.
  - **`studio_play_page.cpp`:** `_start_dialogue` resolves dialogues with `StudioDialogueEditor::find_dialogue_path()`, so old `dialogue_id` triggers and title-named files both play.
  - **Checks in this session:** the patch applied cleanly, braces and parentheses balance in every changed file, every declared method is defined, and line endings stay CRLF.
  - **APIs checked in this 4.7.2 tree:**
    - `TextEdit::get_line_column_at_pos` returns `(-1, -1)` past the line end when not clamping
    - the `gui_input` signal runs before the control's own input handling
    - `Tree`: `item_mouse_selected`, `item_activated`, `set_allow_reselect`, `get_column_at_position`
    - `TreeItem`: `set_visible`, `set_custom_bg_color`, `set_metadata`
    - `Range::share`, `ColorPickerButton` (in `color_picker.h`), `DirAccess::remove_absolute`, `Window::popup_centered_clamped`
    - `Key::INSERT`, `KEY_DELETE`, `UP`, `DOWN`
- [x] Build the editor.
- [x] Test:
  - **Dialogue saving:**
    - a new dialogue saves as `<title_slug>.json`
    - renaming the title moves the file and removes the old one
    - a duplicate title or slug is refused
    - an old `rm_ch01_dlg_*` file opens and moves on save
  - **Dialogue Commands popup:** double-clicking an empty line or past a line's end opens the popup and inserts there; double-clicking a word selects it without a popup.
  - **Quick Access:** nesting and jumping, including clicking the same entry twice, and Play Section.
  - **Events:**
    - new, save, delete
    - insert every command
    - If with and without Else (turning Else off on a non-empty branch is refused)
    - Show Choices with 2-4 options, and removing an option
    - folding and unfolding, stripes after folding, Delete, Insert, and Ctrl+Up / Ctrl+Down across blocks
  - **Picker:** typing filters the list, the notes and script preview, and Open in Dialogue Editor for both an existing title and a new one.
  - **Triggers:** Story and Maps "Edit Dialogue" opens the Dialogue tab, and Play still runs old `dialogue_id` triggers.
- [x] Commit Phase A (stage `studio_events_page.h` and `.cpp` explicitly).
- **Not in this phase (Phase B):**
  - triggers using `event_id` with Edit Event
  - universal doors and `start`
  - the Layers popup and scene props
  - `player_scale`
  - the UI conventions on Story and Maps
  - Story undo / redo
  - running events in the Play tab
- Event Manager edits have no undo yet.

## Pre-Stage 4, Phase B (applied 2026-11-26, not built)

- [x] Spec: `STUDIO_SPEC.md` records Event Contents mouse-first editing, the 1 px line borders and `HSplitContainer` columns on every tab, Player Size, the single permanent Player block on the Spawns tab, door arrival priority, red Delete buttons with confirmation, and Props as an entity tab (the Layers popup holds layers only).
- [x] Code (patch applied to the working tree; 12 files, about +3,400 / -580):
  - **`studio_editor_plugin.h` / `.cpp`:**
    - `StudioUI`: `make_frame_style()`, `frame()`, `make_columns()`, `style_delete_button()`.
    - `StudioDoors`: `list_areas()`, `find_area_of_door()`, `find_door_conflicts()`, `add_door_to_file()`.
    - `StudioDoorPicker`: Target Area, Target Door and Create Return Door, shared by the Story and Maps Exit popups.
    - The trigger callback is now `_edit_event_from_trigger(event_id, legacy dialogue_id)`, and it shows the Events tab. `_is_area_unsaved(path)` makes Create Return Door refuse a file another tab is editing.
  - **`studio_events_page.h` / `.cpp`:**
    - A selection outline on the selected row.
    - Drag-and-drop reordering, where If and Show Choices blocks move whole and can't be dropped inside themselves.
    - A right-click menu with Duplicate, Cut, Paste and a red Delete that asks first.
    - `open_or_prepare(event_id, legacy_dialogue)` starts a new event with a Text command for an older trigger's dialogue.
  - **`studio_story_page.h` / `.cpp`:**
    - Player Size (`player_scale`, migrated from `character_scale`) and a Props tab.
    - The Spawns tab is the Player (`start`, migrated from `spawns`).
    - Exits use the door picker, and Door IDs must be unique across scenes and maps.
    - Triggers have `event_id` and an Edit Event button.
    - A Layers popup (Layers... button, or double-click the open scene).
    - Slider + SpinBox pairs, red confirmed deletes, and 30-step undo / redo (Ctrl+Z, Ctrl+Y, Ctrl+Shift+Z) with edits merged per field within one second.
    - Framed three-column split.
  - **`studio_maps_page.h` / `.cpp`:** the same Player block, door picker, Edit Event, Layers popup, sliders, confirmed deletes and frames. `write_map_file()` keeps grids one row per line. Undo still covers tiles and layers only.
  - **`studio_play_page.h` / `.cpp`:**
    - Runs `res://events` commands: dialogue, choice / when / end, bubble, flags, counters, quests, items, if / else / end, common events, wait, stop, the camera commands, mood and shader blends, fade, tint and flash, move, set_position, animation, emote, visibility, change_area, music, sfx and cutscene. Minigame, save screen and title screen are logged only.
    - Door arrival priority, with the arrival door inactive until the player steps out of it.
    - The launch bar's "Begin At" is the Player start or any door.
    - Player Size applies to the player only.
  - **`studio_dialogue_editor.cpp`, `studio_characters_page.cpp`:** framed columns in an `HSplitContainer`.
  - **Checks:** `git apply --check` was clean; braces, brackets and parentheses balance; declared methods match their definitions (the checker was verified with a planted error); no stale names remain; the engine APIs were checked in this tree.
  - **Line endings:** these files are LF (`.gitattributes` sets `eol=lf`). The Phase A note above saying CRLF was wrong.
- [x] Build the editor (first build covers Stage 3D, 3D.5, Phase A and Phase B).
- [x] Test:
  - **Events:** selection outline; dragging commands and whole blocks (and dropping a block on itself is refused); right-click Duplicate, Cut and Paste, including Paste into another event; Delete asks first.
  - **Frames and splits:** every tab shows the 1 px frames, and the splitters resize the columns.
  - **Story:**
    - an old scene with `character_scale` and several spawns migrates, and the status line says so
    - Player Size changes only the green Player marker
    - Props place and draw, behind and in front of the player
    - the Layers popup works, including Remove with confirmation and placing a layer by clicking while the popup is open
    - undo / redo after typing, dragging and placing
  - **Story and Maps:**
    - the Spawns tab has no Insert +, no Delete, and the Delete key does nothing on the Player
    - Exit Target Area and Target Door; a duplicate Door ID is refused on save
    - Create Return Door into a scene, into a map (rows stay one per line), and into the same area; it's refused while the other tab has unsaved edits
    - Edit Event with an empty `event_id`, and with an older `dialogue_id`
  - **Play:**
    - each command, if / else and choice branches, Esc picking a choice's cancel option
    - change_area, and arriving at a linked door versus the Player start
    - the arrival door doesn't fire again until stepped out of
    - older `dialogue_id` triggers still play
    - an on_enter trigger after a change_area runs once the current event ends
    - cutscene play and skip
- [x] Commit Phases A and B (stage the new files explicitly, including `studio_events_page.*` and `studio_play_page.*`; leave out `CLAUDE.md` and `.claude/`).

## Pre-Stage 4, Phase B fixes (applied 2026-11-26, not built)

- [x] Spec: `STUDIO_SPEC.md` records the Event Contents shortcuts (Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D, and Copy in the right-click menu), sidescroller zones counting by x only, and the single Save All (Ctrl+S) button with ` *` markers on tabs that have unsaved edits.
- [x] Code (patch applied to the working tree; 14 files, about +360 / -80):
  - **Sidescroller doors and triggers (`studio_play_page.cpp`):** the player only moves left and right, so its feet keep the y it started at. The zone test also checked that y against each zone's height. Starting at the Player start (on the floor) missed doors whose boxes end above the floor, while arriving from a map put the player at the door's own y. `_player_in_zone()` now checks only x in scenes; maps still use the tile box.
  - **Event Contents drag-and-drop (`studio_events_page.cpp`):** `Tree` resets its drop mode to 0 at every drag end, so setting `DROP_MODE_INBETWEEN` once in the constructor worked for one drag only. It's now set in `get_drag_data_fw()` on every drag. Also adds Copy to the right-click menu, and Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D on the selected row (whole If and Show Choices blocks included).
  - **Camera zoom creep (`studio_play_page.h` / `.cpp`):** the zoom code was fine. The autowrapped Playtest Log's minimum height grew with each line until the left column stretched the page. The 16:9 view then grew with it, which looked like zooming in. The left column now scrolls, and the log sits in a fixed-height scroll box that follows the newest line.
  - **Save All (`studio_editor_plugin.*` and the Story, Maps, Events, Dialogue and Characters tabs):**
    - The per-tab Save buttons are gone. Each `_save_*()` returns bool, and each tab has `save_if_dirty()`, `has_unsaved_changes()` and `set_dirty_callback()`.
    - The top bar has Save All with a one-line result (the full summary is its tooltip). Tabs with unsaved edits show ` *`.
    - Ctrl+S is caught in `main_vbox`'s `gui_input`. Save All stops and switches to the first tab whose save is refused.
- [x] Build the editor.
- [x] Test:
  - **Sidescroller start:** start Play in a scene and walk into a door, a tripwire and an interact trigger placed above the floor line; they should behave the same as when arriving from a map.
  - **Drag-and-drop:** drag rows and blocks many times in a row.
  - **Shortcuts:** Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D, including on blocks and pasting into another event.
  - **Zoom:** play a long dialogue; the view size and zoom should stay steady while the log fills.
  - **Save All:**
    - ` *` appears and clears on each tab
    - Ctrl+S works from a text field, a list and a canvas
    - a duplicate Door ID or an empty Title stops Save All on that tab
    - the summary shows several saved tabs
- [x] Commit Phases A and B with these fixes.

## Stage 3E complete (2026-11-26)

- [x] Stage 3E (Stage 3D Play tab, Stage 3D.5, Pre-Stage 4 Phases A and B, and the Phase B fixes) is built, tested and committed as `9f623be` ("Stage 3E: Complete Event Manager, Dialogue Editor, Universal Doors, UI polish, and unified Save All").
  - The Event Manager (Events tab), with mouse-first editing and clipboard shortcuts.
  - The Dialogue Editor (Dialogue tab), keyed by Title.
  - Universal doors with Target Area / Target Door and Create Return Door.
  - The single Player block, Player Size, Props and the Layers popup in Story and Maps.
  - Story undo / redo.
  - Running events in the Play tab, with door arrival priority.
  - 1 px framed panels with split columns on every tab.
  - The unified Save All (Ctrl+S) with ` *` tab markers.
- **Next: Stage 4**
  - [ ] Database tab: Characters, Quests, Items, Music, Flags (see STUDIO_SPEC.md, "Database").
  - [ ] Cutscenes tab: the .ogv cutscene list and player (see "Cutscenes and audio").
  - [ ] Save / Load slots: four manual slots and one automatic crash-recovery slot (see "Saves and menus").
  - [ ] Problem Checker: missing portrait, flag used but never set, unreachable scene, broken exit, broken reward, shown as a problem list (see "Studio").

## Stage 4A: Database and Cutscenes tabs (applied 2026-11-26, not built)

- [x] Spec: `STUDIO_SPEC.md` records:
  - Database decisions (Flags, Counters, Items, Quests, Mood Presets in `res://data`)
  - Event Manager database pickers
  - Story mood presets from the Database
  - Cutscene decisions (`res://data/cutscenes.json`, the preview, and real `.ogv` playback for `cutscene` commands and `video` door transitions)
  - The open question about where quest, item, flag, counter and mood IDs come from is resolved; only minigame IDs stay typed as text.
- [x] Code (patch applied to the working tree; 12 files including 4 new ones, about +2,170 / -80):
  - **`studio_database_page.h` / `.cpp` (new):**
    - Layout: registry list, entry list with Insert + and a red Delete that asks first, and the selected entry's fields.
    - Slider + SpinBox pairs; quest steps with + Step, Remove (asks first), Up and Down.
    - Built-in mood presets can be adjusted but not renamed or deleted.
    - Saving writes only the files that changed, refuses invalid or duplicate IDs, and keeps keys it doesn't edit.
    - `flags.json` keeps `flags` and `counters` as `{id: default}` maps, with a `descriptions` block beside them, so existing readers are unchanged.
    - Static readers: `list_ids()`, `list_quest_steps()`, `list_mood_presets()`, `find_mood_preset()`.
  - **`studio_cutscenes_page.h` / `.cpp` (new):**
    - Lists `res://cutscenes/*.ogv`; settings whose file is gone are kept and shown as missing.
    - Preview with Play / Pause, a seekable timeline and a time readout.
    - Title, Skippable and Volume, saved to `cutscenes.json`.
    - `find_cutscene()` gives the Play tab a video's settings.
  - **`studio_editor_plugin.*`:** the Database and Cutscenes tabs replace their placeholders and are part of Save All and the ` *` markers. The Database gets the installment ID.
  - **`studio_events_page.*`:**
    - New parameter types: counter, quest, quest step, item, mood preset and condition.
    - Pick... dropdowns come from the Database; free text still works.
    - If Condition's key follows its kind, and Update Quest's step follows the typed quest.
  - **`studio_story_page.*`:** the mood dropdown is rebuilt from the Database's built-in and custom presets when the tab is shown. A deleted preset is shown as missing and keeps its values.
  - **`studio_play_page.*`:**
    - Set Mood Preset uses Database presets.
    - Videos (cutscene commands and `video` door transitions) use their Cutscenes-tab volume and skippable setting; a door's video plays, then the area changes.
    - E / Enter / Space skips any skippable video.
    - Movement and zones pause while a video is on screen.
  - **Checks:** `git apply --check` was clean; brackets balance; declared and defined methods match; no stale names; LF line endings.
- [ ] Build the editor.
- [ ] Test:
  - **Database:**
    - each registry: insert, edit, delete with confirmation
    - quest steps: add, reorder, remove
    - built-in presets can't be renamed or deleted
    - an invalid or duplicate ID makes Save All stop on the Database tab
    - `flags.json` keeps `_comment` / `_example` and the Play tab still reads it
  - **Event pickers:** every listed popup, If Condition switching kind, Update Quest steps following the quest, typing an unknown ID.
  - **Story:** a custom preset appears in the dropdown and applies its values; a deleted preset shows as missing.
  - **Cutscenes:**
    - the list and missing entries
    - Play / Pause, scrubbing and the time readout
    - Title, Skippable and Volume save with Save All
    - the preview stops when leaving the tab
  - **Play:**
    - a cutscene command, with and without skipping
    - a `video` door transition, including one whose video is missing (it fades instead)
    - the volume setting
- [ ] Commit Stage 4A (stage the new `studio_database_page.*` and `studio_cutscenes_page.*` explicitly).
- **Next in Stage 4:** Save / Load slots, then the Problem Checker.

## Stage 4B: RPG Maker names, Characters rework, Save / Load, Test Presets and Problem Checker (applied 2026-11-26, not built)

- [x] Spec: `STUDIO_SPEC.md` records:
  - Switches / Variables naming (JSON keys unchanged)
  - the reworked Characters tab (no left-facing setting; Rows before Columns; `rpg_fps` / `rpg_animations`; `portrait_rows` / `portrait_columns`; Auto-Fill 4-Dir Walk)
  - scene props in the Play tab and the color-coded playtest log
  - Save / Load slots and Test Presets (Playtest decisions)
  - Problem Checker decisions
  - vertical splits and the Story canvas right-click menu (Studio UI conventions)
- [x] Code (applied to the working tree in three parts):
  - **Part 1 (polish and fixes):**
    - Switches / Variables labels in Events, Database, Dialogue and Play.
    - Scene props load and draw in the Play tab (they were only loaded for maps and never drawn in scenes).
    - Story canvas right-click: Copy, Paste Here (fresh IDs; pasted doors unlinked) and a red Delete that asks first, each one undo step.
    - `VSplitContainer`s on Story, Maps, Events, Dialogue, Cutscenes and Play.
    - The Play log is a color-coded, scrolling `RichTextLabel`; all 48 log lines were shortened and categorized.
  - **Part 2 (Characters):**
    - `studio_characters_page.*` rewritten: the roster with a red Delete; ID and Display Name over three tabs (Story Sprite, RPG Sprite, Portraits & Voices); preview with Play / Pause, Step Frame and 1x-3x over the clickable sheet.
    - One shared sprite editor with Rows before Columns, per-animation Loop, Manual Frame Pick, and Auto-Fill 4-Dir Walk.
    - Clickable portrait cells for naming expressions; voices with Remove (asks first).
    - The left-facing setting is removed everywhere.
    - Play maps use `rpg_animations` when they exist; sidescroller sprites always mirror when facing left.
    - Play and the Dialogue preview cut portraits by each character's own grid.
  - **Part 3 (Play and plugin):**
    - Save / Load popup with six slots in `user://saves/<installment>`, an overwrite confirmation and the `save_screen` command. Loading skips `on_enter` triggers.
    - Test Presets (`res://data/test_presets.json`) with New, Save as Preset, Delete, Launch and an editor; saved with Save All, and the Play tab shows ` *`.
    - `studio_problem_checker.*` (new): a Problems button with the count; errors and warnings; double-clicking jumps to the tab and item through `reveal()` on the Story, Maps, Events, Dialogue and Characters tabs.
  - **Checks:** `git apply --check` was clean for each part; brackets balance; declared and defined methods match; no stale names; LF line endings.
- [x] Build the editor.
- [x] Test:
  - **Names:** labels read Switches / Variables; existing events with `set_flag` / `set_counter` and If kind `flag` / `counter` still load and save unchanged.
  - **Play:**
    - scene props behind and in front of the player
    - log colors, and the log scrolling without resizing the page
    - vertical splits on each tab
  - **Story right-click:** Copy, Paste Here and Delete on Cast, Props, Doors and Triggers, then undo and redo each.
  - **Characters:**
    - an older record with `flip_left` loads, and the key is gone after Save All
    - Rows / Columns frame math
    - Loop off in the preview
    - Manual Frame Pick and Clear Frames
    - Auto-Fill on a 3 x 4 sheet, then walking on a map in all four directions
    - portrait cell naming, with a 2 x 4 and a custom grid shown in Play and the Dialogue preview
    - voice Remove asks first
  - **Save / Load:**
    - save is refused during a dialogue, cutscene and event
    - saving over a slot asks first
    - Load restores the area, position, switches, items, mood and music without `on_enter`
    - Open Save Screen from an event resumes the event after closing
  - **Test Presets:**
    - New / Save as Preset / Delete / Launch
    - door and Player start
    - switches, variables and items applied
    - ` *` and Save All, including a preset without a name
  - **Problems:**
    - a broken `target_door`, a duplicate Door ID, a missing event, a missing dialogue Title, an out-of-place `end`, an unknown expression and a missing image each show up
    - double-click jumps to each tab
    - Rescan
- [x] Commit Stage 4B (stage the new `studio_problem_checker.*` explicitly; leave out `CLAUDE.md` and `.claude/`).

## Stage 4B fixes: mirror pivot and Rows / Columns labels (applied 2026-11-26, not built)

- [x] **Sidescroller mirror pivot (`studio_play_page.cpp`):**
  - Cause: `RendererCanvasCull::canvas_item_add_texture_rect_region()` handles a negative width by flipping the image and negating the width, but keeps the rect's position. `_draw_character()` also moved the position right by one frame width before negating, so left-facing sprites drew at `[x + w / 2, x + 3w / 2]` and jumped one frame width when turning around.
  - Fix: only the width is negated now, so left and right both cover `[x - w / 2, x + w / 2]`.
  - The Story preview draws cast and the Player as boxes, with no sprites or mirroring, so it needed no change.
- [x] **Rows / Columns labels (`studio_characters_page.cpp`):**
  - On the Story Sprite, RPG Sprite and Portrait Sheet forms, **Rows** (listed first) now labels the horizontal count and **Columns** the vertical count.
  - The animation strip field is labeled **Column**.
  - The frame-size readout, portrait cell readout, preview messages, Auto-Fill text and RPG hint use the new wording, and the count fields have tooltips saying which direction they count.
  - The JSON keys (`columns`, `rows`, `rpg_*`, `portrait_*`, `row`) and the slicing math are unchanged, so existing files keep the same frame sizes.
- [x] **Spec:** "Character data decisions" now explains the label mapping and the mirror centering.
- [x] Build and test:
  - Walk left and right in a scene; the sprite stays in place when turning.
  - A 13 x 4 story sheet shows Rows 13 / Columns 4 with the same 64 x 128 frames as before.
  - An older `characters.json` loads with identical frames.
  - Auto-Fill on an RPG sheet with Columns 4.

## Stage 4B complete (2026-11-26)

- [x] Stage 4B is committed as `3989ad3`: the Characters rework, RPG Maker MZ names (Switches / Variables), scene props and the canvas right-click menu, vertical splits, the color-coded playtest log, Save / Load slots, Test Presets, the Problem Checker, and the sprite mirror and Rows / Columns label fixes.
- Stage 4 is complete: Stage 4A added the Database tab, Cutscenes tab, Event pickers and Play .ogv playback; Stage 4B added Save / Load and the Problem Checker.
- **Next:** not planned yet.

## Stage 4C plan (2026-11-28)

Four parts, each built with `scons platform=windows target=editor accesskit=no d3d12=no -j12` before the next starts.

- [x] **Part 1: shared folder tree, and scene / map management (Story, Maps).** Built cleanly (see "Stage 4C Part 1" below).
  - New `studio_folder_tree.*`: `StudioFolderTree`, a Tree-based list that replaces each tab's ItemList. It has collapsible folder rows, Ctrl+Click / Shift+Click multi-select, drag-and-drop onto folder rows, a right-click menu (Move to Folder..., the owner's own items), + New Folder, folder rename / delete (asks first; contents go back to the root), and an A -> Z / Most Recent sort toggle.
  - Folders are flat (one level). Each entry's folder is its optional `folder` field. Empty folders are listed in `res://data/studio_folders.json`. The sort choice is kept per list in the project's editor metadata.
  - Story and Maps get Rename (renames the file and its `id`, and updates references to the area), Duplicate (new ID, fresh unique Door and Trigger IDs) and Delete (a red button and a right-click item, behind a `ConfirmationDialog`).
- [x] **Part 2: folders on Events, Dialogue, Database and Characters.** Built cleanly (see "Stage 4C Part 2" below). Each list uses `StudioFolderTree` with the same `folder` field. Database Switches / Variables keep theirs in `flags.json` under `folders`, beside `descriptions`.
- [x] **Part 3: Studio-wide search (Ctrl+F).** Built cleanly (see "Stage 4C Part 3" below). A search box in the top bar finds scenes, maps, events (IDs, titles, commands), dialogue lines, characters and Database Switches / Variables, and jumps to the result through each tab's `reveal()`.
- [x] **Part 4: conditional visibility.** Built cleanly (see "Stage 4C Part 4" below). Placed Cast, Props and Triggers in scenes and maps get an optional `condition_switch` and `condition_state` (`on` / `off`). The Play tab shows the entity, or runs the trigger, only while that switch matches.

## Stage 4C Part 1: folder tree and scene / map management (applied and built 2026-11-28)

- [x] **`studio_folder_tree.*` (new):**
  - `StudioFolders`: reads and writes the folder lists in `res://data/studio_folders.json`, sets `folder` in a plain JSON file, and reads `created`.
  - `StudioFolderTree`: Tree in `SELECT_MULTI` (Godot's own Ctrl / Shift handling). One selected entry emits `entry_selected`, so the tabs' existing open logic is unchanged. It also emits `entry_activated`, `move_requested(indices, folder)` and `menu_action(id, indices)`.
  - It has folder rows with counts and fold state, drag forwarding (`DROP_MODE_ON_ITEM`), the right-click menu with a Move to Folder submenu, the New / Rename Folder dialog with name checks, Delete Folder (asks first), and the A -> Z / Recent toggle saved with `set_project_metadata("studio_sort", <list>)`.
- [x] **`studio_editor_plugin.*`:**
  - `StudioAreas`: `read`, `write` (each tab's writer), `set_folder`, `rename` (updates older `target_scene` / `target_id` and test-preset `area_id`), `duplicate` (fresh Door and Trigger IDs, internal links remapped), `remove` (system trash, else delete) and `count_incoming_links`.
  - `StudioAreaActions`: the Rename dialog (live ID check), Duplicate, and the red Delete confirmation. Shared by both tabs.
- [x] **Story and Maps:** the scene and map ItemLists are now `StudioFolderTree`s with Rename... / Duplicate / Delete buttons and right-click items. Moving writes `folder` to the files and to the open data. New scenes and maps get `created`.
- [x] **Spec:** added "Scene and map management" and "Folders and sorting".
- [x] **Build:** `scons platform=windows target=editor accesskit=no d3d12=no -j12` linked `bin/godot.windows.editor.x86_64.exe` with no errors. The first try failed on a most-vexing-parse line in `StudioAreas::rename` (`Dictionary(presets[i])[...] = ...`), fixed with a named local.
- [ ] **Test (user):**
  - New Folder, then drag one scene and a Ctrl / Shift selection onto it, and Move to Folder from the right-click menu
  - rename a folder; delete a folder (its scenes return to the top level)
  - A -> Z / Recent toggle, kept after restarting the editor
  - Rename a scene and a map; an older exit with `target_scene` and a test preset follow the new ID; Rename is refused with unsaved edits
  - Duplicate a scene with two linked doors: the copy's doors get `_copy` IDs and link to each other; the Problem Checker shows no duplicate Door IDs
  - Delete (single and multiple) asks first, mentions incoming doors, and closes the open scene

## Stage 4C Part 2: folders on Events, Dialogue, Database and Characters (applied and built 2026-11-28)

- [x] **`studio_folder_tree.*`:** `set_entry_label()` (updates a row while its name is typed, without rebuilding) and `get_tree_control()` (for the Database's Delete key).
- [x] **Events and Dialogue:** the event and dialogue lists are `StudioFolderTree`s (`events`, `dialogue`). Moving writes `folder` with `StudioFolders::set_file_folder()` and into the open file's data. `list_dialogues()` now also returns `folder` and `created`. New events and dialogues get `created`.
- [x] **Database:** the entry list is a `StudioFolderTree` whose list key follows the registry (`database_switch`, ...). Rows carry `folder`, and Switches / Variables load and save theirs through `flags.json`'s `folders`. Moving marks the registry edited (Save All). New items, quests and mood presets get `created`.
- [x] **Characters:** the roster is a `StudioFolderTree` (`characters`); records carry `folder` and new ones get `created`. Moving marks the tab unsaved.
- [x] **Spec:** "Folders and sorting" now covers all six tabs and where each keeps `folder`.
- [x] **Build:** linked with no errors after two compile fixes (a most-vexing-parse line in `set_entry_label`, and a missing `scene/gui/tree.h` include in the Database page).
- [ ] **Test (user):**
  - folders, multi-select, drag and Move to Folder on Events, Dialogue, each Database registry and Characters
  - a moved event or dialogue keeps its folder after editing and Save All; a renamed dialogue (new slug) keeps its folder
  - Switches / Variables: after a move and Save All, `flags.json` has `folders` and the other keys are unchanged; with no folders left, `folders` is removed
  - the Database Delete key, and typing an ID on the Database and Characters tabs, still update the list

## Stage 4C Part 3: Studio-wide search (applied and built 2026-11-28)

- [x] **`studio_search.*` (new):** `StudioSearch`, a LineEdit with a top-level results panel (a two-column Tree, kind and text) that floats over the page without taking focus from the box. It indexes scenes / maps and their entities, events and commands, dialogues and lines (`StudioDialogueEditor::list_dialogues()`), characters and `flags.json` Switches / Variables, rebuilt on focus. All-words matching, 150-row cap, Up / Down / Enter / Esc, and click to open.
- [x] **`studio_editor_plugin.*`:** the search box is in the nav bar after the tabs. **Ctrl+F** is handled beside Ctrl+S in `_main_gui_input`. Results go through `_reveal_problem()`, whose `database` case now calls the new `StudioDatabasePage::reveal(registry, entry_id)`.
- [x] **Spec:** added "Studio-wide search".
- [x] **Build:** linked with no errors on the first try.
- [ ] **Test (user):**
  - Ctrl+F from each tab (including while typing in the Dialogue script)
  - find a scene, a door (opens its popup), an event command (selects its row), a dialogue line (caret on the line), a character, a Switch and a Variable
  - Up / Down / Enter / Esc and clicking; the list closes when focus leaves
  - a file saved after the last search shows up the next time the box gets focus

## Stage 4C Part 4: conditional visibility (applied and built 2026-11-28)

- [x] **Story and Maps (`studio_story_page.cpp`, `studio_maps_page.cpp`):**
  - New `FIELD_SWITCH` field type (a dropdown filled from `StudioDatabasePage::list_ids(REG_FLAGS)`).
  - `condition_switch` and `condition_state` (`on,off`) added to the Cast, Props and Trigger field specs, so the popups, normalizing and undo handle them like any other field.
  - `_strip_unused_conditions()` in each writer drops both keys when no Switch is set.
  - `_entity_label()` now adds `[<switch> ON/OFF]` to the list and canvas labels. The old label text is `_entity_base_label()`.
- [x] **Play (`studio_play_page.*`):**
  - `_switch_matches()` / `_condition_met()` read `run_flags`. Actors carry `condition_switch` / `condition_on`.
  - Cast and prop drawing (scenes and maps) and the `on_enter` / `tripwire` / `interact` trigger checks skip entities whose condition doesn't match. A skipped tripwire is cleared from `zones_inside`, so it fires once its Switch matches.
- [x] **Spec:** added "Conditional visibility".
- [x] **Build:** linked with no errors on the first try.
- [ ] **Test (user):**
  - set Only When Switch on a cast member, a prop and a trigger in a scene and a map; the files gain the two keys, and clearing the Switch removes them
  - Play: each one is hidden or idle until a Control Switches command (or an override / test preset) turns the Switch on, and an `off` condition works the other way
  - a tripwire fires when its Switch turns on while the player stands in it
  - older scenes and maps load and save without new keys

## Stage 4C complete (2026-11-28, not committed)

- [x] All four parts are applied and built: the folder tree on six tabs, scene / map Rename / Duplicate / Delete, Studio-wide search, and conditional visibility.
- New files to stage explicitly: `editor/plugins/studio_folder_tree.h`, `studio_folder_tree.cpp`, `studio_search.h`, `studio_search.cpp`. Leave out `CLAUDE.md` and `.claude/`.
- [ ] Test each part's list above in the editor, then commit Stage 4C.

## Stage 4C fixes: folder-tree right-click crash and cast collision (applied 2026-11-28, not built)

- [x] **Crash fix (`studio_folder_tree.cpp`):**
  - Root cause: `PopupMenu::clear()` defaults to `p_free_submenus = true`. Each right-click on an entry cleared the context menu, which queue-freed the Move to Folder submenu while `move_menu` still pointed at it. The next right-click, or opening the submenu, used freed memory. It now calls `clear(false)` on both menus and checks that the submenu is still the menu's child before attaching it.
  - The menu and drag targets are now entry keys, not indices. Entries carry a new `key`: the file path for Story, Maps, Events and Dialogue, and `<row>:<id>` for Database and Characters. Keys are resolved back to indices when the item is picked or dropped. A list refreshed while the menu was open (a tab switch, a save) can't hit the wrong entry, and a target that's gone does nothing.
  - No `TreeItem*` is kept past a call. All lookups go through `_get_item_index()` / `_find_entry_item()`, which check for a null item, a missing root and out-of-range metadata. Right-clicks are ignored while the tree has no root.
  - `entry_activated` and drop-to-folder moves are emitted deferred, so an owner that rebuilds the list doesn't free TreeItems inside the Tree's own input handling. A deferred selection that settles after the page has left the scene tree is dropped.
  - Rename Folder and Delete Folder check that the folder still exists, and Move to Folder ignores a folder index that's gone.
- [x] **Other right-click / jump handlers:**
  - Search: Up / Down with no results no longer dereferences a null root. Opening a result is deferred out of the results Tree's click.
  - The Problem Checker's jump is deferred too.
  - The Events Contents list's selected row, right-click and drag start check that the row index is in range.
- [x] **Cast collision:**
  - Maps cast get **Passable** (`passable`, default false), and labels show `[passable]`.
  - Play: `Actor::passable` and `player_passable`, plus `_get_blocking_cast()` in `_is_map_blocked()`. A member the player already overlaps never traps them.
  - Events: a new `collision` command (Set Character Collision..., Characters & Movement) with `who` and `passable`, handled in Play.
- [x] **Spec:** "Cast collision", plus the command and field lists.
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`.
- [ ] **Test (user):**
  - right-click entries, folders and empty space repeatedly on all six tabs; open Move to Folder each time; switch tabs while a menu is open; then pick an item
  - drag entries onto folders, and double-click entries
  - Maps: a solid cast member blocks the player, a passable one doesn't, and a member on the spawn tile lets the player walk off
  - an event with Set Character Collision for a cast ID and for Player, both on and off; re-entering the map resets them

## Stage 4C.5 plan: 4-Tier Cast & NPC System

Built on the uncommitted Stage 4C work. Each part is left ready for the user to compile; I don't run scons.

- [x] **Part 1: NPC Generator sub-tab.**
  - `studio_npc_generator.*` (new): the `StudioNpc` helpers (load / find presets, pools, idle and walk frame rects, idle-frame textures, tints), shared by Parts 2-3, and `StudioNpcGenerator`, the editor for `res://data/npc_presets.json` with batch import.
  - `studio_editor_plugin.*`: Characters becomes a TabContainer with Cast and NPC Generator; Save All, the `*` marker and the installment ID cover both.
- [x] **Part 1 upgrade: universal entry menu and NPC animations.** Applied, not built (see "Stage 4C.5 Part 1 upgrade" below).
- [x] **Part 2: Ambience crowds.** Applied, not built (see "Stage 4C.5 Part 2" below).
  - Story / Maps area properties: `ambience_pool` (dropdown from `StudioNpc::list_pools()`), `ambience_density` (0-20), `ambience_switch` and `ambience_state`.
  - Play: non-solid, non-interactive walkers from the pool. Scenes walk left and right between the room edges and doors; maps walk between walkable edge and door tiles on BFS paths around blocked cells.
  - Events: a new `ambience` command (Set Ambience Crowd: pool override, density override, visible).
- [x] **Part 3: Prop NPCs, State Pages and Quick Talk.** Applied, not built (see "Stage 4C.5 Part 3" below).
  - Story / Maps props: `npc_preset` (dropdown), `facing` and `passable`. The idle frame stands in for the texture in the editors and Play.
  - `pages`: State Pages edited in a shared dialog (`studio_prop_pages.*`, new). Each page has a condition switch / state, visible, facing, and Quick Talk (speaker, 1-4 lines, optional set-switch on finish). Pages are evaluated last to first.
  - Play: interact runs Quick Talk through the existing event runner, and solid prop NPCs block the player.

## Stage 4C.5 Part 1: NPC Generator (applied 2026-11-28, not built)

- [x] **`studio_npc_generator.h/.cpp` (new):**
  - `StudioNpc::normalize_preset / load_presets / find_preset / list_ids / list_pools / load_sheet / get_cell_rect / get_idle_rect / get_walk_rect / make_idle_texture / get_tints`
  - `StudioNpcGenerator`:
    - list, fields and preview, with folders under the list key `npc_presets`
    - batch import through an `EditorFileDialog` in `FILE_MODE_OPEN_FILES`, then a settings dialog
    - validation on save (valid, unique IDs; valid pool tags)
    - reloads from disk when shown with no unsaved edits
- [x] **`studio_editor_plugin.*`:**
  - `characters_tabs` (a TabContainer) holds `characters_page` (Cast) and `npc_generator` (NPC Generator).
  - `_is_page_unsaved`, `_save_all`, the installment ID and the dirty callback cover both. A Problem Checker or Search jump to a character opens Cast.
- [x] **Spec:** added "Cast tiers and NPC presets".
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`. Remember to `git add` the two new files.
- [ ] **Test (user):**
  - Characters shows Cast and NPC Generator; Cast works as before
  - + New Preset, editing every field (ID / pool labels update in the list), tints (+ / color / Remove), Walk preview, tint preview
  - Batch import of a mix such as `a.png`, `a_rpg.png`, `b.png`: two presets, with `a` getting both sheets
  - Save All writes `res://data/npc_presets.json`, and the tab's `*` clears; an invalid or duplicate ID refuses with a message
  - folders, drag-to-folder and sorting on the preset list

## Stage 4C.5 Part 1 upgrade: universal entry menu and NPC animations (applied 2026-11-28, not built)

- [x] **`studio_folder_tree.*`:**
  - Built-in entry items: Duplicate (when the owner connects `duplicate_requested`), Cut, Paste (into a folder or the top level) and Delete (when the owner connects `delete_requested`), then Move to Folder.
  - Ctrl+D / Ctrl+X / Ctrl+V / Delete on the list, each deferred out of the Tree's input.
  - The clipboard is kept by entry key; cut rows dim, and the clipboard clears when the list key changes.
  - `set_delete_confirmation(confirm, note)`: the tree asks in a red dialog, unless the owner asks itself (Story and Maps).
  - `_rebuild_keeping_selection()` is shared by sort and Cut.
- [x] **Owners:**
  - Story and Maps: Duplicate and Delete moved from the owner menu items to the tree signals, and Duplicate copies every selected entry.
  - Events (`_duplicate_events` / `_delete_events`) and Dialogue (`_duplicate_dialogues` / `_delete_dialogues`, new: the Dialogue tab had no Delete before) copy and trash files.
  - Database (`_duplicate_entries` / `_delete_entries`; the tree's Delete key replaces the old single-entry handler), Characters (`_duplicate_characters` / `_delete_characters`) and NPC Generator (`_duplicate_presets` / `_delete_presets`) edit their lists.
- [x] **NPC Generator rewritten around animations (`studio_npc_generator.*`):**
  - Story Sheet / RPG Sheet / Variety tabs. The Cast sub-tab's animation list, fields and Manual Frame Pick, plus a clickable sheet overlay and animated preview.
  - Default Idle + Walk / Auto-Fill 4-Dir Walk.
  - `StudioNpc::make_default_animations / get_animation_cells / find_animation / get_walk_fps`. `get_idle_rect` / `get_walk_rect` / `make_idle_texture` now use the preset's `idle` / `walk` (`_<facing>` on RPG sheets) animations, with cell 0 as the fallback.
  - Part 1 presets migrate once (`story_walk_row` / `fps` become the walk animation).
- [x] **Spec:** "Folders and sorting" (entry menu, Duplicate and Delete rules), "Scene and map management", and "Cast tiers and NPC presets" (animations, layout).

## Stage 4C.5 Part 2: ambience crowds (applied 2026-11-28, not built)

- [x] **Story and Maps:**
  - An Ambience Crowd section (Pool from `StudioNpc::list_pools()`, Density 0-20, Only When Switch, Switch Is), filled by `_fill_ambience_fields()` and written by `_ambience_changed()` (a normal undo step on Story).
  - `_strip_unused_conditions()` drops the keys without a pool, or the Switch keys without a Switch.
- [x] **Play (`studio_play_page.*`):**
  - `Walker` structs.
  - `_get_ambience_signature()`: the crowd respawns when its pool, density, Switch or visibility changes.
  - `_spawn_walkers()` (pool presets with a sheet for the mode, a random tint and scale, scene edges and doors or map edge and door cells as targets) and `_plan_walker()` (map paths from `_find_map_path()`, a 4-direction BFS over the collision grid).
  - `_update_ambience()` moves them; `_draw_walkers()` draws them behind the cast, using the presets' walk and idle animations.
  - `_reset_ambience()` runs on start and on every area change.
- [x] **Events:**
  - the `ambience` command (Set Ambience Crowd..., Characters & Movement): `pool` (new `PARAM_POOL` picker), `density` (-1 keeps the area's), `visible`
  - its summary in the Contents list; Play applies the overrides until the area changes
- [x] **Spec:** "Ambience crowds" and the command list.
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`.
- [ ] **Test (user):**
  - right-click Duplicate / Cut / Paste / Delete / Move to Folder, and Ctrl+D / X / V / Delete, on all seven lists (each delete asks first; Story and Maps ask with link counts)
  - NPC Generator: add and edit animations, Manual Frame Pick on the sheet, Default Idle + Walk, Auto-Fill 4-Dir Walk; an older preset gains default animations once
  - Story and Maps: choose a pool, density and Switch; the keys appear in the saved file, and choosing (none) removes them
  - Play a scene and a map with a crowd: walkers use the walk and idle frames, tints and scales; they walk between edges and doors (maps: around walls), never block the player, and appear or vanish as the Switch changes
  - an event with Set Ambience Crowd (another pool, a density, visible off); re-entering the area resets it

## Stage 4C.5 Part 3: Prop NPCs, State Pages and Quick Talk (applied 2026-11-28, not built)

- [x] **`studio_prop_pages.h/.cpp` (new):**
  - `StudioPropPages::load_switch_defaults / normalize_pages / switch_matches / resolve / describe_page`
  - `StudioPropPagesDialog`: the page list (+ Page, Remove, Up, Down) and the fields (Only When Switch, Switch Is, Visible, Facing, NPC Preset, Speaker, Lines 1-4, Then Set Switch, To). Apply Pages returns the cleaned array.
- [x] **Story and Maps (`studio_story_page.*`, `studio_maps_page.*`):**
  - Fields: `FIELD_NPC` (`npc_preset`, a dropdown from `StudioNpc::list_ids()`), plus `facing` and `passable` in the prop field specs.
  - The popup: `_update_prop_rows()` shows Facing and Passable only with a preset and Texture only without one. The **State Pages...** button opens a `StudioPropPagesDialog`, a child of the entity popup, and `_prop_pages_done()` applies its result.
  - Textures: `_make_prop_texture()` uses the active page's (by Switch defaults) preset idle frame, else the static Texture, in every `prop_textures` path. The canvas mirrors left-facing NPC props in Story and draws hidden props faint.
  - Saving: `_strip_unused_conditions()` drops the NPC keys without a preset and drops empty `pages`. Labels show `[npc ...]` / `[N pages]`.
- [x] **Play (`studio_play_page.*`):**
  - Drawing: props draw from `_get_prop_state()` (`resolve` with `run_flags`) and `_get_prop_npc_frame()`, with sheets cached per area.
  - Collision: `_get_blocking_props()` in map movement (`_is_map_blocked`) and scene movement (`_move_scene_player`), with the same "already overlapping" rule as solid cast.
  - Talking: `_find_talking_prop()` and `_start_prop_talk()` run after interact triggers. The built-in `quick_talk` command calls `_start_quick_talk()`, then a `set_flag` follows when the page has Then Set Switch.
- [x] **Spec:** added "Prop NPCs and State Pages".
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`. `git add` the two new `studio_prop_pages.*` files.
- [ ] **Test (user):**
  - Story and Maps: pick an NPC Preset on a prop. Facing and Passable appear and Texture hides; the idle frame shows (mirrored facing left in Story). Choosing (none) brings the Texture back, and the saved file has no NPC keys.
  - State Pages: add pages with Switch conditions, overrides and Quick Talk, then reorder and remove them. The canvas follows the Database defaults: a hidden page is drawn faint, and an override preset or facing shows.
  - Play: talk to a prop NPC (E / Enter / Space) next to it. The player faces it, the lines play, and Then Set Switch changes the next page, so a second talk uses the new page.
  - Play: a solid prop NPC blocks the player in a scene and on a map; a passable one doesn't; a player placed on top of one can walk off.
  - A static prop with a Quick Talk page talks too, and hiding pages make props vanish and stop talking.
  - Older scenes and maps load and save unchanged.

## Stage 4D plan: canvas polish, lighting and atmosphere

Built on Stage 4C.5 Part 3 (`643e8cf`). Each part is left ready for the user to compile; I don't run scons.

- [x] **Part 1: hover nameplates, lights and god rays, atmosphere effects, and Story camera guides.** Applied, not built (see below).
- [x] **Part 2: autorun triggers and Random Branch, the off-screen ambience lifecycle with density / spawn ranges and behaviors, Set Light / Ray and Set Atmosphere, conditional lights, Database Music / SFX / Shaders / Prop Library, the Assets import presets and unused scan, dialogue script export / re-import, and the Chapter Manifest.** Applied, not built (see below). The live flicker / shimmer preview in the editors was left for later.

## Stage 4D Part 1 (applied 2026-11-28, not built)

- [x] **`studio_canvas_fx.h/.cpp` (new):**
  - `StudioFx::draw_nameplate`
  - `get_color`, `light_flicker`, `draw_light`, `draw_god_ray`, `ray_shimmer`, `light_tint_at`
  - `add_atmosphere_overlay` / `set_atmosphere`: a screen-texture shader (blur, heat, grain) on a full-rect child Control
- [x] **Story and Maps (`studio_story_page.*`, `studio_maps_page.*`):**
  - Kinds: `KIND_LIGHT` / `KIND_RAY` (keys `lights` / `god_rays`), with field specs, a new `FIELD_COLOR` (`ColorPickerButton`), tables, defaults and placement (pixels on maps).
  - Fields: `display_name` on props, exits and triggers.
  - Saving: `_strip_unused_conditions()` drops empty display names, empty light / ray lists and zero atmosphere.
  - Drawing: `_draw_lights_and_rays()` (glows, beams, handles); Story's `_hit_test()` and both selection outlines know the handles.
  - Nameplates: `_get_entity_canvas_rect()`, `_entity_display_name()` (cast names from `characters.json`) and `_draw_nameplates()`. Hover tracking runs in `_canvas_gui_input` / `_canvas_mouse_exited`.
  - Atmosphere: the section (`_fill_atmosphere_fields()` / `_atmosphere_changed()`) and the canvas overlay.
  - Story only: Camera Guides and Horizon Y (`_draw_camera_guides()`, `_guides_changed()`, project metadata `studio_story_guides`).
- [x] **Play (`studio_play_page.*`):**
  - Layers over the canvas: `light_layer` (add blend; `_draw_light_layer()`), `atmosphere_overlay`, then `hud_layer` (`_draw_hud()`: nameplates, fades and the focus hint, moved out of `_canvas_draw()`). `_redraw_layers()` refreshes all three each frame.
  - `_draw_character()` takes a tint, and `_light_tint()` is applied to the cast, the player, prop NPCs and walkers.
  - Nameplates: `_draw_play_nameplates()` with `door_titles` (from `StudioDoors::list_areas()` on area entry). `_is_prop_in_reach()` is now shared with Quick Talk.
- [x] **Spec:** "Hover nameplates", "Lights and god rays", "Atmosphere effects" and "Story camera guides".
- [x] **Nameplate polish:**
  - `StudioFx::draw_nameplate(canvas, cursor, text, alpha, bounds)` draws outlined white text (`draw_string_outline`, 2 px) with no pill, next to the cursor (+14, +16) and clamped inside the visible view. Maps clamp to the scroll view.
  - Only the hovered entity is labeled; the distance-faded neighbors are gone. Play keeps 100% in reach and 40% out of reach.
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`. `git add` the two new `studio_canvas_fx.*` files.
- [ ] **Test (user):**
  - Story and Maps: hover cast, props, prop NPCs, doors and triggers. The hovered one's name shows next to the cursor as outlined text (no box), stays inside the view at the edges, and nothing else is labeled. Display Name changes the text, and clearing it falls back.
  - Lights and God Rays tabs: Insert +, place by clicking, edit every field (color button, flicker, angle), copy / paste (Story), undo. Glows and beams show in the preview. Older scenes and maps save without new keys.
  - Atmosphere sliders: the preview blurs, shimmers and grains; at 0 the overlay is gone and the keys aren't saved.
  - Play: lights and rays add light, flicker and shimmer, and shake with the camera. Tint Characters colors the cast, the player, prop NPCs and walkers inside the radius. The atmosphere covers the view, but nameplates and fades stay sharp.
  - Play nameplates: next to the cursor, full opacity in reach and 40% out of reach. Doors show "To <area>". Nothing shows during dialogue, cutscenes, fades or events.
  - Story Camera Guides: the frame follows Camera Zoom and Offset Y. Horizon Y moves the horizon and vanishing point, and the toggle and value survive restarting the editor.

## Stage 4D Part 1 fix: entity popup crash (applied 2026-11-28, not built)

- [x] **Root cause:** Stage 4D's script added `case FIELD_COLOR:` between `case FIELD_ENUM:` and the dropdown block when building the entity popups, in both `studio_story_page.cpp` and `studio_maps_page.cpp`. Every Enum field (Facing, Switch Is, door and trigger Type, Transition) fell through and was built as a `ColorPickerButton`. Selecting an entry, which is the first click of a double-click and also what the Problem Checker / Search reveal does, runs `_fill_entity_fields()`. Its `FIELD_ENUM` branch did `Object::cast_to<OptionButton>(widget)->select(...)` on that ColorPickerButton, which dereferences null and crashes. Choosing a value would have crashed the same way in `_entity_option_selected()`.
- [x] **Fix:** `FIELD_ENUM` builds an `OptionButton` again, and `FIELD_COLOR` keeps its own `ColorPickerButton` case.
- [x] **Hardening:**
  - `_fill_entity_fields()` skips a missing widget and checks every cast (LineEdit, SpinBox, CheckBox, ColorPickerButton and the four dropdown kinds) before using it.
  - `_entity_option_selected()` bounds-checks the widget index and returns if it isn't an OptionButton.
- [x] **Checked, no change needed:**
  - Every kind-indexed table (`KIND_KEYS`, `KIND_TITLES`, `KIND_ID_PREFIXES`, `KIND_COLORS`) has 7 entries, `current_entity[KIND_MAX]` has 7 initializers, `_get_fields()` covers `KIND_LIGHT` / `KIND_RAY`, and the popup build, list and tab loops run to `KIND_MAX`.
  - The State Pages button, NPC Preset dropdown, Display Name LineEdit and `StudioPropPagesDialog` (a child of the entity popup) are created before use.
  - The popup opens from two places: a double-click in the entity list (`item_activated`) and the Problem Checker / Search reveal. There's no canvas double-click or Edit button. Both go through `_entity_activated()` -> `_select_entity()` -> `_fill_entity_fields()`, so both are covered.
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`.
- [ ] **Test (user):**
  - In Story and Maps, double-click a Cast, Prop, prop NPC, Door, Trigger, Light and God Ray entry, plus the Player (Spawns). Each popup opens, and the Facing / Type / Switch Is dropdowns list their options and save.
  - Light and ray Color buttons edit their colors.
  - A Problem Checker or Search jump to an entity opens its popup.

## Stage 4D Part 1 polish: shader lights and god rays, Play mouse controls (applied 2026-11-28, not built)

- [x] **`studio_canvas_fx.*`:**
  - `add_light_layer(parent, rays)`: a full-rect child with a `blend_add` canvas shader (`LIGHT_SHADER` / `RAY_SHADER`).
  - `draw_light()` / `draw_god_ray()` now draw one quad each, with style / softness / dust / shimmer packed into the UVs (`local + 10 * code`) and intensity halved into the vertex alpha. The stacked circles and polygon bands are gone.
  - `get_light_style()` added.
- [x] **Lights and god rays:**
  - Lights: smooth (`pow(1 - d, 2 / softness)`), warm_glow (exponential halo, warmer edge) and spotlight (even pool, soft rim) styles, each with a soft core hotspot.
  - Rays: a full-width rectangle tapered in the shader, with smoothstep-feathered sides, `exp(-v * 2.6 / softness)` lengthwise fade, sine streaks, hashed dust motes drifting with TIME, and a shimmer pulse.
- [x] **Story and Maps:**
  - New fields: Light `softness` / `style`, God Ray `softness` / `dust`.
  - `ray_fx_layer` and `light_fx_layer` sit under the atmosphere overlay, drawn by `_draw_fx_layer()`. `_draw_lights_and_rays()` now only refreshes them and draws the handles.
- [x] **Play:**
  - Layers: `ray_layer` and `light_layer` (shader layers, `_draw_ray_layer()` / `_draw_light_layer()`, sharing `_set_shake_transform()`) replace the CanvasItemMaterial add layer.
  - Hover picking moved into `_pick_interactable()` (a `HoverTarget`), shared by `_draw_play_nameplates()` and the new `_click_interact()`.
  - `_canvas_gui_input()`: left-click advances dialogue or skips a skippable cutscene, else clicks the thing under the cursor. The first click still only takes focus.
  - The out-of-reach note (`reach_hint_*`) draws on the HUD.
- [x] **Spec:** "Lights and god rays" (softness, style, dust, shader rendering) and a new "Play mouse controls".
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`.
- [ ] **Test (user):**
  - Lights in each style and at softness 0.1 / 1 / 2: smooth gradients with no rings, in the Story and Maps previews and in Play.
  - God rays: feathered sides, a fade into the air with no hard end, and dust motes and streaks that move; Softness, Dust and Shimmer change them.
  - Play: click to advance a dialogue (mid-typing finishes the line) and to skip a skippable cutscene.
  - Play: click a prop with Quick Talk, a door, an interact trigger and a cast member standing in one, in reach. Out of reach, the "out of reach" note shows by the cursor and fades. The keyboard works as before, and the first click only focuses.

## Stage 4D Part 2 (applied 2026-11-28, not built)

The last C++ Studio update before Stage 5 (GDScript runtime). Built on Stage 4D Part 1 polish (`44888ff`). I didn't run scons.

- [x] **Autorun and Random Branch:**
  - Story and Maps: Trigger Type gains `auto` (`tripwire,interact,on_enter,auto`). `tripwire` is the walk-in ("touch") type.
  - Play: `auto_armed` is filled in `_enter_area()` (none after loading a save slot). `_check_autorun()` runs from `_update()` once the fade is over and no dialogue, cutscene, video transition or event is running, before `_check_zones()`. Once on: one run per playtest. Once off: one run per entry, re-armed when its Switch condition stops passing.
  - Events: `random_branch` (Flow Control): `branches` 2-4 and `weight_1`..`weight_4`, a block head with `when` rows like Show Choices (`_is_block_head`, normalize, insert / replace, insert-point and drop rules). Rows read `Random Branch: 2 ways (weights 50 / 50)` and `When [Random 1: 50%]`. All-zero weights are refused.
  - Play: `random_branch` rolls by weight and jumps to that `when` (`_is_event_block_head` includes it).
- [x] **Ambience lifecycle (`studio_play_page.*`):**
  - `_spawn_walkers()` / `_plan_walker()` / `ambience_targets` replaced with `_load_ambience_pool()`, `_collect_ambience_doors()`, `_get_view_rect()`, `_ambience_margin()`, `_walker_visible()`, `_pick_offscreen_point()`, `_make_walker()`, `_plan_walker_exit()`, `_plan_walker_stroll()` and `_step_walker()`.
  - `Walker` gains `behavior`, `stage`, `fade_at_end`, `leaving`, `alpha`, `fade_rate`, `look_time`, `offscreen_time`, `size` and `exit_dir`.
  - `_get_ambience_settings()` reads `ambience_density_min/max`, `ambience_spawn_min/max` and `ambience_behavior`, falling back to an older `ambience_density`.
  - The signature is now the pool only. A change sends the walkers off-screen instead of clearing them. The first crowd after an area load is placed in place (`ambience_fill_now`).
  - The `ambience` command gains `behavior` (`area|mixed|pass_through|stroll_pause|door_to_door`).
- [x] **Story and Maps:**
  - Ambience Crowd: Density Min / Max, Spawn Every Min / Max (s) and Behavior replace Density. `_strip_unused_conditions()` writes the range (min <= max), drops the older `ambience_density`, and writes `ambience_behavior` only when it isn't mixed.
  - Lights and God Rays gain Only When Switch / Switch Is, stripped when empty. The previews draw ones that are off by the Database defaults at 25%.
  - Props: **Place from Library...** (`_open_prop_library()`, `_library_prop_picked()`) copies texture, display name, NPC preset, scale and passable, and adds `library_id`.
  - Music: a **Database...** dropdown beside Browse (`_fill_music_picker()`, `_music_picked()`).
- [x] **Lights and atmosphere in Play:**
  - `_is_light_on()` (`enabled` and the Switch condition) gates `_draw_light_layer()`, `_draw_ray_layer()` and `_light_tint()` (through `_get_active_lights()`).
  - `set_light` edits the area's copy (immediately, or through `LightBlend`s over `frames`).
  - `set_atmosphere` sets `atmo_targets` / `atmo_rates`. `atmo_values` start from the area and drive `StudioFx::set_atmosphere()`.
- [x] **Events (`studio_events_page.*`):**
  - `set_light` and `set_atmosphere` (Camera, Mood & Shaders), with row summaries.
  - New parameter kinds: `PARAM_LIGHT` (a picker of every light and ray ID in scenes and maps), plus `PARAM_MUSIC` / `PARAM_SFX` (Browse plus a Database dropdown that fills in the path; `_param_pick` uses item metadata). Play SFX's Browse now starts in `res://sfx`.
- [x] **Database (`studio_database_page.*`):**
  - Registries: `REG_MUSIC` (`music.json` `tracks`), `REG_SFX` (`sfx.json` `sounds`), `REG_SHADERS` (`shaders.json` `shaders`) and `REG_PROPS` (`prop_library.json` `props`).
  - The fields come from a `DB_FIELDS` table, with generic handlers.
  - An inline preview: Play / Play from Loop Start / Stop, with loop points honoured while previewing.
  - Shared readers: `list_entries()`, `find_entry()`, `list_referenced_paths()`.
  - Play applies a Music entry's volume and loop points (`music_volume`, `music_loop*`).
- [x] **Assets (`studio_assets_page.h/.cpp`, new):**
  - `StudioAssetsPage` sits under the folder list, with Route to presets (Auto, characters / backgrounds / props / music / sfx / cutscenes), Overwrite, Import Files... (copies, then rescans the file system) and Scan Unused Assets.
  - `INSTALLMENT_FOLDERS` gains `res://sfx`, `res://props` and `res://shaders`.
- [x] **Dialogue (`studio_dialogue_editor.cpp`):**
  - **Export Script...** writes `.txt` (`[L001]` markers, `~` for commands) or `.md` (`## ` headers, `> ` notes, `**Speaker:**`, backticked commands, `<!-- L001 -->` markers).
  - **Re-Import Script...** merges by marker (`_dlg_reimport()`): commands and choices are always kept, missing ones are restored, and a file with no markers falls back to plain replacement.
- [x] **Problem Checker and Search:**
  - New checks: lights and rays (missing or duplicate IDs, unknown Switches), autorun without Once or a Switch, long Display Names, stale `library_id`s, ambience pools with no presets, Random Branch with all weights 0, Set Light / Ray targets no area has, and missing Database Music / SFX / Shader / Prop Library files, loop points and shader extensions.
  - A **Chapter Manifest** tab (`build_manifest()`): chapters, then scenes, maps, events, dialogues and a Notes Index. Double-clicking reveals.
  - Search indexes lights and god rays, display names, Switch conditions, `[autorun]`, `[library ...]`, and the Items, Quests, Music, SFX, Shader and Library Prop entries.
- [x] **Spec:**
  - New sections: "Autorun triggers", "Prop Library", "Script export and re-import", "Assets tab" and "Chapter Manifest & Notes Index".
  - Updated: the event commands, Database decisions, the Problem Checker, "Ambience crowds", "Lights and god rays", "Atmosphere effects" and conditional visibility.
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`. `git add` the two new `studio_assets_page.*` files.
- [ ] **Test (user):**
  - **Autorun:**
    - A scene with an `auto` trigger (Once on) runs its event after the fade-in, once per playtest, and not on re-entry.
    - With Once off and a Switch: it runs on each entry. Turning its Switch off and on (from another event) runs it again, and it never loops by itself.
    - Two auto triggers run one after the other. Loading a save slot runs none.
  - **Random Branch:**
    - Insert one with 3 branches (weights 70 / 20 / 10). Its When rows show 70% / 20% / 10%.
    - Put a different Quick Bubble in each branch. Playing it repeatedly picks them at about those rates (the log says which).
    - Lowering Branches while branch 3 holds commands refuses. Drag, copy and paste move the whole block. All-zero weights are refused.
  - **Ambience:**
    - Older files load with Density as both Min and Max, and save as min / max.
    - Play a long scene with a crowd and walk around. No walker pops in or out inside the view: they come in past the edges, leave fully off-screen, and fade only at doors.
    - Stroll & Pause walkers stop 1-3 s and turn around. Door to Door walkers fade at doors. Mixed shows all three.
    - The count wanders inside Min..Max, and new walkers arrive at the Spawn Every intervals.
    - Turning the crowd's Switch off (or Set Ambience Crowd, Visible off) makes the walkers walk off rather than vanish.
    - The same on a map bigger than the view, and on a map that fits in the view (door fades only).
    - Camera zoom and offsets change the edges correctly.
  - **Lights:**
    - Lights and rays with Only When Switch show only when it matches in Play (and draw faint in the editors when off by default).
    - Set Light / Ray: off / on, a color and intensity change over 60 frames, and an unknown ID logs an error. Re-entering the area restores them.
    - Set Atmosphere fades blur / heat / grain in and back out.
  - **Database:**
    - Music, SFX, Custom Shaders and Prop Library: Insert, edit, Browse, Play / Stop. Play from Loop Start, then loop back at Loop End.
    - Save All writes `music.json`, `sfx.json`, `shaders.json` and `prop_library.json`.
    - Play/Fade Music, Play SFX and the Story / Maps Music field list the entries, and picking one fills in the path.
    - In Play, a track with loop points loops there.
  - **Prop Library:** Place from Library... in Story and Maps inserts a prop with the library's texture, NPC preset and so on, and an empty library shows a disabled hint.
  - **Assets:**
    - Import a PNG, an OGG, a WAV and an OGV with Auto. Each lands in the right folder, and a second import gets `_2`.
    - Scan Unused Assets lists only files nothing references.
  - **Dialogue:**
    - Export .txt and .md, then re-import unchanged: no difference.
    - Edit spoken text, a header and a note, reorder lines, delete a `@choice` line and add a new line. On re-import the text edits apply, the choice comes back in place, and new lines appear.
    - An old plain `.txt` still replaces the script.
  - **Problems:**
    - The new warnings and errors appear and reveal their entity or row.
    - The Chapter Manifest groups by chapter, lists notes, and double-click opens them.
  - **Search** finds lights, rays, display names, autorun triggers and Music / SFX / Library entries.

## Stage 4D Part 2 follow-up: Lock Movement on the Dialogues & Text command (applied 2026-11-28, not built)

- [x] **Dialogue tab (`studio_dialogue_editor.*`):**
  - The Lock Movement checkbox, `lock_movement_check` and `_lock_movement_toggled()` are removed.
  - New files no longer write `lock_movement`. An older file's value survives a save as an unknown key.
  - `list_dialogues()` entries carry `lock_movement`, for older commands.
- [x] **Events (`studio_events_page.*`):**
  - `dialogue` gains `lock_movement` (PARAM_BOOL, default true).
  - The Dialogues & Text picker has a **Lock Movement** checkbox (`picker_lock_check`). It opens with the command's value, or, for an older command without one, its dialogue file's (else on), and OK writes it.
  - The row shows `[player can walk]` when it's off.
- [x] **Play (`studio_play_page.*`):**
  - The `dialogue` command's `lock_movement` overrides the file's.
  - `_is_free_walk_dialogue()`: movement is allowed while an unlocked dialogue is open and its event only waits on it (`WAIT_DIALOGUE`), with no choice showing.
  - `_check_free_walk_exits()`: screen-edge exits only. `_close_free_walk_dialogue()` ends the dialogue and drops the rest of its event. `_request_area_change()` calls it too.
  - `_interact()` refuses while a dialogue is open. `interact_block_time` (0.25 s, set in `_end_dialogue()`) gates `_interact()` and `_click_interact()`. `_end_dialogue()` resets `lock_movement` to true.
- [x] **Spec:** a new "Lock Movement" section, the `dialogue` command and dialogue fields updated, and the Open item about `lock_movement` removed.
- [ ] **Build (user):** `scons platform=windows target=editor accesskit=no d3d12=no -j12`.
- [ ] **Test (user):**
  - The Dialogue tab no longer shows Lock Movement. Saving an older dialogue keeps its `lock_movement` key.
  - A new Dialogues & Text command has Lock Movement on. Turning it off saves `"lock_movement": false` and the row shows `[player can walk]`.
  - An older event whose dialogue file had `lock_movement: false`: the picker opens with it off, and Play lets the player walk.
  - Lock on: the player can't move during the dialogue, as before.
  - Lock off, in a Story scene and in a Map:
    - The player walks while the box is open.
    - Press E / click next to a door, an NPC and an interact trigger: only the text advances. The last press closes the box without opening the door.
    - A dialogue `@choice` holds the player until it's picked.
    - Walking across a tripwire does nothing until the dialogue closes.
  - Lock off in a Story scene: walk into a screen-edge exit. The dialogue closes, the next area loads, the rest of the event doesn't run, and the log says so.
  - An older trigger with only `dialogue_id` whose file has `lock_movement: false` still lets the player walk.

## Stage 5 Part 1: headless game state, saves, settings and the JSON Game Runner (applied 2026-11-29, GDScript only)

- Lives in the installment project `Documents/new-game-project`, under `res://runtime/`. No C++ changed, and scons was not run. `project.godot` gains the three autoloads, `run/main_scene` (the smoke test) and a 1920 x 1080 base viewport in a 1280 x 720 window. A backup of the old file is in the session scratchpad.
- [x] `runtime/core/shika_data.gd`: static helpers ported from the Studio C++, so the game reads files exactly like Play:
  - lenient JSON getters
  - characters, the area and door index (`StudioDoors`), and dialogue lookup by Title
  - mood presets, Music, Cutscenes and NPC presets (`StudioNpc`, normalized)
  - State Page resolve (`StudioPropPages`), event block helpers, dialogue parsing, and light flicker and tint (`StudioFx`)
- [x] `runtime/fx/light.gdshader`, `god_ray.gdshader`, `atmosphere.gdshader`: copied word for word from `studio_canvas_fx.cpp`.
- [x] Autoloads: `SettingsManager.gd`, `GameState.gd` and `SaveManager.gd` (see the spec's "Shipped game runtime").
- [x] `runtime/dialogue_box.gd`: the Play tab's dialogue runner. It has the tags, `@set` / `@if` / `@choice`, portraits, voices on the Voice bus, the thought style and `[AUTO]`. It still counts 60 fps frames, multiplied by Text Speed.
- [x] `runtime/game_runner.tscn` / `.gd`: a port of `studio_play_page.cpp`:
  - areas, doors (fade and video), movement and collision, the camera, and conditional visibility
  - prop NPCs and State Pages, all four trigger types, nameplates and mouse controls
  - the whole event runner, the ambience lifecycle, and lights, rays and atmosphere
  - the save, load and autosave hooks
- [x] `runtime/tests/smoke_test.tscn` / `.gd`: an F5 menu, pause menu and automated checks.
- [x] Verified with the existing editor binary:
  - `--headless --import`: no script errors.
  - `--headless -- --smoke-test`: 19 checks, 18 passed, 1 warning (this installment has no interact trigger yet), 0 failed.
  - A windowed screenshot run: the prologue (parallax, god ray, mood, walkers, cast), the `huh` dialogue with Sora's portrait, and the map with walkers, all drawn correctly.
- Seen during `--import`, from the existing C++ plugin and not touched here: connect errors for `StudioPropPagesDialog` `confirmed`, `EditorNode` `distraction_free_mode_changed` and `StudioProblemChecker` `custom_action`.
- [ ] **Test (user):** open `new-game-project`, press F5:
  - New Game in each area: walk, step on a tripwire, use the door, hover a door for its nameplate.
  - F2 / F3 quick save and load. Esc: save to a slot (with a thumbnail), change settings, rebind Interact, load.
  - Run Automated Checks.
- Next: Stage 5 Part 2, the Title & Menu UI (done below).

## Stage 5 Part 2: Title & Menu UI (applied 2026-11-29, GDScript and scenes only)

- Lives in `Documents/new-game-project/runtime/ui/`. No C++ changed, and scons was not run. `project.godot`'s `run/main_scene` is now `res://runtime/ui/title_screen.tscn`; the smoke test scene is unchanged.
- [x] `default_theme.tres` (made by `ui/tools/build_theme.gd`, no font sizes) plus `ui_kit.gd` (widget and focus helpers, the config reader) and `session_request.gd` (New Game or load handed from the Title Screen to the session).
- [x] `components/split_shell.tscn` / `.gd`: the 30 / 70 rail and workspace shell with background texture and video slots.
- [x] `components/options_panel.tscn` / `.gd`: General, Audio, Display and Controls, wired to `SettingsManager` (rebinding included).
- [x] `components/save_slots_panel.tscn` / `.gd`: File 1-4 and Auto, details card with a 320 x 180 screenshot, Title Mode and Pause Mode, honouring `can_save()`.
- [x] `title_screen.tscn` / `.gd`: New Game (`config.json` start, else the first area), Save Files, Options, Extras (Gallery, Side Stories), Credits and Quit. Starter `gallery.json`, `side_stories.json` and `credits.json` were created in `res://data/`.
- [x] `game_session.tscn` / `.gd` and `pause_menu.tscn` / `.gd`: the runner wrapper, the pause menu with Inventory, Story Tracker, Options, Save Files and the Quit confirmation, and the "Autosaved!" toast. `game_runner.gd` gained an `autosave_toast` export (default on) so the session shows its own toast instead.
- [x] `runtime/tests/ui_test.tscn`: opens every view, starts a session, pauses, saves, asks to delete, deletes and resumes.
- [x] Verified with the editor binary (`--check-only --script` can not see the autoloads, so the scenes themselves were run):
  - `--headless --import`: no script errors.
  - `res://runtime/tests/ui_test.tscn`: all checks passed.
  - Main scene for 120 frames: no errors. Smoke test (`-- --smoke-test`): 18 passed, 1 warning, 0 failed, as before.
- Not checked here: how it looks (no windowed run) and a real gamepad.
- [ ] **Test (user):** press F5 in `new-game-project`:
  - Title: every rail button; Esc steps back. Save Files and Options with the mouse, keyboard and a pad. Extras > Gallery and Side Stories (unlock one with `GameState.unlock("cgs", "cg_01")`).
  - New Game, then Esc: Save to a file (with a note), Load, Delete, Inventory, Story Tracker, Options, Quit to Title.
  - Look and feel: tweak the palette in `ui/tools/build_theme.gd`, re-run it, and drop art into the `BackgroundTexture`, `GameLogo` and `KeyArt` slots.

## Milestone 1: 3D Prop Maker, Raw Assets, 3D Prop Library (not compiled yet)
- New: studio_prop_builder (JSON to Node3D, shared), studio_prop_viewport (orbit preview), studio_prop_library (Database > Prop Library), studio_raw_assets_page (old Assets importer, now Database > Raw Assets). studio_assets_page is now the Prop Maker.
- Database is a TabContainer: Registries | Raw Assets | Prop Library. The 2D registry is titled "Prop Presets (2D)".
- Props: res://props/<id>.json. "scale" is size in metres; per-face textures apply to box and wedge only.
- Build and test pending (user compiles).

## Milestone 2: Side Scroll 3D diorama, fly camera, shared gizmo (not compiled yet)
- StudioPropViewport: right-drag look + W A S D Q E Shift fly (polled only while right button held), camera override for Camera Mode, environment override.
- New: studio_gizmo_3d (shared Move/Scale/Rotate, used by the Prop Maker and Side Scroll), studio_scene3d_builder (3D scene JSON to Node3D, normalize, 2D conversion), studio_scene3d_editor (the diorama editor). studio_prop_builder gained build_by_id / bounds_by_id.
- Story tab is labelled Side Scroll with a 2D / 3D switch. Play skips 3D scenes; Problem Checker notes them.
- Prop Maker gizmo keys are now W Move, E Scale, R Rotate.
- Deviations: Sprite3D objects (including sprite_2d) are anchored at their feet; Camera Mode shows 16:9 letterboxed.

## Milestone 2 follow-up: fly fix, keybinds, multi-select, Side Scroll 3D cleanup (not compiled yet)
- StudioPropViewport: flying no longer stops on focus loss (only when the right button is released, polled each frame); physical keys; fly keys consumed while flying; flying starts after a 4 px drag or a fly key, so a quick right-click calls a context-menu callback instead.
- StudioGizmo3D: MODE_SELECT (no handles) and text_field_has_focus().
- Prop Maker and Side Scroll keys: V / Esc Select, M Move, E Scale, R Rotate, F, End, Ctrl+D / C / V / Z / Y, Delete / Backspace (Tab in Side Scroll), handled in shortcut_input.
- Side Scroll 3D: multi-selection (Shift+click, box select, multi-select hierarchy), group gizmo edits, right-click and "+ Add" menus with a prop picker, one-row toolbar, inspector first with collapsible Scene Settings / Environment & Fog. The 2D Scene Builder is unchanged; its Ctrl+Z / Ctrl+Y now only act while it is shown.

## Milestone 2 follow-up 2: startup signal errors, Prop Maker parity with Side Scroll (not compiled yet)
- Root cause of four "nonexistent signal" errors: connect() to an inherited signal inside the constructor of a class that isn't registered in ClassDB (it is added after memnew's constructor returns). Fixed by connecting later: StudioPropViewport gui_input, StudioProblemChecker custom_action and StudioPropPagesDialog confirmed on NOTIFICATION_ENTER_TREE (guarded); StudioEditorPlugin connects EditorNode's distraction_free_mode_changed on ENTER_TREE and disconnects on EXIT_TREE. This restores right-drag fly, wheel, middle-drag and quick right-click in Side Scroll and the Prop Maker, the Problems window's Rescan, and the State Pages dialog's OK.
- Prop Maker (studio_assets_page): multi-selection (Shift+click, box select, multi-select Parts list), group gizmo edits, group Duplicate / Copy / Paste / Delete / Mirror / Snap to Floor, a right-click menu and a "+ Add" menu, and a one-row toolbar matching Side Scroll. Pivot moved into the inspector. Move stays the default tool.

## Milestone 3 Part 1: 3D camera commands, Event Previewer, Cutscene Videos in Database (not compiled yet)
- New: studio_camera_director (Cut, Smooth Slide with four eases and quaternion slerp, Follow; snapshot / restore for saves) and studio_event_previewer (embedded in Events).
- Events: `camera_move` and `camera_follow` commands, PARAM_VEC3 and PARAM_MARKER fields, `position` on move / set_position, Preview Scene + Auto + Previewer toggle, Use Previewer Camera.
- The top-level Cutscenes tab is gone (PAGE_PLAY is now 7); StudioCutscenesPage is Database > Cutscene Videos, saved by the Database page's Save All.
- StudioScene3D: `movement` (side / free), trigger `activation`, `door_id`, `target_door`, `target_position`; find_marker() and find_object_node() (object nodes carry `studio_object_id`). Side Scroll's inspector shows Movement, Activation, Door ID, Target Door and Target Position.
- Problem Checker: checks 3D scenes and maps instead of skipping them, and Camera Move markers against the Preview Scene (or any 3D area).
- Not yet: Play tab 3D, 3D Maps (Part 2) and the runtime port (Part 3).

## Milestone 3 Part 2a: 3D Maps, 3D doors, 3D problem reveal (not compiled yet)
- StudioScene3DEditor: set_area_folder() (res://scenes or res://maps) replaces the hardcoded folder in the list, save and new; map mode retitles the list, hides Convert 2D..., makes new maps with default_map() and selects the 1 m grid. Grid sizes are now 0.05 / 0.1 / 0.25 / 0.5 / 1 m. reveal() selects an object or Camera Angle Marker by ID, after the discard question if there is one.
- Maps: a 2D Tile Map / 3D Map switch; 3D maps open in a StudioScene3DEditor at res://maps. The 2D list hides 3D maps; save, unsaved state, installment and reveal cover both.
- StudioScene3D: default_map(); scene `camera_follow_player`, `use_bounds`, `bounds_min`, `bounds_max`; trigger `once`. The inspector shows Camera Follows Player, Walk Bounds, Bounds Min / Max and Once.
- StudioDoors::list_areas: 3D exit triggers' `door_id` are doors.
- Problem Checker: 3D problems carry kind_key "object" or "marker" and the ID; Side Scroll and Maps reveal select it.
- Not yet: Play tab 3D (Part 2b) and the runtime port (Part 3).

## Milestone 3 Part 2b: 3D Play tab (not compiled yet)
- StudioPlayPage: MODE_SCENE_3D for "world": "3d" scenes and maps, and WAIT_CAMERA. A StudioPropViewport (world_3d) sits behind the canvas in the 16:9 frame, with navigation, grid, mouse and focus off; its camera is the StudioCameraDirector shot plus shake. The canvas skips its black fill and the 2D world in 3D areas; 2D light layers and point-and-click are off there.
- _character_frame(): the frame picking from _draw_character, now shared by 2D drawing and the 3D Sprite3Ds (_apply_sprite_frame).
- Player Sprite3D at the Player Spawn; side (X) and free (camera-relative X/Z) movement; walk bounds or objects box + 1 m; prop footprint blocking with a 0.3 m step-over; camera_follow_player using the spawn offset.
- NPC objects are Actors (feet_3d, target_3d, node_3d, sprite_3d, sheet_3d) for move, set_position, visibility, animation and emote; bubbles are projected through the camera.
- trigger_3d: touch / action event triggers (once), exits to target_door or target_scene + target_position with the arrival door kept inactive, and area enter / leave with its event on every entry.
- 3D commands: camera_move (cut, smooth_slide, wait), camera_follow, camera_reset, camera_zoom, camera_focus, camera_shake, move and set_position with `position`, and the dialogue [CAMERA: ...] tags. Ambience, Set Light / Ray and Set Collision log a 2D-only notice.
- Save slots: optional player.position_3d and camera_3d; area kind from the folder. The spawn list shows 3D exit doors.
- Not yet: the runtime port (Part 3).

## Milestone 3 Part 3a: runtime 3D core (GDScript, in new-game-project/runtime; not run yet)
- New: core/prop_builder.gd (StudioPropBuilder: normalize, sizes, bounds, pivots, primitive and faceted meshes with metre UVs, materials, collision shapes, .glb loading; exported .glb props are found through their .import / .remap entries), core/scene3d_builder.gd (StudioScene3D: normalize, default_scene / default_map, environment and fog, lights, sprites with the 100 x 180 stand-in, Area3D triggers, find_marker, find_object_node, object_local_bounds), core/camera_director_3d.gd (StudioCameraDirector: easing, slerp, follow, snapshot / restore).
- shika_data.gd: is_3d, get_vec3, vec3_array; list_areas counts 3D exit door_ids; area_start falls back to a 3D Player Spawn.
- GameState.gd: player_position_3d and has_position_3d, saved as player.position_3d only when set.
- smoke_test.gd: 3D checks on in-memory fixtures (props, scenes, camera director, save fields).
- Not yet: game_runner.gd 3D (Part 3b).
- [x] Headless smoke test: 51 passed, 0 failed (user run).

## Milestone 3 Part 3b: Game Runner 3D (GDScript; not run yet)
- game_runner.gd: Mode.SCENE_3D and Wait.CAMERA; a World3D SubViewportContainer (own World3D and Camera3D) under World; _enter_area() split into a file read and _enter_area_data(), with _enter_area_3d() porting StudioPlayPage's 3D entry (spawn, NPC actors, prop blockers, walk bounds, door / target_position / spawn arrival, camera follow offset). A default sun when the area has no lights.
- Shared _character_frame() for 2D drawing and the 3D Sprite3Ds; side and camera-relative free movement; prop footprint blocking with a 0.3 m step-over; trigger_3d touch / action / once, exits and areas; camera_move (cut, smooth_slide, Wait.CAMERA), camera_follow, camera_reset, camera_zoom, camera_focus, camera_shake, 3D move / set_position and the [CAMERA: ...] tags; 2D-only notices; projected bubbles; 2D lights and point-and-click off in 3D.
- Saves: area kind, GameState player.position_3d and runtime camera_3d, restored by _resume() (which, like _launch(), can take an in-memory area for tests).
- smoke_test.gd checks 4-7: an in-memory 3D scene (spawn, prop blocking, touch once, action, exit to target_position and to a real target_door, Camera Move cut and slide, Camera Follow), an in-memory 3D map (free movement, walk bounds), save / load through JSON, and every 3D area in the project.
- Milestone 3 complete (pending the final headless smoke test).

## Milestone 3 QoL Phase 1 (C++; not compiled yet)
- smoke_test.gd: three `:=` declarations from untyped `runner` calls now `: bool =` (loaded, map_loaded, saved_ok).
- 3D inspector: no set_text() on the field being written (caret fix); data-only text keys skip the world rebuild.
- StudioScene3D: sprite_sheet, walk_speed, npc event_id / interact_radius / once, trigger attach_to; character_frame(), animation_cells(), uses_rpg_sheet(), load_characters() (cached), character_sheet(); NPCs show their idle frame; object_local_bounds(object, scene).
- StudioCameraDirector: fov zoom track (zoom_to), follow_after_move(), is_moving(), is_tracking() / get_tracked_target(), snapshot keeps both.
- Events: camera_zoom_3d, set_speed, camera_move follow_player; StudioEventsPage::command_label().
- New studio_event_picker (Select Event...), used by the 3D Event fields; Side Scroll / Maps pass Open in Events.
- Event Previewer and Play: camera_zoom_3d, follow after move, player-centred camera_reset, zoom on the fov track, WAIT_CAMERA on slides and zooms; Play also sprite_sheet, walk_speed, set_speed (2D and 3D, saved), NPC interact radius, attached triggers, autorun.
- Side Scroll inspector: Sprite Sheet, Walk Speed, Interact Radius, NPC Event / Once, Attach To, Autorun, Center Camera on Player.
- StudioPropViewport: fly speed overlay, Ctrl+0.
- Problem Checker: sprite_sheet, walk_speed, NPC events, attach_to, autorun.
- Next: Phase 2 (inline props, spotlight god rays, 3D hover / click, crowd zones, parity extras), then Phase 3 (runtime).

## Milestone 3 QoL Phase 2 (C++; not compiled yet)
- StudioScene3D and runtime/core/scene3d_builder.gd: empty object / light names fall back to kind / type.
- StudioScene3D: inline props, crowd_zone_3d, spot god rays, light IDs; player_spawn character_id; NPC display_name / facing / passable; trigger display_name / locked / locked_message / transition_video.
- Camera director and Events: Base Camera (`__base__`); `set_character` (also in the Event Previewer).
- Assets: Prop Maker inline mode (edit_inline, StudioInlinePropDialog).
- Side Scroll / 3D Maps inspector: the new fields, switch / pool / mood dropdowns, Add Inline Prop, Add Crowd Zone, Edit Parts..., Save as Reusable Prop..., Edit in Prop Maker.
- NPC Generator: optional preset character_id.
- Play: Player Spawn character (toolbar list removed), strict `player` targeting, NPC variants by switch, NPC blocking, trigger conditions, locked exits and videos, 3D hover and click-to-walk, crowd zones, 3D Set Light / Collision / Ambience.
- Problem Checker: checks for the above.
- Next: user compile and test, then Phase 3 (GDScript runtime parity: set_character, `__base__`, inline props and the new fields).

## Milestone 3 QoL Phase 3: GDScript runtime parity (new-game-project/runtime; not run yet)
- camera_director_3d.gd: fov zoom track, follow_after_move, `__base__`, snapshot / restore of both.
- scene3d_builder.gd: new object, light and scene fields, uses_rpg_sheet, shared character_frame, textureless NPC idle frames, inline props, god ray cones, crowd_zone_3d.
- game_runner.gd: camera_zoom_3d, follow_player, player-centred camera_reset; set_speed, set_character, walk_speed; NPC events, solidity and same-character variants; attach_to, switch conditions, autorun, locked exits and transition videos; 3D set_light, crowd zones, hover nameplates and click-to-walk.
- GameState: player_character_override and speed_multipliers in saves.
- Behaviour changes: only `player` means the player; the `rm_char_nova` fallback is gone (explicit start player, else default_player_id, else Player Spawn character, else first); a chosen start player overrides Player Spawns.
- smoke_test.gd: "Area default" player option and Phase 3 checks.
- First smoke run: 89 of 96 checks passed. Fix: the `debug_characters` merge listed the `_ids` key as a character, so `resolve_character()` errored. The merge now skips it, and `resolve_character()` skips any listed ID without an entry.
- Next: user re-runs the headless smoke test (`godot --headless --path <project> -- --smoke-test`), then `graphify update .`.

## 3D elevation walking and weather particles (C++ and GDScript; not compiled or run yet)
- Elevation: `StudioScene3D::append_walk_solids()` / `probe_walk()` (and the same in scene3d_builder.gd) replace the flat AABB blockers in the Play tab and game_runner.gd. The player climbs Wedge ramps, tilted Box surfaces and rises up to 0.45 m (was a 0.3 m step-over), slopes up to 50 degrees, snaps down small drops and falls from big ones. New scene field `floor_height` (Scene Settings **Floor Height**).
- Behaviour changes: props with `has_collision` off no longer block; a player above the floor with nothing underneath falls on its first step.
- Weather: new `studio_weather_3d.{h,cpp}` and `runtime/core/weather_3d.gd` (CPUParticles3D); `weather_3d` event command (new two-number parameter type for wind); scene `weather_preset` / `weather_intensity` with a live preview in the 3D editor; Event Previewer, Play tab and Game Runner support; `weather_3d` in 3D save slots (GameState in the runtime); Problem Checker values.
- smoke_test.gd: elevation course (ramp, bridge, stairs, wall, steep slope, fall, no-collision prop, camera, save) and weather checks.
- Next: user compiles (scons; two new files in editor/plugins), runs the headless smoke test, then `graphify update .`.

## Solid-NPC check, selection locking and Prop Maker upgrades (C++ and GDScript; not compiled or run yet)
- Solid NPC: the collision code was right; the smoke check still expected the old stopping point. It now accepts x 5.35 to 5.501.
- Locking (`editor_locked`): Prop Maker parts and lights; Side Scroll and 3D Maps objects and lights.
- Prop Maker: Character Reference, Night Preview, Face Resize (T), Surface Snap, Scatter, Eyedropper / Paint Bucket, Symmetry, Rotate About, Punch Opening, Hollow Box, Flush / Trim, material presets, `metallic` / `alpha` / `uv_offset`, embedded `lights`.
- New files: `studio_assets_page_tools.cpp`, `studio_prop_tools.{h,cpp}` (picked up by the existing SCsub). `StudioGizmo3D` gains `MODE_FACE`.
- smoke_test.gd: checks for glass / metal / UV materials, embedded prop lights, placed prop lights and `editor_locked`.
- Next: user compiles (scons), runs the headless smoke test, tries the editor tools by hand, then `graphify update .`.

## Base Studio polish and 2D editor retirement (C++ and GDScript; not compiled or run yet)
- Side Scroll and 3D Maps: hierarchy folders (`folders`, `folder_id`), right-click menu and lock shortcuts, folder-tree area browser with Rename / Duplicate / Delete, custom grid and angle steps (also in the Prop Maker).
- God rays: volumetric rays for spot and omni lights with real shadows, CPU occlusion against solids and floor, moving-character cuts in the shader; Set Light / Ray `change_ray` / `god_ray` / `ray_opacity`.
- 3D tilesets: `data/tilesets.json`, Tileset Palette with Add Tileset..., Tile Stamp, `tile_3d` quads, scene `floor_texture`, `res://tilesets` in Raw Assets.
- Side sheets: `walk_up` / `walk_down`; event command `set_movement_3d` (kept in saves as `movement_3d` until the area changes).
- 2D Scene Builder and 2D Tile Map editors retired; 2D files still play. Create Return Door went with them. `studio_story_page.{h,cpp}` and `studio_maps_page.{h,cpp}` must be deleted by hand before building.
- New files: `editor/plugins/studio_god_rays.{h,cpp}`, `studio_tiles_3d.{h,cpp}`, `studio_snap_choice.{h,cpp}`, `studio_scene3d_tree.cpp`, `studio_area_io.cpp`; `runtime/core/god_rays.gd`, `runtime/fx/volumetric_ray.gdshader`.
- smoke_test.gd: god ray, tile, floor texture, folder, walk up / down, movement mode and save, and 2D playback checks.
- Next: user deletes the four retired files, compiles (scons), runs the headless smoke test, then `graphify update .`.

## Presentation and editor QoL batch (C++ not compiled yet; runtime smoke test passed)
- Sprites discard transparent pixels (`configure_sprite`); character shadows (`character_shadows`, default true); Side Scroll idle is unmirrored after walking.
- Database **Balloons** registry (`res://data/balloons.json`) replaces the built-in emote presets; Problem Checker and Studio search cover it.
- New event commands `screen_fade_out`, `screen_fade_in`, `show_image`, `hide_image`; Wait is a 1-6000 number box; numeric event fields no longer lose their range and step to the slider (this affected Set Move Speed and other numbers, so re-check saved values).
- 3D editor: Camera Mode keeps the last selected camera / marker; Tab toggles it without moving focus; a plain hierarchy click selects one row (Ctrl / Shift for several).
- New files: `editor/plugins/studio_balloons.{h,cpp}`, `studio_screen_layer.{h,cpp}`; `runtime/core/balloons.gd`, `runtime/core/screen_layer.gd`.
- smoke_test.gd: presentation checks. Headless run with the previously built editor: 133 passed, 3 warnings, 0 failed.
- Next: user compiles (scons) and tries the editor, Event Previewer and Play tab by hand.

## Opacity, movement lock, skip dialogue, starting spawn and scale batch (C++ not compiled yet; runtime smoke test passed)
- Universal `opacity`; Set Move Speed **Lock Movement**; **Skip Dialogue (Test Placeholder)**; **Player & NPCs** hierarchy section; opening fades and images with no delay; **Set as Starting Spawn**; single-end Scale gizmo (Alt: symmetric). See STUDIO_SPEC.md.
- Runtime mirrored in `res://runtime/` (the RM THE REAL GAME project).
- smoke_test.gd: new checks; the 3D parity autorun check now expects the autorun to have run during the launch. Headless run with the previously built editor: 139 passed, 3 warnings, 0 failed.
- Next: user compiles (scons) and tries the gizmo, hierarchy, starting spawn, Event Previewer and Play tab by hand.

## Dialogue boxes and the `& <BOX_ID>` line (C++ not compiled yet; runtime checks passed)
- Database **Dialogue Boxes** registry (`res://data/dialogue_boxes.json`, `"boxes"`): MZ-style 9-slice frames with slice insets, text padding and tint, a resizable live preview, and a built-in `DEFAULT` that can't be renamed or deleted (**Reset to Code-Drawn Default**). A new generic `DBF_COLOR` field type serves the tint.
- Dialogue scripts: a standalone `& <BOX_ID>` line switches the box for the lines after it; every dialogue, message and choice opens on DEFAULT. Separate from `[THOUGHT]`. Applied in the Dialogue tab preview (with a **Dialogue Box** insert menu and a Dialogue Commands category), the Play tab, the Event Previewer and `runtime/dialogue_box.gd`.
- No image, a missing image or an unknown ID keeps each surface's existing code-drawn box unchanged (the Dialogue tab and Play tab now build theirs with the shared `StudioDialogueBoxes::make_editor_default_style()`, same values).
- Problem Checker: unregistered `& <BOX_ID>` lines (renames aren't rewritten into scripts), missing images, slices that don't fit the image, invalid or repeated IDs. Studio search lists the boxes.
- New files: `editor/plugins/studio_dialogue_boxes.{h,cpp}`; `runtime/core/dialogue_boxes.gd`.
- smoke_test.gd: `_check_dialogue_boxes`. The full headless smoke scene hung with no output (as in the earlier Sprint 1 session), so it wasn't confirmed; scratch headless checks of `core/dialogue_boxes.gd` and `dialogue_box.gd` passed.
- Next: user compiles (scons), then tries the Database preview, the Dialogue tab, Event Previewer and Play tab by hand.

## Event switching, Auto-Save, sky / glow and lighting presets (C++ not compiled yet; runtime checks passed)
- Events tab: switching events or making a new one never asks. Unsaved edits stay in memory per event (` *` in the list; new events listed as `(unsaved)`), and Save All writes them all, listing any refused in one warning. **Auto-Save** toggle (on by default, per project) writes the open event 0.5 s after the last edit; it waits while the Event ID has focus and leaves renames of saved events to Save All. The discard dialog is gone.
- 3D environment: new `sky` (ProceduralSkyMaterial gradient) and `glow` blocks, both off by default, in the builder, inspector (section renamed **Environment & Lighting**) and `runtime/core/scene3d_builder.gd`.
- Lighting presets: a preset bar at the top of Environment & Lighting with five built-ins (Daylight Clear, Golden Hour, Overcast / Foggy, Moonlit Night, Indoor Warm) and the project's own in `res://data/lighting_presets.json` (Save Current / Overwrite / Rename / Delete, written at once). Apply is one undo step and sets the environment plus the first Sun.
- New files: `editor/plugins/studio_lighting_presets.{h,cpp}`.
- smoke_test.gd: `_check_sky_and_glow`. A scratch headless run of the same checks passed (3/3); the smoke test parses (only the usual autoload errors in check-only mode).
- Next: user compiles (scons), then tries switching events with unsaved edits, Auto-Save, Save All, and the preset bar in Side Scroll and Maps by hand.

## Transform Prop and Studio UI feedback (C++ not compiled yet; runtime checks passed)
- Transform Prop event command: Absolute / Relative move, rotate and scale of a prop, 3D tile or sprite, with duration, easing, wait, a hinge offset about the pivot, and collision keep / disable / enable on finish. Same behaviour in the Event Previewer, Play tab and runtime; changes last until the area is entered again. The Problem Checker flags missing or unmovable targets.
- New shared helpers: `editor/plugins/studio_prop_motion.{h,cpp}` and `runtime/core/prop_motion.gd`. Walk solids honour an in-memory `collision_override` on the object.
- Studio UI feedback: `editor/plugins/studio_ui_fx.{h,cpp}` with popup and panel animations, toasts and procedural sounds; an SFX toggle in the top bar, settings under `studio/ui_fx/`. Wired into tab switching, Save All, duplicates, the Events / Dialogue popups, Play / Previewer start, lighting presets and the 3D fold sections.
- smoke_test.gd: `_check_transform_prop`. A scratch headless run of the same checks passed (6/6).
- Next: user compiles (scons), then tries a door swing with a hinge in the Previewer and Play tab, collision on finish, and the UI sounds and toasts by hand.

## Placed tile improvements (C++ not compiled yet; runtime smoke test passed)
- Scene Hierarchy: unfiled `tile_3d` objects get their own **Tiles (N)** section, folded by default (filed tiles stay in their folders); a tile picked in the viewport unfolds it.
- **Lock Tiles** toggle (3D toolbar, on by default, remembered per project): viewport clicks and box selects pass through tiles; bypassed while Tile Stamp is on.
- Batching: 2+ fully opaque tiles with the same `StudioTiles::batch_key()` draw as one `MultiMeshInstance3D` (`TileBatch<n>`) built from `StudioTiles::build_tile()`, in the Studio builder and `runtime/core/scene3d_builder.gd`. Holders stay findable; `editable_object_node()` takes a tile out of its batch for Transform Prop (Play tab, Event Previewer, Game Runner, RM cart).
- smoke_test.gd: `_check_tile_batching` (placement, mesh, material, shadows, collision, detaching). 168 checks: 157 passed, 11 warnings, 0 failed, headless and with Vulkan.
- Next: user compiles (scons), then tries the Tiles section, Lock Tiles and a Transform Prop on a batched tile by hand.

## Runtime autoload decoupling (runtime only; smoke test passed)
- `runtime/` no longer names autoloads as globals: `runtime/core/autoloads.gd` (`AL.settings()`, `AL.state()`, `AL.saves()`, `AL.node()`) in 11 scripts; `game_runner.gd` finds `/root/RMSurvival` and its HUD at run time and skips exploration without them.
- `runtime/tests/smoke_cli.gd`: the `-s` entry (mounts missing autoloads, runs the smoke test in auto mode). `smoke_test.gd` gains `force_auto_mode`.
- Same results as before on every route (`-s smoke_cli.gd`, `smoke_test.tscn -- --smoke-test`, and with `rm_systems` removed). `ui_test.tscn` keeps its 2 earlier failures.

## Base Studio milestone summary (docs audit, 2026-12-10)
- Done since "Base Studio complete": presentation QoL; opacity and movement lock; dialogue boxes and `& <BOX_ID>`; event switching with per-event buffers, Save All and Auto-Save; sky, glow and lighting presets; Transform Prop; Studio UI FX; placed tile improvements; runtime autoload decoupling.
- STUDIO_SPEC.md audited against `editor/plugins/` and `runtime/`: code locations added to Dialogue boxes, Switching events, Lighting presets, Transform Prop and Studio UI feedback; new sections "Placed tiles" and "Runtime autoload access"; the headless smoke-test command corrected (the main scene is the Title Screen now).
- Still open: every C++ change since "Base Studio complete" is uncompiled. Compile (scons), test by hand, then commit.

## Kimya Phase 1: the shell (C++ not compiled yet)
- Tabs: the page enum gains `PAGE_NODES` and `PAGE_TIMELINE` first and `PAGE_DELIVER` last, so the tab index still equals the enum and every `set_current_tab(PAGE_X)` keeps working. Maps, Events, Dialogue, Database and Play are hidden with `TabBar::set_tab_hidden`. Visible: **Nodes | Timeline | Sets | Characters | Assets | Deliver**; Side Scroll is renamed Sets; the Studio opens on Nodes. Nodes, Timeline and Deliver are placeholder pages.
- Project bar (was the installment bar): **Initialize Kimya Project** runs the shared initializer, then adds `res://shots`, `res://puppets`, `res://renders` and `res://data/kimya_project.json`; on a game project (`studio_project.json` but no Kimya file) the button reads **Make Kimya Project** and adds only those. Nothing is overwritten. With a Kimya file the bar shows the output preset (`cutscene` ogv 12 fps, `mv_24` mp4 24, `mv_30` mp4 30) and the width / height (even, 16 to 7680), written to the file at once. An unreadable file shows its error on the bar, the defaults are used, and the file is left alone until a value is changed.
- New files: `editor/plugins/studio_kimya_project.{h,cpp}` (`StudioKimyaProject`: presets, read with per-value defaults, validated write that keeps other keys, non-destructive `initialize()`).
- Shared-file hooks in `studio_editor_plugin.{h,cpp}` are marked `// Kimya:`. `_initialize_installment()` now returns bool.
- Not in this batch: Assets sub-tabs (Raw Assets and Prop Library under Assets), and the known links to hidden tabs (Sets "Edit Event", Problems entries).
- Next: user compiles (scons), then opens the Studio on an empty project (Initialize Kimya Project), on a game project (Make Kimya Project), and with a broken `kimya_project.json`, and changes the preset and size by hand.

## Kimya Phase 2: shot graphs and the Nodes page (C++ not compiled yet)
- Phase 1 leftovers: the Assets tab has sub-tabs **Prop Maker | Raw Assets | Prop Library** (new instances in the plugin; Database keeps its own, hidden), Open in Prop Maker selects the Prop Maker sub-tab, and the default Project ID is `kv`.
- Shot graphs: `editor/plugins/studio_kimya_graph.{h,cpp}` (`StudioKimyaGraph`). `res://shots/<shot_id>.json` with nodes (`id`, `type`, `name`, graph `position`, `animate_on_n`, `params`, `keyframes`, `modifiers`) and `connections` (schema in KIMYA_SPEC.md). Keys in seconds with linear / smooth (cubic Hermite) / stepped segments; evaluation is a pure function of the time with Animate on Ns quantization before curves and modifiers. Modifiers: Shake (seeded value noise), Follow, Look-at, Path, Expression (own safe parser, no engine access).
- Node types: Asset (prop `.json` / `.glb`, 3D scene, tileset cell), Character (Sprite3D card from `characters.json`), Transform (with pivot), Merge (4 inputs), Light (directional / omni / spot, lighting preset), Camera (with stateless Camera Director moves), Render. They build through `StudioPropBuilder`, `StudioScene3D`, `StudioTiles`, `StudioLightingPresets` and `StudioCameraDirector`; `apply()` sets the animated values per frame without rebuilding.
- Nodes page: `editor/plugins/studio_kimya_nodes_page.{h,cpp}` on `PAGE_NODES`: shot selector, + New Shot, Save Shot (and Save All / `*`), Duration, + Add Node (and right-click), Move / Rotate / Scale, Auto Key, Render Camera, Play / Pause / Stop, scrubber and frame readout, Curves drawer; GraphEdit, inspector (key buttons, Animate on Ns, Camera Moves, modifier stack), curve editor (select / drag / retime / interpolation / delete keys), and a live viewer at the output's aspect ratio (`StudioPropViewport` + `StudioGizmo3D`, writing the selected node's parameters, keyed when Auto Key is on or the value is animated).
- Self-check: `StudioKimyaGraph::self_test()` (curves, Animate on Ns, noise, expressions, loops, modifier timing) runs at Studio start in debug builds and prints failures. Not run yet (needs the build).
- Not done: undo / redo on the Nodes page, renaming shots or node IDs, the Sets trigger "Edit Event" link to the hidden Events tab, GDScript twins (the graph is editor-only until Deliver bakes it in Phase 6).
- Next: user compiles (scons), then makes a shot with a set, a character and a camera move, plays it on 1s and 2s, drags with the gizmo with Auto Key on and off, edits curves, saves, and reopens it.

## Kimya Phase 4: camera preview, clipboard, viewport-first layout, timeline tracks (C++ not compiled yet)
- Camera: Camera View / Free Roam toggle (button and Tab, echoes swallowed); new Camera nodes at (0, 1.5, 6) aimed at the origin; `StudioKimyaGraph::camera_pose()` (shared by `apply()` and the viewer); Camera View falls back to the selected or first camera when none is wired to Render; camera bodies and frustums in Free Roam, gizmo on unwired cameras; dotted motion paths.
- Editing: Delete / Backspace, Ctrl+D / C / X / V, right-click menu on nodes, empty graph and outliner, Disconnect Wires. Page-local undo / redo (Ctrl+Z, Ctrl+Shift+Z, Ctrl+Y), which Phase 2 didn't have.
- Layout: viewer (70%) with Stage Outliner over the inspector (30%) on top, full-width collapsible graph below, coloured node title bars.
- Timeline: `StudioKimyaTimeline` replaces the scrubber slider: frame ruler, playhead, draggable / deletable key diamonds, track rows for keys, modifiers and camera moves.
- Unchanged: + New Shot still makes its Camera / Sun / Merge / Render graph; Add Node and Transform behave as before.
- Not compiled or run: the changes were only read over (declarations match definitions, braces balance).
- Next: user compiles (scons), then tries Tab (also held, and while typing), Camera View on a wired and an unwired camera, the frustum and gizmo, copy / paste of wired nodes with a Follow target, undo after delete and after a gizmo drag, Hide Graph, and retiming and deleting keys on the timeline.

## Kimya Phase 5 (2026-12-13, written, not compiled)

- **Godot UI toggle** replaces Godot Advanced: hides the scene tabs, main screen switcher, run bar, bottom dock and side docks while in the Studio; saved in project metadata. `studio_editor_plugin.{h,cpp}`.
- **Layouts:** every split persists (`kimya_layout` project metadata), low floors, clipped panels, pages scroll. One helper in the plugin walks each page, so Characters, Sets, Assets and Prop Library didn't need their own code. Small floor fixes in `studio_scene3d_editor.cpp` and `studio_assets_page.cpp`.
- **VideoPlane node:** new `studio_kimya_video.{h,cpp}` (FFmpeg cache, frame-by-time playback); graph, inspector, outliner.
- **Bezier handles:** graph evaluation and curve editor; `set_key` now keeps a key's extra fields; three new self-test checks.
- **Timeline page:** new `studio_kimya_timeline.{h,cpp}` and `studio_kimya_timeline_page.{h,cpp}`; in Save All; double-click opens a shot in Nodes.
- **To check after building:** the four bars hide and come back; splits survive a restart; a `.ogv` and an `.mp4` on a VideoPlane show the right frame when scrubbing and playing (Theora seeking is the untested part); handle drag and Shift-drag; timeline reorder, trim, snap, waveform and sync.

## Kimya Phase 6 (2026-12-14, written, not compiled)

- **Video:** conversion progress (`execute_with_pipe`, pumped each frame); `StudioKimyaVideoDecoder` shared by the plane and the new trim dialog (`studio_kimya_video.{h,cpp}`); grouped VideoPlane inspector.
- **Nodes:** click picking, V / Esc / M / R / E / F, a Select tool, the viewer fills its panel with a 16:9 guide, framed outliner and inspector, graph centred on open. `studio_kimya_nodes_page.{h,cpp}`; overlays follow the guide (`studio_kimya_text.cpp`).
- **Timeline:** direct `.wav` / `.ogg` / `.mp3` loading, zero-length streams play, scrub preview. The cause of the silent playback wasn't reproduced.
- **Studio bar:** removed the Save All status label.
- **To check after building:** convert an `.mp4` and watch the bar; drag the Start Marker; an `.ogv` that reports no length; picking and F on each object type; subtitle, balloon and dialogue box against a rendered frame; audio on Play and while scrubbing.

## Kimya Phase 7 (2026-12-14, written, not compiled)

- **Deliver page:** new `studio_kimya_deliver_page.{h,cpp}`: timeline or one shot, `.ogv` / `.mp4` / PNG, frames through a hidden SubViewport then FFmpeg with the music, progress and Cancel, render history. `StudioKimyaFFmpeg` split out of the video conversion code so both use it.
- **Import from Project:** scanning and copying in `studio_kimya_project.{h,cpp}`, the checklist in new `studio_kimya_import_dialog.{h,cpp}`; buttons in the Studio bar and on the Nodes toolbar. Sets, Characters and Assets have no button of their own (the bar's shows on every tab).
- **Timeline:** undo / redo snapshots and Split at Playhead (`StudioKimyaSequence::split_clip`).
- **To check after building:** render a short timeline to each format and play it (audio offset positive and negative); Cancel in both stages; minimised editor; import a set with props and a character from a Shika project and open it in Sets; undo after a trim drag, a split and a BPM change.

## Kimya Phase 8A (2026-12-14, written, not compiled)

- **Space:** one guard, `StudioUI::space_plays`, for Nodes (new) and Timeline; consumed so focused buttons aren't clicked. `studio_editor_plugin.{h,cpp}`.
- **Animation keyframes:** string keys in shot files (`studio_kimya_graph.{h,cpp}`, three new self-test checks); inspector diamond, Auto Key, restart toggle, timeline names and curve drawer (`studio_kimya_nodes_page.{h,cpp}`). Deliver and the Timeline preview follow through `StudioKimyaGraph::apply`.
- **Deliver:** FPS 1 to 120, CRF / Theora quality, target bitrate, audio bitrate, YUV420p, render time and size estimates. `studio_kimya_deliver_page.{h,cpp}`.
- **Unverified engine call:** `Window::get_exclusive_child()` (written from memory; the engine headers weren't read).
- **To check after building:** Space on both pages, while typing in a field, with a button focused, while flying and with a dialog open; a character going idle, walk, attack with restart on and off, on 1s and 2s; save and reopen that shot; renders at 12 and 1 fps and at 120; `.mp4` with a target bitrate and with YUV420p off; `.ogv` with 320k audio.
- **Next:** Batch 8B (multi-track Timeline, audio in Nodes, drag-and-drop), after 8A compiles.

## Kimya Phase 8B (2026-12-14, written, not compiled)

- **Playback FPS:** the project bar's box (1 to 120), pushed live to Nodes and Timeline.
- **Timeline:** schema 2 with video and audio tracks, mute / solo, overwrite editing, context menu (`studio_kimya_timeline.{h,cpp}`, `studio_kimya_timeline_page.{h,cpp}`); `StudioKimyaMixer` plays the audio there and in Nodes. Debug builds run a timeline self-test when the editor starts.
- **Shots:** made from the Timeline; trimming a clip changes the shot's duration.
- **Drops and audio:** OS file drop on Timeline and Nodes (the editor's own handler is held while Studio is shown), image Asset nodes, audio extraction.
- **Deliver:** black gaps, video clips, mixed audio.
- **To check after building:** open an old timeline (backup written, clips in order); move, trim and overwrite on two video tracks; mute and solo; trim a shot clip and undo; drop an .mp4, a .wav, a .png and a .glb; drop a file on another tab (still imports); extract audio; render a timeline with a gap, a video clip and two audio tracks.

## Kimya Phase 8C (2026-12-15, written, not compiled)

- **Panels:** new `studio_kimya_dock.{h,cpp}`; Nodes (five panels, curves now its own) and Timeline (three) use it. Borders, blue focus border, drag to swap or stack, `res://data/kimya_layout.json`, Reset Layout.
- **HUD:** quick tool and keyframe buttons in the Nodes viewer's side margins.
- **Autosave:** `res://data/.autosave/` with a manifest, recovery prompt, cleared by Save All (`studio_kimya_project.{h,cpp}`, `studio_editor_plugin.{h,cpp}`).
- **VideoPlane:** Match Video Resolution and Frame Camera in Front of Video.
- **To check after building:** drag each panel to swap and to stack, restart the editor, Reset Layout; drag while a panel is hidden; narrow and widen the viewer for the HUD; edit without saving, wait a minute, kill the editor, reopen and try Restore and Discard; frame a video plane under a Transform node and check position and aim.

## Kimya Phase 8D: workspace, lights, video and curves (2026-12-15, syntax-checked with cl /Zs, not built with scons)

- **Workspace:** `studio_kimya_dock.{h,cpp}` rewritten as free sub-windows with snapping (layout schema 2); tab stacking and drag-to-swap are gone. Nodes and Timeline use it.
- **Fullscreen and keys:** F fullscreen preview on Nodes and Timeline; frame selection moved to G.
- **Toolbars:** Save Shot and the mode buttons removed from Nodes; Studio menu in the top bar; key buttons on the Tracks header; new margin HUD.
- **Viewer:** the cursor returns to where a right-button look started.
- **VideoPlane:** Affected by Lights & Shadows (`shaded`, on for new planes).
- **Lights:** Lights submenu, wireframes, god rays for omni and spot (scene and prop builders unchanged).
- **Curves:** multi-select, box select, group move and delete, wheel zoom, middle-drag pan.
- **To check after building:** move, resize, shade, maximize and snap each window, restart, Reset Layout; F / Esc on both pages, switching tabs after; open each Studio menu item; right-click look and release; a lit, keyed and half-opaque VideoPlane under a spot light; spot and omni god rays with animated range and angle; Shift-click, box, group drag, Delete, Ctrl+Z and zoom in Curves.

## Kimya: ImagePlane and ImageOverlay (2026-12-15, written, not compiled)

- **ImagePlane** (`image_plane`): a picture on a quad. `texture_path` (Browse... copies outside files into `res://assets/imported/`), Match Image Resolution (`width_m` / `height_m` = pixels / 1000), `pivot`, `billboard_mode`, `double_sided`, `shaded`, `alpha_cut` (`discard` = alpha scissor shadows), `filter_nearest`, `flip_h`, `flip_v`; keyable `opacity`, `tint`, `emission_color`, `emission_energy` (0..8). Picking, gizmos and Frame Camera in Front of Image (shared with VideoPlane through `_frame_camera_on_plane`). Schema in KIMYA_SPEC.md, "ImagePlane and ImageOverlay".
- **ImageOverlay** (`image_overlay`): a flat picture in the frame, a CanvasLayer like the text overlays (`is_overlay_type` now includes it). `fit_mode`, `offset_px`, `scale`, `rotation_deg`, `filter_nearest`, `z_order`, keyable `opacity` and `tint`. Same frame logic as the text overlays (`kimya_frame` meta); Deliver is unchanged.
- **Menus:** + Add Node and the graph's right-click menu now have Media (Video Plane, Image Plane) and Overlays (Dialogue Box, Balloon, Subtitle, Image Overlay) submenus.
- **Drops:** images on Nodes make an ImagePlane sized to the picture's shape, copied to `res://assets/imported/`; `import_media` has a subfolder argument and there is `is_image_file`.
- **Files:** `studio_kimya_graph.{h,cpp}` (also `get_image_size`, self-test cases), `studio_kimya_nodes_page.{h,cpp}`, `studio_kimya_project.{h,cpp}`, KIMYA_SPEC.md, STEP_LOG.md.
- **Decisions:** `width_m` and `height_m` are stored (and keyable) so the ratio survives before a texture loads; a blended lit plane casts no shadow; `pixel_size` and `offset_px` count a 1080-line frame, like the text overlays' design height.
- **To check after building (scons not run):** add each node from both menus; Browse... with an outside file; Match Image Resolution on a non-16:9 picture; keys and Curves on opacity, tint, emission; discard shadows from a lit cut-out; billboard modes and bottom_center; flips; click-select and gizmos; right-click Frame Camera in Front of Image; each fit mode, offset, scale, rotation and z order in the viewer and in a Deliver render; drop png, jpg, jpeg, webp on the viewport and the graph; an old shot with an Asset image still loads; the debug self-test prints no failure.

## Physics props (C++ not compiled yet; runtime smoke test passed)
- 3D props get `physics_mode` static / dynamic / pushable plus `mass`, `friction`, `bounce`, `gravity_scale`, `push_impulse` (see STUDIO_SPEC.md, "Physics props"). Defaults in the 3D Prop Maker; per-instance overrides in the Side Scroll / Maps inspector (Use Prop clears them).
- Moving props build as `RigidBody3D`: frozen in the editor viewport and Event Previewer, simulated in the Play tab and the game (with a `PhysicsFloor` and static bodies for static props). Walk solids follow the bodies each frame; a blocked step pushes a pushable prop.
- Twins kept alike: `StudioPropBuilder` / `runtime/core/prop_builder.gd`, `StudioScene3D` / `runtime/core/scene3d_builder.gd`; `game_runner.gd` builds with `PHYSICS_ACTIVE`.
- smoke_test.gd: `_check_physics_props()`. 177 checks: 166 passed, 11 warnings, 0 failed (headless, scratch copy).
- Next: user compiles (scons), then tries a dynamic and a pushable prop in the Prop Maker, an override in the inspector and a push in the Play tab.

## Dock windows, Godot Advanced menu and command picker (C++ not compiled yet)
- New `studio_dock_window.{h,cpp}`: `StudioDockCanvas` / `StudioDockWindow` (draggable header, shade and maximize buttons, 8 resize handles, 12 px magnetic snapping with guide lines, fractional rects, raise on click, layouts in `res://data/studio_layout.json`). See STUDIO_SPEC.md, "Dock windows".
- Wired into Side Scroll and Maps (`StudioScene3DEditor`), Assets, Events (with a new Command Inspector window), Dialogue, Characters (Cast) and Database > Prop Library. The old fold buttons for Scene Settings and Environment & Lighting are replaced by their own windows. There is no `StudioStoryPage` / `StudioMapsPage` any more: both tabs are `StudioScene3DEditor`, with page IDs `side_scroll` and `maps`.
- Top bar: **Reset Layout** and **Godot Advanced ▾** (a popup with Godot Menus, Workspaces, Bottom Docks and Utilities including Pin Native Bars). Native menu bar, workspace buttons, run bar and bottom strip are hidden while Studio is showing and restored when it isn't.
- Event Commands picker: at most 75% of the window tall, centered and resizable; Search commands... (Enter picks the first match), a category rail and a scrolling list.
- Next: user compiles (scons), then checks each tab's windows (drag, resize, snap, shade, maximize, Reset Layout, restart to see the saved layout), the Godot Advanced popup (menus, workspaces, bottom docks, Pin Native Bars) and the picker with many categories on a small window.

## 3D model (.glb / .gltf) props: import and blueprints (C++ not compiled yet)
- `StudioPropBuilder` / `prop_builder.gd`: a prop with `model_path` is a model prop (`parts: []`, `base_scale`, `collision_mode` auto|custom, `collision_size`, `collision_offset`, `tint`, `model_aabb`). `prop_bounds()` is the model AABB times `base_scale`, so pivots, `bounds_by_id()` and the selection box need no special case. New `is_model_prop`, `model_bounds` (cached), `model_collision_box`, `make_model_prop`, `apply_tint`, `clear_model_cache`. `build()` adds a "Model" node (scaled, pivot-offset, tinted, faded) and one box shape; a missing model is a magenta stand-in. `list_prop_files()` hides a `.glb` that a blueprint wraps.
- `StudioScene3D` / `scene3d_builder.gd`: `_append_prop_solids` adds one box walk solid for a model prop; inline model props build too.
- Prop Library: **Import 3D Model...** (copy to `res://assets/models`, scan, reimport, measure, write the blueprint) and the Model Blueprint inspector (name, tags, base scale, pivot, collision auto/custom, tint, opacity).
- Problem Checker: warnings for a missing model (placed props and blueprints).
- Smoke test: `_check_glb_prop()`. STUDIO_SPEC.md: "3D model props".
- Next: user compiles (scons), imports a .glb and a .gltf, edits the blueprint, places the prop (palette drag, gizmos, Snap to Floor, Transform Prop), walks into it in Play, and runs `smoke_cli.gd` on a scratch copy of the RM project.

## 3D viewport shortcuts, Add Media / Sprite Media, Shift-scaling (C++ not compiled yet)
- `StudioScene3DEditor`: `E` Move (`M` kept), `R` Rotate, `T` Scale, `G` Focus Selected, `F` 3D Viewport Fullscreen (maximizes the viewport dock window, hides all outlines, restores the user's state on exit), backtick toggles Outlines (selection box plus every `studio_helper` line mesh from the builder). Toolbar labels and tooltips updated; the hierarchy menu says Focus (G).
- Reset Layout asks first (`ConfirmationDialog` in `StudioEditorPlugin`).
- `StudioGizmo3D`: holding Shift while dragging a Scale handle scales X, Y and Z together (`_drag(..., p_uniform)`).
- Add Sprite (2D Cutout) is now **Add Media** (Static Image, Sprite Media). Sprite Media: `sprite_2d` + `media_type` / `media_hframes` / `media_vframes` / `media_frames` / `media_fps` / `media_loop`; new `StudioSpriteMedia` and `runtime/core/sprite_media.gd`; inspector rows appear only for Sprite Media.
- **Pixel Size (m)** removed from the inspector and from new objects (0.01 m per pixel baseline; legacy `pixel_size` is still read).
- Smoke test: `_check_sprite_media()`. STUDIO_SPEC.md updated. The prop-viewport (Assets / Prop Library) `F` frame key is unchanged.
- Next: user compiles (scons), then tries the shortcuts (including text fields and right-click flight with E), fullscreen and the Outlines key, Reset Layout's dialog, a Sprite Media sheet in the viewport, Event Previewer and Play tab, Shift-scaling on a sprite and a prop, and runs `smoke_cli.gd` on a scratch copy of the RM project.

## Kimya: merged origin/main (C++ not compiled yet)
- `studio_editor_plugin.{h,cpp}`: kept Kimya's **Studio ▾** menu (Import, Problems, SFX, Godot UI, Reset Layout) and added main's **Godot Advanced ▾** popup after it. Main's standalone Reset Layout and SFX buttons are not added (the menu has both).
- Reset Layout (menu item) now asks first (`ConfirmationDialog`), then resets Kimya's Nodes / Timeline panels and every `StudioDockCanvas` window.
- **Godot UI** and **Pin Native Bars** are one setting (`godot_ui_on`, saved as before). `_apply_studio_docks()` sets distraction-free mode, then `_apply_studio_chrome()` (Kimya: scene tabs, switcher, run bar, bottom dock) and `_set_native_bars_hidden()` (main: title-bar menus, bottom strip). Godot's menus are in Godot Advanced while Godot UI is off.
- Everything else from main comes along: `.glb` props, `StudioSpriteMedia`, E / R / T / F / G / backtick shortcuts, Shift-scaling, dock windows, physics props.
- Next: user compiles (scons), then checks the Studio menu, Godot Advanced, the Godot UI / Pin Native Bars sync, Reset Layout on a Kimya tab and on an Events or Assets tab.
## Lifelike lighting, GLB node_path props and playtest fixes (C++ not compiled yet)
- Environment: `tonemap_mode` (linear / filmic / aces / agx; omitted = linear, new scenes = agx), `tonemap_exposure` 0.1-4, `ssao` / `ssil` blocks, `sky_radiance`. `shadow_blur` 0-10 on scene lights, prop lights and the preset sun. Rows in Environment & Lighting and the light inspectors (Side Scroll, Maps, Assets); lighting presets carry the new keys. See STUDIO_SPEC.md, "Lifelike lighting".
- Prop material: `normal_texture_path`, `normal_scale` (-4..4), `roughness_texture_path` (triplanar like the albedo texture); Normal Map / Roughness Map rows in the 3D Prop Maker.
- GLB sub-node props: `node_path` on model blueprints (subtree only, origin reset, GeometryInstance3D bounds). Prop Library: node_path field and **Split GLB into Props...** dialog. Problem Checker flags a `node_path` that isn't in its model. New `model_has_node`, `model_node_paths`.
- Playtest: the walking player takes the Player Spawn's scale (`StudioPlayPage::_build_player_3d`, `game_runner.gd`); F5 / F6 run the project / current scene from the Studio (`StudioEditorPlugin::_main_gui_input`); the Play canvas and HUD lose the editor focus ring (`_strip_focus_rings`).
- Smoke test: `_check_lifelike_lighting()`, `_check_glb_node_path()`. Not run (no scons, no Godot run in this pass).
- Part A (rm_server_rack drag lag and mouse fallback) is untouched on purpose; the investigation and A/B test plan are in the session notes.
- Next: user compiles (scons), runs `smoke_cli.gd` on a scratch copy of the RM project, then checks the new rows and presets, Split GLB on a multi-node model, F5 / F6 in Studio, a scaled Player Spawn in the Play tab and the game, and the Play canvas focus ring.

## Freezes, cursor restore, shortcuts and curated Split GLB (C++ not compiled yet)
- Prop and model caches in `StudioPropBuilder` and `prop_builder.gd`; in-place gizmo drags with one rebuild on release; gizmo end-on, lost-release and off-grid fixes.
- Right-click flight restores the cursor; Escape and focus loss end it. Backtick hides the floor grid. F5 / F6 moved to `StudioEditorPlugin::shortcut_input`. Dock windows lose the blue focus border.
- New `studio_split_dialog.{h,cpp}`; Prop Library multi-select Delete and Manage / Delete by Source GLB.
- Smoke test: `_check_prop_cache()`.
- Next: compile (scons), run `smoke_cli.gd` on a scratch copy of the RM project, then try: opening and dragging in a big scene, right-click in docked and floating panels, backtick, F5 / F6, and Split GLB on a large pack (whole-pack click, filters, more than 50 saved, bulk delete).

## Kimya Phase 9 (2026-12-15, written, not compiled)

- **Audio:** `volume` (0..2) and `pan` (-1..1) on audio clips (`studio_kimya_timeline.{h,cpp}`); Volume and Pan sliders and boxes in the Timeline's Clip / Track Inspector (`studio_kimya_timeline_page.{h,cpp}`); the shared `StudioKimyaMixer` applies them (volume dB, panned clips get a runtime bus with `AudioEffectPanner`); Deliver adds `volume=` and `pan=` filters only when not default (`studio_kimya_deliver_page.cpp`).
- **Arrows:** Left / Right = one frame on Nodes and Timeline, guarded by the new `StudioUI::arrow_steps()` (`studio_editor_plugin.{h,cpp}`).
- **Hide:** node-level `hidden`; double-click a card body to toggle. `StudioKimyaGraph::apply` hides the holder (and overlay layers); a hidden Camera isn't the render camera; dimmed card and outliner row. Deliver follows through the same build and apply.
- **Marquee:** left-drag box select in the Nodes viewer, Shift adds, Shift+click toggles, gizmo moves, rotates and scales the whole selection (`studio_kimya_nodes_page.{h,cpp}`, `StudioPropViewport::project_point`).
- **Focus rings:** `StudioUI::strip_focus_rings` over the Studio and the Node Inspector; buttons take no focus.
- **Rename:** right-click Rename..., outliner double-click, graph title double-click, Inspector Name; `StudioKimyaGraph::rename_node`.
- **Decisions:** hidden Camera falls through to the next; card body hides, title bar renames; marquee uses the bounds' centre; rotation turns each object in place; the Deliver pan law is a linear balance and may differ slightly from the preview's `AudioEffectPanner`.
- **Not touched:** `studio_kimya_dock.cpp` (its header buttons already take no focus and its active-window border is drawn by the dock; the Studio-wide strip covers its panel contents).
- **Risks to check when building:** the include paths `servers/audio/audio_server.h` and `servers/audio/effects/audio_effect_panner.h` (not looked up, as core directories were off limits); `GraphNode::get_titlebar_hbox()`; `Math::linear_to_db`.
- **To check after building (scons not run):** set Volume 0, 1, 2 and Pan hard left and right on a clip, play on Timeline and in a Nodes shot, then render a short mp4 and listen; undo and redo a volume edit; Left / Right on both pages, while typing in a field and a SpinBox, in the outliner list, with a dialog open, while flying, and while playing; double-click a card body to hide and show a Camera, a Light, a Transform with children and an ImageOverlay, in the viewer and in Deliver; marquee over several objects, Shift add, Shift+click toggle, then Move, Rotate, Scale, Delete, Undo; double-click an outliner row, a card title and use Rename...; click each toolbar, HUD and inspector button and confirm no blue border; the active sub-window still has its blue border.

## Kimya Batch A: foundation, UI cleanup, node copy/paste (2026-12-18)

- New: `studio_drag_number.{h,cpp}` (replaces SpinBox on visible tabs) and `studio_theme.{h,cpp}` (Studio-root theme, font tiers, focus release).
- Window title bars became slim grips; blue focus borders removed; Nodes Viewer is edge to edge without its button and hint strip.
- Removed node modifiers, the Text3D follower delay and VideoPlane chroma key; old shots load and lose them on the next save.
- Node copy/paste: skips a second Render node; Stage Outliner selects several.
- Removed leftover merge-conflict markers from this file, keeping every section.
- C++ not compiled and not run.

## Kimya Batch B: unified Keyframes panel (2026-12-18)

- New `studio_kimya_keyframes.{h,cpp}`: dope sheet and curves in one window with a shared ruler, playhead, view and key selection; replaces the Timeline / Tracks and Curves windows.
- Diamond box / Shift selection, group retime, delete, copy, cut, paste and duplicate of keys.
- Right / middle / Space drag pans, wheel zooms, Home fits all keys. Right-click no longer deletes a diamond.
- Drawn-symbol toolbar and a monospace timecode pill; layout schema 3 with new Nodes defaults.
- C++ not compiled and not run.

## Kimya Batch C: Timeline first, Resolve-style clip properties (2026-12-19)

- Timeline is the first tab; double-click a shot opens Nodes at the playhead's frame; Send to Nodes Shot for video and image clips.
- Timeline schema 3: image clips, linked video and audio, track lock, dB volume, pan, Transform, Cropping and clip keyframes.
- Blade, snapping toggle (S no longer splits), multi-select, beat popover.
- New `studio_kimya_compositor` (preview and Deliver) and `studio_kimya_clip_inspector`.
- C++ not compiled and not run.

## AI tools, Phase 1 Milestone 1A (C++ not compiled yet)
- New `studio_ai.{h,cpp}`, `studio_ai_schema.cpp`, `studio_ai_catalog.cpp`, `studio_ai_validate.cpp`; `StudioAI` registered in `register_editor_types.cpp`.
- Hooks: `StudioScene3D::get_number_ranges()` (now used by `normalize()`), `StudioEventsPage::get_command_schema()`, `StudioProblemChecker::scan_area()`.
- Game project: `addons/studio_ai/` (enabled), `runtime/tools/ai/studio_cli.gd`, `runtime/tests/ai_test.gd`. Studio repo: `tools/studio_ai_test.ps1`. See STUDIO_SPEC.md, "AI tools".
- Checked without compiling: the new GDScript parses; smoke test 232 checks, 0 failed; runtime clamps match the range table; the glTF bounds method matches all 11 model blueprints (checked in a Python port).
- Fixes after the first build: scripts call `StudioAI`'s static methods (`ClassDB.class_call_static`), since a `-s` run can't instantiate an editor class; the test script finds the editor under PowerShell 5.1; tile sizes are checked as two numbers (needs a rebuild).
- Next: compile (scons), run `tools\studio_ai_test.ps1`, then `studio_cli.gd -- write_schemas` to create `data/ai/`.

## Phase 1B: targeted asset refresh and visual capture

- New: `studio_ai_import.cpp` (import jobs), `studio_ai_render.cpp` (render jobs); game side `runtime/tools/ai/capture.gd`, `render_area.gd`, `runtime/tests/ai_capture_test.gd`; `render_snapshot.gd` is now a wrapper that fails loudly.
- `import_status` can verify checksums; validation reports `asset_problems` and checks the floor texture; material limits in the schema are read from the builder.
- Exports leave out the AI addon, tools, tests and `data/ai`.
- Next: compile (scons), run `tools\studio_ai_test.ps1`, rerun `write_schemas`, check the import job and MCP tools in the editor.

## Phase 1C: inspection, event preview, live reload (C++ not compiled yet)

- New: `studio_ai_inspect.cpp`, `studio_ai_preview.cpp`, `studio_ai_reload.cpp`, `AI_GUIDE.md`; game side `runtime/tools/ai/preview_run.gd`, `runtime/tests/ai_inspect_test.gd`, `ai_preview_test.gd`, `ai_reload_test.gd`.
- Hooks: `StudioEventPreviewer` automation, `StudioScene3DEditor` disk stamp / conflict prompt / `reload_live()`, `StudioEditorPlugin::ai_reload()`.
- Checked without compiling: the new GDScript parses; `preview_run.gd` played a fixture event twice with the same trace, captured it, and refused to run outside its sandbox.
- Next: compile (scons), run `tools\studio_ai_test.ps1`, rerun `write_schemas`, try the save conflict prompt and the MCP tools in the editor.
- After the first build: `get_job_status` reported `UNKNOWN_JOB` when a poll landed while the job process was replacing its status file; a job with a request file now reads as running (needs a rebuild). Check in `ai_preview_test.gd`.

## Phase 2A: material presets and PBR channels (C++ not compiled yet)

Branch `phase2a-materials-lighting` (game runtime on its `main`, uncommitted).

- Linked material presets with a local snapshot, `preset_overrides` and per-face `face_presets`; six texture-free built-ins; project files in `res://data/materials`.
- Metallic, AO and emission maps, AO light affect, transparency and cull modes, triplanar sharpness.
- Prop Maker: preset picker, Reset Override, Detach, Save as Preset, Update Preset, per-face pickers. The old copy-once quick presets are replaced by the linked ones.
- AI: schema, `get_asset_catalog` type `material_preset`, validation codes, inspect fields, cache clearing.
- Tests: smoke checks, `ai_materials_test.gd`, and SHA-256 checks of authored files in `tools/studio_ai_test.ps1`.
- Note for 2B: applying an old lighting preset must not silently reset newly enabled effects.

## Phase 2B + 2C: lighting, reflections, atmosphere, post-processing, folders (C++ not compiled yet)

Branch `phase2b-2c-lighting-post` from `phase2a-materials-lighting` (game runtime on its `main`, uncommitted).

- Optional environment keys (ambient / reflection source, fog extras, SSR, SDFGI, volumetric fog, adjustments), `camera.dof`, light shadow bias, `reflection_probe` object, Kelvin helper, three built-in presets, non-destructive preset apply.
- Database Registries: Expand All / Collapse All with remembered folds.
- AI: schema, catalog type `lighting_preset`, validation codes, inspect effective values and preset preview, capture options.
- Tests: smoke checks and `ai_environment_test.gd`; `studio_folders.json` added to the authored-file check.
- Manual checklist after the build: folders fold, Expand All and stay folded after a restart; Kelvin writes a hex colour; depth of field in Camera Mode, sharp in Free Roam, back again; applying an old preset keeps SSR and fog extras.
- Known: in the game (not Play), a probe outside all geometry widens automatic walk limits to its position (`game_runner.gd` left untouched).

## Phase 3A: beveled boxes and procedural part shapes (C++ not compiled yet)

Branch `phase3a-geometry` from `main` (3a77dac1); the game runtime is on its `main`, uncommitted.

- New `studio_prop_shapes.*` / `runtime/core/prop_shapes.gd`: bevels and `frame`, `tube`, `elbow`, `arch`, `stairs`, `railing`, with shared convex collision pieces used by physics, walk solids, picking and wireframes.
- Prop Maker: add menu entries, generic `shape_params` rows (`studio_assets_page_shapes.cpp`), picking and Surface Snap through openings, mirroring and symmetry twins.
- AI: schema fields, validation warnings, `geometry` in `inspect_scene_3d`.
- Tests: walking checks in `smoke_test.gd`; `ai_geometry_test.gd` (legacy and saved-prop parity against a baseline taken before the change, limits, C++/GDScript parity); added to `studio_ai_test.ps1`.
- Manual checklist after the build: add each new shape; edit its parameters and undo; Mirror X / Y / Z on stairs, elbow and a frame with a panel; symmetry mode while editing a parameter; click through a doorway; a dynamic prop made of the new shapes in Play.
- Later: Phase 3B (decals, paths) and, with it, the walk-bounds drift (`game_runner.gd` ignores only `crowd_zone_3d`; Play also ignores `reflection_probe`).
- Future cleanup: `game_runner.gd` calls a game-specific `_rm_is_trio_cart()` check, against the game-agnostic runtime rule. Not changed here.

## Phase 3B: decals, extruded paths, walk-limit fix (C++ not compiled yet)

Branch `phase3b-decals-paths` from `main` (03fc4d46); the game runtime is on its `main`, uncommitted.

- `path` part shape in both shape libraries, with point editing in the Prop Maker (`studio_assets_page_path.cpp`).
- `decal_3d` object in both builders, the 3D editor's Add menu and lighting panel, AI schema / validate / inspect.
- `game_runner.gd`: automatic walk limits now skip `reflection_probe` and `decal_3d`, as Play in the Studio does.
- Tests: path parity and limits in `ai_geometry_test.gd` (baseline `.tmp/phase3b_geometry_baseline.json`, now with the 3A variants), new `ai_decals_test.gd`, a walk-limit check in `smoke_test.gd`. The 3A editor parity passed against the 3A build before these changes.
- Manual checklist after the build: add a Path, Edit Points, drag a point and a handle, insert / delete / smooth / corner, close the loop, undo; mirror an L molding; symmetry mode while dragging; click through a path's bend. Add a Decal, set its albedo, rotate it onto a wall, check the panel rows and undo.

## Phase 4: foliage wind, backlit leaves, scatter_3d

Branch `phase4-vegetation-wind` from `main` (e21bcebf); the game runtime is on its `main`.

Design:
- `environment.wind` is optional and per scene; omitted or disabled means still. It is set on each foliage material after the build, so `project.godot` gets no global shader uniforms.
- A material's `foliage` block is stored only when present; `enabled` swaps its StandardMaterial3D for one cached shader per feature set (`studio_foliage.*` / `runtime/core/foliage_builder.gd`).
- `scatter_3d` is a box object (`opacity` 0, so older builds show nothing) built into one MultiMeshInstance3D. Placement is a masked 32-bit xorshift with 8 draws per candidate, identical in C++ and GDScript.
- Ground is the floor plus static walk solids, so it needs no physics server and works headless.
- The 3D editor rebuilds its world on every edit, so a scatter is regenerated then (same seed, same result), not only on Resnap.

Baseline on the pre-Phase-4 binary: everything passed except 4 checks in `ai_decals_test.gd`, a bug in the test itself (it read `errors` / `warnings` instead of `diagnostics`), now fixed. 41 authored-file hashes matched.

- **Older builds:** they don't know `scatter_3d`. They hide it (`opacity` 0), but saving the scene from one can drop or alter its keys, so don't save scenes with vegetation from a pre-Phase-4 editor.
- **RTX 3050 density:** keep a scatter under 1000 instances and a scene under 10000; turn `cast_shadow` on only up to about 250. `count` is capped at 5000. `validate_scene` warns past these.
- **Compatibility renderer:** foliage uses alpha scissor and `BACKLIGHT` only; heavy scatters with backlight are slower there and should be checked by eye. The captures run on Forward+ only.
- Not done: no Foliage section in the Prop Maker (optional in the plan); a prop part's `foliage` block is edited as JSON.
- Manual checklist: Add > Add Vegetation Scatter; move, resize, change source / seed / count and undo; turn on Scene Wind and toggle Preview Wind; select a prop standing inside grass; point a scatter at a prop; a vine drape on a wall; backlit leaves against the sun; walk through grass in Play.

## Phase 5: pixel-art sprites and interactables (branch phase5-pixel-art-sprites)

- Sprites, blob shadows and balloons moved to render layer 20; decals strip it unless `affect_sprites`. Existing decals therefore stop painting sprites.
- One sprite setup in each builder (`configure_sprite` + `anchor_sprite`) used by scene objects, the walking player and crowd walkers; optional keys and the `characters.json` `sprite3d` block; outline overlay shader.
- `apply_sprite_opacity` and the per-frame depth writes restore the configured `alpha_cut`.
- Editor: inspector rows, "Affect Sprites" on the Decal panel, "3D Sprite" tab on the Characters page, billboard-aware click picking.
- Tests: `runtime/tests/ai_sprites_test.gd`; `ai_decals_test.gd` now requires that decals skip sprites.
- C++ needs a rebuild; its validator, schema and inspect checks are skipped on older editor builds.

## Phase 6A: map traversal, validation and walk view (branch phase6-maps-traversal; C++ not compiled yet)

- Optional `ground_snap`, `walk_slide`, `camera_bounds`, `facing`, `arrival_facing`; shared walk functions in both builders, used by Play and `game_runner.gd`.
- Editor: inspector rows, Walk View overlay (off by default), surface placement. New `studio_walk_check.{h,cpp}`.
- AI: schema keys, traversal validator codes, `walk_path` / `ground_walk` / `camera_point` inspect queries.
- Tests: `runtime/tests/ai_maps_test.gd` and `ai_maps_baseline.gd`; 163 legacy walks recorded before the change replay identically.
- Deferred to 6B: `terrain_3d` heightfield patches with basic raise / lower / smooth / flatten brushes. Not planned in Phase 6: moving platforms carrying the player.

## Phase 6B: terrain_3d heightfield and sculpting (branch phase6b-terrain; C++ syntax-checked only)

- New `studio_terrain.{h,cpp}` (+ `runtime/core/terrain_builder.gd`), `studio_scene3d_terrain_panel.{h,cpp}`.
- Walking, scatter, blob shadows, god rays, floor holes, physics floor, editor picking, schema, validator, inspect.
- Test: `runtime/tests/ai_terrain_test.gd`; parity, brush and validator checks are skipped on older editor builds.

## Phase 7A: interchange safety (branch phase7-interchange-video; C++ not compiled yet)

- New `studio_interchange.{h,cpp}` and `runtime/tools/interchange.gd`: `studio_requires`, packages with SHA-256 manifest and preview-first import.
- One-call save hooks in `studio_scene3d_editor.cpp`, `studio_prop_builder.cpp` and `studio_area_io.cpp`.
- Fixed: saving a prop dropped unknown keys inside parts, materials and foliage blocks (C++ and `prop_builder.gd`).
- Validator codes `UNSUPPORTED_FEATURE`, `INVALID_REQUIRES`, `ABSOLUTE_PATH`; schema and inspect list `studio_requires`.
- Test: `runtime/tests/ai_interchange_test.gd` (C++ parity and validator checks skipped on older builds). The runner's SHA-256 guard now covers `events` and `dialogue`.
- Kimya (read-only check): keeps unknown top-level and object keys, so `studio_requires` passes through unchecked, but its prop save drops unknown part and material keys and `shape_params`, and rewrites unknown shapes (all Phase 3 shapes) to `box`. Its builder has none of the decal, scatter, terrain or probe kinds.
- Not done: 7B (video).

## Phase 7B: prerendered video (branch phase7-interchange-video; C++ not compiled yet)

- New `runtime/tools/ai/video_run.gd` (extends `preview_run.gd`), `studio_ai_video.cpp` (`render_event_video`, `event_render` schema) and `studio_video_render_dialog.{h,cpp}`.
- `studio_events_page.{h,cpp}`: one "Render Video..." button and its handler.
- `vid_` jobs: up to 4 hours, `studio_vid_` sandboxes the preview sweep never matches, a lock file, a stall check.
- Test: `runtime/tests/ai_video_test.gd` (tool checks skipped on builds without 7B), added to `studio_ai_test.ps1`.
