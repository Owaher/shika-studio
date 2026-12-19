/**************************************************************************/
/*  studio_npc_generator.h                                                */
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
#include "scene/resources/atlas_texture.h"

class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class StudioDragNumber;
class StudioFolderTree;
class TabContainer;
class TextureRect;
class Timer;

// NPC presets (see STUDIO_SPEC.md, "Cast tiers and NPC presets"): lightweight sprites for Tier 3 ambience
// crowds and Tier 4 prop NPCs, kept in res://data/npc_presets.json. Shared by the NPC Generator, Story,
// Maps and Play tabs.
namespace StudioNpc {
inline constexpr const char *PRESETS_PATH = "res://data/npc_presets.json";

// Fills a preset's missing fields with defaults and turns JSON floats back into ints. Unknown keys stay.
// A preset without story_animations / rpg_animations (older files) gets the default ones once.
void normalize_preset(Dictionary &r_preset);
// Default animations for a preset's grids: story idle (cell 0) and walk (the second strip, or the first
// on a one-strip sheet); RPG idle_<dir> / walk_<dir> in MZ layout when the sheet has 4+ strips.
Array make_default_animations(const Dictionary &p_preset, bool p_rpg);
// Every preset in npc_presets.json, normalized. Empty when the file is missing or can't be read.
Array load_presets();
// The preset with ID p_id in p_presets, or an empty Dictionary.
Dictionary find_preset(const Array &p_presets, const String &p_id);
// Preset IDs and pool tags (each once, sorted), for the Story / Maps dropdowns.
PackedStringArray list_ids();
PackedStringArray list_pools();

Ref<Texture2D> load_sheet(const String &p_path);
// Cell (p_column across, p_row down) of a sheet of p_size cut into p_columns x p_rows equal frames.
Rect2 get_cell_rect(const Size2 &p_size, int p_columns, int p_rows, int p_column, int p_row);
// The cells an animation plays (its picked frames, else row * columns + start_frame onward).
Vector<int> get_animation_cells(const Dictionary &p_animation, int p_columns);
// The preset's animation for p_kind ("idle" or "walk"). RPG sheets look for <kind>_<facing> first, then
// <kind>; story sheets use <kind>. Empty when there's none.
Dictionary find_animation(const Dictionary &p_preset, bool p_rpg, const String &p_kind, const String &p_facing);
// Standing and walking frames from the preset's "idle" / "walk" animations. No idle animation: cell 0.
// No walk animation: the idle frame. p_step counts walk frames from 0 (it wraps). Story sprites face
// right; callers mirror them for "left".
Rect2 get_idle_rect(const Dictionary &p_preset, bool p_rpg, const String &p_facing, const Size2 &p_size);
Rect2 get_walk_rect(const Dictionary &p_preset, bool p_rpg, const String &p_facing, const Size2 &p_size, int p_step);
// The walk animation's FPS (default 8).
int get_walk_fps(const Dictionary &p_preset, bool p_rpg, const String &p_facing);
// The preset's idle frame as a texture (an AtlasTexture of its sheet), or null without a sheet.
Ref<Texture2D> make_idle_texture(const Dictionary &p_preset, bool p_rpg, const String &p_facing);
// The preset's tints as Colors (white when there are none).
Vector<Color> get_tints(const Dictionary &p_preset);
} // namespace StudioNpc

// Studio > Characters > NPC Generator: edits res://data/npc_presets.json. The preset list (with folders)
// on the left; the selected preset's ID and pool over three tabs (Story Sheet, RPG Sheet, Variety) in
// the center; the live animation preview over the clickable sheet on the right.
class StudioNpcGenerator : public HBoxContainer {
	GDCLASS(StudioNpcGenerator, HBoxContainer);

	enum Sheet {
		SHEET_STORY,
		SHEET_RPG,
		SHEET_MAX,
	};

	enum CenterTab {
		TAB_STORY,
		TAB_RPG,
		TAB_VARIETY,
	};

	enum BatchMode {
		BATCH_AUTO, // Files ending in _rpg are RPG sheets; the rest are story sheets.
		BATCH_STORY,
		BATCH_RPG,
	};

	// One sheet tab's widgets and state (as on the Cast sub-tab).
	struct SheetEditor {
		LineEdit *sheet_edit = nullptr;
		StudioDragNumber *columns_spin = nullptr; // Labeled "Rows" (frames across).
		StudioDragNumber *rows_spin = nullptr; // Labeled "Columns" (strips down).
		Label *frame_size_label = nullptr;
		ItemList *animation_list = nullptr;
		Button *remove_animation_button = nullptr;
		Control *animation_fields = nullptr;
		LineEdit *anim_name_edit = nullptr;
		StudioDragNumber *anim_fps_spin = nullptr;
		CheckBox *anim_loop_check = nullptr;
		StudioDragNumber *anim_row_spin = nullptr;
		StudioDragNumber *anim_start_spin = nullptr;
		StudioDragNumber *anim_count_spin = nullptr;
		CheckBox *manual_pick_check = nullptr;
		Button *clear_frames_button = nullptr;
		Label *frames_label = nullptr;
		Ref<Texture2D> texture;
		int current_animation = -1;
	};

	// Data. file_data is the whole npc_presets.json, so unknown keys survive a save. presets is shared
	// with file_data["presets"].
	Dictionary file_data;
	Array presets;
	String installment_id;
	int current_preset = -1;
	bool data_loaded = false;
	bool dirty = false;
	bool updating_fields = false;
	Callable dirty_callback;
	int browse_sheet = SHEET_STORY;
	int delete_animation_sheet = -1; // The delete confirmation removes an animation of this sheet; -1: the preset.
	int active_sheet = SHEET_STORY; // The sheet the right column shows (the last sheet tab opened).
	PackedStringArray batch_files;
	int preview_frame = 0;
	bool preview_playing = true;
	Ref<AtlasTexture> preview_atlas;

	// Left column.
	StudioFolderTree *preset_tree = nullptr;
	Button *new_button = nullptr;
	Button *batch_button = nullptr;
	Button *delete_button = nullptr;
	Label *status_label = nullptr;

	// Center column (hidden until a preset is selected).
	Control *center = nullptr;
	LineEdit *id_edit = nullptr;
	LineEdit *pool_edit = nullptr;
	OptionButton *pool_option = nullptr; // Picks an existing pool into pool_edit.
	TabContainer *tabs = nullptr;
	SheetEditor sheets[SHEET_MAX];
	OptionButton *character_option = nullptr; // Phase 2: the preset's optional character_id.
	StudioDragNumber *scale_min_spin = nullptr;
	StudioDragNumber *scale_max_spin = nullptr;
	VBoxContainer *tint_box = nullptr;

	// Right column: preview over the sheet.
	Control *right = nullptr;
	Label *preview_heading = nullptr;
	TextureRect *preview_rect = nullptr;
	Button *play_pause_button = nullptr;
	OptionButton *preview_tint_option = nullptr;
	Label *preview_label = nullptr;
	Timer *preview_timer = nullptr;
	TextureRect *sheet_rect = nullptr;
	Control *sheet_overlay = nullptr; // Grid, highlights and frame picking, drawn over sheet_rect.

	EditorFileDialog *file_dialog = nullptr;
	EditorFileDialog *batch_file_dialog = nullptr;
	ConfirmationDialog *batch_dialog = nullptr;
	Label *batch_files_label = nullptr;
	LineEdit *batch_pool_edit = nullptr;
	OptionButton *batch_mode_option = nullptr;
	StudioDragNumber *batch_story_columns_spin = nullptr;
	StudioDragNumber *batch_story_rows_spin = nullptr;
	StudioDragNumber *batch_rpg_columns_spin = nullptr;
	StudioDragNumber *batch_rpg_rows_spin = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;

	// Helpers.
	static const char *_sheet_key(int p_sheet, const char *p_field);
	Dictionary _get_current() const;
	Array _get_animations(int p_sheet) const;
	Dictionary _get_animation(int p_sheet) const;
	int _get_grid(int p_sheet, bool p_columns) const;
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	String _make_unique_id(const String &p_base) const;
	Dictionary _make_preset(const String &p_id, const String &p_pool) const;
	String _preset_label(const Dictionary &p_preset) const;

	// Loading, saving and the list.
	void _load_from_disk();
	bool _save_presets();
	void _rebuild_list();
	void _move_presets(const PackedInt32Array &p_indices, const String &p_folder);
	void _duplicate_presets(const PackedInt32Array &p_indices); // The tree's Duplicate (Ctrl+D).
	void _delete_presets(const PackedInt32Array &p_indices); // The tree's Delete, already confirmed.
	void _select_preset(int p_index);
	void _preset_selected(int p_index);
	void _new_preset();
	void _delete_pressed();
	void _delete_confirmed();

	// Identity and Variety.
	void _rebuild_pool_option();
	void _rebuild_tints();
	void _id_changed(const String &p_text);
	void _pool_changed(const String &p_text);
	void _pool_picked(int p_index);
	void _scale_changed(double p_value, bool p_max);
	void _fill_character_option();
	void _character_picked(int p_index);
	void _add_tint();
	void _tint_changed(const Color &p_color, int p_index);
	void _remove_tint(int p_index);
	void _tab_changed(int p_tab);

	// Sheet tabs (p_sheet is SHEET_STORY or SHEET_RPG).
	void _fill_sheet(int p_sheet);
	void _update_frame_size_label(int p_sheet);
	void _sheet_path_changed(const String &p_text, int p_sheet);
	void _grid_changed(double p_value, int p_sheet);
	void _rebuild_animation_list(int p_sheet);
	void _select_animation(int p_sheet, int p_index);
	void _animation_selected(int p_index, int p_sheet);
	void _add_animation(int p_sheet);
	void _remove_animation(int p_sheet);
	void _anim_name_changed(const String &p_text, int p_sheet);
	void _anim_value_changed(double p_value, int p_sheet);
	void _anim_loop_toggled(bool p_pressed, int p_sheet);
	void _manual_pick_toggled(bool p_pressed, int p_sheet);
	void _clear_frames(int p_sheet);
	void _frames_changed(int p_sheet);
	void _update_frame_mode_ui(int p_sheet);
	void _reset_animations(int p_sheet); // Default Animations (story) / Auto-Fill 4-Dir Walk (RPG).

	// Files and batch import.
	void _browse(int p_sheet);
	void _file_selected(const String &p_path);
	void _batch_pressed();
	void _batch_files_selected(const PackedStringArray &p_paths);
	void _batch_confirmed();

	// Preview and sheet.
	void _show_active_sheet();
	void _restart_preview();
	void _update_preview_timer();
	void _preview_tick();
	void _show_preview_frame();
	void _play_pause_pressed();
	bool _get_sheet_layout(Rect2 &r_cell_area, Size2 &r_cell_size, int &r_columns, int &r_rows) const;
	void _sheet_overlay_draw();
	void _sheet_overlay_gui_input(const Ref<InputEvent> &p_event);

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return dirty; }
	void set_dirty_callback(const Callable &p_callback);

	StudioNpcGenerator();
};
