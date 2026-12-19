/**************************************************************************/
/*  studio_characters_page.h                                              */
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

#include "core/templates/local_vector.h"

#include "scene/gui/box_container.h"
#include "scene/resources/atlas_texture.h"

class AudioStreamPlayer;
class Button;
class CheckBox;
class Control;
class ConfirmationDialog;
class EditorFileDialog;
class GridContainer;
class ItemList;
class StudioDockCanvas;
class StudioFolderTree;
class Label;
class LineEdit;
class OptionButton;
class StudioDragNumber;
class TabContainer;
class TextureRect;
class Timer;

// Studio > Characters: edits res://data/characters.json (see STUDIO_SPEC.md, "Character data
// decisions"). A roster on the left; Character ID and Display Name over three tabs (Story Sprite,
// RPG Sprite, Portraits & Voices) in the center; the live preview over the clickable sheet on the
// right, following whichever sprite tab is open.
class StudioCharactersPage : public HBoxContainer {
	GDCLASS(StudioCharactersPage, HBoxContainer);

	// The two sprite sheets share one editor; each has its own keys in the character record.
	enum Sheet {
		SHEET_STORY,
		SHEET_RPG,
		SHEET_MAX,
	};

	enum CenterTab {
		TAB_STORY,
		TAB_RPG,
		TAB_PORTRAITS,
	};

	enum BrowseTarget {
		BROWSE_STORY_SHEET,
		BROWSE_RPG_SHEET,
		BROWSE_PORTRAIT_SHEET,
		BROWSE_VOICE_FILE,
	};

	enum DeleteTarget {
		DELETE_CHARACTER,
		DELETE_ANIMATION,
		DELETE_VOICE,
	};

	static constexpr int MAX_PORTRAIT_CELLS = 64;

	// One sprite tab's widgets and state.
	struct SheetEditor {
		LineEdit *sheet_edit = nullptr;
		StudioDragNumber *rows_spin = nullptr;
		StudioDragNumber *columns_spin = nullptr;
		StudioDragNumber *fps_spin = nullptr;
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

	// Data. file_data is the whole characters.json, so schema_version, _comment, _example and
	// unknown keys survive a save. Arrays and Dictionaries are shared, so editing an entry of
	// `characters` edits file_data too.
	Dictionary file_data;
	Array characters;
	String installment_id;
	int current_character = -1;
	bool data_loaded = false;
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating_fields = false; // Set while filling widgets from data, so change signals don't write back.
	int active_sheet = SHEET_STORY; // The sheet the right column shows (the last sprite tab opened).
	int preview_frame = 0;
	bool preview_playing = true;
	int preview_zoom = 2;
	int current_portrait_cell = -1;
	int current_voice = -1;
	DeleteTarget delete_target = DELETE_CHARACTER;
	int delete_sheet = SHEET_STORY; // The sheet of the animation the delete confirmation removes.
	BrowseTarget browse_target = BROWSE_STORY_SHEET;

	// Left column.
	StudioFolderTree *character_tree = nullptr; // With folders (see STUDIO_SPEC.md, "Folders and sorting").
	Button *new_character_button = nullptr;
	Button *delete_character_button = nullptr;
	Label *status_label = nullptr;

	// Center column; hidden until a character is selected.
	Control *center = nullptr;
	StudioDockCanvas *dock_canvas = nullptr;
	LineEdit *id_edit = nullptr;
	LineEdit *name_edit = nullptr;
	TabContainer *tabs = nullptr;
	SheetEditor sheets[SHEET_MAX];
	Label *rpg_hint_label = nullptr;

	// Portraits & Voices tab.
	LineEdit *portrait_sheet_edit = nullptr;
	StudioDragNumber *portrait_rows_spin = nullptr;
	StudioDragNumber *portrait_columns_spin = nullptr;
	Label *portrait_info_label = nullptr;
	GridContainer *portrait_grid = nullptr; // One thumbnail button per cell.
	Label *portrait_cell_label = nullptr;
	LineEdit *expression_edit = nullptr;
	Ref<Texture2D> portrait_texture;
	ItemList *voice_list = nullptr;
	Button *remove_voice_button = nullptr;
	Button *play_voice_button = nullptr;
	Control *voice_fields = nullptr;
	LineEdit *voice_tag_edit = nullptr;
	LineEdit *voice_file_edit = nullptr;
	AudioStreamPlayer *voice_preview_player = nullptr;

	// Right column: preview over the sheet.
	Control *right = nullptr;
	Label *preview_heading = nullptr;
	TextureRect *preview_rect = nullptr;
	Ref<AtlasTexture> preview_atlas;
	Button *play_pause_button = nullptr;
	OptionButton *zoom_option = nullptr;
	Label *preview_label = nullptr;
	Timer *preview_timer = nullptr;
	TextureRect *sheet_rect = nullptr; // The whole sheet.
	Control *sheet_overlay = nullptr; // Grid, highlights and frame picking, drawn over sheet_rect.

	EditorFileDialog *file_dialog = nullptr;
	ConfirmationDialog *delete_dialog = nullptr;

	// Helpers.
	static const char *_sheet_key(int p_sheet, const char *p_field);
	Dictionary _get_current_character() const;
	Array _get_animations(int p_sheet) const;
	Dictionary _get_animation(int p_sheet) const;
	int _get_grid(int p_sheet, bool p_columns) const;
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);

	// Roster.
	void _load_from_disk();
	void _rebuild_character_list();
	void _move_characters(const PackedInt32Array &p_indices, const String &p_folder);
	void _duplicate_characters(const PackedInt32Array &p_indices); // The tree's Duplicate (Ctrl+D).
	void _delete_characters(const PackedInt32Array &p_indices); // The tree's Delete, already confirmed.
	void _select_character(int p_index);
	void _character_selected(int p_index);
	void _new_character();
	void _delete_character_pressed();
	bool _save_characters(); // False when saving was refused; the reason is already shown.
	void _id_changed(const String &p_text);
	void _name_changed(const String &p_text);
	void _tab_changed(int p_tab);

	// The "3D Sprite" tab: the record's optional "sprite3d" block.
	LocalVector<Control *> sprite3d_controls;
	void _build_sprite3d_tab();
	void _fill_sprite3d();
	void _set_sprite3d(int p_row, const Variant &p_value);
	void _sprite3d_toggled(bool p_pressed, int p_row);
	void _sprite3d_number(double p_value, int p_row);
	void _sprite3d_picked(int p_index, int p_row);
	void _sprite3d_colored(const Color &p_color, int p_row);

	// Sprite tabs (p_sheet is SHEET_STORY or SHEET_RPG).
	void _fill_sheet(int p_sheet);
	void _update_frame_size_label(int p_sheet);
	void _sheet_path_changed(const String &p_text, int p_sheet);
	void _grid_changed(double p_value, int p_sheet);
	void _rebuild_animation_list(int p_sheet);
	void _select_animation(int p_sheet, int p_index);
	void _animation_selected(int p_index, int p_sheet);
	void _add_animation(int p_sheet);
	void _add_vertical_walks(int p_sheet);
	void _remove_animation_pressed(int p_sheet);
	void _anim_name_changed(const String &p_text, int p_sheet);
	void _anim_value_changed(double p_value, int p_sheet);
	void _anim_loop_toggled(bool p_pressed, int p_sheet);
	void _manual_pick_toggled(bool p_pressed, int p_sheet);
	void _clear_frames(int p_sheet);
	void _frames_changed(int p_sheet);
	void _update_frame_mode_ui(int p_sheet);
	void _auto_fill_walk();

	// Portraits & Voices.
	void _fill_portraits();
	void _portrait_sheet_changed(const String &p_text);
	void _portrait_grid_changed(double p_value);
	void _rebuild_portrait_grid();
	void _portrait_cell_pressed(int p_cell);
	void _expression_changed(const String &p_text);
	Dictionary _get_voices() const;
	void _rebuild_voice_list();
	void _select_voice(int p_index);
	void _voice_selected(int p_index);
	void _add_voice();
	void _remove_voice_pressed();
	void _voice_tag_changed(const String &p_text);
	void _voice_file_changed(const String &p_text);
	void _play_voice();

	// Files and deleting.
	void _browse(int p_target);
	void _file_selected(const String &p_path);
	void _delete_confirmed();

	// Preview and sheet.
	void _show_active_sheet();
	void _restart_preview();
	void _update_preview_timer();
	void _preview_tick();
	void _show_preview_frame();
	void _play_pause_pressed();
	void _step_pressed();
	void _zoom_selected(int p_index);
	bool _get_sheet_layout(Rect2 &r_cell_area, Size2 &r_cell_size, int &r_columns, int &r_rows) const;
	void _sheet_overlay_draw();
	void _sheet_overlay_gui_input(const Ref<InputEvent> &p_event);

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);
	// Problem Checker: selects the character with ID p_character_id.
	void reveal(const String &p_character_id);

	// Studio > Save All (Ctrl+S): saves this tab's open file(s) if they have unsaved edits. Returns false
	// when saving was refused (the reason is already shown); r_summary gets the status line of what was saved.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return dirty; }
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioCharactersPage();
};
