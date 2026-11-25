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
- [ ] Rebuild the editor with the Studio tab. The last attempt, `scons platform=windows target=editor`, stopped during configuration because AccessKit and the D3D12 SDK dependencies are missing. Either install them with `misc/scripts/install_accesskit.py` and `misc/scripts/install_d3d12_sdk_windows.py`, or build with `accesskit=no d3d12=no`.
- [ ] Launch the editor and confirm the Studio tab appears and shows its label.
- [ ] Commit the Studio tab.
