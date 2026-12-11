/**************************************************************************/
/*  studio_rm_systems.h                                                   */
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

// rm-studio branch only (Reality's Mirage). Never port this file to main, which stays game-agnostic.

#include "scene/gui/box_container.h"

class Button;
class CheckButton;
class ConfirmationDialog;
class GridContainer;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class TabContainer;

// Studio > Database > RM Systems: the native editor for res://data/rm_*.json (see STUDIO_SPEC.md,
// "RM Systems"), ported from addons/rm_studio/rm_systems_editor.gd. The loaded dictionaries are edited
// in place, so keys this editor doesn't know survive a save, and only files whose serialized text
// changed are written. The output is byte-identical to the add-on's.
class StudioRmSystems : public VBoxContainer {
	GDCLASS(StudioRmSystems, VBoxContainer);

public:
	enum RmFile {
		RM_SURVIVAL,
		RM_EXPEDITIONS,
		RM_ACTIONS,
		RM_TRIO,
		RM_CRAFTING,
		RM_FILE_MAX,
	};

	enum Section {
		SECTION_SURVIVAL,
		SECTION_EXPLORATION,
		SECTION_ACTIONS,
		SECTION_TRIO,
		SECTION_CARGO,
		SECTION_MAX,
	};

	// True when the project has RM data (res://data/rm_survival_config.json); the Database page shows
	// the sub-tab only then.
	static bool is_available();

private:
	Dictionary files[RM_FILE_MAX];
	String saved_text[RM_FILE_MAX]; // Serialized contents as of the last load or save.
	bool loaded = false;
	bool dirty = false;
	bool simple = true; // Simple Mode: advanced rows and Cargo & Crafting are hidden, their values untouched.
	bool rebuild_queued = false;
	Callable dirty_callback;
	PackedStringArray mood_ids;
	PackedStringArray character_ids;
	String pending_event_path;
	String pending_event_text;
	String selected_expedition;
	String selected_group = "actions";
	String selected_action;
	String selected_item;
	String selected_recipe;

	Label *addon_warning = nullptr;
	CheckButton *simple_check = nullptr;
	Label *dirty_label = nullptr;
	Label *status_label = nullptr;
	TabContainer *tabs = nullptr;
	VBoxContainer *section_boxes[SECTION_MAX] = {};
	ConfirmationDialog *reload_confirm = nullptr;
	ConfirmationDialog *overwrite_confirm = nullptr;

	// Load and save.
	static Dictionary _read_json(const String &p_path, PackedStringArray &r_errors);
	static void _check_shape(const Dictionary &p_survival, const Dictionary &p_expeditions, const Dictionary &p_actions, PackedStringArray &r_errors);
	static void _check_trio_shape(const Dictionary &p_trio, PackedStringArray &r_errors);
	static void _check_crafting_shape(const Dictionary &p_crafting, PackedStringArray &r_errors);
	static PackedStringArray _read_character_ids();
	static String _serialize(const Dictionary &p_data);
	static Variant _tidy(const Variant &p_value);
	static bool _store_text(const String &p_path, const String &p_text);
	PackedStringArray _validate() const;
	void _validate_crafting(PackedStringArray &r_problems) const;
	bool _save_all();

	// Shell.
	void _request_reload();
	void _set_dirty(bool p_dirty);
	void _mark_dirty();
	void _changed();
	void _report(const String &p_message, bool p_error = false);
	void _warn(const String &p_message); // _report() as an error, plus a warning toast.
	void _queue_rebuild();
	void _rebuild();
	void _set_simple_mode(bool p_on);
	void _apply_tab_visibility();
	void _update_addon_warning();

	// Survival & Zones.
	void _build_survival();
	void _build_time_blocks();
	void _mood_picker(Control *p_parent, const Dictionary &p_block);
	void _on_mood_selected(int p_index, OptionButton *p_option, LineEdit *p_custom, const Dictionary &p_block);
	void _set_mood_custom(const String &p_text, const Dictionary &p_block);
	void _rename_zone(const String &p_new_id, const String &p_old_id);
	void _add_zone();
	void _delete_zone(const String &p_id);
	void _rename_block(const String &p_new_id, const Dictionary &p_block);
	void _add_block();
	void _move_block(int p_index, int p_direction);
	void _delete_block(int p_index);
	PackedStringArray _block_ids() const;
	PackedStringArray _users_of(const String &p_key, const String &p_id) const;

	// Exploration Areas.
	void _build_exploration();
	static Dictionary _read_area_choices();
	void _area_picker(Control *p_parent, const Dictionary &p_areas, const String &p_current, const String &p_none, const Callable &p_picked);
	void _on_area_selected(int p_index, OptionButton *p_option, const Callable &p_picked);
	void _set_area_id(const String &p_area, const Dictionary &p_row);
	void _set_linked_area(const String &p_area, const Array &p_linked, int p_index);
	void _delete_linked_area(const Array &p_linked, int p_index, const Dictionary &p_row);
	void _linked_rooms(Control *p_parent, const Dictionary &p_areas, const Dictionary &p_row);
	void _add_linked_room(const Dictionary &p_areas, const Dictionary &p_row);
	static Array _bound_areas(const Dictionary &p_row);
	static void _fill_repeatable(Dictionary p_row);
	void _after_mode_change(const Dictionary &p_row);
	void _on_expedition_selected(int p_index, ItemList *p_list);
	void _add_expedition();
	void _delete_expedition();
	void _rename_expedition(const String &p_new_id, const String &p_old_id);

	// Actions & Rests.
	void _build_actions();
	void _on_action_selected(int p_index, ItemList *p_list);
	void _add_action(const String &p_group);
	void _delete_action();
	void _rename_action(const String &p_new_id, const String &p_group, const String &p_old_id);

	// Trio & Pushcart.
	Variant _control(const String &p_key) const;
	void _set_control(const String &p_key, const Variant &p_value);
	void _set_key_control(const String &p_new_text, const String &p_key, const String &p_other);
	void _on_control_value(double p_value, const String &p_key);
	void _on_control_toggled(bool p_on, const String &p_key);
	void _build_controls();
	void _build_trio();
	void _build_blockers(const Dictionary &p_blockers);
	void _build_safe_spots();
	void _rename_entry(const String &p_new_id, const Dictionary &p_table, const String &p_old_id);
	void _add_entry(const Dictionary &p_table, const String &p_base, const Dictionary &p_row);
	void _delete_entry(const Dictionary &p_table, const String &p_id);

	// Cargo & Crafting.
	void _build_cargo();
	void _build_items_editor();
	static Dictionary _use_effect(Dictionary p_item);
	void _effect_spin(Control *p_parent, const Dictionary &p_item, const String &p_key);
	void _on_effect_changed(double p_value, const Dictionary &p_item, const String &p_key);
	void _on_consume_toggled(bool p_on, const Dictionary &p_item);
	void _clear_use_effect(const Dictionary &p_item);
	void _add_item();
	PackedStringArray _item_users(const String &p_id) const;
	void _delete_item();
	void _rename_item(const String &p_new_id, const String &p_old_id);
	void _build_recipes_editor();
	void _swap_ingredient(const Dictionary &p_ingredients, const String &p_old_id, const Dictionary &p_picked);
	void _add_ingredient(const Dictionary &p_ingredients);
	void _add_recipe();
	void _delete_recipe();
	void _rename_recipe(const String &p_new_id, const String &p_old_id);
	PackedStringArray _item_ids() const;
	void _id_list(Control *p_parent, const Dictionary &p_table, const String &p_selected, int p_which);
	void _on_id_selected(int p_index, ItemList *p_list, int p_which);

	// Copy and Gen Event: one-command event files for the Events tab's Select Event... picker.
	void _command_buttons(Control *p_parent, const String &p_copy_label, const String &p_command);
	static String _event_name(const String &p_command);
	static String _event_title(const String &p_command);
	static Dictionary _event_data(const String &p_command);
	void _copy(const String &p_command);
	void _gen_event(const String &p_command);
	void _write_event(const String &p_path, const String &p_text);
	void _overwrite_confirmed();

	// Ids.
	static bool _valid_id(const String &p_id);
	bool _can_rename(const Dictionary &p_table, const String &p_old_id, const String &p_new_id);
	static void _rename_key(Dictionary p_table, const String &p_old_id, const String &p_new_id);
	static String _unique_id(const Array &p_taken, const String &p_base);

	// Widgets. Handlers take the row Dictionary they edit: Dictionaries are shared, so edits land in files[].
	VBoxContainer *_card(Control *p_parent, const String &p_title);
	VBoxContainer *_column(Control *p_parent);
	HBoxContainer *_row(Control *p_parent);
	GridContainer *_grid(Control *p_parent, int p_columns);
	Label *_label(Control *p_parent, const String &p_text);
	Button *_button(Control *p_parent, const String &p_text, const Callable &p_action);
	void _spin(Control *p_parent, const Dictionary &p_row, const String &p_key, double p_low, double p_high, double p_step, double p_default = 0.0);
	void _array_spin(Control *p_parent, const Array &p_values, int p_index);
	void _check(Control *p_parent, const Dictionary &p_row, const String &p_key);
	LineEdit *_line(Control *p_parent, const String &p_text);
	LineEdit *_text_edit(Control *p_parent, const Dictionary &p_row, const String &p_key);
	LineEdit *_commit_edit(Control *p_parent, const String &p_text, const Callable &p_commit);
	void _choice(Control *p_parent, const Dictionary &p_row, const String &p_key, const PackedStringArray &p_choices, const Callable &p_after = Callable());
	void _optional_choice(Control *p_parent, const Dictionary &p_row, const String &p_key, const PackedStringArray &p_choices);
	void _master_detail(Control *p_parent, VBoxContainer *&r_master, VBoxContainer *&r_detail);
	ItemList *_item_list(Control *p_parent);

	void _on_spin_changed(double p_value, const Dictionary &p_row, const String &p_key);
	void _on_array_spin_changed(double p_value, const Array &p_values, int p_index);
	void _on_check_toggled(bool p_on, const Dictionary &p_row, const String &p_key);
	void _on_text_changed(const String &p_text, const Dictionary &p_row, const String &p_key);
	void _on_commit_submitted(const String &p_text, LineEdit *p_edit, const Callable &p_commit);
	void _on_commit_focus_exited(LineEdit *p_edit, const Callable &p_commit);
	void _on_choice_selected(int p_index, OptionButton *p_option, const Dictionary &p_row, const String &p_key, const Callable &p_after);

protected:
	void _notification(int p_what);

public:
	// Reads the five files again; unsaved edits are lost.
	void reload_from_disk();
	bool has_unsaved_changes() const { return dirty; }
	// Studio > Save All (Ctrl+S). Returns false when saving was refused (the reason is already shown);
	// r_summary gets the status line.
	bool save_if_dirty(String &r_summary);
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback) { dirty_callback = p_callback; }

	StudioRmSystems();
};
