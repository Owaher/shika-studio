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

### Next milestone: Stage 3B-1, Story tab: sidescroller scene and layer builder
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
- [ ] Build the editor.
- [ ] Test on a scratch project: New, Save and reopen a scene and check the JSON; the discard prompt; layers with real PNGs, parallax panning on a wide scene, opacity, In Front; the floor line follows Floor Y; click-to-place for each tab and the readout; the Cast picker with `characters.json`; mood presets and sliders; and that a broken scene file can't be overwritten.
- [ ] Commit Stage 3B-1 (stage the two new files explicitly).
- Not in this stage: a live preview of mood effects, the safe-area guide, depth lanes, markers, cut-out layers, click-to-select on the preview, placed characters drawn as sprites, problem checks for exit targets, and undo and redo.
- Still open from earlier: undo and redo on Studio pages (the spec includes scene dragging), a save prompt when the editor closes with unsaved edits, and the Stage 2A restart check.

### Stage 3B-1.5: layer position and scale
- [x] Code applied (not built or committed yet) in `editor/plugins/studio_story_page.h` / `.cpp`, and documented in `STUDIO_SPEC.md` (the `layers` bullet under "Scene format decisions"):
  - **New layer fields:** `offset_x` (-4096 to 15360, default 0), `offset_y` (-2160 to 2160, default 0), and `scale` (0.05-10.0, default 1.0). Stage 3B-1 scene files load with these defaults through `_normalize_layer` and are written with them on the next save. New layers get them right after `texture`.
  - **Inspector:** X, Y and Scale SpinBoxes in Parallax Layers, using the existing `_layer_value_changed`.
  - **Drawing:** a new `_get_layer_rect()` places each layer at `(offset_x - camera_x * parallax_x, offset_y)` with size `texture size * scale`. Drawing, the outline, the full-screen check and click placement all use it. The selected layer gets a subtle white outline (60% opacity, 1 px) when it's smaller than the scene or its offset isn't (0, 0).
  - **"Click Canvas Moves" dropdown** under the preview: Active Entity Tab (the default, same as before) or Selected Layer. It's a page setting, not saved. In Selected Layer mode, a click sets the layer's bottom-center on that point (the top-left if no texture is loaded), and undoes parallax so the layer lands under the cursor when the camera is panned. A layer at (0, 0) that covers at least 1920x1080 is never moved by clicks; the status points to the X and Y fields.
  - No new headers. `Array::get(int)` was checked (`core/variant/array.h:106`).
- [ ] Build the editor.
- [ ] Test: old 3B-1 scenes load with offset 0,0 and scale 1.0; X, Y and Scale fields move and resize a prop; the outline appears only for small or offset layers; Selected Layer clicks plant the prop's bottom-center under the cursor, including on a panned wide scene with parallax other than 1.0; a full-screen background refuses click moves; and Active Entity Tab mode still places entities.
- [ ] Commit Stage 3B-1 and 3B-1.5 (stage `studio_story_page.h` and `.cpp` explicitly).

### Later: Stage 3B-2, Story tab: MZ-style script dialogue editor
- Goal, from "Dialogue":
  - a script-style text editor with autocomplete and live preview
  - tags for speed, wait, pause, expression and per-character voice (for example `[Happy]`)
  - a speaker name box and a portrait chosen from the character's 4x2 MZ portrait sheet (Stage 3A `expressions`)
  - named switches and plain-word conditions using `flags.json`
  - choices that run commands and set switches
  - per-scene and per-line notes that are never exported
  - export and import of all dialogue as text for proofreading
- To decide first: the readable dialogue file format under `res://dialogue`.
- [ ] Not started; this comes after 3B-1.
- Resolved on 2026-11-25 (from Stage 2B): the character ID style and the `sprite_sheet` / `portrait_sheet` fields are settled in `STUDIO_SPEC.md` under "Character data decisions".
