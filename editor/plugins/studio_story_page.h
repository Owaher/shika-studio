/**************************************************************************/
/*  studio_story_page.h                                                   */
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

#include "scene/gui/box_container.h" // HBoxContainer and VBoxContainer.
#include "scene/resources/texture.h"

class AspectRatioContainer;
class Button;
class CheckBox;
class ConfirmationDialog;
class EditorFileDialog;
class GridContainer;
class HSlider;
class ItemList;
class Label;
class LineEdit;
class OptionButton;
class SpinBox;
class StudioDialogueEditor;
class TabContainer;

// Studio > Story. "Scene Builder" edits res://scenes/<scene_id>.json (scene settings, parallax
// layers, mood, placed characters, spawns, exits and triggers) with a 16:9 preview that places
// the selected item where you click. "Dialogue Script" shows the StudioDialogueEditor.
class StudioStoryPage : public VBoxContainer {
	GDCLASS(StudioStoryPage, VBoxContainer);

public:
	enum EntityKind {
		KIND_CHARACTER,
		KIND_SPAWN,
		KIND_EXIT,
		KIND_TRIGGER,
		KIND_MAX,
	};

	static constexpr int MOOD_EFFECT_COUNT = 6;

private:
	enum Mode {
		MODE_SCENE_BUILDER,
		MODE_DIALOGUE_SCRIPT,
	};

	enum BrowseTarget {
		BROWSE_MUSIC,
		BROWSE_LAYER_TEXTURE,
	};

	// What a left-click on the preview moves (a page setting, not saved).
	enum ClickTarget {
		CLICK_ENTITY, // The selected item of the active Cast / Spawns / Exits / Triggers tab.
		CLICK_LAYER, // The selected layer's offset_x / offset_y.
	};

	static constexpr int PENDING_NONE = -1;
	static constexpr int PENDING_NEW_SCENE = -2;

	// Data. `scene` is the whole scene file, so unknown keys survive a save. Arrays and
	// Dictionaries are shared, so editing an entry of scene["layers"] edits `scene` too.
	Dictionary scene;
	String loaded_path; // Empty for a new scene that hasn't been saved yet.
	bool scene_open = false;
	bool dirty = false;
	bool updating_fields = false; // Set while filling widgets from data, so change signals don't write back.
	String installment_id;
	PackedStringArray character_ids; // From res://data/characters.json, for the Cast picker.
	PackedStringArray scene_files; // res://scenes/*.json, in list order.
	Vector<Ref<Texture2D>> layer_textures; // Parallel to scene["layers"].
	int current_layer = -1;
	int current_entity[KIND_MAX] = { -1, -1, -1, -1 };
	int active_kind = KIND_CHARACTER;
	real_t camera_x = 0;
	int click_target = CLICK_ENTITY;
	int pending_action = PENDING_NONE; // What to do after "Discard unsaved changes?" is confirmed.

	// Mode bar and the two modes.
	Button *scene_mode_button = nullptr;
	Button *dialogue_mode_button = nullptr;
	HBoxContainer *scene_builder = nullptr;
	StudioDialogueEditor *dialogue_editor = nullptr;

	// Left column: scene browser.
	ItemList *scene_list = nullptr;
	Button *new_scene_button = nullptr;
	Button *save_button = nullptr;
	Label *status_label = nullptr;

	// Center column: 16:9 preview.
	Control *canvas = nullptr;
	HSlider *camera_slider = nullptr;
	Label *camera_label = nullptr;
	Label *readout_label = nullptr;
	OptionButton *click_target_option = nullptr;

	// Right column: inspector, hidden until a scene is open.
	Control *inspector = nullptr;
	LineEdit *id_edit = nullptr;
	LineEdit *title_edit = nullptr;
	SpinBox *chapter_spin = nullptr;
	SpinBox *width_spin = nullptr;
	SpinBox *floor_spin = nullptr;
	LineEdit *music_edit = nullptr;

	ItemList *layer_list = nullptr;
	Button *remove_layer_button = nullptr;
	Button *layer_up_button = nullptr;
	Button *layer_down_button = nullptr;
	Control *layer_fields = nullptr;
	LineEdit *layer_name_edit = nullptr;
	LineEdit *layer_texture_edit = nullptr;
	SpinBox *layer_x_spin = nullptr;
	SpinBox *layer_y_spin = nullptr;
	SpinBox *layer_scale_spin = nullptr;
	SpinBox *parallax_x_spin = nullptr;
	SpinBox *parallax_y_spin = nullptr;
	SpinBox *opacity_spin = nullptr;
	CheckBox *in_front_check = nullptr;

	OptionButton *mood_option = nullptr;
	CheckBox *effect_checks[MOOD_EFFECT_COUNT] = {};
	HSlider *effect_sliders[MOOD_EFFECT_COUNT] = {};

	TabContainer *entity_tabs = nullptr;
	ItemList *entity_lists[KIND_MAX] = {};
	Button *remove_entity_buttons[KIND_MAX] = {};
	Control *entity_field_boxes[KIND_MAX] = {};
	Vector<Control *> entity_widgets[KIND_MAX]; // One widget per field, in field-spec order.
	Button *edit_dialogue_button = nullptr; // On the Triggers tab.

	EditorFileDialog *file_dialog = nullptr;
	BrowseTarget browse_target = BROWSE_MUSIC;
	ConfirmationDialog *discard_dialog = nullptr;

	// Helpers.
	Array _get_entities(int p_kind) const;
	Dictionary _get_entity(int p_kind, int p_index) const;
	Dictionary _get_current_layer() const;
	int _get_width() const;
	int _get_floor_y() const;
	void _set_dirty(bool p_dirty);
	void _set_status(const String &p_text);
	void _load_character_ids();
	Vector2 _canvas_to_scene(const Vector2 &p_point) const;

	// Scene files.
	void _refresh_scene_list();
	void _select_loaded_scene_in_list();
	void _open_scene_file(const String &p_path);
	void _create_new_scene();
	void _close_scene();
	void _scene_list_selected(int p_index);
	void _new_scene_pressed();
	void _discard_confirmed();
	void _save_scene();

	// Filling widgets from data.
	void _fill_all();
	void _fill_scene_fields();
	void _update_camera_range();
	void _rebuild_layer_list();
	void _select_layer(int p_index);
	void _fill_layer_fields();
	void _reload_layer_textures();
	void _fill_mood_fields();
	void _rebuild_entity_list(int p_kind);
	void _select_entity(int p_kind, int p_index);
	void _fill_entity_fields(int p_kind);

	// Scene and audio fields.
	void _id_changed(const String &p_text);
	void _title_changed(const String &p_text);
	void _music_changed(const String &p_text);
	void _scene_value_changed(double p_value);
	void _camera_changed(double p_value);

	// Layers.
	void _layer_selected(int p_index);
	void _add_layer();
	void _remove_layer();
	void _move_layer(int p_direction);
	void _layer_name_changed(const String &p_text);
	void _layer_texture_changed(const String &p_text);
	void _layer_value_changed(double p_value);
	void _layer_front_toggled(bool p_pressed);

	// Mood.
	void _mood_preset_selected(int p_index);
	void _mood_effect_toggled(bool p_pressed, int p_effect);
	void _mood_amount_changed(double p_value, int p_effect);

	// Cast, spawns, exits and triggers.
	void _entity_tab_changed(int p_tab);
	void _entity_selected(int p_index, int p_kind);
	void _add_entity(int p_kind);
	void _remove_entity(int p_kind);
	void _set_entity_field(int p_kind, int p_field, const Variant &p_value);
	void _entity_text_changed(const String &p_text, int p_kind, int p_field);
	void _entity_value_changed(double p_value, int p_kind, int p_field);
	void _entity_toggled(bool p_pressed, int p_kind, int p_field);
	void _entity_option_selected(int p_index, int p_kind, int p_field);
	void _edit_trigger_dialogue();

	// Modes.
	void _set_mode(int p_mode);

	// Files.
	void _browse(int p_target);
	void _file_selected(const String &p_path);

	// Preview.
	Rect2 _get_layer_rect(int p_index) const;
	bool _is_full_screen_layer(int p_index) const;
	void _canvas_draw();
	void _draw_layers(bool p_in_front, real_t p_scale);
	void _canvas_gui_input(const Ref<InputEvent> &p_event);
	void _canvas_mouse_exited();
	void _click_target_selected(int p_index);

protected:
	void _notification(int p_what);

public:
	void set_installment_id(const String &p_installment_id);
	// Switches to Dialogue Script and opens (or prepares) p_dialogue_id, owned by a scene or map ID.
	void edit_dialogue(const String &p_dialogue_id, const String &p_owner_id);

	StudioStoryPage();
};
