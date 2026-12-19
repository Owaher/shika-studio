/**************************************************************************/
/*  studio_editor_plugin.h                                                */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "editor/plugins/editor_plugin.h"
#include "scene/gui/box_container.h"

class Button;
class HBoxContainer;
class MenuButton;
class ConfirmationDialog;
class Timer;
class Control;
class HSplitContainer;
class Label;
class LineEdit;
class OptionButton;
class PanelContainer;
class StudioDragNumber;
class PopupMenu;
class PopupPanel;
class CheckBox;
class StudioAssetsPage;
class StudioKimyaNodesPage;
class StudioKimyaDeliverPage;
class StudioKimyaImportDialog;
class StudioKimyaTimelinePage;
class StudioPropLibrary;
class StudioCharactersPage;
class StudioDatabasePage;
class StudioDialogueEditor;
class StudioEventsPage;
class StudioNpcGenerator;
class StudioPlayPage;
class StudioProblemChecker;
class StudioScene3DEditor;
class StudioSearch;
class StyleBoxFlat;
class TabBar;
class TabContainer;
class VBoxContainer;

// The shared Studio look (see STUDIO_SPEC.md, "Studio UI conventions"), used by every Studio page.
namespace StudioUI {
// A 1 px subtle-contrast outline with inner padding, for framing panels.
Ref<StyleBoxFlat> make_frame_style();
// Wraps p_content in a framed PanelContainer and returns the frame. The frame copies p_content's
// size flags and stretch ratio, so it can replace p_content in a container or split.
PanelContainer *frame(Control *p_content);
// An HSplitContainer whose children are dragged apart; each child should be a frame().
HSplitContainer *make_columns();
// Red text for a Delete button (including a ConfirmationDialog's OK button that deletes).
void style_delete_button(Button *p_button);
// Kimya: the Studio's root control, and whether Space may play / pause p_page: the page is shown, no text or number
// field has the keyboard, no dialog is open over the editor, and the focus isn't in another editor dock.
void set_studio_root(const Control *p_root);
bool space_plays(const Control *p_page);
// Kimya Phase 9: whether Left / Right may step the playhead one frame: space_plays(), and the focus isn't in a control
// that uses the arrow keys itself (a list, tree, slider, drop-down, tab bar or scroll bar).
bool arrow_steps(const Control *p_page);
// Kimya: stops every button and slider under p_root taking the keyboard (the blue outlines themselves are gone through
// StudioTheme). Call it again on controls built later (an inspector rebuild).
void strip_focus_rings(Control *p_root);
} // namespace StudioUI

// The installment folders "Initialize Installment" creates (shown in Database > Raw Assets).
namespace StudioInstallment {
PackedStringArray get_folders();
} // namespace StudioInstallment

// Universal doors (see STUDIO_SPEC.md, "Universal doors"), shared by the Side Scroll, Maps and Play tabs.
namespace StudioDoors {
// Every res://scenes/*.json and res://maps/*.json, scenes first, each in file-name order:
// {kind: "scene" or "map", id, title, path, doors: PackedStringArray, start: Dictionary}.
// p_open_path / p_open_kind / p_open_data: an area open in an editor, whose in-memory (maybe unsaved)
// data replaces its file. An unsaved area (empty p_open_path) is added with an empty path.
Array list_areas(const String &p_open_path = String(), const String &p_open_kind = String(), const Dictionary &p_open_data = Dictionary());
// Index into p_areas of the area holding door p_door_id, or -1.
int find_area_of_door(const Array &p_areas, const String &p_door_id);
} // namespace StudioDoors

// Scene and map file management (see STUDIO_SPEC.md, "Scene and map management"), shared by the Side
// Scroll and Maps tabs. Legacy 2D maps keep their one-row-per-line grids (studio_area_io.cpp).
namespace StudioAreas {
// The parsed area file, or an empty Dictionary when it can't be read.
Dictionary read(const String &p_path);
// Writes p_data to a scene or map file (chosen by p_path's folder).
Error write(const String &p_path, const Dictionary &p_data);
// Sets the area's "folder" (erased when empty) on disk. Returns an error message, or an empty string.
String set_folder(const String &p_path, const String &p_folder);
// Renames the area to p_new_id: writes <dir>/<p_new_id>.json with the new "id", removes the old file,
// and points older exits' target_scene / target_id and test presets' area_id at the new ID. Returns an
// error message (nothing changed), or an empty string with r_report describing what was updated.
String rename(const String &p_path, const String &p_new_id, String &r_new_path, String &r_report);
// Copies the area to a new ID (<id>_copy, _copy_2, ...) with fresh Door and Trigger IDs that no area
// uses; its own target_door links follow the renamed doors. Returns an error message, or "".
String duplicate(const String &p_path, String &r_new_path, String &r_report);
// Moves the area file to the system trash (or deletes it). Returns an error message, or "".
String remove(const String &p_path);
// How many doors in other areas lead into p_paths' doors.
int count_incoming_links(const PackedStringArray &p_paths);
// The starting spawn (see STUDIO_SPEC.md, "Starting spawn"): "start" in res://data/config.json, which New
// Game and the Play tab begin at. get_start() is the configured scene or map file (which may be gone), or "".
String get_start();
// Makes p_path the start. The old start's door is dropped unless p_keep_door (a rename); every other key of
// config.json stays. Returns an error message, or "".
String set_start(const String &p_path, bool p_keep_door = false);
} // namespace StudioAreas

// The Rename, Duplicate and Delete actions with their dialogs, shared by the Side Scroll and Maps tabs.
class StudioAreaActions : public Node {
	GDCLASS(StudioAreaActions, Node);

	String noun; // "scene" or "map", for messages.
	Callable unsaved_callback; // (path) -> bool: a Studio tab has unsaved edits to that file.
	Callable done_callback; // (old_path, new_path, status): new_path is "" when deleted, old_path "" when created.

	ConfirmationDialog *rename_dialog = nullptr;
	LineEdit *rename_edit = nullptr;
	Label *rename_error = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;
	String rename_path;
	PackedStringArray delete_paths;

	void _rename_text_changed(const String &p_text);
	String _check_new_id(const String &p_id) const;
	void _rename_confirmed();
	void _delete_confirmed();

public:
	void setup(const String &p_noun, const Callable &p_unsaved, const Callable &p_done);
	void request_rename(const String &p_path);
	void duplicate(const String &p_path);
	void request_delete(const PackedStringArray &p_paths);

	StudioAreaActions();
};

class StudioEditorPlugin : public EditorPlugin {
	GDCLASS(StudioEditorPlugin, EditorPlugin);

	// Kimya: the tab index is the page enum. Nodes and Timeline go first and Deliver last so the visible tabs
	// read Nodes | Timeline | Sets | Characters | Assets | Deliver; game-only pages are hidden, not removed.
	enum Page {
		PAGE_TIMELINE,
		PAGE_NODES,
		PAGE_STORY, // Shown as "Sets".
		PAGE_MAPS,
		PAGE_EVENTS,
		PAGE_DIALOGUE,
		PAGE_DATABASE,
		PAGE_CHARACTERS,
		PAGE_ASSETS,
		PAGE_PLAY, // Milestone 3: the Cutscenes tab is now Database > Cutscene Videos.
		PAGE_DELIVER,
		PAGE_MAX,
	};

	VBoxContainer *main_vbox = nullptr;
	TabBar *nav_tabs = nullptr;
	Button *save_all_button = nullptr;
	MenuButton *studio_menu_button = nullptr; // Kimya: Import, Problems, SFX, Godot UI and Reset Layout.
	HBoxContainer *nav_bar = nullptr; // Hidden with the project bar while a preview is fullscreen.
	HBoxContainer *installment_bar = nullptr;
	StudioProblemChecker *problem_checker = nullptr;
	StudioSearch *search = nullptr; // Studio-wide search (Ctrl+F).
	bool godot_ui_on = false; // Kimya: Godot's own bars and side docks (in the Studio menu).
	Vector<ObjectID> hidden_chrome; // Kimya: the editor bars this plugin hid, to show again.
	Label *save_status_label = nullptr; // The last Save All result; the full summary is its tooltip.
	Button *advanced_button = nullptr; // "Godot Advanced": opens advanced_popup.
	ConfirmationDialog *reset_layout_dialog = nullptr;
	PopupPanel *advanced_popup = nullptr;
	CheckBox *pin_bars_check = nullptr;
	Vector<Button *> workspace_buttons;
	Vector<Button *> bottom_dock_buttons;
	Vector<Button *> menu_buttons;
	Vector<ObjectID> hidden_native; // Native title bar controls this Studio hid.
	bool bottom_panel_hidden = false;
	Vector<Control *> pages;
	Vector<String> page_titles; // Translated tab titles, without the " *" unsaved marker.

	// Kimya: the project bar (was the installment bar): project, output preset and size, and
	// "Initialize Kimya Project" / "Make Kimya Project".
	Label *installment_label = nullptr;
	LineEdit *installment_id_edit = nullptr;
	Button *initialize_button = nullptr;
	HBoxContainer *kimya_output_box = nullptr;
	OptionButton *kimya_preset_option = nullptr;
	StudioDragNumber *kimya_fps_spin = nullptr; // Playback FPS.
	StudioDragNumber *kimya_width_spin = nullptr;
	StudioDragNumber *kimya_height_spin = nullptr;

	// Assets page: the 3D Prop Maker.
	StudioAssetsPage *assets_page = nullptr;
	// Kimya: the Assets tab's sub-tabs: Prop Maker, Raw Assets and Prop Library (the last two were Database's).
	TabContainer *assets_tabs = nullptr;
	StudioPropLibrary *prop_library = nullptr;

	// Kimya: the Nodes page (shot graphs in res://shots).
	StudioKimyaNodesPage *nodes_page = nullptr;
	StudioKimyaTimelinePage *timeline_page = nullptr; // Kimya: res://data/kimya_timeline.json.
	StudioKimyaDeliverPage *deliver_page = nullptr; // Kimya Phase 7: renders.
	StudioKimyaImportDialog *import_dialog = nullptr; // Kimya Phase 7: Import from Project.

	// Characters page: two sub-tabs, Cast (the Character & Sprite Setup editor, characters.json) and
	// NPC Generator (npc_presets.json).
	TabContainer *characters_tabs = nullptr;
	StudioCharactersPage *characters_page = nullptr;
	StudioNpcGenerator *npc_generator = nullptr;

	// Side Scroll and Maps: the 3D editor on res://scenes and on res://maps.
	StudioScene3DEditor *scene_editor = nullptr;
	StudioScene3DEditor *map_editor = nullptr;

	// Events page: the Event Manager (res://events).
	StudioEventsPage *events_page = nullptr;

	// Dialogue page: the Dialogue Editor (res://dialogue), one conversation per Title.
	StudioDialogueEditor *dialogue_page = nullptr;

	// Database page: Flags, Counters, Items, Quests and Mood Presets (res://data).
	StudioDatabasePage *database_page = nullptr;


	// Play page: in-editor playtest of scenes, maps and dialogue.
	StudioPlayPage *play_page = nullptr;

	bool studio_active = false;
	bool distraction_free_before_studio = false;

	static inline StudioEditorPlugin *singleton = nullptr;
	void _nav_tab_changed(int p_tab);
	void _refresh_tab_titles();
	bool _is_page_unsaved(int p_page) const;
	void _show_problems();
	void _reveal_problem(const Dictionary &p_problem);
	void _save_all();
	void _main_gui_input(const Ref<InputEvent> &p_event);
	void _studio_menu_pressed(int p_id); // Kimya
	void _kimya_fullscreen(bool p_fullscreen); // Kimya
	void _godot_ui_toggled(bool p_pressed); // Kimya
	void _advanced_pressed();
	void _pin_bars_toggled(bool p_pressed);
	void _reset_layout_pressed();
	void _reset_layout_confirmed();
	void _open_native_menu(const String &p_title);
	void _show_native_menu(const String &p_title);
	void _select_workspace(const String &p_name);
	void _toggle_bottom_dock(const String &p_name);
	void _open_project_settings();
	void _open_editor_settings();
	void _reload_project();
	void _refresh_advanced_popup();
	void _set_native_bars_hidden(bool p_hidden);
	PopupMenu *_find_native_menu(const String &p_title) const;
	int _find_bottom_tab(const String &p_name) const;
	void _sfx_toggled(bool p_pressed);
	void _apply_studio_docks();
	void _apply_studio_chrome(); // Kimya
	void _open_shot_from_timeline(const String &p_path, const String &p_clip_id, double p_time); // Kimya
	void _send_media_to_nodes(const String &p_path); // Kimya
	// Kimya: while Studio is shown, files dropped from the OS go to the Timeline or Nodes page under the mouse;
	// anywhere else they reach the editor's own handler, which is held here meanwhile.
	Vector<Callable> editor_drop_handlers;
	void _hook_file_drop();
	void _unhook_file_drop();
	void _files_dropped(const Vector<String> &p_files);
	// Kimya: autosave. It waits until the recovery question (asked the first time Studio is shown) is answered.
	Timer *autosave_timer = nullptr;
	ConfirmationDialog *autosave_dialog = nullptr;
	Array autosave_found;
	bool autosave_held = true;
	bool autosave_checked = false;
	bool autosave_warned = false;
	double autosave_elapsed = 0.0;
	void _autosave_tick();
	void _check_autosave();
	void _restore_autosave();
	void _autosave_action(const String &p_action);
	void _reset_kimya_layout(); // Nodes and Timeline panels back to their places.
	void _import_from_project(); // Kimya
	void _project_imported(); // Kimya
	bool _kimya_has_unsaved() const; // Kimya: the Nodes or Timeline tab, for Deliver.

	void _open_prop_in_maker(const String &p_path);
	void _refresh_installment_view();
	bool _initialize_installment();
	void _installment_id_submitted(const String &p_text);
	void _initialize_kimya_project(); // Kimya
	void _kimya_preset_selected(int p_index); // Kimya
	void _kimya_size_changed(double p_value); // Kimya: the size or the Playback FPS.
	void _write_kimya_output(const Dictionary &p_output); // Kimya: saves it and updates Nodes and Timeline.
	void _open_dialogue(const String &p_key);
	void _edit_event_from_trigger(const String &p_event_id, const String &p_legacy_dialogue);
	void _distraction_free_mode_changed(bool p_enabled);

protected:
	void _notification(int p_what);
	virtual void shortcut_input(const Ref<InputEvent> &p_event) override; // F5 / F6.

public:
	virtual String get_plugin_name() const override { return TTRC("Studio"); }
	bool has_main_screen() const override { return true; }
	virtual void make_visible(bool p_visible) override;
	virtual void edit(Object *p_object) override {}
	virtual bool handles(Object *p_object) const override { return false; }

	static StudioEditorPlugin *get_singleton() { return singleton; }
	Dictionary ai_reload(const Dictionary &p_args); // reload_scene_live.

	StudioEditorPlugin();
	~StudioEditorPlugin();
};
