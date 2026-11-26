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
class ConfirmationDialog;
class Control;
class HSplitContainer;
class Label;
class LineEdit;
class OptionButton;
class PanelContainer;
class StudioCharactersPage;
class StudioCutscenesPage;
class StudioDatabasePage;
class StudioDialogueEditor;
class StudioEventsPage;
class StudioMapsPage;
class StudioPlayPage;
class StudioProblemChecker;
class StudioStoryPage;
class StyleBoxFlat;
class TabBar;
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
} // namespace StudioUI

// Universal doors (see STUDIO_SPEC.md, "Universal doors"), shared by the Story, Maps and Play tabs.
namespace StudioDoors {
// Every res://scenes/*.json and res://maps/*.json, scenes first, each in file-name order:
// {kind: "scene" or "map", id, title, path, doors: PackedStringArray, start: Dictionary}.
// p_open_path / p_open_kind / p_open_data: an area open in an editor, whose in-memory (maybe unsaved)
// data replaces its file. An unsaved area (empty p_open_path) is added with an empty path.
Array list_areas(const String &p_open_path = String(), const String &p_open_kind = String(), const Dictionary &p_open_data = Dictionary());
// Index into p_areas of the area holding door p_door_id, or -1.
int find_area_of_door(const Array &p_areas, const String &p_door_id);
// Messages for each door in p_exits whose ID another scene or map already uses. p_skip_paths are this
// area's own file paths (where it was loaded from, and where it will be saved).
PackedStringArray find_door_conflicts(const Array &p_exits, const PackedStringArray &p_skip_paths);
// Adds p_door to the exits of the area file p_area_path and writes it back (scenes and maps keep their
// own file layout). Returns an error message, or an empty string.
String add_door_to_file(const String &p_area_path, const Dictionary &p_door);
} // namespace StudioDoors

// The Exit popup's Target Area and Target Door dropdowns and Create Return Door button, shared by
// the Story and Maps tabs. It never edits data itself; the owner gets callbacks.
class StudioDoorPicker : public VBoxContainer {
	GDCLASS(StudioDoorPicker, VBoxContainer);

	Array areas; // StudioDoors::list_areas().
	String own_door_id;
	String own_area_path;
	Callable door_changed_callback; // (door_id): the Target Door was picked ("" for not linked).
	Callable create_return_callback; // (area Dictionary, new door ID): Create Return Door was confirmed.

	OptionButton *area_option = nullptr;
	OptionButton *door_option = nullptr;
	Button *return_button = nullptr;
	Label *hint_label = nullptr;
	ConfirmationDialog *return_dialog = nullptr;
	LineEdit *return_id_edit = nullptr;

	Dictionary _get_selected_area() const;
	void _fill_doors(const String &p_select);
	void _area_selected(int p_index);
	void _door_selected(int p_index);
	void _return_pressed();
	void _return_confirmed();

public:
	void set_callbacks(const Callable &p_door_changed, const Callable &p_create_return);
	// Fills both dropdowns. p_legacy_area_id is an older exit's target scene or map, used to preselect
	// the Target Area while target_door is still empty.
	void set_target(const Array &p_areas, const String &p_target_door, const String &p_own_door_id, const String &p_own_area_path, const String &p_legacy_area_id);

	StudioDoorPicker();
};

class StudioEditorPlugin : public EditorPlugin {
	GDCLASS(StudioEditorPlugin, EditorPlugin);

	enum Page {
		PAGE_STORY,
		PAGE_MAPS,
		PAGE_EVENTS,
		PAGE_DIALOGUE,
		PAGE_DATABASE,
		PAGE_CHARACTERS,
		PAGE_ASSETS,
		PAGE_CUTSCENES,
		PAGE_PLAY,
		PAGE_MAX,
	};

	VBoxContainer *main_vbox = nullptr;
	TabBar *nav_tabs = nullptr;
	Button *save_all_button = nullptr;
	Button *problems_button = nullptr;
	StudioProblemChecker *problem_checker = nullptr;
	Label *save_status_label = nullptr; // The last Save All result; the full summary is its tooltip.
	Button *advanced_button = nullptr;
	Vector<Control *> pages;
	Vector<String> page_titles; // Translated tab titles, without the " *" unsaved marker.

	// Installment status bar.
	Label *installment_label = nullptr;
	LineEdit *installment_id_edit = nullptr;
	Button *initialize_button = nullptr;

	// Assets page: one status line per installment folder.
	Vector<Label *> folder_status_labels;

	// Characters page: Character & Sprite Setup editor.
	StudioCharactersPage *characters_page = nullptr;

	// Story page: Sidescroller Scene & Layer Builder.
	StudioStoryPage *story_page = nullptr;

	// Maps page: 48 px top-down RPG map editor.
	StudioMapsPage *maps_page = nullptr;

	// Events page: the Event Manager (res://events).
	StudioEventsPage *events_page = nullptr;

	// Dialogue page: the Dialogue Editor (res://dialogue), one conversation per Title.
	StudioDialogueEditor *dialogue_page = nullptr;

	// Database page: Flags, Counters, Items, Quests and Mood Presets (res://data).
	StudioDatabasePage *database_page = nullptr;

	// Cutscenes page: the .ogv videos in res://cutscenes and their settings.
	StudioCutscenesPage *cutscenes_page = nullptr;

	// Play page: in-editor playtest of scenes, maps and dialogue.
	StudioPlayPage *play_page = nullptr;

	bool studio_active = false;
	bool distraction_free_before_studio = false;

	void _nav_tab_changed(int p_tab);
	void _refresh_tab_titles();
	bool _is_page_unsaved(int p_page) const;
	void _show_problems();
	void _reveal_problem(const Dictionary &p_problem);
	void _save_all();
	void _main_gui_input(const Ref<InputEvent> &p_event);
	void _advanced_toggled(bool p_pressed);
	void _distraction_free_mode_changed(bool p_enabled);
	void _apply_studio_docks();

	Control *_create_assets_page();
	void _refresh_installment_view();
	void _initialize_installment();
	void _installment_id_submitted(const String &p_text);
	void _open_project_folder();
	void _open_dialogue(const String &p_key);
	void _edit_event_from_trigger(const String &p_event_id, const String &p_legacy_dialogue);
	bool _is_area_unsaved(const String &p_path) const;

public:
	virtual String get_plugin_name() const override { return TTRC("Studio"); }
	bool has_main_screen() const override { return true; }
	virtual void make_visible(bool p_visible) override;
	virtual void edit(Object *p_object) override {}
	virtual bool handles(Object *p_object) const override { return false; }

	StudioEditorPlugin();
};
