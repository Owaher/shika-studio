/**************************************************************************/
/*  studio_events_page.h                                                  */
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

#include "core/templates/hash_set.h"
#include "scene/gui/box_container.h"

class AcceptDialog;
class Button;
class ConfirmationDialog;
class EditorFileDialog;
class GridContainer;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class PopupMenu;
class TextEdit;
class Timer;
class CheckBox;
class StudioDockCanvas;
class StudioRmEventGraph; // rm-studio only.
class StudioDockWindow;
class StudioEventPreviewer;
class StudioFolderTree;
class StudioVideoRenderDialog;
class Tree;
class TreeItem;

// Studio > Events: the Event Manager. Edits res://events/<event_id>.json, an ordered list of
// commands that triggers run (see STUDIO_SPEC.md, "Event format decisions"). The center is an
// RPG Maker-style Event Contents list; double-clicking an empty "◆" row opens the categorized
// Event Commands popup, and double-clicking a command edits it. Rows can also be dragged to reorder
// them and right-clicked for Duplicate / Cut / Paste / Delete, so events can be built mouse-only.
class StudioEventsPage : public HBoxContainer {
	GDCLASS(StudioEventsPage, HBoxContainer);

public:
	enum Category {
		CATEGORY_DIALOGUE,
		CATEGORY_PROGRESSION,
		CATEGORY_FLOW,
		CATEGORY_CAMERA,
		CATEGORY_CHARACTERS,
		CATEGORY_AUDIO,
		CATEGORY_RM, // rm-studio only: Reality's Mirage (studio_rm_events.*).
		CATEGORY_MAX,
	};

	// Parameter kinds, which pick the field built in the parameter popup.
	enum ParamType {
		PARAM_STRING,
		PARAM_TEXT, // Several lines.
		PARAM_BOOL,
		PARAM_INT,
		PARAM_FLOAT,
		PARAM_ENUM, // One of ParamSpec::choices ("a|b|c").
		PARAM_FLAG, // A flag ID, with a picker from the Database (flags.json).
		PARAM_COUNTER, // A counter ID, with a picker from the Database (flags.json).
		PARAM_QUEST, // A quest ID, with a picker from the Database (quests.json).
		PARAM_QUEST_STEP, // A step ID of the quest typed in the same popup.
		PARAM_ITEM, // An item ID, with a picker from the Database (items.json).
		PARAM_MOOD, // A mood preset ID (built-in or custom, mood_presets.json).
		PARAM_CONDITION, // If Condition's key: flags, counters, items or quests, matching its "kind".
		PARAM_WHO, // "player", a character ID or a display name, with a picker from characters.json.
		PARAM_EVENT, // An event ID, with a picker from res://events.
		PARAM_PATH, // A res:// file, with Browse. ParamSpec::choices holds the filter, ParamSpec::def_text the folder.
		PARAM_OPTIONS, // Choice labels, one per line.
		PARAM_COLOR,
		PARAM_POOL, // An NPC preset pool tag, with a picker from npc_presets.json (Stage 4C.5).
		// Stage 4D Part 2.
		PARAM_LIGHT, // A light or god ray ID, with a picker of every ID placed in res://scenes and res://maps.
		PARAM_MUSIC, // A music path, with Browse and a picker from the Database's Music registry.
		PARAM_SFX, // An SFX path, with Browse and a picker from the Database's SFX registry.
		// Milestone 3.
		PARAM_VEC3, // [x, y, z] in metres (three spin boxes). def_text is "x,y,z".
		PARAM_MARKER, // A Camera Angle Marker ID, with a picker of the event's Preview Scene markers.
		PARAM_CHARACTER, // A character ID, with a picker from characters.json (Phase 2).
		PARAM_VEC2, // [x, z] (two spin boxes). def_text is "x,z".
		PARAM_OFFSET, // [x, y] screen pixels (two spin boxes). def_text is "x,y".
		PARAM_BALLOON, // A balloon ID from the Database's Balloons registry (a dropdown).
		PARAM_PROP, // An object ID (prop, tile or sprite), with a picker of the event's Preview Scene objects.
		PARAM_RM_LIST, // rm-studio only: an ID from StudioRmEvents::list_ids(choices) (a dropdown).
	};

	struct ParamSpec {
		const char *cmd;
		const char *key;
		const char *label;
		ParamType type;
		const char *def_text; // Default value as text (or the Browse folder for PARAM_PATH).
		double min;
		double max;
		const char *choices;
	};

	struct CommandSpec {
		const char *cmd;
		const char *menu_label; // As listed in the Event Commands popup.
		const char *row_label; // Start of the Event Contents row.
		Category category;
	};

private:
	// Event Contents right-click menu.
	enum ContextAction {
		CONTEXT_DUPLICATE,
		CONTEXT_COPY,
		CONTEXT_CUT,
		CONTEXT_PASTE,
		CONTEXT_DELETE,
	};

	enum RowKind {
		ROW_COMMAND, // A command, block head (if / choice) or branch (else / when / end).
		ROW_INSERT, // The empty "◆" row at the end of each block and of the list.
	};

	// One visible line of Event Contents, built from the flat command list.
	struct Row {
		RowKind kind = ROW_COMMAND;
		int index = -1; // Command index (ROW_COMMAND), or where a new command goes (ROW_INSERT).
		int depth = 0;
	};

	// Data. `event` is the whole file, so unknown keys survive a save.
	Dictionary event;
	Array commands; // event["commands"], normalized on load (blocks closed, strays turned into comments).
	String loaded_path; // Empty for an event that hasn't been saved yet.
	bool event_open = false;
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating_fields = false;
	String installment_id;
	// The event list's keys, in list order: a res://events/*.json path, or "unsaved:<id>" for an event that
	// was never saved (see STUDIO_SPEC.md, "Switching events and Auto-Save").
	PackedStringArray event_files;
	PackedStringArray event_labels; // Each entry's label without the " *" unsaved marker.
	String current_key; // The open event's key in event_files.
	// Unsaved edits of the events that aren't open, by key: {event, commands, loaded_path, folded (Array)}.
	// Save All writes them all; switching back restores them.
	Dictionary buffers;
	// Auto-Save: writes the open event 0.5 s after the last edit (on by default, remembered per project).
	bool autosave_enabled = true;
	Timer *autosave_timer = nullptr;
	Button *autosave_toggle = nullptr;
	Vector<Row> rows;
	HashSet<int> folded; // Command indexes of folded block heads.

	// Project lists for the pickers, reloaded when the tab is shown.
	PackedStringArray flag_ids;
	PackedStringArray counter_ids;
	PackedStringArray item_ids;
	PackedStringArray quest_ids;
	PackedStringArray mood_ids;
	PackedStringArray who_names; // "player", then each character's display name (or ID).
	PackedStringArray character_ids; // Phase 2: every character ID, for Swap Character Sprite.
	PackedStringArray event_ids;
	PackedStringArray light_ids; // Stage 4D Part 2: every light and god ray ID in scenes and maps.
	Array dialogues; // StudioDialogueEditor::list_dialogues().

	Callable open_dialogue_callback; // (title): shows the Dialogue tab with that dialogue.

	// Left column: event browser, with folders (see STUDIO_SPEC.md, "Folders and sorting").
	StudioFolderTree *event_tree = nullptr;
	Button *new_button = nullptr;
	Button *delete_button = nullptr;
	Label *status_label = nullptr;

	// Center column: event info and Event Contents.
	Control *editor_column = nullptr;
	LineEdit *id_edit = nullptr;
	LineEdit *title_edit = nullptr;
	LineEdit *notes_edit = nullptr;
	// Milestone 3: the 3D scene the previewer shows and Camera Move's marker picker reads
	// (event["preview_scene"], editor only), and the embedded Event Previewer.
	PackedStringArray preview_scene_ids; // 3D scenes and maps, parallel to preview_scene_option items 1..n.
	OptionButton *preview_scene_option = nullptr;
	Button *previewer_toggle = nullptr;
	StudioVideoRenderDialog *video_dialog = nullptr; // Render Video...
	Control *previewer_frame = nullptr;
	StudioDockCanvas *dock_canvas = nullptr;
	StudioDockWindow *previewer_window = nullptr;
	TextEdit *inspector_text = nullptr;
	// rm-studio only: the List | Graph toggle and the event card graph (studio_rm_flow_graph.h).
	Control *contents_frame = nullptr;
	StudioRmEventGraph *flow_graph = nullptr;
	Button *list_view_button = nullptr;
	Button *graph_view_button = nullptr;
	Button *inspector_edit_button = nullptr;
	StudioEventPreviewer *previewer = nullptr;
	Tree *contents_tree = nullptr; // Column 0: fold marker, column 1: the row text. Item metadata: index into rows.
	PopupMenu *context_menu = nullptr;
	int context_row = -1; // Index into rows of the right-clicked row.
	Array clipboard; // Whole commands or blocks from Copy / Cut; kept while the editor runs, so it works across events.

	// Event Commands popup.
	AcceptDialog *commands_dialog = nullptr;
	LineEdit *command_search = nullptr;
	int command_filter = -1; // The selected category on the left rail, or -1 for All.
	Vector<Button *> command_rail_buttons; // [0] is All, then one per category.
	Vector<Label *> command_category_titles;
	Vector<Button *> command_buttons;
	Vector<int> command_button_category;
	Vector<String> command_button_cmd;
	Vector<String> command_button_search;
	int insert_at = -1; // Where the next picked command goes.

	// Parameter popup: built from the command's ParamSpecs each time it opens.
	ConfirmationDialog *param_dialog = nullptr;
	GridContainer *param_grid = nullptr;
	Vector<Control *> param_fields; // One per ParamSpec of param_cmd, in table order.
	String param_cmd;
	int param_edit_index = -1; // -1: inserting at insert_at.
	EditorFileDialog *param_file_dialog = nullptr; // A child of param_dialog, so it can open over it.
	LineEdit *param_browse_target = nullptr;
	// Pickers that follow another field in the same popup (cleared each time the popup is built).
	OptionButton *param_kind_option = nullptr; // If Condition's kind.
	OptionButton *param_condition_picker = nullptr;
	LineEdit *param_quest_edit = nullptr; // Update Quest's quest_id.
	OptionButton *param_step_picker = nullptr;

	// Dialogues & Text picker.
	ConfirmationDialog *dialogue_picker = nullptr;
	LineEdit *picker_title_edit = nullptr;
	ItemList *picker_list = nullptr;
	TextEdit *picker_notes_view = nullptr; // Read-only, scrollable.
	TextEdit *picker_script_view = nullptr;
	CheckBox *picker_lock_check = nullptr; // The command's lock_movement.
	CheckBox *picker_skip_check = nullptr; // The command's skip_dialogue.
	int picker_edit_index = -1; // -1: inserting at insert_at.

	ConfirmationDialog *delete_command_dialog = nullptr;
	ConfirmationDialog *delete_event_dialog = nullptr;
	int delete_index = -1;

	// Helpers.
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	void _load_project_lists();
	static const CommandSpec *_find_command(const String &p_cmd);
	static Variant _param_default(const ParamSpec &p_spec);
	static Dictionary _make_command(const String &p_cmd);
	static int _block_end(const Array &p_commands, int p_head);
	static Array _normalize_commands(const Array &p_commands, PackedStringArray &r_problems);
	String _row_text(int p_index) const;
	Color _row_color(int p_index) const;

	// Event files.
	void _refresh_event_list();
	void _select_loaded_in_list();
	void _move_events(const PackedInt32Array &p_indices, const String &p_folder);
	void _duplicate_events(const PackedInt32Array &p_indices); // The tree's Duplicate (Ctrl+D).
	void _delete_events(const PackedInt32Array &p_indices); // The tree's Delete, already confirmed.
	bool _open_event_file(const String &p_path); // False when it can't be read (nothing changes then).
	void _create_event(const String &p_id);
	String _next_free_event_id() const;
	void _open_or_prepare_now(const String &p_event_id, const String &p_legacy_dialogue);
	void _event_list_selected(int p_index);
	void _new_pressed();
	// Switching: the open event's unsaved edits go into buffers (true if they did), and a key is opened
	// from its buffer or its file (false if the file can't be read; nothing changes then).
	bool _stash_current();
	bool _open_key(const String &p_key);
	void _switch_to(const String &p_key);
	String _list_label(int p_index) const; // event_labels[p_index], with " *" when it has unsaved edits.
	void _refresh_current_label();
	// Writes one event to res://events/<id>.json. Returns the problem (empty on success); r_loaded_path
	// becomes the written path.
	String _write_event(Dictionary &r_event, const Array &p_commands, String &r_loaded_path);
	// Saves the open event. p_quiet (Auto-Save): problems go to the status line, not a popup.
	bool _save_event(bool p_quiet = false);
	void _autosave_toggled(bool p_pressed);
	void _autosave_timeout();
	void _id_focus_exited();
	void _delete_event_pressed();
	void _delete_event_confirmed();

	// Event Contents.
	void _fill_fields();
	void _info_text_changed(const String &p_text);
	void _rebuild_contents(int p_select_index = -1);
	void _apply_folds();
	void _contents_activated();
	void _contents_mouse_selected(const Vector2 &p_position, MouseButton p_button);
	void _contents_gui_input(const Ref<InputEvent> &p_event);
	Row _selected_row() const;
	void _shift_folds(int p_from, int p_delta);
	void _move_selected(int p_direction);
	void _delete_selected();
	void _delete_command_confirmed();
	void _contents_selection_changed();

	// Mouse-first editing: drag-and-drop reordering and the right-click menu.
	bool _get_movable_range(int p_index, int &r_start, int &r_end) const;
	int _drop_point(const Row &p_row, int p_section) const;
	int _paste_point(const Row &p_row) const;
	bool _is_valid_insert_point(int p_at) const;
	Variant get_drag_data_fw(const Point2 &p_point, Control *p_from);
	bool can_drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from) const;
	void drop_data_fw(const Point2 &p_point, const Variant &p_data, Control *p_from);
	bool _drop_target(const Point2 &p_point, const Variant &p_data, int &r_start, int &r_end, int &r_at) const;
	void _move_range(int p_start, int p_end, int p_at);
	void _insert_block(const Array &p_block, int p_at);
	Array _copy_range(int p_start, int p_end) const;
	void _remove_range(int p_start, int p_end);
	void _open_context_menu(int p_row, const Vector2 &p_screen_position);
	void _context_menu_id_pressed(int p_id);
	void _update_command_inspector();
	void _set_graph_view(bool p_graph); // rm-studio only.
	void _refresh_flow_graph(); // rm-studio only.
	int _row_of_command(int p_index) const; // rm-studio only.
	void _flow_select(int p_index); // rm-studio only.
	void _flow_activate(int p_index); // rm-studio only.
	void _flow_menu(int p_index, const Vector2 &p_screen_position); // rm-studio only.
	void _flow_insert(int p_at); // rm-studio only.
	void _contents_empty_clicked(const Vector2 &p_position, MouseButton p_button);

	// Event Commands popup and parameter popups.
	void _open_commands_popup(int p_insert_at);
	void _command_picked(const String &p_cmd);
	void _command_filter_changed();
	void _command_rail_pressed(int p_category);
	void _command_search_submitted(const String &p_text);
	void _command_search_changed_text(const String &p_text);
	void _open_param_dialog(const String &p_cmd, int p_edit_index);
	void _param_confirmed();
	void _param_pick(int p_index, LineEdit *p_target, OptionButton *p_picker);
	void _fill_picker(OptionButton *p_picker, const PackedStringArray &p_ids);
	PackedStringArray _condition_ids(const String &p_kind) const;
	void _param_kind_selected(int p_index);
	void _param_quest_changed(const String &p_text);
	void _param_browse(LineEdit *p_target, const String &p_filter, const String &p_folder);
	void _param_file_selected(const String &p_path);
	void _insert_command(const Dictionary &p_command, int p_at);
	bool _replace_command(int p_index, const Dictionary &p_command);
	static bool _has_params(const String &p_cmd);
	int _find_head(int p_branch) const;

	// Dialogues & Text picker.
	void _open_dialogue_picker(int p_edit_index);
	void _fill_picker_list();
	void _picker_title_changed(const String &p_text);
	void _picker_item_selected(int p_index);
	void _show_picker_preview(const String &p_title);
	void _picker_confirmed();
	void _picker_custom_action(const StringName &p_action);
	bool _apply_picker_title();
	// Milestone 3: Preview Scene and the Event Previewer.
	void _fill_preview_scene_option();
	void _preview_scene_selected(int p_index);
	void _preview_auto_pressed();
	void _previewer_toggled(bool p_pressed);
	void _render_video_pressed();
	Array _preview_markers() const;
	Array _preview_objects() const; // The Preview Scene's props, tiles and sprites (Transform Prop's picker).
	void _param_use_preview_camera();
	Array _previewer_commands() const;
	int _previewer_selected_command() const;
	void _previewer_command_started(int p_index);

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);
	// Milestone 3 QoL (StudioEventPicker's preview): a command's row label ("Camera Move", "Text", ...), or the
	// command name when it isn't a known command.
	static String command_label(const String &p_cmd);
	// The command and parameter tables as data, for StudioAI: {cmd: {label, category, params: {key: {type,
	// default, min, max, enum}}}}.
	static Dictionary get_command_schema();
	// Called with (title) when "Open in Dialogue Editor" is pressed.
	void set_open_dialogue_callback(const Callable &p_callback);
	// Opens res://events/<p_event_id>.json, or prepares a new unsaved event with that ID (a trigger's
	// Edit Event). For a new event, a non-empty p_legacy_dialogue (an older trigger's dialogue_id) becomes
	// its first command: one Dialogues & Text command for that dialogue.
	void open_or_prepare(const String &p_event_id, const String &p_legacy_dialogue = String());
	// Problem Checker: opens res://events/<p_event_id>.json and selects command p_command (-1: none).
	void reveal(const String &p_event_id, int p_command);

	// Studio > Save All (Ctrl+S): saves every event with unsaved edits (the open one and the switched-away
	// ones). Returns false when any was refused (listed in one warning; those stay unsaved, the rest are
	// saved); r_summary gets the status line of what was saved.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return dirty || !buffers.is_empty(); }
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioEventsPage();
};
