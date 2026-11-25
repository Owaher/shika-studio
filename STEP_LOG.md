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
- [ ] Build the editor, then check: the 7 tabs switch pages, the toggle hides and shows the side docks, and other tabs keep their docks.
- [ ] Check whether restarting the editor while on the Studio tab keeps the docks hidden in other screens.
- [ ] Commit Stage 2A.
