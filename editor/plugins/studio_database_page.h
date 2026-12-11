/**************************************************************************/
/*  studio_database_page.h                                                */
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

#include "scene/gui/box_container.h"
#include "scene/resources/style_box.h"

class AudioStreamPlayer;
class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class HSlider;
class ItemList;
class Label;
class PanelContainer;
class LineEdit;
class SpinBox;
class StudioFolderTree;
class StudioCutscenesPage;
class StudioPropLibrary;
class StudioRmSystems;
class TabContainer;
class TextEdit;
class TextureRect;

// Studio > Database: three sub-tabs (Milestone 1). Registries: the Flags, Counters, Items, Quests and
// Mood Presets registries in res://data (see STUDIO_SPEC.md, "Database decisions"), plus (Stage 4D
// Part 2) Music, SFX, Custom Shaders and the 2D Prop Presets (REG_PROPS, "Prop Presets (2D)"). Raw
// Assets: the file importer and Scan Unused Assets. Prop Library: the 3D props in res://props. The static readers let the Events, Story and Play tabs use the registries straight
// from the files.
class StudioDatabasePage : public HBoxContainer {
	GDCLASS(StudioDatabasePage, HBoxContainer);

public:
	enum Registry {
		REG_FLAGS,
		REG_COUNTERS,
		REG_ITEMS,
		REG_QUESTS,
		REG_MOODS,
		// Stage 4D Part 2: list registries edited through the generic field table (DB_FIELDS).
		REG_MUSIC, // res://data/music.json "tracks": {id, name, path, volume, loop, loop_start, loop_end}.
		REG_SFX, // res://data/sfx.json "sounds": {id, name, path, volume}.
		REG_SHADERS, // res://data/shaders.json "shaders": {id, name, path (.gdshader), params}.
		REG_PROPS, // res://data/prop_library.json "props": 2D prop presets for Place from Library (shown as "Prop Presets (2D)").
		// res://data/balloons.json "balloons": {id, name, texture_path, mode, hframes, vframes, frame_count, fps,
		// offset_y, scale, duration} (see STUDIO_SPEC.md, "Emote balloons").
		REG_BALLOONS,
		// res://data/dialogue_boxes.json "boxes": {id, name, image, slice_top/right/bottom/left,
		// margin_top/right/bottom/left, tint} (see STUDIO_SPEC.md, "Dialogue boxes"). DEFAULT is built in.
		REG_DIALOGUE_BOXES,
		REG_MAX,
	};

	static constexpr int MOOD_EFFECT_COUNT = 6;

	// Shared readers. IDs come in file order (mood presets: built-ins first).
	static PackedStringArray list_ids(Registry p_registry);
	static PackedStringArray list_quest_steps(const String &p_quest_id);
	// Every mood preset: {id, builtin, <effect>: {enabled, amount}} for each of the six effects.
	static Array list_mood_presets();
	// The preset with ID p_id, or an empty Dictionary.
	static Dictionary find_mood_preset(const String &p_id);
	// Stage 4D Part 2: the rows of a list registry (Items, Quests, Music, SFX, Shaders, Prop Library), in
	// file order. Rows without a string "id" are skipped.
	static Array list_entries(Registry p_registry);
	// The first row of p_registry whose p_key equals p_value, or an empty Dictionary.
	static Dictionary find_entry(Registry p_registry, const String &p_key, const String &p_value);
	// Every res:// path the Database points at (item icons, music, SFX, shaders, prop textures).
	static PackedStringArray list_referenced_paths();

private:
	enum DataFile {
		FILE_FLAGS, // flags.json: Flags and Counters.
		FILE_ITEMS,
		FILE_QUESTS,
		FILE_MOODS,
		FILE_MUSIC,
		FILE_SFX,
		FILE_SHADERS,
		FILE_PROPS,
		FILE_BALLOONS,
		FILE_DIALOGUE_BOXES,
		FILE_MAX,
	};

	enum DeleteTarget {
		DELETE_ENTRY,
		DELETE_STEP,
	};

	// Data. files[] are the whole files, so keys Studio doesn't edit survive a save. entries[] are
	// the editable rows: Flags and Counters rows are {id, default, description}; the other
	// registries' rows are their file entries.
	Dictionary files[FILE_MAX];
	Array entries[REG_MAX];
	bool file_dirty[FILE_MAX] = {};
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating = false;
	bool loaded = false;
	String installment_id;
	int current_registry = REG_FLAGS;
	int current_entry = -1;
	int current_step = -1;
	DeleteTarget delete_target = DELETE_ENTRY;

	// Sub-tabs: Registries (everything below), Raw Assets and Prop Library.
	TabContainer *sub_tabs = nullptr;
	StudioPropLibrary *prop_library = nullptr;
	// Milestone 3: the Cutscene Videos sub-tab (formerly the top-level Cutscenes tab).
	StudioCutscenesPage *cutscenes_page = nullptr;
	// rm-studio only: the RM Systems sub-tab (res://data/rm_*.json), shown when the project has RM data.
	StudioRmSystems *rm_systems = nullptr;
	void _update_rm_systems_tab();

	// Left column: registries. Center column: entries.
	ItemList *registry_list = nullptr;
	Label *entries_heading = nullptr;
	StudioFolderTree *entry_tree = nullptr; // With folders (see STUDIO_SPEC.md, "Folders and sorting").
	Button *insert_button = nullptr;
	Button *delete_button = nullptr;
	Label *status_label = nullptr;

	// Right column: one field box per registry; only the current one is shown.
	Control *inspector = nullptr;
	Control *field_boxes[REG_MAX] = {};
	LineEdit *id_edits[REG_MAX] = {};
	CheckBox *flag_default_check = nullptr;
	LineEdit *flag_description_edit = nullptr;
	SpinBox *counter_default_spin = nullptr;
	LineEdit *counter_description_edit = nullptr;
	LineEdit *item_name_edit = nullptr;
	LineEdit *item_icon_edit = nullptr;
	TextureRect *item_icon_preview = nullptr;
	TextEdit *item_description_edit = nullptr;
	CheckBox *item_key_check = nullptr;
	LineEdit *quest_title_edit = nullptr;
	TextEdit *quest_description_edit = nullptr;
	ItemList *step_list = nullptr;
	Button *remove_step_button = nullptr;
	Button *step_up_button = nullptr;
	Button *step_down_button = nullptr;
	Control *step_fields = nullptr;
	LineEdit *step_id_edit = nullptr;
	LineEdit *step_text_edit = nullptr;
	Label *mood_builtin_label = nullptr;
	CheckBox *mood_checks[MOOD_EFFECT_COUNT] = {};
	SpinBox *mood_spins[MOOD_EFFECT_COUNT] = {};
	// Stage 4D Part 2: one widget per DB_FIELDS row (nullptr for rows of other registries).
	Vector<Control *> generic_fields;
	AudioStreamPlayer *preview_player = nullptr; // Music / SFX inline preview.
	Label *preview_label = nullptr;
	EditorFileDialog *path_dialog = nullptr; // Browse... for generic path fields.
	int path_dialog_field = -1; // Index into DB_FIELDS.
	// Dialogue Boxes: the live preview stage and the built-in DEFAULT's reset.
	Label *box_hint_label = nullptr;
	Button *box_reset_button = nullptr;
	PanelContainer *box_preview_panel = nullptr;
	HSlider *box_width_slider = nullptr;
	bool box_preview_fill = false;
	Ref<StyleBox> box_preview_default; // The Dialogue tab's code-drawn box.

	ConfirmationDialog *delete_dialog = nullptr;
	EditorFileDialog *icon_dialog = nullptr;

	// Helpers.
	static DataFile _file_of(int p_registry);
	static int _registry_of_file(int p_file); // The list registry stored in p_file (-1 for flags.json / moods).
	static Dictionary _read_file(int p_file);
	void _mark_edited(int p_registry);
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	Dictionary _get_entry() const;
	Dictionary _get_step() const;
	String _entry_label(int p_registry, const Dictionary &p_entry) const;
	String _next_free_id(int p_registry) const;
	// Built-in mood presets and the DEFAULT dialogue box: they can't be renamed or deleted.
	static bool _is_protected(int p_registry, const Dictionary &p_entry);

	// Loading and saving.
	void _load_all();
	bool _save_database(); // False when saving was refused; the reason is already shown.
	bool _write_file(int p_file, const Dictionary &p_data);

	// Lists.
	void _registry_selected(int p_index);
	void _rebuild_entry_list();
	void _move_entries(const PackedInt32Array &p_indices, const String &p_folder);
	void _duplicate_entries(const PackedInt32Array &p_indices); // The tree's Duplicate (Ctrl+D).
	void _delete_entries(const PackedInt32Array &p_indices); // The tree's Delete, already confirmed.
	void _select_entry(int p_index);
	void _entry_selected(int p_index);
	void _fill_fields();
	void _insert_pressed();
	void _delete_pressed();
	void _delete_confirmed();
	void _entry_list_gui_input(const Ref<InputEvent> &p_event);

	// Fields.
	void _id_changed(const String &p_text);
	void _text_changed(const String &p_text, const String &p_key);
	void _text_edit_changed(TextEdit *p_edit, const String &p_key);
	void _toggled(bool p_pressed, const String &p_key);
	void _value_changed(double p_value, const String &p_key);
	void _browse_icon();
	void _icon_selected(const String &p_path);
	void _update_icon_preview();

	// Quest steps.
	void _rebuild_step_list();
	void _select_step(int p_index);
	void _step_selected(int p_index);
	void _add_step();
	void _remove_step_pressed();
	void _move_step(int p_direction);
	void _step_text_changed(const String &p_text, const String &p_key);

	// Mood presets.
	void _mood_toggled(bool p_pressed, int p_effect);
	void _mood_amount_changed(double p_value, int p_effect);

	// Generic fields (Music, SFX, Shaders, Prop Library) and the audio preview.
	void _generic_text_changed(const String &p_text, int p_field);
	void _generic_text_edit_changed(int p_field);
	void _generic_toggled(bool p_pressed, int p_field);
	void _generic_value_changed(double p_value, int p_field);
	void _generic_option_selected(int p_index, int p_field);
	void _generic_color_changed(const Color &p_color, int p_field);
	void _generic_browse(int p_field);
	void _generic_path_selected(const String &p_path);
	void _preview_play(bool p_from_loop_start);
	void _preview_stop();

	// Dialogue Boxes.
	void _update_box_preview();
	void _box_reset_pressed();
	void _box_width_changed(double p_width);
	void _box_width_preset(int p_width); // 0: fill the column.

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);
	// Search and Problem Checker: shows the p_registry list and selects the entry whose ID is p_entry_id.
	void reveal(int p_registry, const String &p_entry_id);

	// Studio > Save All (Ctrl+S): saves every registry file with unsaved edits. Returns false when
	// saving was refused (the reason is already shown); r_summary gets the status line of what was saved.
	// Also saves cutscenes.json when the Cutscene Videos sub-tab has unsaved edits, and the rm_*.json
	// files when RM Systems has.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const;
	// Problem Checker (formerly the Cutscenes tab): shows the Cutscene Videos sub-tab.
	void reveal_cutscenes();
	// Save All: shows the RM Systems sub-tab when its save was refused.
	void reveal_rm_systems();
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);
	// Prop Library > Open in Prop Maker: called with the prop's res:// path.
	void set_open_prop_callback(const Callable &p_callback);

	StudioDatabasePage();
};
