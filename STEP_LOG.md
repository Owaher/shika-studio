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
- [ ] Build the editor.
- [ ] Test on a scratch project: initialize with `rm`, check the 7 folders and 3 JSON files and the status bar, confirm that a second press can't overwrite anything, test an invalid ID, check the Assets tab statuses and the "Open Project Folder" button, and check what happens with a broken `studio_project.json`.
- [ ] Commit Stage 2B.
- Still open: the character ID style (`rm_char_nova`) and the `sprite_sheet` and `portrait_sheet` fields are placeholders until the spec's naming-rule and portrait-sheet questions are decided.
