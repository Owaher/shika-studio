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

#include "scene/gui/box_container.h"
#include "scene/resources/atlas_texture.h"

class AudioStreamPlayer;
class Button;
class CheckBox;
class EditorFileDialog;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class SpinBox;
class TextureRect;
class Timer;

// Studio > Characters: edits res://data/characters.json (character list, sprite sheet grid,
// animations, left-facing mode, portrait sheet and expression slots) with a live preview.
class StudioCharactersPage : public HBoxContainer {
	GDCLASS(StudioCharactersPage, HBoxContainer);

	enum BrowseTarget {
		BROWSE_SPRITE_SHEET,
		BROWSE_PORTRAIT_SHEET,
		BROWSE_VOICE_FILE,
		BROWSE_RPG_SHEET,
	};

	static constexpr int RPG_DIRECTIONS = 4; // MZ order: down, left, right, up.

	static constexpr int PORTRAIT_COLUMNS = 4;
	static constexpr int PORTRAIT_ROWS = 2;
	static constexpr int PORTRAIT_SLOTS = PORTRAIT_COLUMNS * PORTRAIT_ROWS;

	// Data. file_data is the whole characters.json, so schema_version, _comment, _example and
	// unknown keys survive a save. Arrays and Dictionaries are shared, so editing an entry of
	// `characters` edits file_data too.
	Dictionary file_data;
	Array characters;
	String installment_id;
	int current_character = -1;
	int current_animation = -1;
	bool data_loaded = false;
	bool dirty = false;
	Callable dirty_callback; // Tells the Studio plugin to refresh this tab's " *" marker.
	bool updating_fields = false; // Set while filling widgets from data, so change signals don't write back.

	// Left column.
	ItemList *character_list = nullptr;
	Button *new_character_button = nullptr;
	Label *status_label = nullptr;

	// Middle and right columns; hidden until a character is selected.
	HBoxContainer *details = nullptr;

	// Middle column.
	LineEdit *id_edit = nullptr;
	LineEdit *name_edit = nullptr;
	LineEdit *sprite_sheet_edit = nullptr;
	SpinBox *columns_spin = nullptr;
	SpinBox *rows_spin = nullptr;
	SpinBox *fps_spin = nullptr;
	OptionButton *left_facing_option = nullptr;
	Label *frame_size_label = nullptr;
	// RPG chibi sprite sheet (top-down, 4 directions).
	LineEdit *rpg_sheet_edit = nullptr;
	SpinBox *rpg_columns_spin = nullptr;
	SpinBox *rpg_rows_spin = nullptr;
	Label *rpg_info_label = nullptr;
	Ref<Texture2D> rpg_texture;
	TextureRect *rpg_preview_rects[RPG_DIRECTIONS] = {};
	Ref<AtlasTexture> rpg_preview_atlases[RPG_DIRECTIONS];
	ItemList *animation_list = nullptr;
	Button *remove_animation_button = nullptr;
	VBoxContainer *animation_fields = nullptr;
	LineEdit *anim_name_edit = nullptr;
	SpinBox *anim_row_spin = nullptr;
	SpinBox *anim_start_spin = nullptr;
	SpinBox *anim_count_spin = nullptr;
	SpinBox *anim_fps_spin = nullptr;

	// Right column.
	TextureRect *preview_rect = nullptr;
	Ref<AtlasTexture> preview_atlas;
	Ref<Texture2D> sprite_texture;
	Timer *preview_timer = nullptr;
	CheckBox *preview_left_check = nullptr;
	Label *preview_label = nullptr;
	int preview_frame = 0;
	TextureRect *sheet_rect = nullptr; // Full sprite sheet.
	Control *sheet_overlay = nullptr; // Grid, highlights and frame picking, drawn over sheet_rect.
	CheckBox *manual_pick_check = nullptr;
	Button *clear_frames_button = nullptr;
	Label *frames_label = nullptr;
	LineEdit *portrait_sheet_edit = nullptr;
	Label *portrait_info_label = nullptr;
	Ref<Texture2D> portrait_texture;
	LineEdit *expression_edits[PORTRAIT_SLOTS] = {};
	TextureRect *portrait_rects[PORTRAIT_SLOTS] = {};
	Ref<AtlasTexture> portrait_atlases[PORTRAIT_SLOTS];

	// Voice snippets: the character's "voices" map (tag -> audio path).
	ItemList *voice_list = nullptr;
	Button *remove_voice_button = nullptr;
	Button *play_voice_button = nullptr;
	VBoxContainer *voice_fields = nullptr;
	LineEdit *voice_tag_edit = nullptr;
	LineEdit *voice_file_edit = nullptr;
	AudioStreamPlayer *voice_preview_player = nullptr;
	int current_voice = -1;

	EditorFileDialog *file_dialog = nullptr;
	BrowseTarget browse_target = BROWSE_SPRITE_SHEET;

	Dictionary _get_current_character() const;
	Dictionary _get_current_animation() const;
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);

	void _load_from_disk();
	void _rebuild_character_list();
	void _rebuild_animation_list();
	void _select_character(int p_index);
	void _select_animation(int p_index);
	void _fill_character_fields();
	void _fill_animation_fields();
	void _update_frame_size_label();
	void _update_rpg_preview();

	void _character_selected(int p_index);
	void _new_character();
	bool _save_characters(); // False when saving was refused; the reason is already shown.
	void _id_changed(const String &p_text);
	void _name_changed(const String &p_text);
	void _sprite_sheet_changed(const String &p_text);
	void _grid_value_changed(double p_value);
	void _left_facing_selected(int p_index);
	void _animation_selected(int p_index);
	void _add_animation();
	void _remove_animation();
	void _anim_name_changed(const String &p_text);
	void _anim_value_changed(double p_value);
	void _portrait_sheet_changed(const String &p_text);
	void _rpg_sheet_changed(const String &p_text);
	void _rpg_grid_changed(double p_value);
	void _expression_changed(const String &p_text, int p_slot);
	void _browse(int p_target);
	void _file_selected(const String &p_path);

	void _restart_preview();
	void _preview_tick();
	void _show_preview_frame();
	void _update_portrait_previews();
	void _update_preview_timer();

	Dictionary _get_voices() const;
	void _rebuild_voice_list();
	void _select_voice(int p_index);
	void _voice_selected(int p_index);
	void _add_voice();
	void _remove_voice();
	void _voice_tag_changed(const String &p_text);
	void _voice_file_changed(const String &p_text);
	void _play_voice();

	bool _get_sheet_layout(Rect2 &r_cell_area, Size2 &r_cell_size, int &r_columns, int &r_rows) const;
	void _sheet_overlay_draw();
	void _sheet_overlay_gui_input(const Ref<InputEvent> &p_event);
	void _manual_pick_toggled(bool p_pressed);
	void _clear_frames();
	void _frames_changed();
	void _update_frame_mode_ui();

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);

	// Studio > Save All (Ctrl+S): saves this tab's open file(s) if they have unsaved edits. Returns false
	// when saving was refused (the reason is already shown); r_summary gets the status line of what was saved.
	bool save_if_dirty(String &r_summary);
	bool has_unsaved_changes() const { return dirty; }
	// Called with no arguments whenever the unsaved state changes.
	void set_dirty_callback(const Callable &p_callback);

	StudioCharactersPage();
};
